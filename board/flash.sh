#!/bin/sh
# Flash the ready-made image board/dist/eva-dash-esp32-8048s050.bin over USB, then show the log.
#   ./board/flash.sh              finds the serial port itself
#   ./board/flash.sh /dev/cu.usbserial-110
#   ./board/flash.sh --no-monitor [PORT]
#   ./board/flash.sh --portrait [--no-monitor] [PORT]   the portrait image (./board/build.sh portrait)
# Uses esptool from the ESP-IDF install if there is one, else any esptool on the PATH
# (python3 -m pip install esptool). It does not build: ./board/build.sh does.
set -e
cd "$(dirname "$0")"
MONITOR=1
BIN=dist/eva-dash-esp32-8048s050.bin
[ "$1" = "--portrait" ] && { BIN=dist/eva-dash-esp32-8048s050-portrait.bin; shift; }
[ "$1" = "--no-monitor" ] && { MONITOR=0; shift; }
[ -f "$BIN" ] || { echo "$BIN is missing: run ./board/build.sh (with portrait for the portrait image)"; exit 1; }

PORT="$1"
if [ -z "$PORT" ]; then
  # the board's USB-C socket is a CH340 serial chip: usbserial / wchusbserial on a Mac, ttyUSB on Linux
  for p in /dev/cu.usbserial-* /dev/cu.wchusbserial* /dev/cu.usbmodem* /dev/ttyUSB* /dev/ttyACM*; do
    [ -e "$p" ] && { PORT="$p"; break; }
  done
fi
[ -n "$PORT" ] || { echo "No serial port found. Is the board plugged in with a data cable? (FLASHING.md, Troubleshooting)"; exit 1; }
echo "Port: $PORT"

if [ -f env.sh ] && . ./env.sh 2>/dev/null; then ESPTOOL="python -m esptool"
elif command -v esptool.py >/dev/null; then ESPTOOL="esptool.py"
elif command -v esptool >/dev/null; then ESPTOOL="esptool"
else ESPTOOL="python3 -m esptool"; fi

$ESPTOOL --chip esp32s3 --port "$PORT" --baud 460800 --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 "$BIN"

if [ "$MONITOR" = 1 ]; then
  echo "Log from the board, 115200 baud (tap RESET to see it from the start; Ctrl-] to leave):"
  PY=python3; command -v python >/dev/null && PY=python      # the ESP-IDF environment's python has pyserial
  $PY -m serial.tools.miniterm --dtr 0 --rts 0 "$PORT" 115200 || echo "(no log: needs pyserial and a terminal)"
fi
