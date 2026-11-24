#!/bin/sh
# Build the browser simulator: ui/simulator-web.html, ONE self-contained file (wasm, fonts,
# JavaScript and the sound clips from sounds/ all inside it). Open it straight from disk; it needs no server and no network.
# Same C sources as the Mac simulator (sim/main_sdl.c, firmware/), compiled with Emscripten.
set -e
cd "$(dirname "$0")"

command -v emcmake >/dev/null || { echo "Emscripten is missing: brew install emscripten"; exit 1; }
command -v cmake >/dev/null || { echo "cmake is missing: brew install cmake"; exit 1; }
command -v python3 >/dev/null || { echo "python3 is missing"; exit 1; }
[ -f third_party/lvgl/lvgl.h ] || git submodule update --init --depth 1 third_party/lvgl

mkdir -p build
GEN=""; command -v ninja >/dev/null && GEN="-G Ninja"
emcmake cmake -S . -B build/web $GEN -DCMAKE_BUILD_TYPE=Release > build/web-configure.log 2>&1 || { cat build/web-configure.log; exit 1; }
cmake --build build/web --target dash_sim > build/web-build.log 2>&1 || { tail -40 build/web-build.log; exit 1; }

# put the generated JavaScript (which carries the wasm, -sSINGLE_FILE) into the page shell
python3 - <<'PY'
js = open('build/web/dash_sim.js', encoding='utf-8').read().replace('</script', '<\\/script')
shell = open('sim/web/shell.html', encoding='utf-8').read()
mark = '/*DASH_SIM_JS*/'
assert shell.count(mark) == 1
html = shell.replace(mark, js)

# the slot clips that exist in sounds/ go in too, as data: URIs, so the page has sound with no other file
import base64, json, os, re
slots = re.findall(r'X\(\w+,\s*"(\w+)"', open('firmware/logic/sound.h', encoding='utf-8').read())
clips = {}
for s in slots:
    path = 'sounds/%s.wav' % s
    if os.path.exists(path):
        clips[s] = 'data:audio/wav;base64,' + base64.b64encode(open(path, 'rb').read()).decode('ascii')
mark = '/*DASH_SOUNDS*/{}'
assert html.count(mark) == 1
html = html.replace(mark, json.dumps(clips))
print('sound clips built in: %d of %d' % (len(clips), len(slots)))
open('ui/simulator-web.html', 'w', encoding='utf-8').write(html)
print('wrote ui/simulator-web.html, %.2f MB' % (len(html.encode('utf-8')) / 1e6))
PY
