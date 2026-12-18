"""Installs and removes the keypad's Claude Code integration: command hooks in
~/.claude/settings.json. Only entries that run our own binary are ever touched,
and every write is preceded by a backup."""

from __future__ import annotations

import json
import os
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .config import write_atomic

QUICK_TIMEOUT = 10  # hooks tell the agent and answer {} at once
DECIDE_TIMEOUT = 630  # PermissionRequest waits for yes / no on the keypad (the agent gives up after 600 s)
KEEP_BACKUPS = 5

# event -> tool matcher. The hooks report where a session is in its turn; only PermissionRequest decides
# (yes / no on the keypad).
# PreToolUse is only for AskUserQuestion (a question waits for you).
EVENTS = {
    "SessionStart": "", "SessionEnd": "", "UserPromptSubmit": "", "PreToolUse": "AskUserQuestion",
    "PermissionRequest": "", "Notification": "", "Stop": "", "StopFailure": "",
}
# Left by older versions (which asked "continue?" on the keypad): removed on install.
OLD_ENV = ("CLAUDE_CODE_STOP_HOOK_BLOCK_CAP",)


def home() -> Path:
    if d := os.environ.get("CLAUDE_CONFIG_DIR"):
        return Path(d)
    return Path.home() / ".claude"


def settings_path() -> Path:
    """The user-scope Claude Code settings file."""
    return home() / "settings.json"


@dataclass
class Status:
    hooks: int = 0  # number of our hook entries
    expected: int = len(EVENTS)  # number we would install
    binary: str = ""  # binary the hooks should point at
    stale: bool = False  # hooks point at another binary path, or carry an older install's timeouts
    old: bool = False  # our binary, with an older install's timeouts (install again to update)
    settings: str = ""

    @property
    def installed(self) -> bool:
        return self.hooks == self.expected and not self.stale


def _read_settings() -> dict[str, Any]:
    p = settings_path()
    try:
        text = p.read_text(encoding="utf-8")
    except FileNotFoundError:
        return {}
    if not text.strip():
        return {}
    try:
        m = json.loads(text)
    except ValueError as e:
        raise RuntimeError(f"{p} is not valid JSON: {e}") from e
    if not isinstance(m, dict):
        raise RuntimeError(f"{p} is not a JSON object")
    return m


def _write_settings(m: dict[str, Any]) -> None:
    p = settings_path()
    p.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    data = (json.dumps(m, indent=2, ensure_ascii=False) + "\n").encode()
    try:
        old = p.read_bytes()
    except FileNotFoundError:
        old = None
    if old is not None:
        if old == data:
            return  # nothing to change: no write, no backup
        bak = p.with_name(p.name + ".keypad-backup-" + time.strftime("%Y%m%d-%H%M%S"))
        write_atomic(bak, old, 0o600)
        backups = sorted(p.parent.glob(p.name + ".keypad-backup-*"))  # the timestamp sorts chronologically
        for b in backups[:-KEEP_BACKUPS]:
            b.unlink(missing_ok=True)
    write_atomic(p, data, 0o600)


def _ours(h: Any) -> str | None:
    """The binary a hook handler runs, if it is one of ours."""
    if not isinstance(h, dict):
        return None
    cmd, args = h.get("command"), h.get("args")
    if not isinstance(cmd, str) or not isinstance(args, list) or not args or args[0] != "hook":
        return None
    name = Path(cmd.replace("\\", "/")).name.lower().removesuffix(".exe")
    return cmd if name == "keypad" else None


def _strip(hooks: dict[str, Any]) -> None:
    """Removes our handlers from every event, dropping groups left empty."""
    for ev in list(hooks):
        keep = []
        for g in hooks[ev] if isinstance(hooks[ev], list) else []:
            if not isinstance(g, dict):
                keep.append(g)
                continue
            lst = g.get("hooks") if isinstance(g.get("hooks"), list) else []
            rest = [h for h in lst if _ours(h) is None]
            if lst and not rest:
                continue
            keep.append({**g, "hooks": rest})
        if keep:
            hooks[ev] = keep
        else:
            del hooks[ev]


def install(binary: str) -> None:
    """Adds hooks for binary (replacing any of ours)."""
    m = _read_settings()
    hooks = m.get("hooks") if isinstance(m.get("hooks"), dict) else {}
    _strip(hooks)
    for ev, matcher in EVENTS.items():
        entry = {"type": "command", "command": binary, "args": ["hook", ev],
                 "timeout": DECIDE_TIMEOUT if ev == "PermissionRequest" else QUICK_TIMEOUT}
        hooks.setdefault(ev, []).append({**({"matcher": matcher} if matcher else {}), "hooks": [entry]})
    m["hooks"] = hooks
    _drop_old_env(m)
    _write_settings(m)


def _drop_old_env(m: dict[str, Any]) -> None:
    if isinstance(m.get("env"), dict):
        for k in OLD_ENV:
            m["env"].pop(k, None)
        if not m["env"]:
            del m["env"]


def uninstall() -> None:
    """Removes everything install added."""
    m = _read_settings()
    if isinstance(m.get("hooks"), dict):
        _strip(m["hooks"])
        if not m["hooks"]:
            del m["hooks"]
    _drop_old_env(m)
    _write_settings(m)


def check(binary: str) -> Status:
    st = Status(binary=binary, settings=str(settings_path()))
    try:
        m = _read_settings()
    except RuntimeError:
        return st
    hooks = m.get("hooks") if isinstance(m.get("hooks"), dict) else {}
    for ev in EVENTS:
        for g in hooks.get(ev) or []:
            for h in (g.get("hooks") or []) if isinstance(g, dict) else []:
                if (cmd := _ours(h)) is not None:
                    st.hooks += 1
                    want = DECIDE_TIMEOUT if ev == "PermissionRequest" else QUICK_TIMEOUT
                    if cmd != binary:
                        st.stale = True
                    elif h.get("timeout") != want:
                        st.stale = st.old = True
    return st
