#!/usr/bin/env python3
"""Check the browser simulator against the LVGL reference renders.

Opens ui/simulator-web.html from a file:// URL in headless Chrome, once per state
(?state=NAME&still=1), screenshots the page and compares the 800x480 canvas area with
ui/lvgl-screens/NAME.png, pixel by pixel. Needs Chrome and pillow (build/venv).

    build/venv/bin/python tools/check_web.py [STATE ...]      (default: every state)
"""
import os, subprocess, sys, tempfile
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHROME = os.environ.get("CHROME", "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome")
PAGE = "file://" + os.path.join(ROOT, "ui", "simulator-web.html")
REF = os.path.join(ROOT, "ui", "lvgl-screens")
OUT = os.path.join(ROOT, "build", "webtest")

def shot(state):
    path = os.path.join(OUT, state + ".png")
    with tempfile.TemporaryDirectory() as prof:
        r = subprocess.run([CHROME, "--headless=new", "--force-device-scale-factor=1", "--force-color-profile=srgb",
                            "--hide-scrollbars", "--window-size=800,600", "--virtual-time-budget=6000",
                            "--enable-logging=stderr", "--user-data-dir=" + prof, "--screenshot=" + path,
                            "%s?state=%s&still=1&scale=1" % (PAGE, state)], capture_output=True, text=True, timeout=120)
    console = [l for l in r.stderr.splitlines() if "CONSOLE" in l]
    return path, console

def to565(im):
    r, g, b = im.split()
    return Image.merge("RGB", (r.point(lambda v: v >> 3), g.point(lambda v: v >> 2), b.point(lambda v: v >> 3))).tobytes()

def main():
    os.makedirs(OUT, exist_ok=True)
    states = sys.argv[1:] or sorted(f[:-4] for f in os.listdir(REF) if f.endswith(".png"))
    bad = 0
    for st in states:
        path, console = shot(st)
        got = Image.open(path).convert("RGB").crop((0, 0, 800, 480))
        ref = Image.open(os.path.join(REF, st + ".png")).convert("RGB")
        exact = got.tobytes() == ref.tobytes()
        # the panel is RGB565: compare the 5/6/5-bit values too (the browser's GPU and the PNG
        # exporter may round the expansion to 8 bits differently, by one step)
        g565, r565 = to565(got), to565(ref)
        n565 = sum(1 for i in range(0, len(g565), 3) if g565[i:i + 3] != r565[i:i + 3])
        if exact:
            print("%-18s identical, 8-bit RGB (384000 pixels)" % st)
        elif n565 == 0:
            d = ImageChops.difference(got, ref)
            mx = max(d.tobytes())
            print("%-18s identical as RGB565; 8-bit values differ by at most %d" % (st, mx))
        else:
            d = ImageChops.difference(got, ref)
            print("%-18s DIFFERENT: %d pixels differ as RGB565, largest 8-bit channel difference %d, inside %s"
                  % (st, n565, max(d.tobytes()), d.getbbox()))
            d.point(lambda v: min(255, v * 8)).save(os.path.join(OUT, st + "-diff.png"))
            bad += 1
        for l in console:
            print("    console:", l.split("CONSOLE", 1)[1][:200])
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
