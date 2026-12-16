"""Brings a Claude Code session's terminal (window and, where the terminal allows it, tab)
to the front, and tells which session's terminal is in front now.

A session's locator comes from its SessionStart hook (hook.locator): the chain of
parent processes ([pid, name], nearest first), the tty (macOS) and a few of the
terminal's environment variables. Nothing here ever types into a terminal."""

from __future__ import annotations

import sys
from typing import Any

from .common import chain, plain

if sys.platform == "win32":
    from . import win as _os
elif sys.platform == "darwin":
    from . import mac as _os
else:
    _os = None


def supported() -> bool:
    return _os is not None


def activate(loc: dict[str, Any], title: str = "") -> bool:
    """Brings the terminal of the session with this locator to the front. title: the session's
    name, used to find its tab when the terminal offers nothing better. False if it could not."""
    if _os is None or not loc:
        return False
    try:
        return bool(_os.activate(loc, title))
    except Exception:
        return False


def front() -> Any:
    """What is in front now, in a form only showing() reads (None = unknown)."""
    if _os is None:
        return None
    try:
        return _os.front()
    except Exception:
        return None


def showing(loc: dict[str, Any], fr: Any) -> bool:
    """Whether the session with this locator is the terminal (and tab) in front."""
    if _os is None or fr is None or not loc:
        return False
    try:
        return bool(_os.showing(loc, fr))
    except Exception:
        return False


__all__ = ["activate", "chain", "front", "plain", "showing", "supported"]
