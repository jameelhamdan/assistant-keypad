"""Renders every screen into out/gallery.png (contact sheet), no hardware needed.
    python firmware/sim/shots.py
STEPS and sheet() are shared with demo.py, which records the same sheet animated."""
import sys
from collections.abc import Callable
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).parent))
import scenarios as sc
from keypad_sim import Sim

out = Path(__file__).parent / "out"


def _begin(kp: Sim):
    kp.msg(sc.HELLO); kp.msg({**sc.SETTINGS, "face": 2})  # Clawd
    kp.msg({"t": "status", "sessions": [], "sel": ""})
    kp.wait(1000)


def _state(state: str, kw: dict) -> Callable[[Sim], None]:
    def go(kp: Sim):
        kp.msg(sc.one(state, **kw)); kp.wait(1000)
    return go


def _transcript(kp: Sim):
    kp.msg(sc.status()); kp.msg(sc.feed()); kp.wait(1000)
    kp.hold(0, 800); kp.wait(300)


# (tile label, what the keypad does to get there): each step carries on from the one before.
STEPS: list[tuple[str, Callable[[Sim], None]]] = [
    ("no sessions", _begin),
    *[(state, _state(state, kw)) for state, kw in sc.STATES.items()],
    ("six sessions: tool shown", lambda kp: (kp.msg(sc.status()), kp.wait(1000))),
    ("knob hold: details card", lambda kp: (kp.hold(0, 800), kp.wait(300))),
    ("key 3: the session asking", lambda kp: (kp.key(3), kp.wait(1000))),
    ("the session asking: 7 allow, 5 deny", lambda kp: (kp.hold(0, 800), kp.hold(0, 800), kp.wait(1000))),
    ("knob: next session", lambda kp: (kp.turn(1), kp.wait(1000))),
    ("knob hold again: transcript", _transcript),
]


def sheet(tiles: list[tuple[str, Image.Image]]) -> Image.Image:
    w, h, pad, cols = 320 * 2, 170 * 2, 28, 3
    rows = (len(tiles) + cols - 1) // cols
    im = Image.new("RGB", (cols * (w + 12) + 12, rows * (h + pad + 12) + 12), (40, 40, 44))
    d = ImageDraw.Draw(im)
    for i, (name, tile) in enumerate(tiles):
        x, y = 12 + (i % cols) * (w + 12), 12 + (i // cols) * (h + pad + 12)
        d.text((x, y + 6), name, fill=(230, 230, 230))
        im.paste(tile.resize((w, h), Image.NEAREST), (x, y + pad))
    return im


if __name__ == "__main__":
    tiles: list[tuple[str, Image.Image]] = []
    with Sim() as kp:
        for name, step in STEPS:
            step(kp); tiles.append((name, kp.image()))
    sheet(tiles).save(out / "gallery.png")
    print("wrote", out / "gallery.png", len(tiles), "screens")
