# Source this to get the ESP-IDF toolchain used for this board:   . board/env.sh
# Set ESP_ROOT to your ESP-IDF folder first if it is not ~/esp (see FLASHING.md, "Toolchain"):
#   export ESP_ROOT=/path/to/esp
# or put that line (and anything else local, such as TMPDIR) in board/env.local.sh, which git ignores.
[ -f "${EVA_BOARD_DIR:-board}/env.local.sh" ] && . "${EVA_BOARD_DIR:-board}/env.local.sh"
[ -f ./env.local.sh ] && . ./env.local.sh
: "${ESP_ROOT:=$HOME/esp}"
export IDF_TOOLS_PATH="$ESP_ROOT/.espressif"
export IDF_COMPONENT_CACHE_PATH="$ESP_ROOT/.component-cache"
if [ ! -f "$ESP_ROOT/esp-idf/export.sh" ]; then
  echo "ESP-IDF not found in $ESP_ROOT/esp-idf (see FLASHING.md, Toolchain)"; return 1 2>/dev/null || exit 1
fi
. "$ESP_ROOT/esp-idf/export.sh" > /dev/null
