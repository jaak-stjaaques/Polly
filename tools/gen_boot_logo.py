#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Draw VERBATIM's boot logo and pack it into a small RGB565 run-length bitmap: assets/verbatim-boot.png
(240 x 240), assets/logo.png (480 x 480) and firmware/gen/verbatim_boot_logo.h (what the firmware draws).

The logo: two big quotation marks, word for word, printed through the chip's lattice (each one cut into thin bars),
and between them the word VERBATIM as the chip says it: its frames, a bar each, as loud as each frame is (amber:
buzz, blue: hiss), read from the word's own data in firmware/gen/verbatim_words.h."""

import re
from itertools import groupby
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

root = Path(__file__).resolve().parent.parent
S = 4                                   # drawn 4x larger, then shrunk: smooth edges
BG = (14, 20, 17)                       # the firmware's C_BG
INK = (226, 232, 220)                   # C_INK
GREEN = (108, 214, 90)                  # C_GREEN
AMBER = (255, 186, 72)                  # C_AMBER
BLUE = (140, 196, 210)                  # C_BLACKKEY
KBITS = [5, 5, 4, 4, 4, 4, 4, 3, 3, 3]


def mix(c, a, base=BG):
    return tuple(round(base[i] + (c[i] - base[i]) * a) for i in range(3))


def word_frames(name):
    """[(energy, voiced)] of a word, read from the firmware's word data"""
    h = (root / "firmware/gen/verbatim_words.h").read_text()
    def arr(n):
        body = re.search(r"\b" + n + r"\[\d+\] = \{(.*?)\};", h, re.S).group(1)
        return [int(v) for v in re.findall(r"\d+", body)]
    data, off = arr("word_bits"), arr("word_off")
    names = re.search(r'word_names\[\] =(.*?);', h, re.S).group(1)
    names = "".join(re.findall(r'"(.*?)"', names)).split("\\0")
    w = names.index(name)
    bits = "".join(f"{b:08b}" for b in data[off[w]:off[w + 1]])
    pos, out = 0, []
    def get(n):
        nonlocal pos
        v = int(bits[pos:pos + n] or "0", 2)
        pos += n
        return v
    while pos + 4 <= len(bits):
        e = get(4)
        if e == 15:
            break
        if not e:
            out.append((0, False))
            continue
        rep, p = get(1), get(5)
        if not rep:
            for i in range(10 if p else 4):
                get(KBITS[i])
        out.append((e, p != 0))
    return out


img = Image.new("RGB", (240 * S, 240 * S), BG)
d = ImageDraw.Draw(img)


def P(x, y):
    return (x * S, y * S)


# the quotation marks, through the lattice: each mark a disc with a tail (a 6, a 9), cut into bars


def bez(a, b, c, n=24):
    return [((1 - t) ** 2 * a[0] + 2 * (1 - t) * t * b[0] + t * t * c[0],
             (1 - t) ** 2 * a[1] + 2 * (1 - t) * t * b[1] + t * t * c[1]) for t in (i / n for i in range(n + 1))]


def mark(m, cx, cy, r, turn):
    """a 9 (turn False: a closing mark's half) or a 6 (turn True: an opening one's), drawn into the mask m"""
    tip = (cx - 0.75 * r, cy + 2.7 * r)
    pts = bez((cx + r, cy), (cx + 1.05 * r, cy + 1.9 * r), tip) + bez(tip, (cx + 0.15 * r, cy + 1.85 * r), (cx - 0.1 * r, cy + 0.9 * r))
    if turn:
        pts = [(2 * cx - x, 2 * cy - y) for x, y in pts]
    md = ImageDraw.Draw(m)
    md.polygon([(x * S, y * S) for x, y in pts], fill=255)
    md.ellipse([P(cx - r, cy - r), P(cx + r, cy + r)], fill=255)


mask = Image.new("L", img.size, 0)
R = 11
for cx in (30, 62):                     # the opening mark, two 6s (their discs at the bottom)
    mark(mask, cx, 94, R, True)
for cx in (178, 210):                   # the closing mark, two 9s (their discs at the top)
    mark(mask, cx, 66, R, False)
bars = Image.new("L", img.size, 0)
bd = ImageDraw.Draw(bars)
for x in range(0, 240 * S, 4 * S):
    bd.rectangle([x, 0, x + int(2.6 * S), 240 * S], fill=255)
img.paste(Image.new("RGB", img.size, GREEN), (0, 0), ImageChops.multiply(mask, bars))
# the word between them, frame by frame
fr = word_frames("VERBATIM")
n = len(fr)
bw = 3
x = 120 - n * bw / 2
base = 82
for e, voiced in fr:
    h = 2 + e * 2.6
    c = AMBER if voiced else BLUE
    if e:
        d.rectangle([P(x, base - h / 2), P(x + bw - 1.2, base + h / 2)], fill=c)
    else:
        d.rectangle([P(x, base - 0.6), P(x + bw - 1.2, base + 0.6)], fill=mix(INK, 0.3))
    x += bw

# the name, spaced
font = ImageFont.truetype(str(root / "assets/fonts/IBMPlexMono-Medium.ttf"), 24 * S)
text = "VERBATIM"
gap = 3 * S
widths = [d.textlength(ch, font=font) for ch in text]
total = sum(widths) + gap * (len(text) - 1)
x = (240 * S - total) / 2
for i, (ch, w) in enumerate(zip(text, widths)):
    d.text((x, 140 * S), ch, font=font, fill=INK)
    x += w + gap
small = ImageFont.truetype(str(root / "assets/fonts/IBMPlexMono-Medium.ttf"), 9 * S)
sub = "WORD FOR WORD, UNTIL IT ISN'T"
d.text(((240 * S - d.textlength(sub, font=small)) / 2, 174 * S), sub, font=small, fill=mix(GREEN, 0.9))

image = img.resize((240, 240), Image.LANCZOS)
image = image.quantize(colors=96, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).convert("RGB")
image.save(root / "assets/verbatim-boot.png")
image.resize((480, 480), Image.NEAREST).save(root / "assets/logo.png")

background = Image.new("RGB", image.size, image.getpixel((0, 0)))
left, top_, right, bottom = ImageChops.difference(image, background).getbbox()


def rgb565(pixel):
    red, green, blue = pixel
    return ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3)


pixels = map(rgb565, image.crop((left, top_, right, bottom)).get_flattened_data())
runs = []
for colour, group in groupby(pixels):
    n = sum(1 for _ in group)
    while n > 65535:
        runs.append((65535, colour))
        n -= 65535
    runs.append((n, colour))
lines = []
for start_ in range(0, len(runs), 6):
    lines.append("    " + ", ".join(f"{count}, 0x{colour:04x}" for count, colour in runs[start_:start_ + 6]) + ",")
header = (
    "/* Generated by tools/gen_boot_logo.py (assets/verbatim-boot.png). */\n"
    f"#define BOOT_LOGO_X {left}u\n"
    f"#define BOOT_LOGO_Y {top_}u\n"
    f"#define BOOT_LOGO_WIDTH {right - left}u\n"
    f"#define BOOT_LOGO_HEIGHT {bottom - top_}u\n"
    "static const uint16_t boot_logo_runs[] = {\n"
    + "\n".join(lines) + "\n};\n"
)
(root / "firmware/gen/verbatim_boot_logo.h").write_text(header)
print(f"{len(runs)} runs, box {left},{top_} {right - left}x{bottom - top_}")
