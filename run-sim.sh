#!/bin/sh
# Build the Mac simulator and open it.   ./run-sim.sh [1-6]   (a number starts that scenario)
#   ./run-sim.sh --export   rebuilds and rewrites ui/lvgl-screens/*.png instead (no window)
set -e
cd "$(dirname "$0")"

command -v cmake >/dev/null || { echo "cmake is missing: brew install cmake"; exit 1; }
if ! pkg-config --exists sdl2 2>/dev/null; then
  echo "SDL2 is missing: brew install sdl2 pkg-config"; exit 1
fi
[ -f third_party/lvgl/lvgl.h ] || git submodule update --init --depth 1 third_party/lvgl

mkdir -p build
GEN=""; command -v ninja >/dev/null && GEN="-G Ninja"
cmake -S . -B build/sim $GEN -DCMAKE_BUILD_TYPE=Release > build/sim-configure.log 2>&1 || { cat build/sim-configure.log; exit 1; }
if [ "$1" = "--export" ]; then
  cmake --build build/sim --target dash_export | tail -1
  mkdir -p ui/lvgl-screens
  exec build/sim/dash_export ui/lvgl-screens
fi
cmake --build build/sim --target dash_sim | tail -1
echo "Keys: LEFT/RIGHT states, 1-6 scenarios, H help, ESC quit (full list in README.md)"
exec build/sim/dash_sim "$@"
