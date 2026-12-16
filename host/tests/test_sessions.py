import time

from keypad import proto
from keypad.core import sessions as S
from keypad.core.text import redact


class Clock:
    def __init__(self):
        self.t = 1000.0

    def __call__(self):
        return self.t

    def tick(self, s):
        self.t += s


def make():
    c = Clock()
    return S.Sessions(clock=c), c


def test_redact():
    assert redact("export API_KEY=abc123") == "export API_KEY=***"
    assert redact("token sk-abcdefghijklmnop1234") == "token ***"


def test_long_claude_message_kept_whole():
    s = S.Sessions()
    msg = "\n".join(f"Line {i} of a long answer." for i in range(150))
    s.add_log("a", {"k": "c", "t": msg})
    assert s.get("a").log[-1]["t"] == msg


def test_the_phase_folds_in_subagents_and_background_work():
    x = S.Session(id="a", state=S.THINKING)
    assert S.phase(x) == "thinking"
    x.subagents = 1
    assert S.phase(x) == "agent"
    x.subagents = 3
    assert S.phase(x) == "swarm"
    x.state, x.subagents, x.bg = S.IDLE, 0, 2
    assert S.phase(x) == "background"
    x.state, x.unseen = S.DONE, True
    assert S.phase(x) == "done", "finished and not looked at wins over background work"
    x.unseen = False
    assert S.phase(x) == "background"
    x.state = S.ATTENTION
    assert S.phase(x) == "attention"
    assert set(S.PHASES) >= {S.phase(S.Session(id="b", state=st)) for st in (S.IDLE, S.TOOL, S.ERROR)}


def test_each_session_keeps_its_key():
    s, _ = make()
    for i in range(3):
        s.touch(f"s{i}", S.IDLE, "Ready", "")
    assert [s.get(f"s{i}").slot for i in range(3)] == [0, 1, 2]
    s.touch("s1", S.THINKING, "x", "")
    assert s.get("s1").slot == 1, "a key never moves while the session lives"


def test_nine_sessions_drop_the_oldest_idle_one_and_reuse_its_key():
    s, c = make()
    for i in range(8):
        s.touch(f"s{i}", S.THINKING if i != 2 else S.IDLE, "x", "")
        c.tick(1)
    s.touch("s8", S.THINKING, "x", "")
    assert s.get("s2") is None and s.get("s8").slot == 2
    assert sorted(x.slot for x in s.live()) == list(range(8))


def test_the_latest_activity_is_shown_but_not_flickering():
    s, c = make()
    s.touch("a", S.THINKING, "x", "")
    assert s.current().id == "a"
    c.tick(1)
    s.touch("b", S.THINKING, "x", "")
    assert s.current().id == "a", "too soon after the last switch"
    c.tick(S.DWELL)
    s.touch("b", S.TOOL, "Bash", "")
    assert s.current().id == "b"


def test_a_session_chosen_on_the_keypad_holds_against_plain_activity():
    s, c = make()
    s.touch("a", S.IDLE, "Ready", "")
    s.touch("b", S.IDLE, "Ready", "")
    assert s.select("a") and s.current().id == "a"
    c.tick(S.DWELL + 1)
    s.touch("b", S.THINKING, "x", "")
    assert s.current().id == "a"
    c.tick(S.HOLD)
    s.touch("b", S.TOOL, "x", "")
    assert s.current().id == "b", "after HOLD seconds the latest activity is shown again"


def test_what_needs_you_comes_to_the_front_and_the_next_follows():
    s, c = make()
    s.touch("a", S.THINKING, "x", "")
    s.touch("b", S.THINKING, "x", "")
    s.select("a")
    s.touch("b", S.ATTENTION, "Permission", "Bash: ls")
    assert s.current().id == "b", "a request beats a chosen session"
    c.tick(1)
    s.touch("a", S.DONE, "Finished", "")
    assert s.current().id == "b", "a finished turn does not push a waiting request away"
    c.tick(1)
    s.touch("b", S.THINKING, "Thinking", "")  # answered at the PC
    assert s.current().id == "a", "the next session that needs you is shown"


def test_seen_clears_a_finished_turn():
    s, _ = make()
    s.touch("a", S.DONE, "Finished", "")
    assert s.get("a").unseen and S.phase(s.get("a")) == "done"
    assert s.seen("a") and S.phase(s.get("a")) == "idle"
    assert not s.seen("a")


def test_turn_timer():
    s, c = make()
    s.start("a", "/tmp/p")
    c.tick(3600)
    s.touch("a", S.THINKING, "x", "")
    c.tick(2)
    s.touch("a", S.TOOL, "Bash", "")  # still the same turn
    s.touch("a", S.ATTENTION, "Permission", "")
    assert S.wire(s.live(), now=c())[0]["since"] == 2


def test_wire_carries_key_phase_and_counts():
    s, c = make()
    s.touch("abcdefghij", S.THINKING, "Thinking", "", "/w/api")
    s.set_work("abcdefghij", 2, 1)
    w = S.wire(s.live(), now=c())[0]
    assert w["id"] == "abcdefgh" and w["slot"] == 0 and w["state"] == "swarm" and w["sub"] == 2 and w["bg"] == 1
    assert w["project"] == "api"


def test_text_fits_keypad_buffers():
    t = proto.fit("نعم" * 50, proto.SESSION_NAME)
    assert len(t.encode()) <= proto.SESSION_NAME and t.endswith("…")
    assert proto.fit("short", 10) == "short"


def test_new_session_survives_prune():
    s = S.Sessions()
    for i in range(40):
        sid = f"s{i:02d}"
        s.touch(sid, S.THINKING, "x", "", "/tmp/p")
        time.sleep(0.0005)
        assert s.get(sid), f"{sid} pruned as soon as it was created"
    assert len(s.live()) == S.MAX_SESSIONS
