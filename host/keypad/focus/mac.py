"""macOS: Terminal.app and iTerm2 select the session's tab by its tty (AppleScript; macOS asks
once for permission to control them); tmux switches to the session's pane; any other terminal
is brought to the front as an app, from the session's parent processes."""

from __future__ import annotations

from typing import Any

from .. import osutil
from .common import chain

TERMINAL = """
on run argv
  set t to item 1 of argv
  tell application "Terminal"
    repeat with w in windows
      repeat with b in tabs of w
        if tty of b is t then
          set selected of b to true
          set index of w to 1
          activate
          return "ok"
        end if
      end repeat
    end repeat
  end tell
  return "no"
end run
"""

ITERM = """
on run argv
  set t to item 1 of argv
  tell application "iTerm2"
    repeat with w in windows
      repeat with b in tabs of w
        repeat with s in sessions of b
          if tty of s is t then
            select w
            select b
            select s
            activate
            return "ok"
          end if
        end repeat
      end repeat
    end repeat
  end tell
  return "no"
end run
"""

FRONT = """
tell application "System Events" to set p to first application process whose frontmost is true
set n to name of p
set u to unix id of p
set t to ""
try
  if n is "Terminal" then
    tell application "Terminal" to set t to tty of selected tab of front window
  else if n is "iTerm2" then
    tell application "iTerm2" to set t to tty of current session of current window
  end if
end try
return (u as text) & "|" & n & "|" & t
"""

RAISE_PID = """
on run argv
  tell application "System Events"
    set frontmost of (first application process whose unix id is ((item 1 of argv) as integer)) to true
  end tell
end run
"""


def _osa(script: str, *args: str) -> str:
    try:
        r = osutil.run(["osascript", "-e", script, *args], timeout=5)
    except (OSError, osutil.subprocess.SubprocessError):
        return ""
    return r.stdout.strip() if r.returncode == 0 else ""


def _app(loc: dict[str, Any]) -> str:
    prog = (loc.get("env") or {}).get("TERM_PROGRAM", "")
    return {"Apple_Terminal": "Terminal", "iTerm.app": "iTerm2"}.get(prog, "")


def activate(loc: dict[str, Any], title: str = "") -> bool:
    env = loc.get("env") or {}
    if pane := env.get("TMUX_PANE"):
        osutil.run(["tmux", "select-window", "-t", pane], timeout=3)
        osutil.run(["tmux", "select-pane", "-t", pane], timeout=3)
    tty, app = loc.get("tty", ""), _app(loc)
    if tty and app and not env.get("TMUX"):
        if _osa(TERMINAL if app == "Terminal" else ITERM, tty) == "ok":
            return True
    for pid, _ in reversed(chain(loc)):  # the outermost parent is the terminal app
        if _osa(RAISE_PID, str(pid)) == "" and _front_pid() == pid:
            return True
    return False


def _front_pid() -> int:
    out = _osa(FRONT)
    try:
        return int(out.split("|", 1)[0])
    except ValueError:
        return 0


def front() -> tuple[int, str, str]:
    parts = (_osa(FRONT).split("|") + ["", "", ""])[:3]
    return (int(parts[0]) if parts[0].isdigit() else 0), parts[1], parts[2]


def showing(loc: dict[str, Any], fr: tuple[int, str, str]) -> bool:
    pid, app, tty = fr
    if app in ("Terminal", "iTerm2") and tty and loc.get("tty") and not (loc.get("env") or {}).get("TMUX"):
        return tty == loc["tty"]
    return any(p == pid for p, _ in chain(loc))
