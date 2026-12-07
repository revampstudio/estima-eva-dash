# Source this to get the ESP-IDF toolchain used for this board:   . board/env.sh
# Everything lives on the data disk (see FLASHING.md, "Toolchain"). Override ESP_ROOT on another machine.
: "${ESP_ROOT:=/Volumes/data/esp}"
export IDF_TOOLS_PATH="$ESP_ROOT/.espressif"
export IDF_COMPONENT_CACHE_PATH="$ESP_ROOT/.component-cache"
[ -d /Volumes/data/tmp ] && export TMPDIR=/Volumes/data/tmp
if [ ! -f "$ESP_ROOT/esp-idf/export.sh" ]; then
  echo "ESP-IDF not found in $ESP_ROOT/esp-idf (see FLASHING.md, Toolchain)"; return 1 2>/dev/null || exit 1
fi
. "$ESP_ROOT/esp-idf/export.sh" > /dev/null
