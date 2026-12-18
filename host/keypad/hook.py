"""The Claude Code command hook. It must never fail: whatever happens, it prints a
JSON object and exits 0. `{}` (no decision) at once, except PermissionRequest, which
waits for yes / no on the keypad and prints the agent's decision.

Standard library only (plus keypad.ipc and keypad.dirs): it starts on every
prompt, permission request, question and stop, so it must start quickly."""

from __future__ import annotations

import json
import os
import sys

QUICK_TIMEOUT = 5  # never let a stuck agent stall Claude Code
DECIDE_TIMEOUT = 620  # a permission request waits for the keypad (the agent gives up after 600 s)
ANCESTORS = 12  # how far up the process tree the terminal is looked for
ENV_HINTS = ("TERM_PROGRAM", "WT_SESSION", "ITERM_SESSION_ID", "TMUX", "TMUX_PANE", "TERM_SESSION_ID",
             "VSCODE_GIT_IPC_HANDLE", "KITTY_WINDOW_ID", "WEZTERM_PANE")


def _clip(s: str, n: int) -> str:
    """Not core.text.clip (different truncation math, off by one at the
    boundary) -- this file is stdlib-only and can't import it."""
    return s[:n] + "…" if len(s) > n else s


def slim(p: dict) -> dict:
    """Keeps only what the agent shows. Tool output, file contents and
    transcripts never leave the hook process."""
    out = {k: p[k] for k in ("session_id", "cwd", "hook_event_name", "permission_mode", "agent_id", "agent_type",
                             "source", "reason", "notification_type", "error_type") if k in p}
    for k, n in (("prompt", 300), ("last_assistant_message", 300), ("message", 300), ("error", 300)):
        if isinstance(p.get(k), str):
            out[k] = _clip(p[k], n)
    if isinstance(tp := p.get("transcript_path"), str) and tp:
        out["transcript_path"] = tp  # the agent follows the file itself
    tool = p.get("tool_name")
    if not isinstance(tool, str) or not tool:
        return out
    out["tool_name"] = tool
    inp = p.get("tool_input") if isinstance(p.get("tool_input"), dict) else {}
    if tool == "AskUserQuestion":
        qs = inp.get("questions") if isinstance(inp.get("questions"), list) else []
        out["tool_input"] = {"questions": [{"question": _clip(q["question"], 300)} for q in qs[:4]
                                           if isinstance(q, dict) and isinstance(q.get("question"), str)]}
        return out
    keep = {k: _clip(v, 300) for k in ("command", "description", "file_path", "notebook_path", "pattern", "url", "query",
                                       "prompt", "path") if isinstance(v := inp.get(k), str)}
    out["tool_input"] = keep
    return out


# ---- where the session's terminal is (SessionStart only) ----

def _tree_win() -> dict[int, tuple[int, str]]:
    """pid -> (parent pid, exe name), from a Toolhelp snapshot."""
    import ctypes
    from ctypes import wintypes

    class PE(ctypes.Structure):
        _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD), ("th32ProcessID", wintypes.DWORD),
                    ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", wintypes.DWORD),
                    ("cntThreads", wintypes.DWORD), ("th32ParentProcessID", wintypes.DWORD),
                    ("pcPriClassBase", ctypes.c_long), ("dwFlags", wintypes.DWORD), ("szExeFile", ctypes.c_wchar * 260)]

    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    snap = k32.CreateToolhelp32Snapshot(2, 0)  # TH32CS_SNAPPROCESS
    out: dict[int, tuple[int, str]] = {}
    if not snap or snap == wintypes.HANDLE(-1).value:
        return out
    try:
        e = PE()
        e.dwSize = ctypes.sizeof(PE)
        ok = k32.Process32FirstW(snap, ctypes.byref(e))
        while ok:
            out[e.th32ProcessID] = (e.th32ParentProcessID, e.szExeFile)
            ok = k32.Process32NextW(snap, ctypes.byref(e))
    finally:
        k32.CloseHandle(snap)
    return out


def _tree_ps() -> tuple[dict[int, tuple[int, str]], dict[int, str]]:
    """pid -> (parent pid, command name), and pid -> tty, from one `ps`."""
    import subprocess

    tree, ttys = {}, {}
    r = subprocess.run(["ps", "-Ao", "pid=,ppid=,tty=,comm="], capture_output=True, text=True, timeout=2)
    for line in r.stdout.splitlines():
        parts = line.split(None, 3)
        if len(parts) == 4 and parts[0].isdigit() and parts[1].isdigit():
            pid = int(parts[0])
            tree[pid] = (int(parts[1]), os.path.basename(parts[3]))
            if parts[2] not in ("?", "??", "-"):
                ttys[pid] = "/dev/" + parts[2] if not parts[2].startswith("/") else parts[2]
    return tree, ttys


def locator() -> dict:
    """What the agent needs to bring this session's terminal tab to the front: the
    chain of parent processes, the terminal device and the terminal's environment."""
    out: dict = {"env": {k: os.environ[k][:200] for k in ENV_HINTS if os.environ.get(k)}}
    try:
        tree, ttys = (_tree_win(), {}) if sys.platform == "win32" else _tree_ps()
        chain, pid = [], os.getppid()
        while pid > 1 and pid in tree and len(chain) < ANCESTORS:
            parent, name = tree[pid]
            chain.append([pid, name])
            if pid in ttys and "tty" not in out:
                out["tty"] = ttys[pid]
            pid = parent
        out["chain"] = chain
    except Exception:
        pass
    return out


def run_hook(args: list[str]) -> int:
    out: object = {}
    try:
        if len(args) == 1:
            event = args[0]
            payload = json.loads(sys.stdin.buffer.read(5 << 20) or b"{}")
            if isinstance(payload, dict):
                from . import ipc

                body = slim(payload)
                if event == "SessionStart":
                    body["locator"] = locator()
                wait = DECIDE_TIMEOUT if event == "PermissionRequest" else QUICK_TIMEOUT
                reply = ipc.request("POST", "/hook", {"event": event, "payload": body}, timeout=wait)
                if event == "PermissionRequest" and isinstance(reply, dict):
                    out = reply
    except BaseException:  # agent not running, bad input, anything: behave as if no hook existed
        out = {}
    sys.stdout.write(json.dumps(out))
    sys.stdout.flush()
    return 0
