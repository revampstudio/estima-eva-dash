#!/usr/bin/env python3
"""Regenerate the LVGL C fonts in firmware/fonts/ from the OFL source fonts.

Pipeline (all established tools, nothing drawn by hand):
  1. Barlow Condensed SemiBold (static TTF from google/fonts, SIL OFL). Only weight 600:
     the mock-up's CSS rule `svg text { font-weight: 600 }` overrides its font-weight="700"
     attributes, so the browser draws every Latin glyph of the design in SemiBold.
     The design uses `font-variant-numeric: tabular-nums`; lv_font_conv cannot apply
     OpenType features, so the `tnum` feature is frozen in with pyftfeatfreeze
     (opentype-feature-freezer).
  2. Noto Serif JP (variable font from google/fonts, SIL OFL): the wght=900 instance
     is cut with fontTools.varLib.instancer, then subset with pyftsubset to ONLY the
     kanji that appear in firmware/ui/*.c.  The subset TTF is kept in the repo so the
     13 MB download is only needed when the kanji set changes.
  3. lv_font_conv (LVGL's official converter, via npx) writes one .c per size, 4 bpp.

Two hand-rolled steps, flagged (both are small edits of the generated tables, see
add_letter_spacing() and boost_edges() below):
  * the design uses `letter-spacing: 0.5px` on all Latin text and LVGL's letter_space style
    is whole pixels only, so the half pixel is baked into the Barlow advance widths;
  * the 4-bit coverage values go through a gamma curve so text has the weight Chrome gives it.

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
GAMMA = float(os.environ.get("DASH_FONT_GAMMA", "0.45"))     # see boost_edges()

ASCII = "0x20-0x7E,0xA0,0xB0,0xD7"     # printable ASCII + no-break space + degree + multiplication sign
UPPER = "0x20-0x5F,0xB0"               # space .. underscore (digits, capitals, punctuation) + degree
DTC = "0123456789ABCDEFPU-"            # fault-code characters
BIG_KANJI = "非常事態"                   # the 190 px alarm glyphs

# name, weight, size, glyphs (range string or literal symbols), kanji fallback size
BARLOW = [
    ("600", 14, ASCII, None), ("600", 16, ASCII, None), ("600", 18, ASCII, 15),
    ("600", 20, ASCII, 16), ("600", 22, ASCII, 18), ("600", 24, ASCII, 20),
    ("600", 26, ASCII, 20), ("600", 28, ASCII, 22), ("600", 30, UPPER, None),
    ("600", 36, UPPER, None), ("600", 44, UPPER, None), ("600", 64, UPPER, None),
    ("600", 72, "sym:0123456789-+. ", None), ("600", 92, "sym:0123456789-", None),
    ("600", 130, "sym:0123456789!", None), ("600", 156, "sym:0123456789-", None),
    ("600", 160, "sym:" + DTC, None), ("600", 168, "sym:0123456789-", None),
    ("600", 176, "sym:0123456789.-", None),
    ("600", 190, "sym:LINKOST ", None),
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
    cmd += ["--size", str(size), "--bpp", "4", "--no-compress", "--format", "lvgl", "--lv-include", "lvgl.h",
            "--lv-font-name", name, "-o", os.path.relpath(out, ROOT)]
    if fallback:
        cmd += ["--lv-fallback", fallback]
    run(cmd)
    return out


def edge_lut(gamma):
    return [round(15 * (v / 15.0) ** gamma) for v in range(16)]


def boost_edges(path, gamma):
    """Second hand-rolled step, flagged: map every 4-bit coverage value through a gamma curve.

    Chrome on macOS thickens glyph edges (font smoothing); LVGL blends raw FreeType coverage,
    which measures 10-25 % lighter at the small sizes. A gamma below 1 lifts the partly covered
    edge pixels and leaves full and empty pixels alone, so large digits barely change and
    small captions gain the weight they have in the mock-up. GAMMA = 1.0 switches this off.
    """
    if gamma == 1.0:
        return
    lut = edge_lut(gamma)
    src = open(path, encoding="utf-8").read()
    a = src.index("glyph_bitmap[] = {")
    b = src.index("};", a)
    body = re.sub(r"0x([0-9a-fA-F])([0-9a-fA-F])",
                  lambda m: "0x%x%x" % (lut[int(m.group(1), 16)], lut[int(m.group(2), 16)]), src[a:b])
    src = src[:a] + body + src[b:]
    src = src.replace(" * Opts:", " * Then: 4-bit coverage through gamma %.2f by tools/gen_fonts.py\n * Opts:" % gamma, 1)
    open(path, "w", encoding="utf-8").write(src)


def char_weights():
    """How often each character occurs in the UI's own strings (digits get a floor weight)."""
    w = {}
    for f in glob.glob(os.path.join(ROOT, "firmware", "ui", "*.c")):
        for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', open(f, encoding="utf-8").read()):
            for ch in lit:
                w[ch] = w.get(ch, 0) + 1
    # Balance the letters among themselves. Digits (one shared tabular advance) and the space
    # cannot be balanced against anything without making all-letter headings drift, so they
    # just round to nearest.
    for ch in "0123456789 \u00a0":
        w[ch] = 0
    return w


def add_letter_spacing(path, sixteenths, weights):
    """Bake the mock-up's letter-spacing into the advance widths, in whole pixels.

    Hand-rolled step, flagged. The browser places glyphs at fractional positions; LVGL rounds
    every advance to a whole pixel, and simply rounding (advance + 0.5 px) to nearest makes
    lines drift: a space is 4.5 px at 20 px size and would always round up. So the advances
    are rounded here instead, and the round-up / round-down choice of the glyphs that sit
    nearest to a half pixel is made so that the errors cancel over the text the UI actually
    shows (weighted by how often each character occurs). Glyphs with the same exact advance,
    e.g. the tabular digits, always get the same choice.
    """
    src = open(path, encoding="utf-8").read()
    codes = [int(c, 16) for c in re.findall(r"/\* U\+([0-9A-F]{4}) ", src[:src.index("glyph_dsc[]")])]
    advs = [int(v) for v in re.findall(r"\.adv_w = (\d+)", src)][1:]
    assert len(codes) == len(advs), (path, len(codes), len(advs))
    exact = [(a + sixteenths) / 16.0 for a in advs]
    groups = {}                                   # exact advance -> glyph indexes
    for i, e in enumerate(exact):
        groups.setdefault(e, []).append(i)
    choice = {e: round(e) for e in groups}
    wt = {e: sum(weights.get(chr(codes[i]), 0.2) for i in idx) for e, idx in groups.items()}
    wt = {e: (0 if any(chr(codes[i]) in '0123456789 \u00a0' for i in groups[e]) else v) for e, v in wt.items()}

    def bias():
        return sum(wt[e] * (choice[e] - e) for e in groups)

    for _ in range(len(groups)):
        b = bias()
        best, best_abs = None, abs(b)
        for e in groups:                          # try the other rounding of one group
            alt = (int(e) + 1) if choice[e] == int(e) else int(e)
            if alt < 1 or abs(alt - e) > 0.75:
                continue
            nb = abs(b + wt[e] * (alt - choice[e]))
            if nb < best_abs - 1e-9:
                best, best_abs, best_alt = e, nb, alt
        if best is None:
            break
        choice[best] = best_alt
    final = [choice[e] for e in exact]
    # The no-break space takes the opposite rounding to the ordinary space when the true width is
    # near a half pixel (4.5 px at 20 px size). The UI mixes the two in its five-space gaps
    # (screens.h GAP5) so that the gap comes out at the mock-up's width.
    if 0x20 in codes and 0xA0 in codes:
        e = exact[codes.index(0x20)]
        if abs(e - round(e)) >= 0.25:
            final[codes.index(0xA0)] = (int(e) + 1) if final[codes.index(0x20)] == int(e) else int(e)
    out = iter([0] + [16 * v for v in final])
    src = re.sub(r"\.adv_w = (\d+)", lambda m: ".adv_w = %d" % next(out), src)
    src = src.replace(" * Opts:", " * Then: advances + %d/16 px letter-spacing, rounded to whole pixels with balanced "
                      "error, by tools/gen_fonts.py\n * Opts:" % sixteenths, 1)
    open(path, "w", encoding="utf-8").write(src)


def main():
    for d in (DL, WORK, SRC, OUT):
        os.makedirs(d, exist_ok=True)
    venv_bin = os.path.dirname(sys.executable)

    # --- sources and licences -------------------------------------------------
    for w in ("SemiBold",):
        n = "BarlowCondensed-%s.ttf" % w
        shutil.copyfile(fetch(n, GF + "barlowcondensed/" + n), os.path.join(SRC, n))
    shutil.copyfile(fetch("OFL-BarlowCondensed.txt", GF + "barlowcondensed/OFL.txt"),
                    os.path.join(SRC, "OFL-BarlowCondensed.txt"))
    shutil.copyfile(fetch("OFL-NotoSerifJP.txt", GF + "notoserifjp/OFL.txt"),
                    os.path.join(SRC, "OFL-NotoSerifJP.txt"))

    # --- Barlow: freeze tabular figures ---------------------------------------
    tnum = {}
    for key, w in (("600", "SemiBold"),):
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
    weights = char_weights()
    for s in KANJI_SIZES:
        name = "font_jp_%d" % s
        boost_edges(conv(subset, s, "sym:" + kanji, name), GAMMA)
        names.append(name)
    boost_edges(conv(subset, 190, "sym:" + BIG_KANJI, "font_jp_190"), GAMMA)
    names.append("font_jp_190")
    for weight, size, glyphs, fb in BARLOW:
        name = "font_bc%s_%d" % (weight, size)
        path = conv(tnum[weight], size, glyphs, name, "font_jp_%d" % fb if fb else None)
        add_letter_spacing(path, 8, weights)
        boost_edges(path, GAMMA)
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
