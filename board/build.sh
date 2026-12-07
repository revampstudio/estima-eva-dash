#!/bin/sh
# Build the board firmware and refresh the ready-to-flash image in board/dist/.
#   ./board/build.sh            normal build (mode from board/main/board_config.h: AUTO)
#   ./board/build.sh clean      throw the build folder away first
# Needs the ESP-IDF toolchain described in FLASHING.md ("Toolchain").
set -e
cd "$(dirname "$0")"
[ -f ../third_party/lvgl/lvgl.h ] || git -C .. submodule update --init --depth 1 third_party/lvgl
. ./env.sh
[ "$1" = "clean" ] && rm -rf build
# -DDASH_MODE= and -DDASH_NO_VSYNC=OFF: never let a test setting from an earlier build into dist/
idf.py -DDASH_MODE= -DDASH_NO_VSYNC=OFF build
mkdir -p dist
OUT="$PWD/dist/eva-dash-esp32-8048s050.bin"
(cd build && python -m esptool --chip esp32s3 merge_bin -o "$OUT" @flash_args)
(cd dist && shasum -a 256 eva-dash-esp32-8048s050.bin > eva-dash-esp32-8048s050.bin.sha256)
ls -l "$OUT"
echo "Flash it with:  ./board/flash.sh"
