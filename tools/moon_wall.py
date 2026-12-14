#!/usr/bin/env python3
"""moon_wall.py - build the MoonlightOS desktop wallpaper header.

The source is a public-domain NASA/Goddard full-Moon photograph:
  https://images-assets.nasa.gov/image/GSFC_20171208_Archive_e001861/
  GSFC_20171208_Archive_e001861~orig.jpg
NASA images are not copyrighted in the United States (NASA media usage
guidelines); the derived asset below keeps the credit in moon_wall.h.

The desktop is 800x600 but the wall is stored at 400x300, 4 bits per pixel:
the display server reconstructs it at 2x with a fixed 3:1 bilinear blend in
RGB, so neighbouring palette entries blend into in-between tones. 60,000 bytes
of rodata, 16 colours, no framebuffer-sized RAM buffer. That is the whole
point: a wallpaper must not cost 1.9 MB on a machine this small.

Requires Pillow (PIL). The generated header is committed, so a normal build
does not need Pillow or the network.

Usage:
  tools/moon_wall.py                 # use ./moon_orig.jpg, write the header
  tools/moon_wall.py --fetch         # download the NASA source into /tmp
  tools/moon_wall.py --image FILE
  tools/moon_wall.py --preview FILE  # also write an 800x600 PNG preview
"""
import argparse
import os
import random
import sys
import urllib.request

try:
    from PIL import Image, ImageChops, ImageDraw, ImageFilter
except ImportError:  # pragma: no cover - build-time tool
    sys.exit("moon_wall.py needs Pillow: python3 -m pip install Pillow")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE_URL = (
    "https://images-assets.nasa.gov/image/GSFC_20171208_Archive_e001861/"
    "GSFC_20171208_Archive_e001861~orig.jpg"
)
DEFAULT_OUT = os.path.join(ROOT, "userspace", "gui", "moon_wall.h")

WALL_W, WALL_H = 400, 300
MOON_PX = 196
MOON_X, MOON_Y = 190, 42

# A fixed 16-colour ramp: five night blues, eight lunar greys, two glow
# blues and white. The moon is a neutral grey body; the sky carries the blue.
PALETTE = [
    (4, 6, 14),
    (8, 12, 24),
    (13, 20, 38),
    (20, 30, 52),
    (28, 40, 68),
    (58, 64, 82),
    (82, 86, 104),
    (110, 112, 130),
    (140, 140, 156),
    (168, 168, 182),
    (196, 196, 206),
    (220, 220, 228),
    (240, 240, 244),
    (255, 255, 255),
    (34, 52, 90),
    (70, 92, 140),
]


def fetch_source(dest):
    print("fetching", SOURCE_URL)
    urllib.request.urlretrieve(SOURCE_URL, dest)
    return dest


def build(image_path):
    src = Image.open(image_path).convert("RGB")
    grey = src.convert("L")
    # The published frame is the Moon on black; the bounding box of the lit
    # disk is stable, so the crop does not depend on hand-picked pixels.
    box = grey.point(lambda v: 255 if v > 18 else 0).getbbox()
    if box is None:
        sys.exit("source image has no lit disk")
    moon = src.crop(box)
    w, h = moon.size
    side = min(w, h)
    moon = moon.crop(((w - side) // 2, (h - side) // 2,
                      (w + side) // 2, (h + side) // 2))
    moon = moon.resize((MOON_PX, MOON_PX), Image.LANCZOS)

    wall = Image.new("RGB", (WALL_W, WALL_H))
    draw = ImageDraw.Draw(wall)
    for y in range(WALL_H):
        t = y / (WALL_H - 1)
        draw.line(
            [(0, y), (WALL_W, y)],
            fill=(int(5 + 11 * t), int(8 + 17 * t), int(20 + 39 * t)),
        )

    # A soft blue halo behind the disk. Keeping it additive avoids a visible
    # rectangle where the glow meets the gradient.
    glow = Image.new("RGB", (WALL_W, WALL_H), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    cx, cy = MOON_X + MOON_PX // 2, MOON_Y + MOON_PX // 2
    for rad in range(130, 20, -4):
        a = int(1 + 26 * (1 - rad / 130))
        gd.ellipse([cx - rad, cy - rad, cx + rad, cy + rad], fill=(a // 3, a // 2, a))
    glow = glow.filter(ImageFilter.GaussianBlur(9))
    wall = ImageChops.add(wall, glow)

    # Deterministic starfield, kept clear of the disk and the icon column.
    rnd = random.Random(0x51ED5EED)
    for _ in range(46):
        x, y = rnd.randrange(4, WALL_W - 4), rnd.randrange(4, WALL_H - 4)
        if (x - cx) ** 2 + (y - cy) ** 2 < 112 ** 2:
            continue
        if x < 70 and y < 100:
            continue
        v = rnd.choice([70, 95, 120, 150, 190, 230])
        wall.putpixel((x, y), (v, v, min(255, v + 20)))
        if v >= 150 and rnd.random() < 0.3:
            wall.putpixel((x + 1, y), (v // 2, v // 2, min(255, v // 2 + 20)))
            wall.putpixel((x, y + 1), (v // 2, v // 2, min(255, v // 2 + 20)))

    # The unlit limb fades into the sky: threshold the disk mask so the pasted
    # square never shows a hard edge.
    moon_mask = moon.convert("L").point(lambda v: 255 if v > 10 else 0)
    wall.paste(moon, (MOON_X, MOON_Y), moon_mask)

    # Quantise against the fixed ramp (not an adaptive palette) so the sky is
    # the same five blues on every regeneration.
    pal_img = Image.new("P", (1, 1))
    flat = [c for rgb in PALETTE for c in rgb]
    flat += [0] * (768 - len(flat))
    pal_img.putpalette(flat)
    indexed = wall.quantize(palette=pal_img, dither=Image.Dither.FLOYDSTEINBERG)
    return indexed


def header_bytes(indexed):
    """Nibble-pack the 8-bit indices: high nibble is the left pixel."""
    raw = indexed.tobytes()
    assert len(raw) == WALL_W * WALL_H, len(raw)
    packed = bytearray((WALL_W // 2) * WALL_H)
    for y in range(WALL_H):
        row = y * WALL_W
        out = y * (WALL_W // 2)
        for x in range(0, WALL_W, 2):
            packed[out + x // 2] = ((raw[row + x] & 0xF) << 4) | (raw[row + x + 1] & 0xF)
    return bytes(packed)


def emit(indexed, out_path):
    packed = header_bytes(indexed)
    lines = []
    lines.append("/* userspace/gui/moon_wall.h - generated by tools/moon_wall.py.")
    lines.append(" * Do not edit by hand; run the generator instead.")
    lines.append(" *")
    lines.append(" * Moon photograph: NASA/Goddard Space Flight Center,")
    lines.append(" * GSFC_20171208_Archive_e001861 (full Moon). NASA media are not")
    lines.append(" * copyrighted in the United States; credit is kept here.")
    lines.append(" *")
    lines.append(" * 400x300, 4 bits per pixel (high nibble = left pixel), 16-colour")
    lines.append(" * palette. 60,000 bytes of rodata; the display server reconstructs it")
    lines.append(" * at 2x with a 3:1 bilinear blend in RGB, so no 32-bit wallpaper buffer")
    lines.append(" * ever exists in RAM. */")
    lines.append("#ifndef GUI_MOON_WALL_H")
    lines.append("#define GUI_MOON_WALL_H")
    lines.append("")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("#define MOON_WALL_W 400")
    lines.append("#define MOON_WALL_H 300")
    lines.append("#define MOON_WALL_ROW_BYTES (MOON_WALL_W / 2)")
    lines.append("#define MOON_WALL_BYTES (MOON_WALL_ROW_BYTES * MOON_WALL_H)")
    lines.append("")
    lines.append("static const uint32_t moon_wall_pal[16] = {")
    for i in range(0, 16, 4):
        row = ", ".join("0x%06Xu" % ((r << 16) | (g << 8) | b)
                        for (r, g, b) in PALETTE[i:i + 4])
        lines.append("    " + row + ("," if i + 4 < 16 else ""))
    lines.append("};")
    lines.append("")
    lines.append("static const uint8_t moon_wall_px[MOON_WALL_BYTES] = {")
    for i in range(0, len(packed), 16):
        chunk = packed[i:i + 16]
        lines.append("    " + " ".join("0x%02X," % b for b in chunk))
    lines.append("};")
    lines.append("")
    lines.append('_Static_assert(sizeof(moon_wall_px) == MOON_WALL_BYTES, "wall size");')
    lines.append("")
    lines.append("#endif /* GUI_MOON_WALL_H */")
    lines.append("")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print("wrote %s (%d bytes packed)" % (out_path, len(packed)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", default=os.path.join(ROOT, "moon_orig.jpg"))
    ap.add_argument("--fetch", action="store_true",
                    help="download the NASA source to /tmp/opencode/moon")
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--preview", help="write an 800x600 nearest-neighbour PNG")
    args = ap.parse_args()

    image = args.image
    if args.fetch or not os.path.exists(image):
        tmp = "/tmp/opencode/moon"
        os.makedirs(tmp, exist_ok=True)
        image = fetch_source(os.path.join(tmp, "moon_orig.jpg"))

    indexed = build(image)
    emit(indexed, args.out)
    if args.preview:
        indexed.convert("RGB").resize((WALL_W * 2, WALL_H * 2), Image.NEAREST).save(args.preview)
        print("wrote", args.preview)


if __name__ == "__main__":
    main()
