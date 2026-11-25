#!/usr/bin/env python3
"""Write ui/parity.html: per state, the HTML reference (left) and the LVGL render (right)."""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
V2 = [("BOOT", "1. Start-up self-check"), ("NORMAL", "2. Normal driving"),
      ("COOLANT_CAUTION", "3. Coolant caution, 105 °C"), ("COOLANT_ALARM", "4. Coolant alarm, 110 °C"),
      ("ENGINE_COLD", "5. Engine cold, under 60 °C"), ("LOW_BATTERY", "6. Low battery, engine off"),
      ("CHARGING_FAULT", "7. Charging fault"), ("OVER_VOLTAGE", "8. Over-voltage"),
      ("CHECK_ENGINE", "9. Check engine, stored fault codes"), ("OVER_REV", "10. Over-rev"),
      ("LINK_LOST", "11. Link lost"), ("SENSOR_FAULT", "12. Sensor fault")]
NEW = [("MISFIRE", "Misfire code (alarm band)", "A stored or pending P0300-P0304. Red band; RPM digits off-white."),
       ("COLD_OVER_REV", "Cold engine over-rev (caution band)", "Above 3000 r/min while under 60 °C. Marker at 3000 as on screen 5."),
       ("IAT_HIGH", "Intake air hot (caution band)", "70 °C or more. The lower-right tile shows the intake air temperature; battery voltage moves to its caption."),
       ("TPS_FAULT", "Throttle sensor fault (caution band)", "Throttle reading missing or out of range. Same '---' treatment as screen 12, in the lower-right tile."),
       ("O2_SENSOR_FAULT", "O2 sensor not switching (caution band)", "No rich/lean switch for 90 s on a warm running engine."),
       ("FUEL_TRIM_LEAN", "Fuel trim lean (caution band)", "Short-term + long-term trim at +25 % or more for 10 s."),
       ("FUEL_TRIM_RICH", "Fuel trim rich (caution band)", "Short-term + long-term trim at -25 % or less for 10 s."),
       ("CODES_STORED", "Fault codes stored (info)", "What the driving screen shows once the check-engine page has had its 10 s: header and an orange status line, no sound."),
       ("PENDING_CODES", "Pending fault codes (info)", "Mode 07 codes that are not stored yet. Separate from check engine; no sound."),
       ("LONG_IDLE", "Long idle (info)", "Engine running at a standstill for 10 minutes.")]

DIFFS = [
    ("Font weight", "The mock-up asks for weight 700 on headings and big digits, but its own CSS rule (<code>svg text { font-weight: 600 }</code>) overrides those attributes, so the browser draws everything in SemiBold. LVGL matches what the browser draws (SemiBold everywhere), not what the attributes say."),
    ("Colour", "The panel is 16-bit RGB565. Orange #FF8800 becomes #FF8A00, red #FF2200 becomes #FF2000, green #3CFF6E becomes #39FF6B, off-white #F0EAD6 becomes #F7EBD6. Not visible side by side, but measurable."),
    ("Text position", "The browser places each glyph at a fraction of a pixel; LVGL places whole pixels. Lines start at the same pixel and their ends are within about 1 px on average, up to 4-5 px on the longest lines. Word gaps can be 1 px tighter or wider."),
    ("Text edges", "LVGL fonts are 4-bit (16 levels) with no hinting; Chrome uses 256 levels and thickens stems on macOS. A gamma curve in the font conversion brings the weight within a few percent, but small text (14-18 px) is still slightly lighter and a little less smooth."),
    ("Arcs", "LVGL arcs take whole degrees, so the 105 °C and 110 °C zone boundaries sit up to half a degree off, and arc edges are anti-aliased slightly differently (the 4 px zone arc looks about half a pixel thinner)."),
    ("Speed-frame corner brackets", "In the browser these 3 px lines fall on half pixels and come out as 2 solid pixels with a half-bright pixel each side. LVGL draws 3 solid pixels."),
    ("Hexagons", "Corner tips are about half a pixel blunter than the browser's mitred corners; diagonal edges are anti-aliased differently."),
    ("Hazard stripes", "Drawn as 20 px wide diagonal lines; the browser's stripes are 19.8 px. Edge anti-aliasing differs."),
    ("Dashed frame", "The dash pattern runs round the corners as in the browser, but in whole pixels, so individual dashes can sit 1 px off."),
    ("Blinking", "Both columns are stills with every blinking part shown. On the device and in the simulator they blink (1 s, and 0.5 s for the fast ones)."),
    ("Screen 2 values", "The mock-up's screen 2 is animated; the reference is its first frame (62 km/h, 2200 r/min, 91 °C, 14.1 V)."),
]

CSS = """
html { background: #1a1a1a; } body { margin: 0; padding: 24px; color: #cfcfcf; font: 14px/1.45 -apple-system, "Helvetica Neue", Arial, sans-serif; }
h1 { font-size: 20px; color: #fff; margin: 0 0 6px; } h2 { font-size: 15px; color: #fff; margin: 34px 0 8px; }
h2 span { color: #9a9a9a; font-weight: 400; } p { max-width: 1000px; margin: 0 0 10px; color: #b0b0b0; }
.pair { display: flex; gap: 16px; flex-wrap: wrap; } figure { margin: 0; } figcaption { color: #9a9a9a; font-size: 12px; margin-bottom: 4px; }
img { display: block; width: 800px; height: 480px; outline: 1px solid #555; background: #000; image-rendering: pixelated; }
table { border-collapse: collapse; max-width: 1000px; font-size: 13px; } td, th { border: 1px solid #555; padding: 4px 8px; text-align: left; vertical-align: top; } th { color: #fff; }
code { color: #ddd; }
"""


def main():
    h = ["<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>Estima dash - HTML design vs LVGL render</title>",
         "<style>" + CSS + "</style></head><body>",
         "<h1>Estima dash: HTML design (left) and LVGL render (right)</h1>",
         "<p>Left: each 800&times;480 frame of <code>ui-mockup-v2.html</code>, captured with headless Chrome. "
         "Right: the same state drawn by the real LVGL v9 code into a 16-bit RGB565 framebuffer and saved as a PNG "
         "(<code>./run-sim.sh --export</code>). Both are shown at actual pixel size. States added after v2 have no HTML "
         "design, so they show the LVGL render only.</p>",
         "<h2>Known differences</h2><table><tr><th>What</th><th>Difference and why</th></tr>"]
    for a, b in DIFFS:
        h.append("<tr><td>%s</td><td>%s</td></tr>" % (a, b))
    h.append("</table>")
    for name, title in V2:
        h.append("<h2>%s <span>&mdash; %s</span></h2><div class=\"pair\">" % (title, name))
        h.append("<figure><figcaption>HTML design</figcaption><img src=\"ref-screens/%s.png\" alt=\"HTML %s\"></figure>" % (name, name))
        h.append("<figure><figcaption>LVGL render</figcaption><img src=\"lvgl-screens/%s.png\" alt=\"LVGL %s\"></figure></div>" % (name, name))
    h.append("<h2>States added after v2 <span>&mdash; LVGL only, designed in v2's visual language</span></h2>")
    for name, title, note in NEW:
        h.append("<h2>%s <span>&mdash; %s</span></h2><p>%s</p>" % (title, name, note))
        h.append("<figure><figcaption>LVGL render</figcaption><img src=\"lvgl-screens/%s.png\" alt=\"LVGL %s\"></figure>" % (name, name))
    h.append("</body></html>\n")
    out = os.path.join(ROOT, "ui", "parity.html")
    open(out, "w", encoding="utf-8").write("\n".join(h))
    print("wrote", os.path.relpath(out, ROOT))


if __name__ == "__main__":
    main()
