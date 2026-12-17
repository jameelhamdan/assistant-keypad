"""Cuts the expression sheet into face frames: firmware/src/faces/<name>_frames.h.

    python firmware/tools/sheet.py dist/vocaloid-sheet.webp vocaloid

Each panel (between the sheet's dark grid lines, below its title) is cut to a bust, its light background
removed (only the largest shape is kept), scaled to fit the face's box on the keypad screen, and all
frames share one 255-color palette (index 0 = transparent), one byte per pixel.
"""
import argparse
from pathlib import Path

from PIL import Image

NAMES = ["default", "smiling", "pissed", "sad", "crying", "bashful", "impatient", "surprised",
         "submissive", "dominant", "likes", "hates"]
BOX_W, BOX_H = 156, 134   # a frame at rest: room above for hops (the dots), the text line below
BUST = 0.80
NO_BLINK = {"submissive", "dominant"}   # eyes found wrongly: these do not blink
POCKET = 1800             # light areas bigger than this (source pixels) are background               # the part of a panel's height kept (head and shoulders)


def lines(p, w, h, axis):
    n = w if axis == 0 else h
    m = h if axis == 0 else w
    dark = lambda c: c[0] < 40 and c[1] < 90 and c[2] < 70
    hit = [sum(dark(p[i, j] if axis == 0 else p[j, i]) for j in range(0, m, 8)) > m / 8 * 0.8 for i in range(n)]
    out, i = [], 0
    while i < n:
        if hit[i]:
            j = i
            while j + 1 < n and hit[j + 1]:
                j += 1
            out.append((i, j))
            i = j + 1
        else:
            i += 1
    return out


def cutout(im):
    w, h = im.size
    p = im.load()
    light = lambda c: min(c) > 175 and max(c) - min(c) < 34
    bg = [[False] * w for _ in range(h)]
    st = [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for y in range(h) for x in (0, w - 1)]
    while st:
        x, y = st.pop()
        if 0 <= x < w and 0 <= y < h and not bg[y][x] and light(p[x, y]):
            bg[y][x] = True
            st += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    # pockets of background shut in by hair and arms: large light grey areas (eye whites are small)
    seen = [[False] * w for _ in range(h)]
    for y0 in range(h):
        for x0 in range(w):
            if bg[y0][x0] or seen[y0][x0] or not light(p[x0, y0]):
                continue
            region, st = [], [(x0, y0)]
            seen[y0][x0] = True
            while st:
                x, y = st.pop()
                region.append((x, y))
                for X, Y in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if 0 <= X < w and 0 <= Y < h and not seen[Y][X] and not bg[Y][X] and light(p[X, Y]):
                        seen[Y][X] = True
                        st.append((X, Y))
            mean = sum(sum(p[x, y]) for x, y in region) / (3 * len(region))
            if len(region) > POCKET or (len(region) > 40 and mean < 230):   # the backdrop is a light grey, eye whites are white
                for x, y in region:
                    bg[y][x] = True
    comp, sizes = [[-1] * w for _ in range(h)], []
    for y0 in range(h):
        for x0 in range(w):
            if bg[y0][x0] or comp[y0][x0] >= 0:
                continue
            comp[y0][x0], st, n = len(sizes), [(x0, y0)], 0
            while st:
                x, y = st.pop()
                n += 1
                for X, Y in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if 0 <= X < w and 0 <= Y < h and not bg[Y][X] and comp[Y][X] < 0:
                        comp[Y][X] = len(sizes)
                        st.append((X, Y))
            sizes.append(n)
    k = sizes.index(max(sizes))
    out = Image.new("RGBA", (w, h))
    o = out.load()
    for y in range(h):
        for x in range(w):
            if comp[y][x] == k:
                o[x, y] = (*p[x, y], 255)
    return out


def comps(mask, w, h):
    """Connected areas of a mask: lists of (x, y)."""
    seen, out = set(), []
    for y0 in range(h):
        for x0 in range(w):
            if not mask(x0, y0) or (x0, y0) in seen:
                continue
            st, reg = [(x0, y0)], []
            seen.add((x0, y0))
            while st:
                x, y = st.pop()
                reg.append((x, y))
                for X, Y in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if 0 <= X < w and 0 <= Y < h and (X, Y) not in seen and mask(X, Y):
                        seen.add((X, Y))
                        st.append((X, Y))
            out.append(reg)
    return out


def box(reg):
    xs, ys = [x for x, _ in reg], [y for _, y in reg]
    return min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1


def find_eyes(f):
    """The two eyes of a frame (x, y, w, h each), for blinking; None when they are shut or hidden.
    An eye: a dark patch with white in it, inside the face (the biggest skin area in the upper part)."""
    w, h = f.size
    px = f.load()
    skin = lambda x, y: px[x, y][3] > 128 and px[x, y][0] > 170 and px[x, y][0] > px[x, y][1] + 25 > px[x, y][2] + 25
    faces = [r for r in comps(skin, w, h) if box(r)[1] < h * 0.6]
    if not faces:
        return None, None
    face = max(faces, key=len)
    fx, fy, fw, fh = box(face)
    tone = sorted(px[x, y][:3] for x, y in face)[len(face) // 2]
    inside = lambda x, y: fx - 2 <= x < fx + fw + 2 and fy <= y < fy + fh * 0.75
    dark = lambda x, y: inside(x, y) and px[x, y][3] > 128 and max(px[x, y][:3]) < 110
    found = []
    for r in comps(dark, w, h):
        bx, by, bw, bh = box(r)
        if len(r) < 8 or bw > fw * 0.45 or bh > fh * 0.5 or bw < 3 or bh < 3:
            continue
        whites = sum(1 for x in range(bx - 1, bx + bw + 1) for y in range(by - 1, by + bh + 1)
                     if 0 <= x < w and 0 <= y < h and px[x, y][3] > 128 and min(px[x, y][:3]) > 190)
        if whites:
            found.append((len(r), (bx, by, bw, bh)))
    found.sort(reverse=True)
    for i in range(len(found)):
        for j in range(i + 1, len(found)):
            a, b = found[i][1], found[j][1]
            if abs((a[1] + a[3] / 2) - (b[1] + b[3] / 2)) < 8 and abs(a[0] - b[0]) > 12:
                return sorted([a, b]), tone
    return None, tone


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("name")
    ap.add_argument("--preview", help="also write a contact sheet of the frames here")
    a = ap.parse_args()
    sheet = Image.open(a.image).convert("RGB")
    W, H = sheet.size
    p = sheet.load()
    xs, ys = lines(p, W, H, 0), lines(p, W, H, 1)
    merged = []
    for g in xs:   # lines a few pixels apart are one line
        if merged and g[0] - merged[-1][1] < 6:
            merged[-1] = (merged[-1][0], g[1])
        else:
            merged.append(g)
    cols = [(merged[i][1] + 1, merged[i + 1][0]) for i in range(len(merged) - 1)]
    # rows: a title bar, then the pictures; the lines come in pairs (under a title, under its pictures)
    content = [(ys[i][1] + 1, ys[i + 1][0] if i + 1 < len(ys) else H) for i in range(0, len(ys), 2)]
    frames = []
    for r0, r1 in content:
        for c0, c1 in cols:
            panel = sheet.crop((c0 + 2, r0 + 2, c1 - 2, r0 + int((r1 - r0) * BUST)))
            cut = cutout(panel)
            x0, y0, x1, y1 = cut.getbbox()
            cut = cut.crop((x0, 0, x1, cut.height))   # keep the top (hair) at the top
            s = min(BOX_W / cut.width, BOX_H / cut.height)
            frames.append(cut.resize((round(cut.width * s), round(cut.height * s)), Image.LANCZOS))
    # one palette for all
    strip = Image.new("RGB", (sum(f.width for f in frames), max(f.height for f in frames)), (255, 0, 255))
    x = 0
    for f in frames:
        strip.paste(f.convert("RGB"), (x, 0), f.getchannel("A").point(lambda v: 255 if v >= 128 else 0))
        x += f.width
    opaque = Image.new("RGB", (1, 1))
    pal_img = strip.quantize(255, method=Image.Quantize.MEDIANCUT)
    pal = pal_img.getpalette()[:255 * 3]
    pal_ref = Image.new("P", (1, 1))
    pal_ref.putpalette(pal + [0] * (768 - len(pal)))
    root = Path(__file__).resolve().parents[1]
    n = a.name.upper()
    out = [f"// Generated by firmware/tools/sheet.py from {Path(a.image).name}: do not edit.", "#pragma once", "#include <stdint.h>", "",
           f"// Palette (RGB565); index 0 is transparent, pixel i is PALETTE[i - 1]."]
    out.append(f"const uint16_t {n}_PALETTE[255] = {{")
    cols565 = [((pal[i * 3] & 0xF8) << 8) | ((pal[i * 3 + 1] & 0xFC) << 3) | (pal[i * 3 + 2] >> 3) for i in range(255)]
    for i in range(0, 255, 16):
        out.append("    " + ", ".join(f"0x{v:04X}" for v in cols565[i:i + 16]) + ",")
    out.append("};")
    meta = []
    for k, f in enumerate(frames):
        rgb = f.convert("RGB").quantize(palette=pal_ref, dither=Image.Dither.NONE)
        al = f.getchannel("A")
        idx = [0 if al.getpixel((x, y)) < 128 else rgb.getpixel((x, y)) + 1 for y in range(f.height) for x in range(f.width)]
        name = NAMES[k] if k < len(NAMES) else f"f{k}"
        out.append(f"const uint8_t {n}_{name.upper()}[] = {{")
        for i in range(0, len(idx), 24):
            out.append("    " + ",".join(str(v) for v in idx[i:i + 24]) + ",")
        out.append("};")
        eyes, tone = find_eyes(f)
        if name in NO_BLINK:
            eyes = None
        meta.append((name, f.width, f.height, eyes, tone))
    out.append("")
    out.append(f"// eyes: two boxes (x, y, w, h) for blinking, all 0 when the eyes are shut or hidden; skin: the face's tone")
    out.append(f"struct {a.name.capitalize()}Frame {{ const uint8_t *px; uint8_t w, h; uint8_t eyes[2][4]; uint16_t skin; }};")
    out.append(f"enum class {a.name.capitalize()}Look : uint8_t {{ " + ", ".join(m[0].capitalize() for m in meta) + " };")
    out.append(f"const {a.name.capitalize()}Frame {n}_FRAMES[] = {{")
    for name, w, h, eyes, tone in meta:
        e = eyes or [(0, 0, 0, 0)] * 2
        t = tone or (250, 200, 180)
        c = ((t[0] & 0xF8) << 8) | ((t[1] & 0xFC) << 3) | (t[2] >> 3)
        out.append(f"    {{{n}_{name.upper()}, {w}, {h}, {{{{{','.join(map(str, e[0]))}}}, {{{','.join(map(str, e[1]))}}}}}, 0x{c:04X}}},")
    out.append("};")
    (root / "src" / "faces" / f"{a.name}_frames.h").write_text("\n".join(out) + "\n")
    if a.preview:
        pv = Image.new("RGB", (4 * (BOX_W + 8), 3 * (BOX_H + 8)), (18, 18, 18))
        for k, f in enumerate(frames):
            q = f.convert("RGB").quantize(palette=pal_ref, dither=Image.Dither.NONE).convert("RGB")
            pv.paste(q, ((k % 4) * (BOX_W + 8) + (BOX_W - f.width) // 2, (k // 4) * (BOX_H + 8)), f.getchannel("A").point(lambda v: 255 if v >= 128 else 0))
        from PIL import ImageDraw
        dr = ImageDraw.Draw(pv)
        for k, m in enumerate(meta):
            for e in m[3] or []:
                ox, oy = (k % 4) * (BOX_W + 8) + (BOX_W - m[1]) // 2, (k // 4) * (BOX_H + 8)
                dr.rectangle((ox + e[0], oy + e[1], ox + e[0] + e[2] - 1, oy + e[1] + e[3] - 1), outline=(255, 0, 0))
        pv.resize((pv.width * 2, pv.height * 2), Image.NEAREST).save(a.preview)
    print("frames:", ", ".join(f"{m[0]} {m[1]}x{m[2]}{' eyes' if m[3] else ''}" for m in meta), "| bytes:", sum(m[1] * m[2] for m in meta) + 510)


if __name__ == "__main__":
    main()
