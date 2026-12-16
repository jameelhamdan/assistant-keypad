"""Windows: find a session's terminal window from its parent processes, bring it to the
front, and in Windows Terminal select its tab through UI Automation."""

from __future__ import annotations

import ctypes
import os
import threading
from ctypes import wintypes
from typing import Any

from .. import osutil
from .common import chain, plain

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

EnumWindowsProc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumWindows.argtypes = [EnumWindowsProc, wintypes.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.IsWindow.argtypes = [wintypes.HWND]
user32.IsIconic.argtypes = [wintypes.HWND]
user32.GetWindow.argtypes = [wintypes.HWND, ctypes.c_uint]
user32.GetWindow.restype = wintypes.HWND
user32.GetWindowTextLengthW.argtypes = [wintypes.HWND]
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetForegroundWindow.restype = wintypes.HWND
user32.SetForegroundWindow.argtypes = [wintypes.HWND]
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.BringWindowToTop.argtypes = [wintypes.HWND]
kernel32.GetConsoleWindow.restype = wintypes.HWND
kernel32.AttachConsole.argtypes = [wintypes.DWORD]
kernel32.GetConsoleTitleW.argtypes = [wintypes.LPWSTR, wintypes.DWORD]

GW_OWNER, SW_RESTORE, VK_MENU, KEYUP = 4, 9, 0x12, 0x0002
TERMINAL_HOSTS = {"windowsterminal.exe", "wt.exe"}
_console_lock = threading.Lock()  # attaching to a console is process-wide


def _title(hwnd: int) -> str:
    n = user32.GetWindowTextLengthW(hwnd)
    buf = ctypes.create_unicode_buffer(n + 1)
    user32.GetWindowTextW(hwnd, buf, n + 1)
    return buf.value


def _pid(hwnd: int) -> int:
    pid = wintypes.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    return pid.value


def _windows_by_pid() -> dict[int, int]:
    """pid -> its first visible, titled, unowned top-level window."""
    out: dict[int, int] = {}

    def cb(hwnd, _):
        if user32.IsWindowVisible(hwnd) and not user32.GetWindow(hwnd, GW_OWNER) and user32.GetWindowTextLengthW(hwnd):
            out.setdefault(_pid(hwnd), hwnd)
        return True

    user32.EnumWindows(EnumWindowsProc(cb), 0)
    return out


def console_title(loc: dict[str, Any]) -> str:
    """The title of the session's console: in Windows Terminal, the text on its tab.
    Read by attaching to the console for a moment (only when this process has none)."""
    if kernel32.GetConsoleWindow():
        return ""  # attached to a console of our own (started from a terminal): leave it alone
    with _console_lock:
        for pid, _ in chain(loc):
            if not kernel32.AttachConsole(pid):
                continue
            try:
                kernel32.SetConsoleCtrlHandler(None, True)  # a Ctrl+C in that terminal must not reach us
                buf = ctypes.create_unicode_buffer(1024)
                kernel32.GetConsoleTitleW(buf, 1024)
                return buf.value
            finally:
                kernel32.FreeConsole()
                kernel32.SetConsoleCtrlHandler(None, False)
    return ""


def window(loc: dict[str, Any]) -> tuple[int, str]:
    """The session's terminal window and the name of the process that owns it: the window of
    the nearest parent process that has one (Windows Terminal, VS Code, a console host)."""
    wins = _windows_by_pid()
    for pid, name in chain(loc):
        if pid in wins:
            return wins[pid], name.lower()
    if not kernel32.GetConsoleWindow():  # a classic console: its window belongs to conhost, not a parent
        with _console_lock:
            for pid, _ in chain(loc):
                if kernel32.AttachConsole(pid):
                    try:
                        hwnd = kernel32.GetConsoleWindow()
                    finally:
                        kernel32.FreeConsole()
                    if hwnd and user32.IsWindowVisible(hwnd):
                        return hwnd, "conhost.exe"
    return 0, ""


def _raise(hwnd: int) -> bool:
    if user32.IsIconic(hwnd):
        user32.ShowWindow(hwnd, SW_RESTORE)
    # Windows lets only the foreground process give the foreground away; a key event from this
    # process (Alt down and up) counts as the last input, which lifts that limit.
    user32.keybd_event(VK_MENU, 0, 0, 0)
    user32.keybd_event(VK_MENU, 0, KEYUP, 0)
    user32.SetForegroundWindow(hwnd)
    user32.BringWindowToTop(hwnd)
    return user32.GetForegroundWindow() == hwnd


SELECT_TAB = r"""
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$A = [System.Windows.Automation.AutomationElement]
$w = $A::FromHandle([IntPtr][long]$env:KEYPAD_HWND)
$c = New-Object System.Windows.Automation.PropertyCondition($A::ControlTypeProperty, [System.Windows.Automation.ControlType]::TabItem)
foreach ($t in $w.FindAll([System.Windows.Automation.TreeScope]::Descendants, $c)) {
  $n = ($t.Current.Name -replace '^[^\p{L}\p{N}]+', '').Trim().ToLowerInvariant()
  if ($n -eq $env:KEYPAD_TAB) { $t.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select(); exit 0 }
}
exit 1
"""


def select_tab(hwnd: int, title: str) -> bool:
    """Selects the Windows Terminal tab whose title is `title` (spinner marks ignored)."""
    want = plain(title)
    if not want:
        return False
    env = {**os.environ, "KEYPAD_HWND": str(hwnd), "KEYPAD_TAB": want}
    try:
        r = osutil.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", SELECT_TAB], timeout=8, env=env)
    except (OSError, osutil.subprocess.SubprocessError):
        return False
    return r.returncode == 0


def activate(loc: dict[str, Any], title: str = "") -> bool:
    hwnd, owner = window(loc)
    if not hwnd:
        return False
    if owner in TERMINAL_HOSTS:
        tab = console_title(loc) or title
        if tab:
            select_tab(hwnd, tab)  # window only, if the tab cannot be found
    return _raise(hwnd)


def front() -> tuple[int, str]:
    hwnd = user32.GetForegroundWindow()
    return (hwnd, _title(hwnd)) if hwnd else (0, "")


def showing(loc: dict[str, Any], fr: tuple[int, str]) -> bool:
    hwnd, owner = window(loc)
    if not hwnd or hwnd != fr[0]:
        return False
    if owner in TERMINAL_HOSTS:  # one window, many tabs: the window's title is the selected tab's
        tab = console_title(loc)
        return bool(tab) and plain(tab) == plain(fr[1])
    return True
