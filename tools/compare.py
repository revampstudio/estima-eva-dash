#!/usr/bin/env python3
"""Parity helper: put the HTML reference and the LVGL render of each v2 screen side by side.

  build/cmp/<STATE>.png        reference | LVGL | difference (white = pixels that differ clearly)
  build/cmp/<STATE>-zoom-N.png the same three, 2x, in four quadrants, for a close look

Prints, per screen, the share of pixels that differ by more than a rounding error. This number
is a guide for where to look, not a pass mark: the judgement is made by eye.
"""
import os, sys
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(ROOT, "ui", "ref-screens")
LV = os.path.join(ROOT, "ui", "lvgl-screens")
OUT = os.path.join(ROOT, "build", "cmp")
os.makedirs(OUT, exist_ok=True)

names = sys.argv[1:] or sorted(f[:-4] for f in os.listdir(REF) if f.endswith(".png"))
for n in names:
    a = Image.open(os.path.join(REF, n + ".png")).convert("RGB")
    b = Image.open(os.path.join(LV, n + ".png")).convert("RGB")
    d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 96 else 0)
    bad = d.histogram()[255] / (a.width * a.height)
    box = d.getbbox()
    sheet = Image.new("RGB", (a.width * 3 + 20, a.height), (60, 60, 60))
    sheet.paste(a, (0, 0)); sheet.paste(b, (a.width + 10, 0)); sheet.paste(d.convert("RGB"), (2 * a.width + 20, 0))
    sheet.save(os.path.join(OUT, n + ".png"))
    for q, (x, y) in enumerate([(0, 0), (400, 0), (0, 240), (400, 240)]):
        z = Image.new("RGB", (800 * 2 + 10, 480), (60, 60, 60))
        for i, im in enumerate((a, b)):
            z.paste(im.crop((x, y, x + 400, y + 240)).resize((800, 480), Image.NEAREST), (i * 810, 0))
        z.save(os.path.join(OUT, "%s-zoom-%d.png" % (n, q)))
    print("%-18s %5.2f %% of pixels differ clearly   bbox %s" % (n, 100 * bad, box))
