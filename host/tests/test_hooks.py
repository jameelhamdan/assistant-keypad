"""Hooks only report where a session is in its turn; they never decide anything."""

import time

from conftest import SID

from keypad.core import sessions as S


def phase(e, sid=SID):
    return S.phase(e.a.sessions.get(sid))


def test_no_hook_ever_decides(env):
    e = env(connect=False)
    payloads = {
        "SessionStart": {}, "UserPromptSubmit": {"prompt": "go"},
        "PreToolUse": {"tool_name": "AskUserQuestion", "tool_input": {"questions": [{"question": "Which?"}]}},
        "PermissionRequest": {"tool_name": "Bash", "tool_input": {"command": "rm -rf /"}},
        "Notification": {"notification_type": "permission_prompt", "message": "Claude needs your permission"},
        "Stop": {"last_assistant_message": "done"}, "StopFailure": {"error": "rate limited"}, "SessionEnd": {},
        "Whatever": {"garbage": object()},
    }
    for ev, p in payloads.items():
        t0 = time.monotonic()
        assert e.hook(ev, dict(p)) == {}
        assert time.monotonic() - t0 < 0.5, f"{ev} waited"


def test_a_turn_goes_thinking_attention_thinking_done(env):
    e = env(connect=False)
    e.hook("SessionStart", {})
    assert phase(e) == "idle"
    e.hook("UserPromptSubmit", {"prompt": "fix the tests"})
    assert phase(e) == "thinking"
    e.hook("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "pytest"}})
    x = e.a.sessions.get(SID)
    assert phase(e) == "attention" and x.title == "Permission" and "pytest" in x.detail
    e.hook("Stop", {"last_assistant_message": "All green."})
    assert phase(e) == "done" and e.a.sessions.get(SID).unseen


def test_a_question_and_a_permission_notice_need_you(env):
    e = env(connect=False)
    e.hook("UserPromptSubmit", {"prompt": "go"})
    e.hook("PreToolUse", {"tool_name": "AskUserQuestion", "tool_input": {"questions": [{"question": "Which DB?"}]}})
    assert phase(e) == "attention" and e.a.sessions.get(SID).detail == "Which DB?"
    e.hook("UserPromptSubmit", {"prompt": "go"})
    e.hook("Notification", {"notification_type": "idle_prompt", "message": "waiting"})
    assert phase(e) == "thinking", "an idle reminder is not a request"
    e.hook("Notification", {"notification_type": "permission_prompt", "message": "needs permission"})
    assert phase(e) == "attention"


def test_a_failed_turn_is_an_error(env):
    e = env(connect=False)
    e.hook("UserPromptSubmit", {"prompt": "go"})
    e.hook("StopFailure", {"error": "rate_limit"})
    assert phase(e) == "error"
    assert e.a.sessions.get(SID).title == "Usage limit", "the keypad shows a session out of usage tired"


def test_an_api_error_is_not_a_usage_limit(env):
    e = env(connect=False)
    e.hook("UserPromptSubmit", {"prompt": "go"})
    e.hook("StopFailure", {"error": "server_error"})
    assert e.a.sessions.get(SID).title == "Error"


def test_a_secret_never_reaches_the_session_detail(env):
    e = env(connect=False)
    e.hook("UserPromptSubmit", {"prompt": "use API_KEY=hunter2 please"})
    assert "hunter2" not in e.a.sessions.get(SID).detail
    e.hook("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "export TOKEN=abc123"}})
    assert "abc123" not in e.a.sessions.get(SID).detail


def test_session_end_removes_the_session(env):
    e = env(connect=False)
    e.hook("SessionStart", {})
    e.hook("SessionEnd", {"reason": "exit"})
    assert not e.a.sessions.live()


def test_the_locator_is_kept_from_session_start(env):
    e = env(connect=False)
    e.hook("SessionStart", {"locator": {"chain": [[42, "WindowsTerminal.exe"]], "env": {"WT_SESSION": "x"}}})
    assert e.a.sessions.get(SID).locator["chain"] == [[42, "WindowsTerminal.exe"]]
    e.hook("UserPromptSubmit", {"prompt": "go"})
    assert e.a.sessions.get(SID).locator, "later hooks without a locator keep it"
