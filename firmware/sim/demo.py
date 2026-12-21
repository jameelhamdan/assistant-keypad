"""Records the shots.py contact sheet animated (Clawd and every live part of the screen) into docs/img/demo.gif.
    python firmware/sim/demo.py"""
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).parent))
from keypad_sim import Sim
from shots import STEPS, sheet

DEST = Path(__file__).resolve().parents[2] / "docs" / "img" / "demo.gif"
FRAMES = 60   # one sim shot = 100 ms of simulated time: a 6 s loop at 10 fps

# one simulator per tile, each brought to its tile by replaying the steps up to it
sims: list[tuple[str, Sim]] = []
try:
    for i, (name, _) in enumerate(STEPS):
        kp = Sim()
        sims.append((name, kp))
        for _, step in STEPS[: i + 1]:
            step(kp)
    frames = [sheet([(name, kp.image()) for name, kp in sims]) for _ in range(FRAMES)]
finally:
    for _, kp in sims:
        kp.close()

# one palette for every frame, taken from frames spread over the loop so no colour is missed
probe = Image.new("RGB", (frames[0].width, frames[0].height * 4))
for i, f in enumerate(frames[:: FRAMES // 4][:4]):
    probe.paste(f, (0, i * f.height))
pal = probe.quantize(colors=256, dither=Image.Dither.NONE)
frames = [f.quantize(palette=pal, dither=Image.Dither.NONE) for f in frames]
frames[0].save(DEST, save_all=True, append_images=frames[1:], duration=100, loop=0, optimize=True)
print("wrote", DEST, FRAMES, "frames", DEST.stat().st_size // 1024, "KiB")
