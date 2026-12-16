"""The keypad's session states are the words in core.sessions.PHASES; ui.cpp may only compare against those."""

import re
from pathlib import Path

from keypad.core import sessions as S
from keypad.tray import state_word

UI = (Path(__file__).resolve().parents[2] / "firmware" / "src" / "ui.cpp").read_text(encoding="utf-8")
APP = (Path(__file__).resolve().parents[2] / "firmware" / "src" / "app.cpp").read_text(encoding="utf-8")


def test_firmware_only_knows_the_words_the_host_sends():
    used = set(re.findall(r'"(\w+)"', UI.split("// ---- states ----")[1].split("// ---- end states ----")[0]))
    assert used and used <= set(S.PHASES), used - set(S.PHASES)


def test_tray_words_follow_the_states():
    assert state_word("attention") == "needs you" and state_word("done") == "finished"
    assert state_word("thinking") == state_word("tool") == "working"
    assert state_word(S.IDLE) == "idle"
    assert APP  # read: app.cpp exists
