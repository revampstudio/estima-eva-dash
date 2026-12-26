# Putting the firmware on the board

Board: GUITION (Sunton) ESP32-8048S050, the version without touch. Firmware: `board/`. Ready-made image: `board/dist/eva-dash-esp32-8048s050.bin`.

**Nothing here has run on the real board, the adapter or the car.** As of 7 Dec 2026 the firmware compiles with no warnings, its logic passes the unit tests, and a test build has run the whole demo drive in Espressif's emulator (which has no screen, speaker or WiFi). The first flash is the first real test. Expect to need the Troubleshooting section.

## The short version

1. Plug the speaker into the board's "SPEAK" socket.
2. Connect the board to the Mac with a **USB-A to USB-C data cable** (through a USB-A adapter or hub if the Mac has only USB-C sockets; see Cable below).
3. In the repo folder on the Mac:

```
./board/flash.sh
```

It finds the serial port, writes `board/dist/eva-dash-esp32-8048s050.bin` (about half a minute) and then shows the board's log. Tap RESET on the board to see the log from the very start. Ctrl-] leaves the log; the board keeps running.

**The partition table changed on 13 Dec 2026** (a trip-log partition was added). The next flash must be the **full image at 0x0** (what `./board/flash.sh` and the esptool commands below do), not the application alone at 0x10000 (`idf.py app-flash` or similar): an old partition table has no trip-log partition and the log would stay off. Flashing the full image does not touch the trip log itself, so later flashes keep the drives already logged.

## What you should see and hear on first boot

With no OBD adapter in range, which is the case on a desk:

| When | Screen | Sound |
|---|---|---|
| under 1 s | Backlight on, the start-up self-check screen building up row by row | `boot`: rising sweep into a chime, 2 s |
| 2 to 3 s | A small orange "DEMO DATA" label appears at the bottom centre: the board has looked for the adapter's WiFi and not found it. The self-check rows tick off | |
| 5 s | Driving screen, gauges rise from zero | `confirm`: a click |
| 7 s | "ENGINE COLD" in the header while the made-up engine warms up | |
| 27 s | Revs pass 4000 once; the r/min number flashes off-white | `high_rev`: two quick blips |
| 40 s | Orange band: coolant caution | `caution`: rising whoop |
| 44 s | Full-screen red coolant alarm | `alarm`: klaxon, repeating for 6 s |
| 50 s, 54 s | Back to caution, then normal | `caution`, then `confirm` |
| 56 to 64 s | Battery dips to 12.3 to 12.5 V: "CHARGE LOW" under the battery value only (a real charging fault needs 60 s in a row, so no band and no sound here) | |
| 70 s | Link lost: orange band, dashed values, "RECONNECTING // TRY n" | `link_lost`: three beeps |
| 75 s | Normal again | `link_restored`: three rising notes |
| 79 s | Starts again from the self-check | |

**Between sounds the speaker should be completely silent**: no hiss, hum, buzz or ticking, from the moment the board gets power, and no click or pop where a sound starts or stops. If it is not, see "Speaker noise" below.

These times are the simulator's (`./run-sim.sh --timeline 7`); the board runs the same code on the same data, so `./run-sim.sh 7` on the Mac or `ui/demo-drive.mp4` shows what the board should be doing.

The log (115200 baud) should start like this, and then print one status line every 10 s:

```
I (262) dash: Estima Eva dashboard, board firmware (untested on hardware). Mode: auto
I (280) audio: 9 of 9 sound clips ready, 391 kB in flash
I (294) audio: I2S amplifier on DOUT 17, LRCLK 18, BCLK 0 (shared with the BOOT button)
I (321) display: panel 800x480, pixel clock 16 MHz, 2 framebuffer(s) in PSRAM, bounce buffer, swap at the vertical blank
I (....) audio: once: boot
I (....) car: no WiFi network "WiFi_OBDII" in range: demo mode
I (....) dash: demo: demo drive (79 s, repeats)
I (10xxx) dash: demo, screen ENGINE_COLD, NN.N frames/s drawn, free RAM ... kB internal / ... kB PSRAM
```

The frames-per-second figure in that line is the first real measurement of how fast the board draws. Please keep a copy of the first minute of the log.

## Demo mode and car mode

The mode is chosen at power-on, automatically (`DASH_MODE_AUTO`, the default):

- The board looks for a WiFi network with the adapter's name (`WiFi_OBDII`) for about 2 s while the self-check screen is up.
- **Found: car mode.** It joins the network, connects to 192.168.0.10 port 35000, runs the Toyota K-line init and polls the ECU. If the link drops it shows LINK LOST and reconnects for ever. It never falls back to the demo once it has seen the adapter.
- **Not found: demo mode.** It plays the simulator's demo drive in a loop with "DEMO DATA" at the bottom of the screen. It looks for the adapter again every 15 s and switches to car mode, restarting from the self-check, as soon as it appears.

So: to see the demo, keep the adapter unplugged or out of range. To use the car, plug the adapter into the car's OBD socket and power the board. Nothing to press, nothing to rebuild.

To force one mode, change `DASH_MODE` in `board/main/board_config.h` to `DASH_MODE_DEMO` (WiFi never switched on, no label needed) or `DASH_MODE_CAR` (never the demo), or build with `idf.py -DDASH_MODE=DEMO build`, then build and flash again.

The adapter's WiFi name, password (none), address and port are constants at the top of the same file. They are the usual values for these adapters and have not been read off his: check the name on a phone first. If it differs, the board will sit in demo mode in the car.

## The BOOT button

| Press | Does |
|---|---|
| Short | Shows the fault-code page again (`warn_show_codes()`). Nothing happens if no code is stored, which is the case in the demo drive |
| Long (0.8 s) | Demo mode only: next demo scenario, in the simulator's order (demo drive, cold start, normal drive, overheat, alternator failure, link loss, several faults, then the demo drive again). "Several faults" has stored codes, so a short press does something there |
| RESET | Restarts the board |

The BOOT button shares its pin (GPIO0) with the speaker amplifier's clock on this board (V1.1 and later). The firmware gives the pin back to the button whenever no sound is playing. Pressing it during a sound is harmless and still registers, but garbles that sound while held.

## Flashing from this Mac

Port: the board's USB-C socket goes to a CH340 USB-serial chip (per the community pin tables), so it should appear as `/dev/cu.usbserial-XXXX` (or `/dev/cu.wchusbserial*` with WCH's own driver), not as `/dev/cu.usbmodem*`. `ls /dev/cu.*` before and after plugging in shows which. macOS has had a CH340 driver built in since 10.14.

```
cd estima-eva-dash                        # the repo folder

./board/flash.sh                          # flash the ready-made image, then show the log
./board/flash.sh /dev/cu.usbserial-110    # the same, naming the port
./board/flash.sh --no-monitor             # flash only

./board/build.sh                          # rebuild from source and refresh board/dist/ (about 2 min the first time)
./board/build.sh clean                    # the same from scratch
```

By hand, with the toolchain loaded:

```
. board/env.sh                                    # ESP-IDF v5.5.6 from your ESP-IDF folder (Toolchain, below)
cd board
idf.py build
idf.py -p /dev/cu.usbserial-110 flash monitor     # Ctrl-] leaves the monitor
```

## Flashing from the Linux laptop (esptool only, no toolchain)

Not tested: the laptop was offline when this was written. It needs only Python and one file.

Get the image onto the laptop, either way:

```
# on the Mac, in the repo folder, over the network (put your Linux laptop's name in place of LAPTOP):
scp board/dist/eva-dash-esp32-8048s050.bin LAPTOP:~/

# or on the laptop, from GitHub (private repo, needs a logged-in gh or git):
git clone --branch board-firmware --depth 1 https://github.com/revampstudio/estima-eva-dash.git
```

On the laptop:

```
python3 -m venv ~/esptool-venv && ~/esptool-venv/bin/pip install esptool pyserial    # once
sudo usermod -aG dialout $USER        # once, then log out and in (or prefix the next command with sudo)

~/esptool-venv/bin/python -m esptool --chip esp32s3 --port /dev/ttyUSB0 --baud 460800 \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 ~/eva-dash-esp32-8048s050.bin

~/esptool-venv/bin/python -m serial.tools.miniterm /dev/ttyUSB0 115200     # the log; Ctrl-] leaves
```

The image is one merged file (bootloader, partition table and application) written at address 0x0. Its SHA-256 is in `board/dist/eva-dash-esp32-8048s050.bin.sha256` (`sha256sum -c` on the laptop, in the folder with both files). esptool 5 prints a notice that `write_flash` is now spelled `write-flash`; both work.

On Ubuntu 22.04 the `brltty` package grabs CH340 serial chips, and `/dev/ttyUSB0` appears and vanishes at once. If so: `sudo apt remove brltty`, then unplug and replug.

With the repo cloned on the laptop, `./board/flash.sh` does the same once esptool is on the PATH.

## Trip log: reading the drives off the board

The board keeps a log of every drive in its own flash, in the `triplog` partition (8 MB at 0x610000, `board/partitions.csv`): once a second every value it already reads from the car (r/min, speed, battery, coolant, intake air, throttle, fuel trims, O2, check-engine lamp and code counts), every warning as it comes on and goes off, the stored and pending codes when they change, and the link to the car lost and found. One session per power-on, starting when the ECU first answers (bench power-ups without the car start none). About 4.5 bytes a second, so the 8 MB holds roughly 500 hours of driving before the oldest is overwritten. A power cut loses at most the last 5 seconds. The format is described at the top of `firmware/logic/triplog.h`.

Reading it does not change anything on the board. With the board on USB (the dashboard need not be running; esptool resets it into its bootloader and back):

```
# Linux laptop (esptool venv from the section above), about 3 minutes:
~/esptool-venv/bin/python -m esptool --chip esp32s3 --port /dev/ttyUSB0 --baud 460800 \
  read_flash 0x610000 0x800000 triplog.bin

# a Mac, in the repo folder (the port is whatever `ls /dev/cu.usbserial-* /dev/cu.wchusbserial*` shows):
. board/env.sh && python -m esptool --chip esp32s3 --port /dev/cu.usbserial-XXXX --baud 460800 \
  read_flash 0x610000 0x800000 triplog.bin
```

Then decode it (Python 3, nothing to install; the script is `tools/triplog_decode.py` in the repo):

```
python3 tools/triplog_decode.py triplog.bin triplog-out
```

It writes `triplog-out/session-N.csv` for every session still in the log (one row a second: time since power-on, the values, and an events column with warnings, link and codes) and `triplog-out/session-N-summary.txt`: length, battery voltage min / average / max while idling and while driving, highest coolant and intake air temperature, and the warnings with their times. It prints the summaries too. A session marked "partial" has lost its beginning to the ring. A blank cell means there was no fresh reading that second (the link was down, or the ECU does not report that value).

## If flashing does not start: download mode by hand

esptool normally resets the board into its bootloader by itself ("Connecting....."). If it gives up with "Failed to connect":

1. Hold **BOOT**.
2. Tap **RESET** (press and let go) while still holding BOOT.
3. Let go of BOOT. The screen stays dark: the board is waiting for a download.
4. Run the flash command again.
5. When it has finished, tap RESET to start the firmware.

## Cable

Use a USB-A to USB-C **data** cable, as `docs/parts-2026-11-25.md` says: cheap ESP32 display boards often lack the resistors a C-to-C cable or charger needs before it supplies power, so the board may stay dead on a C-to-C cable. If the Mac has only USB-C sockets, put a USB-A adapter or hub between it and the A-to-C cable. A charge-only cable powers the board but no serial port appears.

## Troubleshooting

**No serial port appears.** Charge-only cable, or a C-to-C cable (see Cable). Try the other cable and a different socket. On Linux see the `brltty` note above; `dmesg | tail` shows whether a "ch341" device attached.

**"Failed to connect" or "No serial data received".** Use download mode by hand (above). If it still fails, lower the speed: add `--baud 115200` in place of 460800.

**Black screen, but the log runs.** Read the log first.
- `display: RGB panel: ...` or `no display: stopping here`: the panel driver did not start. The usual cause is PSRAM: look further up for `esp_psram: Found 8MB PSRAM device`. If it says PSRAM was not found, this board is not the N16R8 module the firmware is built for; send the log.
- No error, sounds play, backlight dark: the backlight pin is wrong for this board revision. It is `LCD_GPIO_BACKLIGHT` (2) in `board/main/board_config.h`.
- Backlight on, picture black or garbage: the panel pins or timings do not match this revision. They are in the same file with their source.
- The log stops right after `display: panel 800x480 ...` and nothing more appears, not even `audio: once: boot`: the panel is not signalling its vertical blank. Send the log.

**Black screen and no log at all.** The board is in download mode (tap RESET), has no power (cable), or the flash failed (flash again and watch for "Hash of data verified").

**Wrong colours (blue and orange swapped, faces look inverted).** Red and blue are the other way round on this panel. In `board/main/board_config.h` swap the first five numbers of `LCD_GPIO_DATA` with the last five, rebuild, flash.

**Flicker, a picture that jumps sideways, or tearing.** In this order, one at a time, in `board/main/board_config.h` unless stated:
1. `LCD_PCLK_HZ`: lower it from 16 to 14 MHz, then 12. Slower refresh, steadier picture.
2. `LCD_BOUNCE_LINES`: raise from 10 to 20.
3. `LCD_PCLK_ACTIVE_NEG`: try 0 if single pixels sparkle or text edges crawl.
4. In `board/sdkconfig.defaults` add `CONFIG_SPIRAM_XIP_FROM_PSRAM=y`, delete `board/sdkconfig`, rebuild: the program runs from PSRAM so flash activity cannot disturb the panel.
5. If it flickers only in the car, when the WiFi link is busy, send the log: that is the known RGB-panel-with-WiFi problem the bounce buffer is there for.
If the picture is steady but animations are slow, see README "Demo drive and the video" for what to simplify first (`UI_ANIM_SCREEN_MS`).

**No sound.** The log says `audio: once: boot` whether or not anything is heard: the amplifier gives no feedback.
1. Is the speaker plug fully in the socket marked SPEAK? The plug fit was never measured (parts list).
2. Look at the board's silk-screen for its version. **V1.0** boards use GPIO19 for the amplifier's clock, and some are said to have no amplifier chip fitted at all. For V1.0 set `I2S_GPIO_BCLK` to 19 in `board/main/board_config.h`, rebuild, flash.
3. The amplifier pins (17, 18, 0) are from community pin tables, not from GUITION. If the version is V1.1 or later and it is still silent, send the log and a photo of the back of the board.
4. Quiet rather than silent: `AUDIO_VOLUME_PCT` is already 100; owners of the sister boards report the on-board amplifier is not loud.
The firmware runs normally without sound.

**Speaker noise when nothing is playing.** See the next section.

## Speaker noise

The speaker should be silent whenever no sound is playing. A new board is reported to make a noise with the speaker plugged in even with its factory software, so this firmware does what software can; none of it has been heard on a board yet.

How the amplifier is wired (maker's schematic, sheet "Audio", and the MAX98357A data sheet; links in "Where the pin numbers come from"):

- The chip is a MAX98357. Its data, word-clock and bit-clock inputs go straight to GPIO17, GPIO18 and GPIO0.
- Its shutdown pin (SD_MODE) is **not connected to any GPIO**. It is tied to the 5 V rail through a 1 M resistor (R24), so the chip is always enabled. Firmware cannot switch it off.
- What firmware can use is the chip's standby: it turns its output stage off by itself whenever the bit clock stops.
- The chip is powered straight from the 5 V rail, that is, from whatever feeds the USB socket.

What the firmware now does:

- At rest the clocks are stopped (amplifier in standby), the data and word-clock pins are driven low so they do not float, and the bit-clock pin is held high by the board's own resistor. This is set at the very start of the bootloader, again as the first line of the application, and after every sound.
- Sounds are sent at 44.1 kHz. They were sent at 22.05 kHz before, a rate the data sheet says the chip does not support; that alone may have caused noise.
- Each sound starts after 12 ms of digital silence (the chip needs up to 7.5 ms to wake) and the clocks stop only after the last sample has played out. Every start, end and cut-off is faded over 5 ms, so there is no click.
- The backlight is not dimmed by PWM (PWM dimming is reported to whine on these boards). It is simply on. So there is no backlight frequency to change.

What firmware cannot do:

- **The first moment after power-on or RESET.** The chip's built-in ROM runs first and cannot be changed. From the emulator's timings this is roughly 0.05 to 0.1 s (not measured on the board), during which GPIO17 and GPIO18 float. A short tick or scratch in that moment is possible. The same goes for the whole time the board sits in download mode or is held in reset.
- **Noise that comes in through the 5 V supply or the wiring** (hum, buzz that changes with the cable or charger).
- **Switching the amplifier fully off.** That needs the SD_MODE change below.

What to listen for after flashing this version, with the speaker plugged in:

1. At plug-in: at most a brief tick, then silence.
2. The `boot` sound plays cleanly, with no click at its start or end.
3. Between sounds, ear close to the speaker: silence.
4. Hold BOOT for two seconds while it is noisy (not during RESET). Holding it ties the amplifier's clock pin to ground. Does the noise stop while it is held?

If it is still noisy, tell us:

- **What kind of noise:** hiss, hum, buzz, whine, ticking, or crackle.
- **When:** (a) at plug-in, before the screen lights; (b) while it starts up, in the first second or two; (c) all the time while the screen is on and nothing plays; (d) only just before, during or after a sound.
- Whether holding BOOT changes it, whether it changes with what is on the screen, and whether a different USB supply changes it.
- The board version printed on the back (V1.0, V1.1, ...).

Hardware fixes, cheapest first:

1. **A different 5 V supply and cable.** Try a phone charger or power bank instead of the Mac or a hub (and the other way round). Costs nothing. If the noise changes, it is supply noise.
2. **Power through the board's 4-pin power socket** instead of USB, from a clean 5 V supply, if USB proves noisy.
3. **Two 10 k resistors**, from GPIO17 to GND and from GPIO18 to GND. Both pins and GND are on the board's small expansion sockets, so this can be a plug-in lead with no soldering on the board. They hold the amplifier's inputs low while the chip is in reset or in its ROM, which closes the gap firmware cannot reach.
4. **Take SD_MODE under control** (fine soldering). Remove R24 (1 M, next to the amplifier) and run a wire from the SD_MD pad to a free GPIO on an expansion socket. With R24 gone the chip's own pull-down keeps the amplifier fully off from power-on until the firmware turns it on for a sound. Then set `AMP_SD_GPIO` in `board/main/board_config.h` to that GPIO and rebuild. Removing R24 and wiring nothing mutes the speaker for good.
5. If the amplifier itself hisses while a sound plays: a resistor of 10 to 22 ohm in series with the speaker makes everything quieter, hiss included.

**The button does nothing.** Short press only does something when a fault code is stored; try a long press in demo mode. If a long press does nothing either, the log line `dash: button: ...` is missing: send the log.

**In the car it stays in demo mode.** The adapter's WiFi name is not `WiFi_OBDII`: read it off a phone and set `ELM_WIFI_SSID`. The log says `car: no WiFi network "..." in range`.

**In the car: self-check screen, then LINK LOST for ever.** The log says how far it got:
- `could not join`: wrong name or a password is set. If it joins but `no TCP connection`, the adapter's address or port differs (`ELM_IP`, `ELM_PORT`), or it hands out no address: set `ELM_STATIC_IP` to `"192.168.0.11"`.
- `the adapter answered "?" to ATIB / ATIIA / ATSW`: the adapter is a fake v1.5 and cannot do the Toyota init (see the parts list for the alternative).
- `link failed: ECU never answered (last reply: BUS INIT ERROR)`: ignition off, or none of the three K-line settings suits this ECU. Test the adapter on the car with a phone app first, as the parts list describes.

## What is and is not tested

| Part | State |
|---|---|
| Warning rules, sounds logic, UI drawing | Same code as the simulator. Unit tests pass (67 tests); screen exports unchanged |
| ELM327 reply parser, K-line init with fallbacks, polling, link-lost detection (`firmware/logic/elm327.c`) | Unit-tested on the Mac against a made-up adapter (26 tests). The replies follow the ELM327 data sheet's formats; none was recorded from the real adapter or car. **Not tested on hardware** |
| Whole firmware starting up, demo drive, sound decisions, memory | Ran in Espressif's QEMU (emulated ESP32-S3 with 8 MB PSRAM), in a test build that does not wait for the panel. Two demo loops, no crash, same screen and sound order as the simulator |
| Panel pins and timings, backlight | From a maintained board definition. **Not tested on hardware** |
| Tear-free double buffering with bounce buffers, real frame rate | **Not tested**; QEMU has no LCD peripheral |
| Speaker: amplifier pins, volume, the shared BOOT / clock pin, silence between sounds | Pins from the maker's schematic and community tables. **Not tested**; nothing has been heard |
| BOOT button | **Not tested** (in QEMU the pin reads low for ever, which the firmware now ignores) |
| WiFi join, TCP link to the adapter, reconnect back-off | Compiles. **Not tested**: no adapter was connected |
| Anything in the car | **Not tested**; the car is at the mechanic |
| Flashing from the Linux laptop | **Not tested**; the laptop was offline |
| Trip log: format, ring, power-cut safety, Python decoder (`firmware/logic/triplog.c`, `tools/triplog_decode.py`) | Unit-tested on the Mac against a simulated NOR flash, including power cuts at over 1,300 points in erases, headers and frames. **Not tested on hardware**: real flash timing, whether an erase ever stalls the screen, a real power cut, and the read_flash dump |

## Where the pin numbers come from

No pin was guessed. They are all in `board/main/board_config.h`, with these sources in its comment:

- **Panel (16 data pins, HSYNC 39, VSYNC 41, DE 40, PCLK 42, backlight 2, 16 MHz, porches 8/4/8):** the PlatformIO board definition `esp32-8048S050N.json` in [rzeldent/platformio-espressif32-sunton](https://github.com/rzeldent/platformio-espressif32-sunton) (commit e49cbfe, read 7 Dec 2026), used by [rzeldent/esp32-smartdisplay](https://github.com/rzeldent/esp32-smartdisplay), whose `lvgl_panel_st7262_par.c` passes them to the same ESP-IDF call this firmware uses (`esp_lcd_new_rgb_panel`), in the same order. The [ESP3D-TFT page for this board](https://esp3d.io/esp3d-tft/version_1x/hardware/esp32-s3/sunton-50-8048/) lists the same pins.
- **Speaker amplifier (data 17, word clock 18, bit clock 0; bit clock 19 on V1.0):** not in the rzeldent definition, which has no audio. From the ESP3D-TFT page above ("GPIO 0: BOOT_BTN / I2S_BCLK (v1.1)", "GPIO 19: I2S_BCLK (v1.0)"), the [espboards.dev pin table](https://www.espboards.dev/esp32/cyd-esp32-8048s050/), and [working ESPHome configs for the 7-inch sister board](https://community.home-assistant.io/t/sunton-esp32-8048s70c-voice-assistant/872157) on board versions 1.3 and 1.4. This is the less certain half of the pin map.
- **Amplifier wiring (SD_MODE through 1 M to 5 V, GAIN to ground, supply from 5 V, the 0 ohm links, the 10 k pull-up on GPIO0):** the maker's schematic for board V1.0 and V1.1, sheet "Audio", and the MAX98357A data sheet (standby when the bit clock stops, 7.5 ms wake-up, supported sample rates), both in the maker's download package; a public copy is [woodif/5.0inch_ESP32-8048S050](https://github.com/woodif/5.0inch_ESP32-8048S050), folders `5-Schematic` and `4-Driver_IC_Data_Sheet` (commit f696cdc). The schematic was read by eye from an image; R24 was not measured.
- **USB:** CH340 serial chip on UART0, from the same pages. The firmware logs there.

The drivers are Espressif's: `esp_lcd` RGB panel driver and the I2S standard-mode driver from ESP-IDF, and the `espressif/esp_lvgl_port` component (2.9.2) for LVGL's task, tick and vsync-synchronised flush. LVGL is the repo's pinned submodule (v9.6.0), the same source the simulator builds, configured by `board/main/lv_conf.h`.

## Build facts (7 Dec 2026)

- Toolchain: ESP-IDF v5.5.6, GCC 14.2.0 (crosstool-NG esp-14.2.0_20260121), esptool 4.14.0, Python 3.14.7, on macOS arm64.
- Result: no errors, no warnings (whole build, including LVGL and ESP-IDF).
- Application image `eva_dash.bin`: 2,170,064 bytes (2.17 MB). That is 13 % of the 16 MB flash and 34 % of its 6 MB partition. Of it, 1.17 MB is data (fonts 0.6 MB, sound clips 0.39 MB, fault-code table 0.1 MB) and 0.97 MB is code.
- Merged image `board/dist/eva-dash-esp32-8048s050.bin`: 2,235,600 bytes (bootloader at 0x0, partition table at 0x8000, application at 0x10000).
- Partition table (`board/partitions.csv`), custom, one application and no over-the-air slots:

| Name | Type | Offset | Size |
|---|---|---|---|
| nvs | data | 0x9000 | 24 kB |
| phy_init | data | 0xF000 | 4 kB |
| factory | app | 0x10000 | 6 MB |
| triplog | data (0x40) | 0x610000 | 8 MB (added 13 Dec 2026) |

About 1.9 MB at the end of the flash is left unused.

- Static RAM: 124 kB of the 342 kB internal RAM before anything is allocated; in the emulator 269 kB internal and 7.3 MB PSRAM were free with the UI running and one framebuffer (the real build has two, so about 6.6 MB of PSRAM should be free: an estimate).

## Toolchain

Everything sits in one folder, your ESP-IDF folder, called `ESP_ROOT` here. It can be on any disk.

| What | Where | Size |
|---|---|---|
| ESP-IDF v5.5.6 (git clone, shallow) | `$ESP_ROOT/esp-idf` | 0.7 GB |
| Compilers, Python environment, QEMU (`IDF_TOOLS_PATH`) | `$ESP_ROOT/.espressif` | 3.9 GB |
| Component download cache (`IDF_COMPONENT_CACHE_PATH`) | `$ESP_ROOT/.component-cache` | small |

`board/env.sh` sets those paths and loads the toolchain; `board/build.sh` and `board/flash.sh` use it. It takes `ESP_ROOT` from the environment, or from a file `board/env.local.sh` (not in git) holding one line, `export ESP_ROOT=/path/to/your/esp-idf-folder`; without either it uses `~/esp`. To remove the toolchain, delete that folder.

To set it up again, or on another machine (set `ESP_ROOT` to where it should go, then `export ESP_ROOT` before using the scripts):

```
export ESP_ROOT=~/esp IDF_TOOLS_PATH=~/esp/.espressif
mkdir -p $ESP_ROOT && cd $ESP_ROOT
git clone -b v5.5.6 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git
cd esp-idf && ./install.sh esp32s3
```

The emulator run, for the record (not needed for flashing): `python $IDF_PATH/tools/idf_tools.py install qemu-xtensa`, then in `board/`: `idf.py -B /tmp/build-demo -DDASH_MODE=DEMO -DDASH_NO_VSYNC=1 build qemu --qemu-extra-args "-m 8M"`. `DASH_NO_VSYNC` exists only for that; `board/build.sh` always turns it off.

## Flashing from an Android phone (USB-OTG)

The board's CH340 USB-serial chip (`1a86:7523`) enumerates directly over USB-OTG on Android phones. You can flash `board/dist/eva-dash-esp32-8048s050-portrait.bin` (or the landscape `.bin`) at offset **`0x0`** at 921600 baud using an Android ESP flasher such as `AndroidEspTools` (`io.github.xerootg.esptools`).
