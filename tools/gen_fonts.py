#!/usr/bin/env python3
"""Regenerate the LVGL C fonts in firmware/fonts/ from the OFL source fonts.

Pipeline (all established tools, nothing drawn by hand):
  1. Barlow Condensed SemiBold/Bold (static TTFs from google/fonts, SIL OFL).
     The design uses `font-variant-numeric: tabular-nums`; lv_font_conv cannot apply
     OpenType features, so the `tnum` feature is frozen in with pyftfeatfreeze
     (opentype-feature-freezer).
  2. Noto Serif JP (variable font from google/fonts, SIL OFL): the wght=900 instance
     is cut with fontTools.varLib.instancer, then subset with pyftsubset to ONLY the
     kanji that appear in firmware/ui/*.c.  The subset TTF is kept in the repo so the
     13 MB download is only needed when the kanji set changes.
  3. lv_font_conv (LVGL's official converter, via npx) writes one .c per size, 4 bpp.

One hand-rolled step, flagged: the design uses `letter-spacing: 0.5px` on all Latin
text and LVGL's letter_space style is whole pixels only.  After conversion this script
adds 8/16 px to every Barlow glyph's advance width (`adv_w` is stored in 1/16 px), which
is exactly what the browser does.  The kanji fonts are left untouched (spacing 0).

Usage:  build/venv/bin/python tools/gen_fonts.py        (run-sim.sh sets the venv up)
"""
import os, re, shutil, subprocess, sys, urllib.request, glob

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DL = os.path.join(ROOT, "build", "dl")
WORK = os.path.join(ROOT, "build", "fonts")
SRC = os.path.join(ROOT, "firmware", "fonts", "src")
OUT = os.path.join(ROOT, "firmware", "fonts")
GF = "https://raw.githubusercontent.com/google/fonts/main/ofl/"
LV_FONT_CONV = "lv_font_conv@1.5.3"

ASCII = "0x20-0x7E,0xB0,0xD7"          # printable ASCII + degree sign + multiplication sign
UPPER = "0x20-0x5F,0xB0"               # space .. underscore (digits, capitals, punctuation) + degree
DTC = "0123456789ABCDEFPU-"            # fault-code characters
BIG_KANJI = "非常事態"                   # the 190 px alarm glyphs

# name, weight, size, glyphs (range string or literal symbols), kanji fallback size
BARLOW = [
    ("600", 14, ASCII, None), ("600", 16, ASCII, None), ("600", 18, ASCII, 15),
    ("600", 20, ASCII, 16), ("600", 22, ASCII, 18), ("600", 24, ASCII, 20),
    ("600", 26, ASCII, None), ("600", 28, ASCII, None), ("600", 30, UPPER, None),
    ("600", 36, "sym:" + DTC, None), ("600", 44, "sym:°C%V", None), ("600", 64, "sym:V%°C", None),
    ("600", 72, "sym:0123456789-+. ", None), ("600", 92, "sym:0123456789-", None),
    ("600", 168, "sym:0123456789-", None),
    ("700", 26, ASCII, 20), ("700", 28, ASCII, 22), ("700", 36, UPPER, None),
    ("700", 44, UPPER, None), ("700", 64, UPPER, None), ("700", 130, "sym:0123456789!", None),
    ("700", 156, "sym:0123456789-", None), ("700", 160, "sym:" + DTC, None),
    ("700", 176, "sym:0123456789.-", None),
]
KANJI_SIZES = [15, 16, 18, 20, 22, 32]


def run(cmd):
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True, cwd=ROOT)


def fetch(name, url):
    path = os.path.join(DL, name)
    if not os.path.exists(path):
        print("download", url)
        urllib.request.urlretrieve(url, path)
    return path


def used_kanji():
    chars = set()
    for f in glob.glob(os.path.join(ROOT, "firmware", "ui", "*.[ch]")):
        for ch in open(f, encoding="utf-8").read():
            if 0x3000 <= ord(ch) <= 0x9FFF:
                chars.add(ch)
    return "".join(sorted(chars | set(BIG_KANJI)))


def conv(ttf, size, glyphs, name, fallback=None):
    out = os.path.join(OUT, name + ".c")
    # relative paths: lv_font_conv copies its command line into the generated file
    cmd = ["npx", "-y", LV_FONT_CONV, "--font", os.path.relpath(ttf, ROOT)]
    if glyphs.startswith("sym:"):
        cmd += ["--symbols", glyphs[4:]]
    else:
        cmd += ["-r", glyphs]
    cmd += ["--size", str(size), "--bpp", "4", "--format", "lvgl", "--lv-include", "lvgl.h",
            "--lv-font-name", name, "-o", os.path.relpath(out, ROOT)]
    if fallback:
        cmd += ["--lv-fallback", fallback]
    run(cmd)
    return out


def add_letter_spacing(path, sixteenths):
    src = open(path, encoding="utf-8").read()
    n = [0]

    def bump(m):
        v = int(m.group(1))
        if v == 0:                      # glyph id 0 is the reserved empty entry
            return m.group(0)
        n[0] += 1
        return ".adv_w = %d" % (v + sixteenths)

    src = re.sub(r"\.adv_w = (\d+)", bump, src)
    src = src.replace(" * Opts:", " * Then: every adv_w + %d/16 px (letter-spacing 0.5 px) by tools/gen_fonts.py\n * Opts:" % sixteenths, 1)
    open(path, "w", encoding="utf-8").write(src)
    return n[0]


def main():
    for d in (DL, WORK, SRC, OUT):
        os.makedirs(d, exist_ok=True)
    venv_bin = os.path.dirname(sys.executable)

    # --- sources and licences -------------------------------------------------
    for w in ("SemiBold", "Bold"):
        n = "BarlowCondensed-%s.ttf" % w
        shutil.copyfile(fetch(n, GF + "barlowcondensed/" + n), os.path.join(SRC, n))
    shutil.copyfile(fetch("OFL-BarlowCondensed.txt", GF + "barlowcondensed/OFL.txt"),
                    os.path.join(SRC, "OFL-BarlowCondensed.txt"))
    shutil.copyfile(fetch("OFL-NotoSerifJP.txt", GF + "notoserifjp/OFL.txt"),
                    os.path.join(SRC, "OFL-NotoSerifJP.txt"))

    # --- Barlow: freeze tabular figures ---------------------------------------
    tnum = {}
    for key, w in (("600", "SemiBold"), ("700", "Bold")):
        dst = os.path.join(WORK, "BarlowCondensed-%s-tnum.ttf" % w)
        run([os.path.join(venv_bin, "pyftfeatfreeze"), "-f", "tnum",
             os.path.join(SRC, "BarlowCondensed-%s.ttf" % w), dst])
        tnum[key] = dst

    # --- Noto Serif JP: weight 900 instance, subset to the kanji in use -------
    kanji = used_kanji()
    subset = os.path.join(SRC, "NotoSerifJP-Black-subset.ttf")
    listing = os.path.join(SRC, "NotoSerifJP-Black-subset.txt")
    have = open(listing, encoding="utf-8").read().strip() if os.path.exists(listing) else None
    if have != kanji or not os.path.exists(subset):
        var = fetch("NotoSerifJP-wght.ttf", GF + "notoserifjp/NotoSerifJP%5Bwght%5D.ttf")
        black = os.path.join(WORK, "NotoSerifJP-Black.ttf")
        if not os.path.exists(black):
            run([sys.executable, "-m", "fontTools.varLib.instancer", var, "wght=900", "-o", black])
        run([os.path.join(venv_bin, "pyftsubset"), black, "--text=" + kanji,
             "--output-file=" + subset, "--layout-features=", "--no-hinting", "--name-IDs=*"])
        open(listing, "w", encoding="utf-8").write(kanji + "\n")
    print("kanji in use (%d): %s" % (len(kanji), kanji))

    # --- convert --------------------------------------------------------------
    for f in glob.glob(os.path.join(OUT, "font_*.c")):
        os.remove(f)
    names = []
    for s in KANJI_SIZES:
        name = "font_jp_%d" % s
        conv(subset, s, "sym:" + kanji, name)
        names.append(name)
    conv(subset, 190, "sym:" + BIG_KANJI, "font_jp_190")
    names.append("font_jp_190")
    for weight, size, glyphs, fb in BARLOW:
        name = "font_bc%s_%d" % (weight, size)
        path = conv(tnum[weight], size, glyphs, name, "font_jp_%d" % fb if fb else None)
        add_letter_spacing(path, 8)
        names.append(name)

    with open(os.path.join(OUT, "dash_fonts.h"), "w", encoding="utf-8") as h:
        h.write("/* Generated by tools/gen_fonts.py - do not edit. */\n#ifndef DASH_FONTS_H\n#define DASH_FONTS_H\n\n"
                "#include \"lvgl.h\"\n\n")
        for n in names:
            h.write("LV_FONT_DECLARE(%s)\n" % n)
        h.write("\n#endif\n")
    print("wrote %d fonts" % len(names))


if __name__ == "__main__":
    main()
