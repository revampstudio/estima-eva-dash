#!/bin/sh
# Build the board firmware and refresh the ready-to-flash image in board/dist/.
#   ./board/build.sh            normal build (mode from board/main/board_config.h: AUTO)
#   ./board/build.sh clean      throw the build folder away first
#   ./board/build.sh portrait   the 480x800 portrait layout instead, in its own build folder
#                               (build-portrait/), written to dist/eva-dash-esp32-8048s050-portrait.bin;
#                               which edge is up: DASH_PORTRAIT_ROTATION in board/main/board_config.h
#                               ("clean" and "portrait" can be combined)
# Needs the ESP-IDF toolchain described in FLASHING.md ("Toolchain").
set -e
cd "$(dirname "$0")"
[ -f ../third_party/lvgl/lvgl.h ] || git -C .. submodule update --init --depth 1 third_party/lvgl
. ./env.sh
BUILD=build; PORTRAIT=OFF; NAME=eva-dash-esp32-8048s050; CLEAN=
for a in "$@"; do
  case "$a" in
    clean) CLEAN=1 ;;
    portrait) BUILD=build-portrait; PORTRAIT=ON; NAME=eva-dash-esp32-8048s050-portrait ;;
    *) echo "unknown option: $a (clean, portrait)"; exit 2 ;;
  esac
done
[ -n "$CLEAN" ] && rm -rf "$BUILD"
# -DDASH_MODE= and -DDASH_NO_VSYNC=OFF: never let a test setting from an earlier build into dist/
idf.py -B "$BUILD" -DDASH_MODE= -DDASH_NO_VSYNC=OFF -DDASH_PORTRAIT=$PORTRAIT build
mkdir -p dist
OUT="$PWD/dist/$NAME.bin"
(cd "$BUILD" && python -m esptool --chip esp32s3 merge_bin -o "$OUT" @flash_args)
(cd dist && shasum -a 256 "$NAME.bin" > "$NAME.bin.sha256")
ls -l "$OUT"
echo "Flash it with:  ./board/flash.sh"
