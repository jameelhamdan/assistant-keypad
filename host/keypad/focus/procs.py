"""Locators for sessions that started before Keypad was listening (so no SessionStart hook told
us where their terminal is): their Claude Code process is found by its working folder, and
the locator is built from it the way hook.locator() builds one."""

from __future__ import annotations

import os
from typing import Any

from ..hook import ANCESTORS, ENV_HINTS


def _is_claude(p: Any) -> bool:
    name = (p.info.get("name") or "").lower()
    if name.removesuffix(".exe") == "claude":
        return True
    if name.removesuffix(".exe") in ("node", "bun"):
        return any("claude" in str(a).lower() for a in (p.info.get("cmdline") or [])[1:3])
    return False


def _norm(path: str) -> str:
    return os.path.normcase(os.path.normpath(path)) if path else ""


def claude_processes() -> list[tuple[str, Any]]:
    """(working folder, process) of every Claude Code process this user can see."""
    import psutil

    out = []
    for p in psutil.process_iter(["name", "cmdline"]):
        try:
            if _is_claude(p):
                out.append((_norm(p.cwd()), p))
        except (psutil.Error, OSError):
            continue
    return out


def locator_of(p: Any) -> dict[str, Any]:
    """The locator of a running Claude Code process: its parents, terminal and environment."""
    import psutil

    loc: dict[str, Any] = {}
    try:
        env = p.environ()
        loc["env"] = {k: env[k][:200] for k in ENV_HINTS if env.get(k)}
    except (psutil.Error, OSError):
        loc["env"] = {}
    try:
        if tty := p.terminal():
            loc["tty"] = tty
    except (psutil.Error, OSError, AttributeError):  # terminal() does not exist on Windows
        pass
    chain = []
    try:
        q = p
        while q is not None and q.pid > 1 and len(chain) < ANCESTORS:
            chain.append([q.pid, q.name()])
            q = q.parent()
    except (psutil.Error, OSError):
        pass
    loc["chain"] = chain
    return loc


def match(sessions: list[tuple[str, str]], known: set[int] | None = None,
          procs: list[tuple[str, Any]] | None = None) -> dict[str, dict[str, Any]]:
    """Locators for sessions given as (session id, working folder), newest first. A session belongs
    to the one Claude Code process started in its folder or a parent of it (a session's folder moves
    when it cd's into a subfolder); the nearest folder wins, an ambiguous match is left alone.
    `known` pids already belong to other sessions; each process goes to one session only."""
    procs = claude_processes() if procs is None else procs
    free = [(cwd, p) for cwd, p in procs if cwd and p.pid not in (known or set())]
    out = {}
    for sid, cwd in sessions:
        c = _norm(cwd)
        cands = [(pc, p) for pc, p in free if c == pc or c.startswith(pc.rstrip(os.sep) + os.sep)]
        if not cands:
            continue
        best = max(len(pc) for pc, _ in cands)
        cands = [(pc, p) for pc, p in cands if len(pc) == best]
        if len(cands) == 1:
            out[sid] = locator_of(cands[0][1])
            free.remove(cands[0])
    return out
