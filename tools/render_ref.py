#!/usr/bin/env python3
"""Render each 800x480 frame of ui/ui-mockup-v2.html with headless Chrome into ui/ref-screens/.

The mock-up itself is not modified. A temporary copy in build/ref/ differs only in:
  * fonts come from the same local OFL files the LVGL fonts are converted from
    (instead of the Google Fonts web link), so both sides use identical outlines;
  * blinking is frozen with every blinking part visible, and the animated screen 2 is
    frozen at its first frame, so the stills are repeatable;
  * the page is cropped to the one frame named in the URL hash.
"""
import os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
SRC = os.path.join(ROOT, "ui", "ui-mockup-v2.html")
WORK = os.path.join(ROOT, "build", "ref")
OUT = os.path.join(ROOT, "ui", "ref-screens")

# v2 frame id -> state name used for the LVGL screenshots
FRAMES = [("s1", "BOOT"), ("s2", "NORMAL"), ("s3", "COOLANT_CAUTION"), ("s4", "COOLANT_ALARM"),
          ("s5", "ENGINE_COLD"), ("s6", "LOW_BATTERY"), ("s7", "CHARGING_FAULT"), ("s8", "OVER_VOLTAGE"),
          ("s9", "CHECK_ENGINE"), ("s10", "OVER_REV"), ("s11", "LINK_LOST"), ("s12", "SENSOR_FAULT")]

FONTS = """<style>
@font-face { font-family: "Barlow Condensed"; font-weight: 600; src: url("%(src)s/BarlowCondensed-SemiBold.ttf"); }
@font-face { font-family: "Barlow Condensed"; font-weight: 700; src: url("%(src)s/BarlowCondensed-Bold.ttf"); }
@font-face { font-family: "Noto Serif JP"; font-weight: 900; src: url("%(work)s/NotoSerifJP-Black.ttf"); }
.blink, .blink-fast { animation: none !important; }
</style>
<script>window.setInterval = function () {};</script>
"""

CROP = """<script>
(function () {
  var id = location.hash.slice(1); if (!id) return;
  var f = document.getElementById(id).parentNode;
  Array.prototype.forEach.call(document.body.children, function (c) { if (c !== f) c.style.display = 'none'; });
  document.body.style.cssText = 'margin:0;padding:0;min-width:0;background:#000';
  document.documentElement.style.overflow = 'hidden';
  f.style.outline = 'none';
})();
</script>
"""


def main():
    os.makedirs(WORK, exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    html = open(SRC, encoding="utf-8").read()
    link = [l for l in html.splitlines() if "fonts.googleapis.com/css2" in l]
    assert len(link) == 1, "font link not found"
    html = html.replace(link[0], FONTS % {
        "src": "file://" + os.path.join(ROOT, "firmware", "fonts", "src"),
        "work": "file://" + os.path.join(ROOT, "build", "fonts")})
    html = html.replace("</body>", CROP + "</body>")
    page = os.path.join(WORK, "v2-ref.html")
    open(page, "w", encoding="utf-8").write(html)
    for fid, name in FRAMES:
        out = os.path.join(OUT, name + ".png")
        subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--hide-scrollbars",
                        "--force-device-scale-factor=1", "--window-size=800,480",
                        "--virtual-time-budget=4000", "--allow-file-access-from-files",
                        "--screenshot=" + out, "file://" + page + "#" + fid],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        print("wrote", os.path.relpath(out, ROOT))


if __name__ == "__main__":
    main()
