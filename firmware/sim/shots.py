"""Renders every screen into out/gallery.png (contact sheet), no hardware needed.
    python firmware/sim/shots.py"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).parent))
import scenarios as sc
from keypad_sim import Sim

out = Path(__file__).parent / "out"
tiles: list[tuple[str, Image.Image]] = []
with Sim() as kp:
    kp.msg(sc.HELLO); kp.msg({**sc.SETTINGS, "face": 2})  # Clawd
    kp.msg({"t": "status", "sessions": [], "sel": ""})
    kp.wait(1000)
    tiles.append(("no sessions", kp.image()))
    for state, kw in sc.STATES.items():
        kp.msg(sc.one(state, **kw)); kp.wait(1000); tiles.append((state, kp.image()))
    kp.msg(sc.status()); kp.wait(1000); tiles.append(("six sessions: tool shown", kp.image()))
    kp.hold(0, 800); kp.wait(300); tiles.append(("knob hold: details card", kp.image()))
    kp.key(3); kp.wait(1000); tiles.append(("key 3: the session asking", kp.image()))
    kp.hold(0, 800); kp.hold(0, 800); kp.wait(1000); tiles.append(("the session asking: 7 allow, 5 deny", kp.image()))
    kp.turn(1); kp.wait(1000); tiles.append(("knob: next session", kp.image()))
    kp.msg(sc.status()); kp.msg(sc.feed()); kp.wait(1000)
    kp.hold(0, 800); kp.wait(300); tiles.append(("knob hold again: transcript", kp.image()))
w, h, pad, cols = 320 * 2, 170 * 2, 28, 3
rows = (len(tiles) + cols - 1) // cols
sheet = Image.new("RGB", (cols * (w + 12) + 12, rows * (h + pad + 12) + 12), (40, 40, 44))
d = ImageDraw.Draw(sheet)
for i, (name, im) in enumerate(tiles):
    x, y = 12 + (i % cols) * (w + 12), 12 + (i // cols) * (h + pad + 12)
    d.text((x, y + 6), name, fill=(230, 230, 230))
    sheet.paste(im.resize((w, h), Image.NEAREST), (x, y + pad))
sheet.save(out / "gallery.png")
print("wrote", out / "gallery.png", len(tiles), "screens")
