import json
import time

from conftest import SID
from fakekeypad import first_key

from keypad.core import sessions as S
from keypad.core.markdown import BOLD as B


def test_permission_mode_mirrored(env):
    e = env(first_key)
    e.hook("UserPromptSubmit", {"prompt": "hi", "permission_mode": "acceptEdits"})
    wait_status(e, lambda st: st["sessions"] and st["sessions"][0].get("mode") == "acceptEdits")
    e.hook_bg("PermissionRequest", {"tool_name": "Read", "permission_mode": "default"})
    wait_status(e, lambda st: st["sessions"] and st["sessions"][0].get("mode") == "default")


def test_snapshot_marks_sessions_on_the_keypad(env):
    e = env(first_key)
    for i in range(10):  # a keypad lists the latest 8
        e.hook("SessionStart", {"session_id": f"aaaaaaa{i}-1", "cwd": f"/w/p{i}"})
        time.sleep(0.01)
    snap = e.a.snapshot()
    assert sum(x["on_keypad"] for x in snap["sessions"]) == 8
    assert snap["current"] == "aaaaaaa0-1", "starting a session is not activity worth switching for"


def test_a_session_that_needs_you_is_shown(env):
    e = env(first_key)
    e.hook("SessionStart", {"session_id": "aaaaaaaa-1", "cwd": "/w/one"})
    e.hook("SessionStart", {"session_id": "bbbbbbbb-2", "cwd": "/w/two"})
    e.a.sessions.select("aaaaaaaa")
    e.hook_bg("PermissionRequest", {"session_id": "bbbbbbbb-2", "cwd": "/w/two", "tool_name": "Bash"})
    st = wait_status(e, lambda st: st["sel"] == "bbbbbbbb")
    assert next(x for x in st["sessions"] if x["id"] == "bbbbbbbb")["state"] == "attention"


def test_snapshot_never_exposes_pairing_keys(env):
    e = env(connect=False)
    e.a.store.update("kp-000002", lambda d: setattr(d, "key", "deadbeef"))
    b = json.dumps(e.a.snapshot())
    assert "deadbeef" not in b and '"paired": true' in b and "null" not in b


def wait_status(e, pred, timeout=2.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        st = e.fake.status_snapshot()
        if st and pred(st[-1]):
            return st[-1]
        time.sleep(0.02)
    raise AssertionError(f"status never matched; last: {e.fake.status_snapshot()[-1:]}")


def jl(**kw):
    return json.dumps(kw) + "\n"


def asst(*blocks):
    return jl(type="assistant", message={"content": list(blocks)})


def test_status_follows_the_transcript_live(env, tmp_path):
    e = env(first_key)
    tp = tmp_path / "t.jsonl"
    tp.write_text("", encoding="utf-8")
    e.hook("SessionStart", {"transcript_path": str(tp)})
    e.hook("UserPromptSubmit", {"prompt": "fix the tests"})

    def add(text):
        with open(tp, "a", encoding="utf-8") as f:
            f.write(text)

    add(jl(type="ai-title", aiTitle="Fix tests") + jl(type="user", message={"content": "fix the tests"}))
    add(asst({"type": "text", "text": "Running the tests **first**."}, {"type": "tool_use", "id": "t1", "name": "Bash", "input": {"command": "go test ./..."}}))
    add(jl(type="user", message={"content": [{"type": "tool_result", "tool_use_id": "t1", "is_error": True, "content": "exit status 1\nlots of output"}]}))
    add(asst({"type": "text", "text": "Checking the test."}))
    want = [{"k": "u", "t": "fix the tests"}, {"k": "c", "t": f"Running the tests {B}first{B}."},
            {"k": "t", "t": "Bash(go test ./...)"}, {"k": "r", "t": "Error: exit status 1"},
            {"k": "c", "t": "Checking the test."}]
    wait_status(e, lambda st: st.get("log") == want and st["sessions"][0].get("name") == "Fix tests")


def one(st):
    return (st["sessions"] or [{}])[0]


def add(tp, text):
    with open(tp, "a", encoding="utf-8") as f:
        f.write(text)


def test_transcript_state_follows_tools_subagents_and_background_work(env, tmp_path):
    e = env(None)
    tp = tmp_path / "t.jsonl"
    tp.write_text("", encoding="utf-8")
    e.hook("SessionStart", {"transcript_path": str(tp)})
    e.hook("UserPromptSubmit", {"prompt": "go"})
    add(tp, asst({"type": "tool_use", "id": "t1", "name": "Read", "input": {"file_path": "/w/main.go"}}))
    wait_status(e, lambda st: one(st).get("state") == "tool" and one(st).get("detail") == "main.go")
    add(tp, jl(type="user", message={"content": [{"type": "tool_result", "tool_use_id": "t1", "content": "x"}]}))
    wait_status(e, lambda st: one(st).get("state") == "thinking")
    add(tp, asst({"type": "tool_use", "id": "a1", "name": "Task", "input": {"description": "look"}},
                 {"type": "tool_use", "id": "a2", "name": "Task", "input": {"description": "look more"}}))
    wait_status(e, lambda st: one(st).get("state") == "swarm" and one(st).get("sub") == 2)
    add(tp, jl(type="user", message={"content": [{"type": "tool_result", "tool_use_id": "a1", "content": "x"}]}))
    wait_status(e, lambda st: one(st).get("state") == "agent")
    add(tp, jl(type="user", message={"content": [{"type": "tool_result", "tool_use_id": "a2", "content": "x"}]}))
    add(tp, asst({"type": "tool_use", "id": "b1", "name": "Bash", "input": {"command": "npm run dev", "run_in_background": True}}))
    add(tp, jl(type="user", message={"content": [{"type": "tool_result", "tool_use_id": "b1", "content": "started"}]}))
    e.hook("Stop", {"last_assistant_message": "Dev server is up."})
    st = wait_status(e, lambda st: one(st).get("state") == "done" and one(st).get("bg") == 1)
    e.a.sessions.seen(SID)
    wait_status(e, lambda st: one(st).get("state") == "background")
    add(tp, jl(type="user", message={"content": "<task-notification>b1 finished</task-notification>"}))
    wait_status(e, lambda st: one(st).get("state") == "idle" and "bg" not in one(st))
    assert st


def test_an_interrupt_ends_the_turn(env, tmp_path):
    e = env(None)
    tp = tmp_path / "t.jsonl"
    tp.write_text("", encoding="utf-8")
    e.hook("SessionStart", {"transcript_path": str(tp)})
    add(tp, jl(type="user", message={"content": "go"}) + asst({"type": "tool_use", "id": "t1", "name": "Task", "input": {}}))
    wait_status(e, lambda st: one(st).get("state") == "agent")
    add(tp, jl(type="user", message={"content": "[Request interrupted by user]"}))
    wait_status(e, lambda st: one(st).get("state") == "idle")


def test_answering_at_the_pc_ends_the_attention(env, tmp_path):
    e = env(None)
    tp = tmp_path / "t.jsonl"
    tp.write_text(jl(type="user", message={"content": "go"}), encoding="utf-8")
    e.hook("SessionStart", {"transcript_path": str(tp)})
    add(tp, asst({"type": "tool_use", "id": "t1", "name": "Bash", "input": {"command": "ls"}}))
    res = e.hook_bg("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "ls"}})
    wait_status(e, lambda st: one(st).get("state") == "attention")
    add(tp, jl(type="user", message={"content": [{"type": "tool_result", "tool_use_id": "t1", "content": "ok"}]}))
    wait_status(e, lambda st: one(st).get("state") == "thinking")
    assert res() == {}, "answered in the terminal: the keypad's request is dropped"


def asked(e):
    return wait_status(e, lambda st: one(st).get("ask"))


def test_a_permission_request_is_allowed_on_the_keypad(env):
    e = env(None)
    res = e.hook_bg("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "ls"}})
    st = asked(e)
    e.fake._emit({"t": "answer", "sid": one(st)["id"], "ask": one(st)["ask"], "yes": True})
    assert res() == {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": "allow"}}}
    wait_status(e, lambda st: one(st).get("state") == "thinking" and "ask" not in one(st))


def test_a_permission_request_is_denied_on_the_keypad(env):
    e = env(None)
    res = e.hook_bg("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "rm -rf /"}})
    st = asked(e)
    e.fake._emit({"t": "answer", "sid": one(st)["id"], "ask": one(st)["ask"], "yes": False})
    d = res()["hookSpecificOutput"]["decision"]
    assert d["behavior"] == "deny" and d["message"]


def test_an_answer_to_an_old_request_decides_nothing(env):
    e = env(None)
    res = e.hook_bg("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "ls"}})
    st = asked(e)
    assert not e.a.answer(one(st)["id"], "nope", True)
    e.hook("Stop", {"last_assistant_message": "gave up"})  # Claude Code moved on
    assert res() == {}


def test_without_a_keypad_the_terminal_asks_at_once(env):
    e = env(connect=False)
    t0 = time.monotonic()
    assert e.hook("PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "ls"}}) == {}
    assert time.monotonic() - t0 < 0.5


def test_late_words_after_stop_do_not_restart_the_turn(env, tmp_path):
    e = env(None)
    tp = tmp_path / "t.jsonl"
    tp.write_text("", encoding="utf-8")
    e.hook("SessionStart", {"transcript_path": str(tp)})
    e.hook("UserPromptSubmit", {"prompt": "go"})
    e.hook("Stop", {"last_assistant_message": "Done."})
    add(tp, asst({"type": "text", "text": "Done."}))
    time.sleep(0.8)
    assert one(e.fake.status_snapshot()[-1])["state"] == "done"


class FakeFocus:
    def __init__(self, front=False, ok=True):
        self.asked, self.front_is, self.ok = [], front, ok

    def activate(self, loc, title=""):
        self.asked.append((loc, title))
        return self.ok

    def front(self):
        return "front"

    def showing(self, loc, fr):
        return self.front_is

    def supported(self):
        return True


def test_the_focus_key_brings_the_terminal_to_the_front_and_marks_it_seen(env):
    e = env(None)
    e.a.focuser = FakeFocus()
    e.hook("SessionStart", {"locator": {"chain": [[5, "wt.exe"]]}})
    e.hook("Stop", {})
    assert e.a.sessions.get(SID).unseen
    e.a.message(e.hub.get("kp-000001"), {"t": "focus", "sid": SID[:8]})
    deadline = time.time() + 2
    while e.a.sessions.get(SID).unseen and time.time() < deadline:
        time.sleep(0.01)
    assert e.a.focuser.asked and not e.a.sessions.get(SID).unseen


def test_a_session_without_a_locator_says_so(env):
    e = env(None)
    e.a.focuser = FakeFocus()
    e.hook("UserPromptSubmit", {"prompt": "go"})  # started before Keypad: no SessionStart seen
    e.a.bring_to_front(SID[:8])
    assert not e.a.focuser.asked and "restart" in e.fake.toasts[-1]["text"]


def test_a_terminal_that_cannot_be_found_says_so(env):
    e = env(None)
    e.a.focuser = FakeFocus(ok=False)
    e.hook("SessionStart", {"locator": {"chain": [[5, "x.exe"]]}})
    e.a.bring_to_front(SID[:8])
    assert "Could not find" in e.fake.toasts[-1]["text"]


def test_finishing_in_the_tab_you_look_at_is_already_seen(env):
    e = env(None)
    e.a.focuser = FakeFocus(front=True)
    e.hook("SessionStart", {"locator": {"chain": [[5, "wt.exe"]]}})
    e.hook("UserPromptSubmit", {"prompt": "go"})
    e.hook("Stop", {})
    assert not e.a.sessions.get(SID).unseen and not any("finished" in t["text"] for t in e.fake.toasts)


def test_seen_from_the_keypad(env):
    e = env(None)
    e.hook("Stop", {})
    e.a.message(e.hub.get("kp-000001"), {"t": "seen", "sid": SID[:8]})
    assert not e.a.sessions.get(SID).unseen


def test_sessions_already_running_are_discovered(env, home):
    e = env(first_key)
    d = home / "claude" / "projects" / "-w-one"
    d.mkdir(parents=True)
    (d / "aaaaaaaa-1.jsonl").write_text(
        jl(type="user", cwd="/w/one", message={"content": "fix it"}) + asst({"type": "text", "text": "On it."}), encoding="utf-8")
    e.a.discover()
    s = e.a.sessions.get("aaaaaaaa-1")
    assert s and s.project == "one" and [x["t"] for x in s.log] == ["fix it", "On it."]
    assert e.a.sessions.current().id == "aaaaaaaa-1"


def test_status_trims_long_transcript(env):
    from keypad import proto

    e = env(first_key)
    e.hook("SessionStart", {})
    for i in range(4):  # whole Claude messages, fitted to the keypad's limits
        e.a.sessions.add_log(SID, {"k": "c", "t": f"{i} " + "<&>" * 1000 + "é" * 2000})
    # past the keypad's transcript buffer the oldest entries go first
    e.a.mark_dirty()
    st = wait_status(e, lambda st: 0 < len(st.get("log", [])) < 4)
    assert all(len(x["t"].encode()) <= proto.LOG_CLAUDE_TEXT for x in st["log"])
    assert sum(len(x["t"].encode()) + 1 for x in st["log"]) <= proto.LOG_POOL
    assert len(proto.encode(st)) <= proto.MAX_HOST_MSG
    assert st["log"][-1]["t"].startswith("3 ")
    # short lines all fit
    e.a.sessions._m[SID].log.clear()
    for i in range(S.LOG_MAX):
        e.a.sessions.add_log(SID, {"k": "c", "t": f"line {i}"})
    e.a.mark_dirty()
    wait_status(e, lambda st: len(st.get("log", [])) == S.LOG_MAX)


def test_keypad_gets_the_transcript_when_it_changes(env):
    e = env(first_key)
    e.hook("SessionStart", {})
    e.a.sessions.add_log(SID, {"k": "c", "t": "one"})
    e.a.mark_dirty()
    wait_status(e, lambda st: st.get("log") == [{"k": "c", "t": "one"}])
    e.a.sessions.add_log(SID, {"k": "c", "t": "two"})
    e.a.mark_dirty()
    wait_status(e, lambda st: len(st.get("log") or []) == 2)
    assert e.fake.feeds[-1]["full"] == [{"k": "c", "t": "one"}, {"k": "c", "t": "two"}]
    n = len(e.fake.feeds)
    e.a.mark_dirty()
    time.sleep(0.4)
    assert len(e.fake.feeds) == n, "an unchanged transcript is not sent again"


def test_an_unreadable_transcript_does_not_hide_the_others(env, home, monkeypatch):
    from pathlib import Path

    e = env(connect=False)
    d = home / "claude" / "projects" / "-w-one"
    d.mkdir(parents=True)
    (d / "aaaaaaaa-1.jsonl").write_text(jl(type="user", cwd="/w/one", message={"content": "hi"}), encoding="utf-8")
    (d / "bad.jsonl").write_text("", encoding="utf-8")
    real = Path.stat

    def stat(self, *a, **k):
        if self.name == "bad.jsonl":
            raise FileNotFoundError("path too long")
        return real(self, *a, **k)

    monkeypatch.setattr(Path, "stat", stat)
    e.a.discover()
    assert e.a.sessions.get("aaaaaaaa-1") is not None
