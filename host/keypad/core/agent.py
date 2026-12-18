"""Agent ties sessions, transcripts, keypads and configuration together. It is
the device-event sink: the keypad shows sessions and asks to bring one's terminal to the front."""

from __future__ import annotations

import logging
import threading
import time
from collections.abc import Callable
from pathlib import Path
from typing import TYPE_CHECKING, Any

from .. import config, focus, proto
from .ctx import Ctx
from .hooks import Hooks
from .sessions import ATTENTION, DONE, ERROR, IDLE, THINKING, TOOL, Sessions, short, wire
from .stats import Stats
from .text import clip, tool_verb
from .transcript import INTERRUPT, USER, Tail
from .transcript import TOOL as T_TOOL

if TYPE_CHECKING:
    from ..device.hub import Conn, Hub


USAGE_LIMIT = "Usage limit"  # the title of a session stopped by the usage limit (the keypad shows it tired)
BRIGHTNESS = (20, 50, 80, 100)  # what the brightness key steps through (%)
POLL_EVERY = 0.3  # s between looks at the sessions' transcripts
FRONT_EVERY = 1.0  # s between looks at which terminal is in front (only while a session waits to be seen)
LOCATE_EVERY = 20.0  # s between looks for the Claude Code process of sessions whose terminal is not known
DISCOVER_WITHIN = 900  # s: transcripts touched this recently belong to sessions already running when the agent starts
DECIDE_TIMEOUT = 600  # s a permission request waits for yes / no on the keypad before the terminal asks
ASK_TICK = 0.2  # s between looks while a permission request waits
HANDBACK_GRACE = 2.0  # s after a request starts in which PC input does not hand it back to the terminal
DENY_MESSAGE = "The user denied this from the hardware keypad."


class Agent:
    def __init__(self, cfg: config.Config, store: config.Store, log: logging.Logger,
                 presence: Callable[[], tuple[float, bool]] | None = None):
        self.log = log
        self.presence = presence  # seconds since any input at the PC (shown by `keypad status`)
        self.store = store
        self.hub: Hub | None = None
        self.sessions = Sessions()
        self._cfg_lock = threading.Lock()
        self._cfg = cfg
        self._dirty = threading.Event()
        self.stats = Stats()
        self._hooks = Hooks(self)
        self.sessions.on_change = self.mark_dirty
        self._tails: dict[str, Tail] = {}
        self._unreadable: set[str] = set()  # sessions whose transcript could not be understood (logged once)
        self._tail_lock = threading.Lock()
        self.focuser = focus  # replaced in tests
        self._asks: dict[str, tuple[str, threading.Event, list[bool]]] = {}  # sid -> (ask id, answered, [yes])
        self._ask_lock = threading.Lock()
        self._ask_n = 0

    def hook(self, ctx: Ctx, event: str, payload: dict[str, Any]) -> dict[str, Any]:
        """Claude Code's hook: {} (no decision), except a permission request answered on the keypad."""
        t0 = time.monotonic()
        try:
            return self._hooks.hook(ctx, event, payload)
        finally:
            self.stats.hook(event, time.monotonic() - t0)

    # ---- settings ----

    def config(self) -> config.Config:
        with self._cfg_lock:
            return self._cfg.copy()

    def set_config(self, c: config.Config) -> None:
        with self._cfg_lock:
            self._cfg = c.copy()
        self.mark_dirty()

    def presence_view(self) -> dict[str, Any]:
        """Whether you are at the PC (shown by `keypad status`)."""
        idle, ok = self.presence() if self.presence else (0.0, False)
        return {"known": True, "idle": int(idle)} if ok else {"known": False}

    def mark_dirty(self) -> None:
        self._dirty.set()

    def run(self, stop: threading.Event) -> None:
        """Follows the sessions' transcripts and pushes status updates to the keypads until stop is set."""
        self.discover()
        next_poll = next_front = 0.0
        next_locate = time.monotonic() + LOCATE_EVERY
        while not stop.is_set():
            if self._dirty.wait(POLL_EVERY):
                time.sleep(0.08)  # coalesce bursts of events
                self._dirty.clear()
                self.push_status()
            now = time.monotonic()
            if now >= next_poll:
                next_poll = now + POLL_EVERY
                self.sync()
            if now >= next_front:
                next_front = now + FRONT_EVERY
                self.check_front()
            if now >= next_locate:
                next_locate = now + LOCATE_EVERY
                self.locate_missing()

    # ---- what the hooks report ----

    def attention(self, sid: str, title: str, detail: str, cwd: str = "") -> None:
        """Claude Code waits for you in this session (a permission prompt or a question)."""
        self.sync(sid)
        self.sessions.touch(sid, ATTENTION, title, detail, cwd)

    def decide(self, ctx: Ctx, sid: str, title: str, detail: str, cwd: str = "") -> dict[str, Any]:
        """A permission request: shown on the keypads with yes / no, and held until a key answers it.
        {} (the terminal asks, as without the keypad) when no keypad is connected, when Claude Code
        gives up on the hook, when you type in that session's terminal, or after DECIDE_TIMEOUT."""
        self.attention(sid, title, detail, cwd)
        if not self.targets():
            return {}
        with self._ask_lock:
            self._ask_n += 1
            ask, ev, ans = str(self._ask_n), threading.Event(), []
            self._asks[sid] = (ask, ev, ans)
        self.sessions.set_ask(sid, ask)
        start = time.monotonic()
        why = "timeout"
        try:
            while time.monotonic() - start < DECIDE_TIMEOUT:
                if ev.wait(ASK_TICK):
                    why = "answered"
                    break
                x = self.sessions.get(sid)
                if ctx.done() or x is None or x.state != ATTENTION:
                    why = "gone"
                    break
                if not self.targets():
                    why = "no keypad"
                    break
                if self._typing_in(x, time.monotonic() - start):
                    why = "answered at the PC"
                    break
        finally:
            with self._ask_lock:
                if self._asks.get(sid, (None,))[0] == ask:
                    del self._asks[sid]
            self.sessions.set_ask(sid, "")
        if not ans:
            self.log.info("permission left to the terminal (%s)", why)
            return {}
        yes = ans[0]
        self.log.info("permission %s on the keypad: %s", "allowed" if yes else "denied", detail)
        self.sessions.touch(sid, THINKING, "Allowed" if yes else "Denied", detail)
        decision: dict[str, Any] = {"behavior": "allow"} if yes else {"behavior": "deny", "message": DENY_MESSAGE}
        return {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": decision}}

    def _typing_in(self, x: Any, waited: float) -> bool:
        """You are at the PC, in this session's terminal: the request is answered there."""
        if waited < HANDBACK_GRACE or not self.presence or not x.locator:
            return False
        idle, ok = self.presence()
        if not ok or idle >= waited - HANDBACK_GRACE:
            return False
        try:
            return bool(self.focuser.showing(x.locator, self.focuser.front()))
        except Exception:
            return False

    def answer(self, sid: str, ask: str, yes: bool) -> bool:
        """The keypad answered a permission request. False if it is no longer waiting."""
        x = self.sessions.find(sid)
        if x is None:
            return False
        with self._ask_lock:
            cur = self._asks.get(x.id)
            if cur is None or cur[0] != ask:
                return False
            cur[2].append(yes)
            cur[1].set()
        return True

    def finished(self, sid: str, last: str, cwd: str = "") -> None:
        """Claude finished its turn."""
        with self._tail_lock:
            if t := self._tails.get(sid):
                t.turn_over()
        self.sessions.touch(sid, DONE, "Finished", last, cwd)
        self.update_work(sid)
        self.check_front()  # finished in the tab you are looking at: nothing to tell you
        x = self.sessions.get(sid)
        if x and x.unseen and self.config().behavior.notify_when_finished:
            self.toast(f"Claude finished: {x.project or short(sid)}", "ok", 4000)

    def failed(self, sid: str, why: str, cwd: str = "", limit: bool = False) -> None:
        """The turn ended on an error (API error, rate limit). `limit`: the usage ran out (the keypad looks tired)."""
        with self._tail_lock:
            if t := self._tails.get(sid):
                t.turn_over()
        self.sessions.touch(sid, ERROR, USAGE_LIMIT if limit else "Error", why, cwd)

    # ---- the live feed: the sessions' transcripts ----

    def discover(self, root: Path | None = None) -> None:
        """Picks up sessions that were already running when the agent started:
        their transcripts under ~/.claude/projects, touched a few minutes ago."""
        from .. import claudecfg

        root = root or claudecfg.home() / "projects"
        now = time.time()
        found: list[tuple[float, Path]] = []
        try:
            for f in root.glob("*/*.jsonl"):
                try:  # one unreadable file (a path past Windows' 260 characters) must not hide the others
                    mtime = f.stat().st_mtime
                except OSError:
                    continue
                if now - mtime < DISCOVER_WITHIN:
                    found.append((mtime, f))
        except OSError:
            return
        for _, f in sorted(found)[-8:]:
            if self.sessions.get(f.stem) is None:
                self.sessions.touch(f.stem, IDLE, "Ready", "")
                self.sessions.set_transcript(f.stem, str(f))
        self.sync()
        self.locate_missing()

    def locate_missing(self) -> None:
        """Finds the terminal of sessions that started before Keypad listened (no SessionStart hook)."""
        live = self.sessions.live()
        missing = [(x.id, x.cwd) for x in live if not x.locator and x.cwd]
        if not missing or not self.focuser.supported():
            return
        known = {p for x in live for p, _ in focus.chain(x.locator)}
        try:
            from ..focus import procs

            found = procs.match(missing, known)
        except Exception as e:  # psutil missing or the OS refused: switching just stays unavailable
            self.log.debug("could not look for Claude Code processes: %s", e)
            return
        for sid, loc in found.items():
            self.sessions.set_locator(sid, loc)
            self.log.info("found the terminal of session %s (pid %s)", short(sid), loc["chain"][0][0] if loc["chain"] else "?")
        if found:
            self.mark_dirty()

    def forget(self, sid: str) -> None:
        with self._tail_lock:
            self._tails.pop(sid, None)
        self._unreadable.discard(sid)

    def sync(self, only: str = "") -> None:
        """Reads what the sessions' transcripts gained since last time (all of
        them, or just `only`) and mirrors it on the keypads."""
        changed = False
        for x in self.sessions.live():
            if (only and x.id != only) or not x.transcript:
                continue
            with self._tail_lock:
                tail = self._tails.get(x.id)
                if tail is None or tail.path != x.transcript:
                    tail = self._tails[x.id] = Tail(x.transcript)
                first, before = not tail.seen, tail.activity
                entries = tail.poll()
                moved = tail.activity - before
            if not tail.readable() and x.id not in self._unreadable:
                self._unreadable.add(x.id)
                self.log.warning("the transcript of session %s is not in a format Keypad knows (%d lines, no messages): "
                                 "its feed stays empty", short(x.id), tail.lines)
            if tail.title:
                self.sessions.set_name(x.id, tail.title)
            if tail.mode:
                self.sessions.set_mode(x.id, tail.mode)
            self.sessions.set_cwd(x.id, tail.cwd)
            if first:
                for e in entries:
                    self.sessions.add_log(x.id, {"k": e.kind, "t": e.text})
                changed = True
            elif entries or moved:
                self.follow(x.id, entries, moved)
                changed = True
            changed = self.update_work(x.id) or changed
        if changed:
            self.mark_dirty()

    def update_work(self, sid: str) -> bool:
        """Subagents and background jobs, from the session's transcript."""
        with self._tail_lock:
            t = self._tails.get(sid)
            work = (t.subagents(), t.bg) if t else (0, 0)
        return self.sessions.set_work(sid, *work)

    def follow(self, sid: str, entries: list, moved: int) -> None:
        """New lines of a session's transcript: log them, and move its state along."""
        for e in entries:
            if e.kind != INTERRUPT:
                self.sessions.add_log(sid, {"k": e.kind, "t": e.text})
        s = self.sessions.get(sid)
        if not s:
            return
        with self._tail_lock:
            t = self._tails.get(sid)
            tool, detail = t.tool() if t else ("", "")
        last = entries[-1] if entries else None
        if last is not None and last.kind == INTERRUPT:
            with self._tail_lock:
                if t:
                    t.turn_over()
            self.sessions.touch(sid, IDLE, "Interrupted", "")
            return
        if s.state in (IDLE, DONE, ERROR):
            # Only a prompt or a tool call starts new work: Claude's last words of a finished turn may
            # arrive after its Stop hook.
            if last is None or last.kind not in (USER, T_TOOL):
                return
        elif s.state == ATTENTION and not moved:
            return  # still waiting for you
        if tool:
            self.sessions.touch(sid, TOOL, tool_verb(tool), detail)
        elif last is not None and last.kind == USER:
            self.sessions.touch(sid, THINKING, "Thinking", clip(last.text, 160))
        else:  # Claude's text, a tool's result, or the answer to a request: back to thinking
            self.sessions.touch(sid, THINKING, "Thinking", "")

    # ---- the PC's foreground ----

    def check_front(self) -> None:
        """A finished session whose terminal tab is in front has been seen."""
        waiting = [x for x in self.sessions.live() if x.unseen and x.locator]
        if not waiting:
            return
        fr = self.focuser.front()
        for x in waiting:
            if self.focuser.showing(x.locator, fr) and self.sessions.seen(x.id):
                self.log.debug("session %s seen at the PC", short(x.id))

    def bring_to_front(self, sid: str) -> None:
        """The keypad asked for a session's terminal."""
        x = self.sessions.find(sid)
        if x is None:
            return
        name = x.project or short(x.id)
        if not x.locator:
            self.locate_missing()
            x = self.sessions.find(sid) or x
        if not x.locator:
            self.toast(f"{name}: restart the session to switch to it", "warn", 3000)
            return
        if self.focuser.activate(x.locator, x.name):
            self.sessions.seen(x.id)
            self.stats.count("focus_ok")
        else:
            self.stats.count("focus_failed")
            self.toast(f"Could not find the terminal of {name}", "warn", 3000)

    # ---- keypads ----

    def targets(self) -> list[str]:
        """The keypads that are connected over Wi-Fi."""
        if self.hub is None:
            return []
        return [c.id for c in self.hub.conns() if c.live]

    def toast(self, text: str, level: str = "info", ms: int = 2500) -> None:
        """A short message on every keypad."""
        if self.hub is None:
            return
        for c in self.hub.conns():
            if c.live:
                c.send({"t": "toast", "text": proto.fit(clip(text, 60), proto.TOAST_TEXT), "level": level, "ms": ms})

    def shown_id(self) -> str:
        cur = self.sessions.current()
        return cur.id if cur else ""

    def push_status(self) -> None:
        if self.hub is None:
            return
        live = self.sessions.live()
        lst = wire(live)
        sel = short(self.shown_id())
        if not any(s["id"] == sel for s in lst):
            sel = lst[0]["id"] if lst else ""
        log = next((x.log for x in live if short(x.id) == sel), [])
        for c in (c for c in self.hub.conns() if c.live):
            c.send({"t": "status", "sessions": lst, "sel": sel})
            c.push_feed(sel, log)

    def connected(self, c: Conn) -> None:
        c.feed = None  # a (re)connected keypad has no transcript yet
        if c.live:  # a cable used for setup shows nothing
            self.stats.count("keypad_connects")
            self.push_status()

    def disconnected(self, c: Conn) -> None:
        if c.live:
            self.stats.count("keypad_disconnects")
        self.mark_dirty()

    def message(self, c: Conn, m: dict[str, Any]) -> None:
        t, sid = m["t"], str(m.get("sid", ""))
        if t == "session":
            self.sessions.select(sid)
            self.mark_dirty()
        elif t == "focus":
            self.sessions.select(sid)
            threading.Thread(target=self.bring_to_front, args=(sid,), daemon=True).start()  # may take a second
        elif t == "seen":
            if (x := self.sessions.find(sid)) is not None:
                self.sessions.seen(x.id)
        elif t == "act":
            self.quick_action(c, str(m.get("a", "")))
        elif t == "answer":
            if not self.answer(sid, str(m.get("ask", "")), m.get("yes") is True):
                self.toast("That request is no longer waiting", "warn", 2000)

    def quick_action(self, c: Conn, name: str) -> None:
        """Brightness and the finished alert."""
        if name == "bright":
            d = self.store.device(c.id)
            if d is None:
                return
            level = next((v for v in BRIGHTNESS if v > d.brightness), BRIGHTNESS[0])
            self.store.update(c.id, lambda x: setattr(x, "brightness", level))
            if self.hub:
                self.hub.send_settings(c.id)
            self.toast(f"Brightness {level}%", "info", 1500)
        elif name == "alert":
            cfg = self.config()
            cfg.behavior.notify_when_finished = not cfg.behavior.notify_when_finished
            self.set_config(cfg)
            try:
                config.save(cfg)
            except OSError as e:
                self.log.warning("settings not saved: %s", e)
            self.toast("Finished alert " + ("on" if cfg.behavior.notify_when_finished else "off"), "info", 2000)

    # ---- snapshot for the tray and CLI ----

    def snapshot(self) -> dict[str, Any]:
        live = self.sessions.live()
        conns = self.hub.conns() if self.hub is not None else []
        on = {x["id"] for x in wire(live)}  # the sessions a keypad lists (the latest 8)
        sessions = []
        for x in live:
            v = x.view()
            v.pop("log", None)
            v["on_keypad"] = short(x.id) in on
            v["feed_ok"] = x.id not in self._unreadable
            v["can_focus"] = bool(x.locator) and self.focuser.supported()
            sessions.append(v)
        return {
            "host_id": self.store.host_id(), "keypads": [c.info() for c in conns],
            "devices": [d.view() for d in self.store.devices()], "problems": dict(self.hub.problems) if self.hub else {},
            "sessions": sessions, "presence": self.presence_view(), "current": self.shown_id(),
            "stats": self.stats.view(),
        }

