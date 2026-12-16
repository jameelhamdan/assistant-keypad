"""Helpers shared by the platform modules."""

from __future__ import annotations

from typing import Any


def chain(loc: dict[str, Any]) -> list[tuple[int, str]]:
    """The locator's parent processes, nearest first."""
    out = []
    for x in loc.get("chain") or []:
        if isinstance(x, list | tuple) and len(x) == 2 and isinstance(x[0], int):
            out.append((x[0], str(x[1])))
    return out


def plain(title: str) -> str:
    """A tab title without the spinner and status marks Claude Code puts in front of it."""
    i = 0
    while i < len(title) and not title[i].isalnum():
        i += 1
    return title[i:].strip().casefold()
