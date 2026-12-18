"""The registry of Claude Code sessions, keyed by session_id, and which one the keypad shows."""

from __future__ import annotations

import copy
import threading
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Any

from .. import proto
from .markdown import device_text, render
from .text import clip, project_of

# A session's own state (what hooks and the transcript say it is doing):
IDLE, THINKING, TOOL, ATTENTION, DONE, ERROR = "idle", "thinking", "tool", "attention", "done", "error"
ENDED = "ended"  # internal: the session is gone
# What the keypad and the tray are told (`phase`): the own state, with subagents and background work folded in.
# ui.cpp compares against these words only.
AGENT, SWARM, BACKGROUND = "agent", "swarm", "background"
PHASES = (IDLE, THINKING, TOOL, AGENT, SWARM, BACKGROUND, ATTENTION, DONE, ERROR)
BUSY = {THINKING, TOOL}
STALE_AFTER = 6 * 3600

# transcript line kinds
LOG_USER, LOG_CLAUDE, LOG_RESULT = "u", "c", "r"
LOG_MAX = 32  # the keypad scrolls back through these (firmware MAX_LOG)
MAX_SESSIONS = 8  # one per key

HOLD = 10.0  # s a session chosen on the keypad stays shown against plain activity elsewhere
DWELL = 4.0  # s at least between two switches for plain activity (no flicker between busy sessions)


@dataclass
class Session:
    id: str
    project: str = ""
    cwd: str = ""
    transcript: str = ""  # path of the session's transcript file (the live feed follows it)
    state: str = IDLE
    title: str = ""
    detail: str = ""
    subagents: int = 0  # subagents running now (Task / Agent tool calls without a result)
    bg: int = 0  # background shells and agents still running
    unseen: bool = False  # finished (or failed) and you have not looked at it on the PC yet
    slot: int = -1  # its key, 0-7, for as long as it lives
    started: float = field(default_factory=time.time)
    turn: float = 0.0  # when the current stretch of work began (the keypad's elapsed timer)
    last: float = field(default_factory=time.time)
    name: str = ""  # the session's title, as on its terminal tab
    mode: str = ""  # Claude Code's permission mode (default, acceptEdits, plan, auto, dontAsk, bypassPermissions; "" = not seen yet)
    locator: dict[str, Any] = field(default_factory=dict)  # how to find its terminal (focus/), from the SessionStart hook
    log: list[dict[str, str]] = field(default_factory=list)  # latest transcript lines, oldest first
    ask: str = ""  # id of a permission request the keypad may answer yes / no ("" = none)

    def view(self) -> dict[str, Any]:
        d = {k: copy.copy(v) for k, v in self.__dict__.items()}
        d["phase"] = phase(self)
        return d


def phase(x: Session) -> str:
    """The word the keypad shows for a session."""
    if x.state in (ATTENTION, ERROR):
        return x.state
    if x.state in BUSY:
        return SWARM if x.subagents >= 2 else AGENT if x.subagents == 1 else x.state
    if x.state == DONE and x.unseen:
        return DONE
    if x.bg > 0 or x.subagents > 0:
        return BACKGROUND
    return IDLE


def priority(p: str) -> int:
    """How much a phase needs you: what the keypad switches to first."""
    return {ATTENTION: 3, ERROR: 2, DONE: 2}.get(p, 1 if p != IDLE else 0)


def fit_log(kind: str, text: str) -> str:
    """A transcript entry as the keypad stores it: Claude's text whole (up to
    8 KB) with its Markdown styled, your prompt up to 2 KB, tool lines short."""
    if kind == LOG_CLAUDE:
        return render(text, max_bytes=proto.LOG_CLAUDE_TEXT)
    return proto.fit(device_text(text), proto.LOG_USER_TEXT if kind == LOG_USER else proto.LOG_TEXT)


def short(sid: str) -> str:
    return sid[:8]


class Sessions:
    def __init__(self, clock: Callable[[], float] = time.time) -> None:
        self._lock = threading.Lock()
        self._m: dict[str, Session] = {}
        self._current = ""
        self._chosen_at = -1e9  # when a session was last chosen on the keypad
        self._switched_at = -1e9  # when the shown session last changed by itself
        self.now = clock
        self.on_change: Callable[[], None] = lambda: None  # called after a session's state changed

    # ---- registry ----

    def _get(self, sid: str) -> Session:
        x = self._m.get(sid)
        if x is None:
            x = self._m[sid] = Session(id=sid, started=self.now(), last=self.now())
            self._prune(keep=sid)
            used = {s.slot for s in self._m.values()}
            x.slot = next((i for i in range(MAX_SESSIONS) if i not in used), -1)
        return x

    def _prune(self, keep: str) -> None:
        """Drops a session once there are too many: an ended one, else the least recently
        active idle one, else the least recently active; never the one just added or the shown one."""
        if len(self._m) <= MAX_SESSIONS:
            return
        cands = [x for x in self._m.values() if x.id not in (keep, self._current)]
        if not cands:
            return
        rank = {ENDED: 0, IDLE: 1}
        del self._m[min(cands, key=lambda x: (rank.get(phase(x) if x.state != ENDED else ENDED, 2), x.last)).id]

    def get(self, sid: str) -> Session | None:
        with self._lock:
            x = self._m.get(sid)
            return copy.deepcopy(x) if x else None

    def find(self, prefix: str) -> Session | None:
        """The live session whose id starts with prefix (the keypad sends 8 characters)."""
        with self._lock:
            for sid, x in self._m.items():
                if prefix and sid.startswith(prefix) and x.state != ENDED:
                    return copy.deepcopy(x)
        return None

    def project(self, sid: str) -> str:
        x = self.get(sid)
        return x.project if x else ""

    def live(self) -> list[Session]:
        """Sessions with recent activity, newest first."""
        now = self.now()
        with self._lock:
            out = [copy.deepcopy(x) for x in self._m.values() if x.state != ENDED and now - x.last < STALE_AFTER]
        return sorted(out, key=lambda x: x.last, reverse=True)

    # ---- state ----

    def start(self, sid: str, cwd: str, locator: dict[str, Any] | None = None) -> None:
        """Registers a (re)started session."""
        with self._lock:
            x = self._get(sid)
            x.started, x.subagents, x.bg, x.unseen = self.now(), 0, 0, False
            if locator:
                x.locator = locator
        self.touch(sid, IDLE, "Ready", "", cwd)

    def touch(self, sid: str, state: str, title: str, detail: str, cwd: str = "") -> None:
        """Records what a session is doing and decides which session the keypad shows."""
        with self._lock:
            x = self._get(sid)
            if cwd:
                x.cwd, x.project = cwd, project_of(cwd)
            before = priority(phase(x))
            if x.state not in BUSY and state in BUSY:
                x.turn = self.now()  # a new turn: restart the "Working… (12s)" timer
            if state in (DONE, ERROR):
                x.unseen = True
            elif state in BUSY or state == ATTENTION:
                x.unseen = False
            x.state, x.title, x.detail, x.last = state, title, detail, self.now()
            self._follow(x, before)
        self.on_change()

    def set_ask(self, sid: str, ask: str) -> None:
        """A permission request the keypad may answer (ask id), or none ("")."""
        with self._lock:
            x = self._m.get(sid)
            if x is None or x.ask == ask:
                return
            x.ask = ask
        self.on_change()

    def set_work(self, sid: str, subagents: int, bg: int) -> bool:
        """Subagents and background jobs running in a session (from its transcript). True if changed."""
        with self._lock:
            x = self._m.get(sid)
            if x is None or (x.subagents, x.bg) == (subagents, bg):
                return False
            before = priority(phase(x))
            x.subagents, x.bg = subagents, bg
            self._follow(x, before)
        self.on_change()
        return True

    def seen(self, sid: str) -> bool:
        """You looked at the session on the PC: a finished turn no longer waits for you."""
        with self._lock:
            x = self._m.get(sid)
            if x is None or not x.unseen:
                return False
            x.unseen = False
            if x.state == DONE:
                x.state, x.title = IDLE, "Idle"
        self.on_change()
        return True

    def _follow(self, x: Session, before: int) -> None:
        """Which session is shown after x changed (lock held).
        Something that needs you (a request, a finished turn, an error) comes to the front unless
        something needing you more is shown; plain activity comes to the front only when nothing
        urgent is shown, no session was chosen on the keypad in the last HOLD seconds and the
        screen has not switched in the last DWELL seconds."""
        now = self.now()
        if x.state == ENDED:
            if self._current == x.id:
                self._current = self._best(exclude=x.id)
            return
        cur = self._m.get(self._current)
        if cur is None or cur.state == ENDED:
            self._show(x.id)
            return
        mine = priority(phase(x))
        if cur.id == x.id:
            if mine < before and mine < 2:  # it no longer needs you: show the next one that does
                nxt = self._best(exclude=x.id, at_least=2)
                if nxt:
                    self._show(nxt)
            return
        theirs = priority(phase(cur))
        if mine >= 2:
            if mine > theirs:
                self._show(x.id)
        elif mine == 1 and theirs <= 1 and now - self._chosen_at >= HOLD and now - self._switched_at >= DWELL:
            self._show(x.id)

    def _show(self, sid: str) -> None:
        if sid != self._current:
            self._current, self._switched_at = sid, self.now()

    def _best(self, exclude: str = "", at_least: int = 0) -> str:
        """The session that needs you most (longest waiting first), else the latest active."""
        c = [x for x in self._m.values() if x.id != exclude and x.state != ENDED and priority(phase(x)) >= at_least]
        if not c:
            return ""
        top = max(priority(phase(x)) for x in c)
        if top >= 2:
            return min((x for x in c if priority(phase(x)) == top), key=lambda x: x.last).id
        return max(c, key=lambda x: x.last).id

    def select(self, prefix: str) -> bool:
        """Shows the session whose id starts with prefix (chosen on the keypad)."""
        with self._lock:
            for sid, x in self._m.items():
                if prefix and sid.startswith(prefix) and x.state != ENDED:
                    self._current, self._chosen_at = sid, self.now()
                    return True
        return False

    def current(self) -> Session | None:
        with self._lock:
            if self._current not in self._m or self._m[self._current].state == ENDED:
                self._current = self._best()
            sid = self._current
        return self.get(sid)

    # ---- the mirrored transcript ----

    def add_log(self, sid: str, *lines: dict[str, str]) -> None:
        """Appends transcript lines, skipping empty ones and immediate repeats."""
        with self._lock:
            x = self._get(sid)
            for line in lines:
                line = {"k": line["k"], "t": fit_log(line["k"], line["t"])}
                if line["t"] and not (x.log and x.log[-1] == line):
                    x.log.append(line)
            del x.log[:-LOG_MAX]

    def set_transcript(self, sid: str, path: str) -> None:
        if path:
            with self._lock:
                self._get(sid).transcript = path

    def set_cwd(self, sid: str, cwd: str) -> None:
        """The working directory, when a session was found before any hook told us."""
        if cwd:
            with self._lock:
                x = self._get(sid)
                if not x.cwd:
                    x.cwd, x.project = cwd, project_of(cwd)

    def set_name(self, sid: str, name: str) -> None:
        if name:
            with self._lock:
                self._get(sid).name = name

    def set_mode(self, sid: str, mode: str) -> None:
        with self._lock:
            self._get(sid).mode = mode

    def set_locator(self, sid: str, locator: dict[str, Any]) -> None:
        if locator:
            with self._lock:
                self._get(sid).locator = locator


def wire(sessions: list[Session], now: float | None = None) -> list[dict[str, Any]]:
    """Live sessions for the status message (at most 8, each on its key's slot)."""
    out = []
    now = time.time() if now is None else now
    for x in sessions[:MAX_SESSIONS]:
        d = {"id": short(x.id), "slot": x.slot, "project": proto.fit(x.project, proto.SESSION_PROJECT),
             "state": phase(x), "title": proto.fit(clip(x.title, 40), proto.SESSION_TITLE),
             "since": int(now - (x.turn or x.started)), "ago": int(now - x.last)}
        if x.detail:
            d["detail"] = proto.fit(clip(x.detail, 120), proto.SESSION_DETAIL)
        if x.name:
            d["name"] = proto.fit(clip(x.name, 38), proto.SESSION_NAME)
        if x.mode:
            d["mode"] = proto.fit(x.mode, proto.SESSION_MODE)
        if x.subagents:
            d["sub"] = x.subagents
        if x.bg:
            d["bg"] = x.bg
        if x.ask and x.state == ATTENTION:
            d["ask"] = x.ask
        out.append(d)
    return out
