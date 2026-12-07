#!/bin/sh
# Build the Mac simulator and open it.   ./run-sim.sh [1-7]   (a number starts that scenario; 7 = demo drive)
#   ./run-sim.sh --portrait ...    the same, with the 480x800 portrait layout (own build folder);
#                                  --portrait --export writes ui/lvgl-screens-portrait/*.png
#   ./run-sim.sh --export          rebuilds and rewrites ui/lvgl-screens/*.png instead (no window)
#   ./run-sim.sh --record demo     records the demo drive from the framebuffer to ui/demo-drive.mp4
#   ./run-sim.sh --record 3 x.mp4  records scenario 3 to x.mp4      (no window; needs ffmpeg)
#   ./run-sim.sh --timeline        prints when each screen and each sound starts, for every scenario
set -e
cd "$(dirname "$0")"

command -v cmake >/dev/null || { echo "cmake is missing: brew install cmake"; exit 1; }
if ! pkg-config --exists sdl2 2>/dev/null; then
  echo "SDL2 is missing: brew install sdl2 pkg-config"; exit 1
fi
[ -f third_party/lvgl/lvgl.h ] || git submodule update --init --depth 1 third_party/lvgl

BUILD=build/sim; SHOTS=ui/lvgl-screens; PORTRAIT=OFF
if [ "$1" = "--portrait" ]; then BUILD=build/sim-portrait; SHOTS=ui/lvgl-screens-portrait; PORTRAIT=ON; shift; fi

mkdir -p build
GEN=""; command -v ninja >/dev/null && GEN="-G Ninja"
cmake -S . -B $BUILD $GEN -DCMAKE_BUILD_TYPE=Release -DDASH_PORTRAIT=$PORTRAIT > $BUILD-configure.log 2>&1 || { cat $BUILD-configure.log; exit 1; }
if [ "$1" = "--timeline" ]; then
  cmake --build $BUILD --target dash_export > $BUILD-build.log 2>&1 || { tail -40 $BUILD-build.log; exit 1; }
  for n in ${2:-1 2 3 4 5 6 7}; do $BUILD/dash_export --timeline "$n" 2>&1; echo; done
  exit 0
fi
if [ "$1" = "--record" ]; then
  command -v ffmpeg >/dev/null || { echo "ffmpeg is missing: brew install ffmpeg"; exit 1; }
  SCN="${2:-demo}"; OUT="${3:-ui/demo-drive.mp4}"
  [ "$SCN" = "demo" ] && SCN=7
  cmake --build $BUILD --target dash_export > $BUILD-build.log 2>&1 || { tail -40 $BUILD-build.log; exit 1; }
  exec $BUILD/dash_export --record "$SCN" "$OUT"
fi
if [ "$1" = "--export" ]; then
  cmake --build $BUILD --target dash_export > $BUILD-build.log 2>&1 || { tail -40 $BUILD-build.log; exit 1; }
  mkdir -p $SHOTS
  exec $BUILD/dash_export $SHOTS
fi
cmake --build $BUILD --target dash_sim > $BUILD-build.log 2>&1 || { tail -40 $BUILD-build.log; exit 1; }
echo "Keys: LEFT/RIGHT states, 1-6 scenarios, H help, ESC quit (full list in README.md)"
exec $BUILD/dash_sim "$@"
