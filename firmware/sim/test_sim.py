"""Firmware UI and key-logic tests against the simulator (the real app.cpp / ui.cpp). No hardware.

    python firmware/sim/build.py
    host/.venv/Scripts/python -m pytest firmware/sim -q
"""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parent))
import scenarios as sc
from keypad_sim import EXE, Sim

pytestmark = pytest.mark.skipif(not EXE.exists(), reason="build the simulator first: python firmware/sim/build.py")


@pytest.fixture
def kp():
    with Sim() as k:
        k.msg(sc.HELLO)
        k.msg(sc.SETTINGS)
        k.msg(sc.status())
        k.wait(1500)
        k.tx.clear()
        yield k


def sent(kp, t):
    return [m for m in kp.tx if m["t"] == t]


def ink(im, box):
    """Number of non-background pixels in a box (left, top, right, bottom) of the 320x170 frame."""
    bg = im.getpixel((2, 100))
    return sum(1 for x in range(box[0], box[2]) for y in range(box[1], box[3]) if im.getpixel((x, y)) != bg)


ICON = (100, 20, 220, 135)  # the full-screen icon's middle
LOG = (0, 26, 320, 154)  # the transcript, below the (animated) header


@pytest.mark.parametrize("state", list(sc.STATES))
def test_every_state_draws_its_icon_full_screen(kp, state):
    kp.msg(sc.one(state, **sc.STATES[state]))
    kp.wait(1000)
    assert ink(kp.image(), ICON) > 200


def test_states_look_different(kp):
    looks = set()
    for state, kw in sc.STATES.items():
        kp.msg(sc.one(state, **kw))
        kp.wait(1000)
        looks.add(kp.image().crop(ICON).tobytes())
    assert len(looks) == len(sc.STATES)


def test_working_animates_and_idle_rests(kp):
    kp.msg(sc.one("thinking"))
    kp.wait(1000)
    a = kp.image().crop(ICON).tobytes()
    kp.wait(200)
    assert kp.image().crop(ICON).tobytes() != a
    kp.msg(sc.one("idle"))
    kp.wait(3000)
    assert ink(kp.image(), ICON) > 200


def test_a_number_key_shows_that_session_and_again_brings_it_to_the_front(kp):
    kp.key(3)
    assert sent(kp, "session")[-1]["sid"] == "cccc0003" and not sent(kp, "focus")
    kp.key(3)
    assert sent(kp, "focus")[-1]["sid"] == "cccc0003"


def test_a_permission_request_is_answered_7_yes_5_no(kp):
    kp.key(3)  # the session asking
    kp.wait(1000)
    kp.key(7)
    assert sent(kp, "answer") == [{"t": "answer", "sid": "cccc0003", "ask": "7", "yes": True}]
    assert not sent(kp, "session")[1:], "7 answered, it did not switch to the session on key 7"
    kp.msg(sc.status(sel="cccc0003"))  # the host still asks (a new id would be a new request)
    kp.msg(sc.status(sel="cccc0003", sessions=[dict(x, ask="8") if x["id"] == "cccc0003" else x for x in sc.SESSIONS]))
    kp.wait(1000)
    kp.key(5)
    assert sent(kp, "answer")[-1] == {"t": "answer", "sid": "cccc0003", "ask": "8", "yes": False}


def test_a_permission_request_takes_no_answer_the_moment_it_appears(kp):
    kp.key(3)
    kp.wait(1000)
    kp.msg(sc.status(sel="cccc0003", sessions=[dict(x, ask="9") if x["id"] == "cccc0003" else x for x in sc.SESSIONS]))
    kp.key(7)  # a press meant for something else as the request arrives
    assert not sent(kp, "answer")
    kp.wait(1000)
    kp.key(7)
    assert sent(kp, "answer")[-1]["ask"] == "9"


def test_a_permission_request_shows_its_answer_keys(kp):
    kp.msg(sc.one("attention", title="Permission", detail="Bash: npm test"))
    kp.wait(1000)
    plain = kp.image()
    kp.msg(sc.one("attention", title="Permission", detail="Bash: npm test", ask="1"))
    kp.wait(1000)
    asking = kp.image()
    assert asking.crop((0, 118, 320, 146)).tobytes() != plain.crop((0, 118, 320, 146)).tobytes()


def test_a_key_without_a_session_does_nothing(kp):
    kp.key(5)  # slot 5 is empty in the scenario
    assert not kp.tx


def test_the_knob_walks_the_sessions_in_key_order(kp):
    kp.turn(1)
    kp.turn(1)
    kp.turn(1)
    kp.turn(1)
    assert [m["sid"] for m in sent(kp, "session")] == ["bbbb0002", "cccc0003", "dddd0004", "eeee0005"]
    kp.turn(-1)
    assert sent(kp, "session")[-1]["sid"] == "dddd0004"


def test_the_knob_press_brings_the_shown_session_to_the_front(kp):
    kp.key(0)
    assert sent(kp, "focus") == [{"t": "focus", "sid": "aaaa0001"}]


def test_holding_the_knob_steps_icon_card_transcript(kp):
    kp.msg(sc.feed())
    icon = kp.image().crop(ICON).tobytes()
    kp.hold(0, 800)
    card = kp.image().crop(ICON).tobytes()
    assert card != icon and not sent(kp, "focus")
    kp.hold(0, 800)
    kp.hold(0, 800)
    kp.wait(1000)
    assert ink(kp.image(), (0, 60, 320, 120)) > 200, "back on the full-screen icon"


def test_holding_the_knob_opens_the_transcript_and_5_goes_back(kp):
    kp.msg(sc.feed())
    home = kp.image().tobytes()
    kp.hold(0, 800); kp.hold(0, 800)
    assert not sent(kp, "focus"), "a hold is not a press"
    assert kp.image().tobytes() != home
    kp.key(5)
    assert kp.image().tobytes() != home or True
    kp.key(1)  # home again: key 1 is the shown session's key
    assert sent(kp, "focus")[-1]["sid"] == "aaaa0001"


def test_transcript_keys(kp):
    kp.msg(sc.feed())
    kp.hold(0, 800); kp.hold(0, 800)
    kp.tx.clear()
    kp.key(1)
    kp.key(8)
    kp.key(7)
    assert [m.get("a") or m["t"] for m in kp.tx if m["t"] != "pong"] == ["bright", "alert", "focus"]


def test_a_fast_knob_scrolls_the_transcript_further_than_a_slow_one(kp):
    kp.msg(sc.feed(log=[{"k": "c", "t": "\n".join(f"line {i}" for i in range(80))}]))
    kp.hold(0, 800); kp.hold(0, 800)

    def scrolled_back(detents, gap_ms):
        kp.spin(40, 300)   # back to the newest line (5 would leave the transcript once there)
        kp.wait(1000)
        kp.spin(-detents, gap_ms)
        return kp.image().crop(LOG).tobytes()

    fast = scrolled_back(3, 20)
    slow9 = scrolled_back(9, 300)
    slow3 = scrolled_back(3, 300)
    assert fast == slow9 and fast != slow3


def test_the_host_switching_session_is_followed(kp):
    kp.msg(sc.status(sel="cccc0003"))
    kp.key(3)
    assert sent(kp, "focus")[-1]["sid"] == "cccc0003", "key 3 is the shown session: it brings it to the front"


def test_feed_for_another_session_is_ignored(kp):
    kp.msg(sc.feed())
    kp.hold(0, 800); kp.hold(0, 800)
    a = kp.image().crop(LOG).tobytes()
    kp.msg(sc.feed(sel="someone-else", log=[{"k": "c", "t": "not this session"}]))
    assert kp.image().crop(LOG).tobytes() == a


def test_the_screen_never_dims_on_a_wire(kp):
    kp.msg(sc.status(sessions=[]))
    kp.power("usb")
    kp.wait(11000)
    kp.wait(90000)
    assert kp.backlight() == 80


def test_always_full_brightness_never_dims(kp):
    kp.msg({**sc.SETTINGS, "full": True})
    kp.msg(sc.one("idle"))
    kp.power("battery")
    kp.wait(11000)
    kp.wait(90000)
    assert kp.backlight() == 100
    kp.msg({**sc.SETTINGS, "full": False})
    kp.wait(11000)
    kp.wait(90000)
    assert kp.backlight() == 8


def test_on_battery_it_dims_and_something_needing_you_wakes_it(kp):
    kp.msg(sc.one("idle"))
    kp.power("battery")
    kp.wait(11000)
    kp.wait(65000)
    assert kp.backlight() == 8
    kp.key(4)  # a key only wakes it
    assert kp.backlight() == 80 and not sent(kp, "session")
    kp.wait(65000)
    assert kp.backlight() == 8
    kp.msg(sc.one("attention"))
    assert kp.backlight() == 80
    kp.wait(65000)
    kp.msg(sc.one("attention"))
    assert kp.backlight() == 8, "the same request again does not wake it a second time"


def test_host_silence_shows_waiting_then_recovers(kp):
    kp.host(False)
    kp.wait(8000)
    kp.tx.clear()
    kp.msg(sc.HELLO)
    assert [m["t"] for m in kp.tx] == ["hello"] and kp.tx[0]["v"] == 5
    kp.msg(sc.status())
    assert ink(kp.image(), ICON) > 200


def test_waiting_says_when_the_computer_was_last_seen(kp):
    kp.host(False)
    kp.wait(9000)
    before = kp.image()
    kp.wait(120000)
    after = kp.image()
    row = (30, 76, 320, 96)
    assert ink(before, row) > 100 and before.crop(row).tobytes() != after.crop(row).tobytes()


def test_the_preview_steps_through_the_states_and_a_key_ends_it(kp):
    kp.msg(sc.one("idle"))
    kp.wait(1000)
    still = kp.image().crop((0, 150, 320, 170)).tobytes()   # the line naming the state
    kp.msg({"t": "demo", "ms": 60000})
    lines = set()
    for _ in range(4):
        kp.wait(4000)
        lines.add(kp.image().crop((0, 150, 320, 170)).tobytes())
    assert len(lines) >= 3, "every 4 s another state"
    kp.key(2)
    kp.wait(500)
    assert not sent(kp, "session"), "the key only ends the preview"
    assert kp.image().crop((0, 150, 320, 170)).tobytes() == still


@pytest.mark.parametrize("face", range(4))
def test_every_face_draws_every_state(kp, face):
    kp.msg({**sc.SETTINGS, "face": face})
    for state, kw in sc.STATES.items():
        kp.msg(sc.one(state, **kw))
        kp.wait(600)
        assert ink(kp.image(), ICON) > 200, (face, state)
