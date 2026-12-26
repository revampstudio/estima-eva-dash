# estima-eva-dash

Evangelion / NERV-inspired ESP32-S3 OBD-II engine dashboard built for a 2002 Toyota Estima (ACR30W, 2AZ-FE), with a desktop SDL2 simulator, single-file browser WebAssembly simulator (`ui/simulator-web.html`), audio warnings, and an on-board flash trip logger.

Runs on a **GUITION ESP32-8048S050** (5" 800×480 RGB IPS panel, ESP32-S3, 8 MB PSRAM, 16 MB flash) connected to a **Wi-Fi ELM327 v1.5** OBD-II adapter. Tested and running live on hardware in both landscape and portrait builds (`board/dist/`). To flash it: [FLASHING.md](FLASHING.md).

## Adapting this for your car and OBD-II reader

Everything car-specific and reader-specific is isolated in a few small files so you can adapt this dashboard to another vehicle or OBD-II adapter without touching the UI or warning engine:

### 1. Pick your vehicle protocol (`firmware/logic/elm327.c` — `init_step()`)

| Vehicle type | What to set in `init_step()` (`firmware/logic/elm327.c`) |
|---|---|
| **Modern OBD-II / CAN (most 2008+ cars)** | Replace the Toyota `ATIB`/`ATIIA`/`ATSH`/`ATSP A4`/`ATSW00` steps with **`ATSP 0`** (auto-detect) or **`ATSP 6`** (ISO 15765-4 11-bit 500 kbps CAN), then `0100` |
| **Older European / Asian non-CAN (1996–2007 ISO 9141-2 / KWP2000)** | Use **`ATSP 0`** (auto-detect), **`ATSP 3`** (ISO 9141-2), or **`ATSP 5`** (KWP2000 fast init), then `0100` |
| **Pre-2008 JDM Toyota K-line (M-OBD / ISO 14230 5-baud)** | Works out of the box (`ATIB 96`, `ATIIA 13`, `ATSH 8113F1`, `ATSP A4`, `ATSW00`, with two fallback headers in `s_profile_ib[]` / `s_profile_sh[]`) |
| **Older US GM / Ford / Chrysler (1996–2007 J1850)** | Use **`ATSP 0`** (auto-detect), **`ATSP 1`** (SAE J1850 PWM), or **`ATSP 2`** (SAE J1850 VPW), then `0100` |

### 2. Match your OBD-II reader (`board/main/board_config.h` & `board/main/car_link.c`)

| Reader type | What to change |
|---|---|
| **Wi-Fi ELM327 v1.5 (default)** | Edit `ELM_WIFI_SSID` (`"WIFI_OBDII"`), `ELM_WIFI_PASSWORD` (`""`), `ELM_IP` (`"192.168.0.10"`), and `ELM_PORT` (`35000`) in `board/main/board_config.h`. Set `ELM_STATIC_IP` (e.g. `"192.168.0.11"`) if your dongle has no DHCP server. |
| **Bluetooth / BLE ELM327** | Replace the Wi-Fi TCP socket in `board/main/car_link.c` with an ESP-IDF BLE GATT client (Nordic UART / `FFF0` service) feeding the same `elm_rx()` / `elm_tick()` parser. |
| **Wired UART / USB serial ELM327** | Replace the TCP read/write in `board/main/car_link.c` with `uart_read_bytes()` / `uart_write_bytes()` on a spare UART — `firmware/logic/elm327.c` stays unchanged. |
| **Direct CAN transceiver (ESP32 TWAI / SN65HVD230)** | Bypass `elm327.c` entirely in `board/main/car_link.c`: decode standard OBD-II Mode 01 CAN frames (request `0x7DF`, replies `0x7E8`) or native vehicle CAN frames and populate `car_data_t` via `car_link_snapshot()`. |

All screens, warning rules, sounds, and trip logging read only from the plain C `car_data_t` struct (`firmware/logic/car_data.h`), so swapping the transport requires zero UI changes.

### 3. Polled PIDs, engine thresholds & board options

- **Polled PIDs (`firmware/logic/elm327.c`):** Standard Mode 01 PIDs live in `s_pid_q[]`, `s_slot[]` (high-rate loop: RPM, speed, throttle, coolant, battery), `s_rest[]` (slow loop: intake air, fuel trims, O2, MIL status, Mode `03`/`07` fault codes), and `elm_decode_pid()`. Any PID your ECU does not advertise in `0100` is skipped automatically.
- **Engine thresholds & warnings (`firmware/logic/warn_config.h`):** Every limit is in one header: coolant caution/alarm (`WARN_COOLANT_*`), redline (`WARN_OVERREV_ON_RPM`), high-rev shift chime (`WARN_HIGH_REV_ON_RPM`), alternator charging voltage (`WARN_CHARGE_ON_V` / `WARN_CHARGE_HOLD_MS`), and misfire cylinder range (`WARN_MISFIRE_DTC_FIRST..LAST` — change `0x0304` to `0x0306` for a 6-cylinder or `0x0308` for a V8).
- **Demo / desk mode (`board/main/board_config.h`):** Set `DASH_MODE` (`DASH_MODE_AUTO`, `DASH_MODE_CAR`, or `DASH_MODE_DEMO`) and `DEMO_WITHOUT_ADAPTER` (`0` = stay dark until the adapter appears, `1` = run the demo drive on a desk).
- **Orientation, volume & sounds:** Build landscape (`./board/build.sh`) or portrait (`./board/build.sh portrait`, rotation `90` or `270` via `DASH_PORTRAIT_ROTATION` in `board/main/board_config.h`). Adjust master volume via `SOUND_MASTER_GAIN_PCT` in `firmware/logic/sound.h`, or swap any `sounds/*.wav` clip (16-bit mono 22 050 Hz WAV).

## Try it

```
git submodule update --init --depth 1      # LVGL v9.6.0, pinned
./run-sim.sh                               # builds and opens the 800x480 simulator
./run-sim.sh 7                             # the same, starting the demo drive
./run-sim.sh --export                      # rewrites ui/lvgl-screens/*.png, no window
./run-sim.sh --record demo                 # records the demo drive to ui/demo-drive.mp4, no window (needs ffmpeg)
./build-web.sh                             # rebuilds ui/simulator-web.html (needs Emscripten)
./run-tests.sh                             # unit tests: the warning state machine, and the ELM327 parser and link sequence
./board/build.sh                           # builds the board firmware (needs ESP-IDF, see FLASHING.md)
./board/flash.sh                           # flashes board/dist/*.bin over USB and shows the board's log
```

Needs cmake, a C compiler and SDL2 (`brew install cmake sdl2 pkg-config`; Homebrew's `sdl2-compat` also works). The tests need only cmake and the compiler.

To look through every screen without building anything, open `ui/parity.html`: the HTML design on the left, the LVGL render on the right, for every state.

### In a browser: `ui/simulator-web.html`

Open the file. That is all: it is one self-contained HTML file (the simulator compiled to WebAssembly, the fonts and the page script are all inside it), it works straight from disk with no server, and it loads nothing from the network. Copy it to a phone or another computer and open it there.

- The canvas is the real 800x480 LVGL screen at one canvas pixel per CSS pixel (1x), with 2x and fit-to-width buttons. It is the same C code as the Mac simulator and the device: `sim/main_sdl.c` and everything under `firmware/`, compiled by Emscripten with its SDL2 port.
- Under the canvas: the current state, its level and the rule that put it there; Prev / Next and a list of all 22 states; the scenarios, with the demo drive first; manual mode with + / - for every raw value; and the sound slots.
- Every button sends the same key the keyboard would, into the same key handler. The keys in the table below work too.
- URL parameters: `?state=COOLANT_ALARM` starts on that state, `?scenario=7` starts a scenario, `?still=1` shows every blinking part and stops the animations (for screenshots), `?scale=1`, `2` or `fit`.

To rebuild it: `brew install emscripten`, then `./build-web.sh`. The page shell is `sim/web/shell.html`. `tools/check_web.py` opens the built file in headless Chrome for every state and compares the canvas with `ui/lvgl-screens/`: as RGB565, the panel's format, all 22 are identical pixel for pixel. The 8-bit values differ by at most 1, because the browser's graphics card widens 5 and 6 bits to 8 by rounding and the PNG exporter does it by repeating bits.

### Demo drive and the video

Scenario 7 is one 79 s drive through the main screens: self-check, cold engine, normal driving (with one hard acceleration through 4000 r/min at 27 s, for the high-revs cue), coolant caution, coolant alarm, recovery, a short battery dip (shown only as "CHARGE LOW" under the battery value: the charging fault needs 60 s), link lost, reconnect. The data is fed the way a WiFi ELM327 on K-line would feed it: one reply every 125 ms, so RPM arrives 3 times a second, speed twice, coolant and battery once, each in the steps the ECU reports (whole km/h, whole degrees, 0.1 V) with a little noise. The car behind it is made up (`sim/sim_data.c`), and it warms up in 15 s where a real engine takes minutes.

`ui/demo-drive.mp4` is that drive recorded from the LVGL framebuffer, not from a screen: `./run-sim.sh --record demo` steps the clock 1/30 s per frame, so the video is 30 frames a second and the same on every run. Its sound track is not edited in: the recorder runs the same `sound_update()` as the simulator on that clock and mixes the clips in `sounds/` with the simulator's own mixer, 735 samples per frame, so each sound starts on the frame its screen appears. It prints the timeline of screens and sounds as it goes.

What moves, and how (all times in `firmware/ui/anim_config.h`; the code is in the portable UI layer, so the device gets it too):

- Gauges glide from one reading to the next (LVGL `lv_anim`, ease-out, 260 ms; the coolant arc 450 ms). Numerals show the true reading and change only when a new one arrives. Digits are fixed-width, so a changing number does not shift.
- The caution / alarm band wipes in over the header from the left and wipes out the same way (220 / 180 ms).
- A change of layout (self-check to driving, driving to a full-screen alert and back) opens the new screen from the centre line outward, edged with a line in its colour (280 ms, 200 ms for the alarm).
- The self-check screen builds up row by row, then ticks its checks off from real data. After it the gauges rise from zero.
- A segment of a bar lights or goes out only when the value is clearly past its boundary (`UI_SEG_HYSTERESIS`, a quarter of a segment), so reading noise cannot make one segment flicker.
- Blinking is on / off only: 1 Hz, and 2 Hz for the EMERGENCY heading and the over-rev segments. A new screen always arrives lit.
- No fades or transparency: the panel is RGB565 and large translucent areas would band and cost a full-screen blend.

Frame rate: the recorded video is 30 frames a second. On the 5-inch 800x480 ESP32-S3 panel, partial gauge glides redraw only 6 to 12 % of the screen and hold smooth frame rates, while full-screen layout transitions redraw the whole PSRAM framebuffer. If you adapt this to a slower board, simplify in this order: the layout opening (set `UI_ANIM_SCREEN_MS` to 0 for a plain cut), then the coolant arc glide (arcs are the dearest thing to draw), then the band wipe. The RPM strip and bar glides are cheap and should stay.

### Simulator keys

| Key | What it does |
|---|---|
| Left / Right | Previous / next state (gallery: every state, held at its reference picture, blinking live) |
| 1 | Scenario: cold start |
| 2 | Scenario: normal drive |
| 3 | Scenario: overheat climb and recovery |
| 4 | Scenario: alternator failure |
| 5 | Scenario: link loss and reconnect |
| 6 | Scenario: several faults at once |
| 7 | Demo drive (see above) |
| 0 | Manual mode with healthy values |
| Q / A | RPM up / down 100 |
| W / S | Speed up / down 5 km/h |
| E / D | Coolant up / down 1 °C |
| R / F | Battery up / down 0.1 V |
| T / G | Intake air up / down 5 °C |
| Y / U | Fuel trim up (lean) / down (rich) 2 % |
| I | Engine off / on |
| L | OBD link on / off |
| X | Coolant sensor on / off |
| Z | Throttle sensor on / off |
| O | O2 sensor stuck / switching |
| C | Stored fault codes: none, one, two |
| V | Show the fault-code page again |
| P | Pending fault code on / off |
| M | Misfire code on / off |
| Space | Pause |
| + / - | Time x1, x4, x16 |
| B | Reboot (power cycle) |
| H | Key list on screen |
| Esc | Quit |

Hold Shift with a value key for ten times the step. Any value key switches to manual mode and keeps the current values. Scenarios loop. The terminal prints which sound slot fires and when; a slot with a file in `sounds/` is also played (see Sounds below).

## Layout

- `firmware/logic/` the warning state machine, the `car_data_t` struct it reads, the list of sound slots, and `elm327.c`: the ELM327 reply parser and the K-line init and polling sequence. Plain C, no LVGL, no ESP-IDF.
- `firmware/ui/` the screens, in portable LVGL v9 C. No SDL or platform calls.
- `firmware/fonts/` LVGL fonts made by `tools/gen_fonts.py`; source fonts and their licences in `firmware/fonts/src/`.
- `sim/` the platform layer for the Mac and the browser (LVGL's SDL driver; `sim/web/shell.html` is the page around the canvas), the headless PNG exporter and video recorder, made-up car data, and the simulator's `lv_conf.h`.
- `board/` the firmware for the GUITION ESP32-8048S050 (ESP-IDF project): panel, speaker, BOOT button, WiFi link to the adapter, demo mode. It compiles `firmware/` and `sim/sim_data.c` unchanged. `board/dist/` holds the built image. See [FLASHING.md](FLASHING.md).
- `tests/` unit tests of the state machine (`test_warn.c`) and of the ELM327 code against a made-up adapter (`test_elm.c`).
- `tools/` font conversion, HTML reference capture, comparison helpers. The Python ones need `python3 -m venv build/venv && build/venv/bin/pip install pillow fonttools opentype-feature-freezer`; font conversion also needs Node (npx).
- `ui/` the HTML mock-ups (design reference), `ref-screens/` (the mock-up captured with headless Chrome), `lvgl-screens/` (the LVGL renders), `parity.html`, `simulator-web.html` (the browser simulator, built) and `demo-drive.mp4`.
- `third_party/lvgl` LVGL, a git submodule pinned at v9.6.0.
- `docs/` research notes.
- `sounds/` the nine slot clips, generic tones made by `tools/gen_tones.py`; `sounds/README.md` lists them. Nothing copyrighted is kept in this repo.

The firmware entry points are few: `dash_ui_init()` once at start, then `warn_update()`, `sound_update()` and `dash_ui_update()` every tick. The simulator fills `car_data_t` from made-up data; on the board `board/main/car_link.c` and `firmware/logic/elm327.c` fill the same struct from the adapter, or the board runs the simulator's scenarios (demo mode).

## Warning rules

Each new caution opens with 3.5 seconds of the full red alarm layout before the usual display listed below. Clearing ends it immediately. Higher-priority conditions take precedence and pause hidden introductions. Reopening saved codes manually skips the flash. Sound and severity stay unchanged. Info notices skip the intro.

Every number below lives in one file, `firmware/logic/warn_config.h`. Change it there and mirror it here (`build/sim/dash_rules` prints the priority, level, hold and sound columns from the header).

| Priority | State | Starts when | Clears when | Hold | Level | How it shows | Sound |
|---|---|---|---|---|---|---|---|
| layer | Link lost | No reply from the adapter for 3 s | First reply | none | Caution | Orange band, values dashed (v2 screen 11) | Once |
| 1 | Coolant alarm | Coolant 110 °C or more | Below 107 °C | 2 s | Alarm | Full screen, red (v2 screen 4) | Repeats |
| 2 | Over-voltage | Battery above 15.0 V | 14.8 V or less | 2 s | Alarm | Full screen, red | Once |
| 3 | Over-rev | Above 6000 r/min | Below 5800 r/min | none | Alarm | Full screen, red | Repeats |
| 4 | Misfire code | Stored or pending P0300 to P0304 | Code gone | none | Alarm | Full screen, red | Once |
| 5 | Coolant caution | Coolant 105 °C or more | Below 102 °C | 2 s | Caution | Orange band (v2 screen 3) | Once |
| 6 | Charging fault | Above 500 r/min and battery under 12.6 V (`WARN_CHARGE_ON_V`) | 12.6 V or more, or engine stopped | 60 s in a row (`WARN_CHARGE_HOLD_MS`) | Caution | Orange band (v2 screen 7), stays while it holds | Once per drive, no confirm when it clears |
| 7 | Low battery, engine off | Under 50 r/min and battery under 11.8 V | 12.0 V or more, or engine started | 2 s | Caution | Full screen, orange (v2 screen 6) | Once |
| 8 | Cold engine over-rev | Coolant under 60 °C and above 3000 r/min | Below 2800 r/min, or coolant 62 °C | 1 s | Caution | Orange band, marker at 3000 (new) | Once |
| 9 | Throttle sensor fault | Throttle reading missing, under 1 % or over 99 % | Valid reading | 2 s | Caution | Orange band, "---" in lower-right tile (new) | Once |
| 10 | O2 sensor not switching | Warm running engine, O2 voltage stays on one side of 0.45 V | First switch | 90 s | Caution | Orange band, value in lower-right tile (new) | Once |
| 11 | Fuel trim lean | Short + long term trim +25 % or more, warm running engine | Below +20 % | 10 s | Caution | Orange band, value in lower-right tile (new) | Once |
| 12 | Fuel trim rich | Short + long term trim -25 % or less, warm running engine | Above -20 % | 10 s | Caution | Orange band, value in lower-right tile (new) | Once |
| 13 | Check engine | A stored fault code not seen before (also codes found at start-up, and on request) | After one turn through the codes at 4 s each, 10 s at least, counted only while the page is on screen; or no stored codes | none | Caution | Full screen, orange, one code every 4 s (v2 screen 9) | Once when the page appears, and for each new code |
| 14 | Sensor fault | Coolant, RPM, speed or battery value missing or implausible for 2 s | Value back | none | Caution | Orange band, "---" in that tile (v2 screen 12) | No |
| 15 | Fault codes stored | One or more stored fault codes | No stored codes | none | Info | Header and status text in orange: the reminder left when the check-engine page has had its time (new) | No |
| 16 | Pending fault codes | A pending code that is not also stored | No such code | none | Info | Header and status text with the code (new) | No |
| 17 | Engine cold | Above 500 r/min and coolant under 60 °C | 62 °C or more, or engine stopped | none | Info | Header and status text, marker at 3000 (v2 screen 5) | No |
| 18 | Long idle | Above 500 r/min and under 1 km/h | 3 km/h or more, or engine stopped | 10 min | Info | Header and status text (new) | No |
| cue | High revs | Revs rise through 4000 r/min | Ready again once the revs have been below 3700 r/min | none | none | No screen, no level: the r/min numeral goes off-white for 0.4 s | Once per rise |

With the start-up self-check and normal driving that makes 21 states. High revs is not one of them: it is a sound cue and never owns the screen (see below). Intake air temperature is not a warning (until 13 Dec 2026 it was a caution at 70 °C held 5 s); it is still read and kept in the trip log. Also in the header: the self-check times (boot screen for at least 3 s, gives up after 20 s), the plausibility window of every value, and "warm" for the fuel trim and O2 checks (coolant 70 °C).

The Sound column means: "Once" plays when the state takes the screen, "Repeats" plays for as long as it owns the screen. The full rule is under Sounds below.

Check engine does not keep the screen. The full-screen page comes up when a stored code is first seen (including codes already there at start-up), turns through the codes at 4 s each for at least 10 s, and then gives the screen back; the driving screen keeps "CHECK ENGINE // n CODES" in its header and an orange status line for as long as a code is stored. Time spent underneath a more urgent screen does not count, so the page is never used up unseen. `warn_show_codes()` brings the page back on request: key V in the simulator, the "Show fault-code page" button on the web page. On the board a short press of the BOOT button calls it (a long press steps through the demo scenarios in demo mode); it does nothing if no code is stored.

High revs (added 7 Dec 2026): a short sound each time the revs rise through 4000 r/min (`WARN_HIGH_REV_ON_RPM`), and not again until they have dropped below 3700 (`WARN_HIGH_REV_REARM_RPM`), so a needle hovering at 4000 cannot make it chatter. It changes nothing on screen except the r/min numeral, which goes off-white for 0.4 s. It stays silent while over-rev or cold engine over-rev is on (or cold over-rev is inside its 1 s hold), during the self-check, with the link lost or the r/min reading missing, and while the alarm is repeating or another warning tone is playing; a cue that cannot play at once is dropped, not played late. A reading that is already above 4000 when judging starts again (after the self-check or a lost link) is not a rise. 4000 was chosen by ear, not from the engine's data: for reference only and not verified for this car, the 2AZ-FE's peak torque is at about 4000 r/min and its red line at about 6500.

How the rules combine:

- The lowest priority number owns the screen: alarm, then caution, then info. Every other active state stays remembered and takes over when the one above it clears.
- Link lost is a layer over everything. While the adapter is silent nothing else is judged, started or cleared, and no alarm sounds on stale values. States that were active are kept and are judged again on the first fresh reply. This follows v2's note ("while the link is lost the other states cannot be judged"); v2's table had link lost at priority 4, below the three alarms.
- Sensor fault is a layer too: a missing value shows "---" in its tile at once, whichever state owns the screen. A drop-out shorter than 2 s freezes the rules that use the value; after 2 s those rules clear and sensor fault is raised.
- A value the ECU never offers (not in its supported list) is never a fault; the rules that need it simply do not fire.
- Nothing is judged during the start-up self-check.

Not verified on the car: every 2AZ-FE threshold, and whether this ECU answers the intake air, throttle, fuel trim and O2 requests at all.

## Fault-code meanings

The check-engine screen names each stored code. The table has 8454 meanings: every generic powertrain code (P0, P2, P3), the generic network codes (U0) and Toyota's own P1 codes of the early 2000s. Body (B) and chassis (C) codes are left out, because this car's engine ECU does not report them on the diagnostic line. A code that is not in the table shows "CODE NOT IN TABLE // LOOK IT UP".

- The text comes from the MIT-licensed [dtc-database](https://github.com/Wal33D/dtc-database), not from memory and not from an SAE document. `tools/dtc/` holds the rows used, both licences, the 28 hand wordings that were kept, the corrections, and `SOURCE.md` with what was and was not cross-checked. `python3 tools/gen_dtc.py` rebuilds `firmware/logic/dtc_table.c`.
- A meaning that fits one line is drawn at 28 px as before; a longer one goes on two lines at 20 px, broken between words at the most even point. `./run-sim.sh --export` measures all 8454 with the real fonts and fails if one does not fit; `build/sim/dash_export <dir> --dtc P0C1D U0100` draws the screen for any codes.
- In flash the table is 106 kB: each distinct word is stored once (918 of them) and a meaning is a list of word numbers. As plain strings it would be 470 kB.

## Sounds

There are nine named slots, each a file `sounds/<slot>.wav`, 16-bit mono WAV at 22 050 Hz. All nine are filled with synthesised alarm and UI tones (`tools/gen_tones.py`, no recordings); replace any file to change that sound. Format: (uncompressed, so the board needs no decoder; `sounds/README.md` has the reasons and an ffmpeg line to convert).

| Slot | Plays | When |
|---|---|---|
| `boot` | once | Power-on, as the self-check begins |
| `confirm` | once | Self-check passed with nothing wrong; the last caution, alarm or stored code is gone |
| `caution` | once | A caution takes the screen (every caution rule with a sound, except the two below) |
| `warning` | once | Over-voltage or misfire code takes the screen |
| `alarm` | repeats | Coolant alarm or over-rev owns the screen |
| `check_engine` | once | The fault-code page appears; each new stored code while it is up |
| `link_lost` | once | The link-lost screen appears (adapter silent for 3 s) |
| `link_restored` | once | First reply after that |
| `high_rev` | once | The revs rise through 4000 r/min (again only after dropping below 3700). A placeholder blip: put your own `sounds/high_rev.wav` there |

The list is `SOUND_SLOT_TABLE` in `firmware/logic/sound.h`; `sound_update()` decides what plays and calls `sound_play(slot)` or `sound_loop(slot)`, which each platform provides. The rule is that a sound belongs to what the driver sees:

- A state's sound plays when that state takes the screen: the first time, and again when it comes back after more than 5 s off screen (`WARN_SOUND_REANNOUNCE_MS`). A rule that becomes true underneath a more urgent screen is silent until its own screen appears.
- A repeating sound runs exactly as long as its state owns the screen.
- Sounds due at the same moment play one after the other, the most urgent first, 150 ms apart. One that has waited 2 s is dropped instead of playing late, and a more urgent sound cuts off a less urgent one still playing.
- Sensor fault, the stored-codes reminder, pending codes, engine cold and long idle are silent.
- `high_rev` is the one sound that belongs to no screen (see High revs above). It plays at once or not at all.

`./run-sim.sh --timeline` prints when each screen and each sound starts in every scenario. The Mac simulator plays the file if it is there and otherwise stays silent, saying so once. The web simulator has the nine files built in (`./build-web.sh` embeds them), shows the slot name as it fires, and can play other files you pick from your disk (they are not uploaded or stored). The video recorder uses the Mac simulator's player. On the board the nine clips are inside the firmware image and play through the on-board I2S amplifier (`board/main/audio.c`, same two-voice mixing as the simulator).

## Fonts

- Barlow Condensed SemiBold and Noto Serif JP (weight 900), both SIL Open Font License. Licences are in `firmware/fonts/src/`.
- Converted with LVGL's own converter, `lv_font_conv` 1.5.3 (via npx), 4 bits per pixel, by `tools/gen_fonts.py`. The kanji font is subset to the 69 kanji the UI uses; large sizes hold digits and a few symbols only.
- The mock-up asks for weight 700 in places, but its CSS overrides that, so the browser draws everything in SemiBold. The LVGL fonts match what the browser draws.
- Established tools do the conversion (pyftfeatfreeze for tabular digits, fontTools for the weight-900 instance and the kanji subset). Two small steps are hand-rolled and marked as such in the script: the design's 0.5 px letter-spacing is baked into the advance widths in whole pixels, and glyph edges go through a gamma curve so text has the weight Chrome gives it.

## Memory estimate (ESP32-S3, 8 MB PSRAM, 16 MB flash)

Measured on the Mac build unless marked as an estimate. Nothing has been measured on a board. The board build itself (7 Dec 2026, ESP-IDF v5.5.6) gives the real flash figure: the whole application image, with LVGL, WiFi, the fonts, the fault-code table and the nine sound clips (0.39 MB), is 2.17 MB, in a 6 MB application partition on the 16 MB flash.

| Item | Size | Where |
|---|---|---|
| Framebuffers, 800x480 RGB565, two (tear-free RGB panel) | 1.54 MB (768 kB each) | PSRAM |
| LVGL heap, all 5 screen layouts built, peak while drawing | 102 kB measured on 64-bit; budget 192 kB | PSRAM or internal |
| Fonts, 26 sizes, uncompressed 4 bpp | 605 kB | flash |
| UI and state machine code | 48 kB on arm64 | flash |
| Fault-code meanings, 8454 codes | 106 kB | flash |
| LVGL library with this configuration | about 300 kB (estimate) | flash |
| ESP-IDF, WiFi and TCP stack | about 1 MB flash, 60 to 100 kB internal RAM (estimate) | both |

Total: about 1.8 MB of the 8 MB PSRAM and, as built, 2.17 MB of the 16 MB flash including the sound clips (the estimate above was 2.1 MB plus 0.4 MB). Both fit with a wide margin.

Risks and how to cut them:

- Frame rate, not memory, is the likely limit. Framebuffers in PSRAM are slow to write, and RGB panels can flicker while WiFi or flash is busy. Use the board vendor's bounce-buffer setting and LVGL direct mode; the UI already redraws only what changed.
- If two framebuffers cost too much speed, one framebuffer plus a partial draw buffer of about 1/10 screen (77 kB) saves 690 kB, at the price of possible tearing.
- Fonts can drop to roughly half by converting with compression (remove `--no-compress` in `tools/gen_fonts.py` and set `LV_USE_FONT_COMPRESSED 1`), at the cost of slower text drawing. The gamma step then has to go.
- The largest fonts are the 190 px kanji (4 glyphs) and the 160 to 176 px digits; each is 40 to 90 kB.

## Parity with the HTML design

`tools/render_ref.py` captures each v2 frame with headless Chrome (same font files as the LVGL fonts, blinking frozen with everything shown). `./run-sim.sh --export` writes the LVGL renders. `tools/make_parity.py` builds `ui/parity.html`, which also lists every known difference and why.

## Credits and limits

Look inspired by the MIT-licensed [idrive7-EVAHUD](https://github.com/PenguinDukeYDAuto/idrive7-EVAHUD). UI library: [LVGL](https://github.com/lvgl/lvgl) (MIT). No NERV logo, anime artwork, anime audio or commercial fonts are included, and none should be committed.

## Hardware

- Screen and brain in one: GUITION ESP32-8048S050, the version without touch. ESP32-S3, 5-inch 800x480 IPS panel, 8 MB PSRAM, 16 MB flash, programmed over USB-C. Firmware: `board/`, how to flash it: [FLASHING.md](FLASHING.md).
- Car data: Kingbolen WiFi ELM327 v1.5 adapter. The board joins the adapter's network (name, address and port are constants in `board/main/board_config.h`). Early-2000s JDM Toyotas speak Toyota K-line rather than generic CAN OBD-II, so the default build uses a custom init with two fallbacks (`firmware/logic/elm327.c`); see **Adapting this for your car and OBD-II reader** above for modern CAN and other vehicles.
- Sound: 2 W 8 Ω speaker on the board's "SPEAK" socket (MAX98357 I2S amplifier); the clips are in the firmware image. Its bit clock shares GPIO0 with the BOOT button on board versions V1.1 and later (V1.0 used GPIO19): see `board/main/board_config.h` and `board/main/audio.c`. Between sounds the amplifier is put in standby and its inputs held still, so the speaker stays silent; its shutdown pin is not on a GPIO (`FLASHING.md`, "Speaker noise").
- With no adapter in range (when `DEMO_WITHOUT_ADAPTER` is `1`), the board runs the simulator's scenarios, the demo drive first, and says "DEMO DATA" at the bottom of the screen.
- Power: ignition-switched 12 V socket, USB-A to USB-C cable.
- Case: 3D printed.
