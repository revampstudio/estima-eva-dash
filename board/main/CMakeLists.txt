# The board's platform layer plus the portable dashboard sources, which are used unchanged:
# firmware/logic, firmware/ui, firmware/fonts and the simulator's made-up car data (demo mode).
set(REPO ${CMAKE_CURRENT_LIST_DIR}/../..)

file(GLOB UI_SOURCES ${REPO}/firmware/ui/*.c)
file(GLOB FONT_SOURCES ${REPO}/firmware/fonts/*.c)
set(LOGIC_SOURCES
    ${REPO}/firmware/logic/warn.c
    ${REPO}/firmware/logic/sound.c
    ${REPO}/firmware/logic/dtc.c            # includes the generated dtc_table.c itself
    ${REPO}/firmware/logic/elm327.c
    ${REPO}/firmware/logic/triplog.c)

# The sound clips: one sounds/<slot>.wav for every slot in SOUND_SLOT_TABLE (firmware/logic/sound.h),
# linked into the app image. Nothing else in sounds/ goes in.
# Re-run CMake when sound.h changes, so an incremental build picks up a new slot's clip.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${REPO}/firmware/logic/sound.h)
file(READ ${REPO}/firmware/logic/sound.h SOUND_H)
string(REGEX MATCHALL "X\\([A-Z_]+, +\"[a-z_]+\"" SLOT_ENTRIES "${SOUND_H}")
set(SOUND_FILES "")
foreach(entry ${SLOT_ENTRIES})
  string(REGEX REPLACE ".*\"([a-z_]+)\"" "\\1" slot "${entry}")
  if(NOT EXISTS ${REPO}/sounds/${slot}.wav)
    message(FATAL_ERROR "sounds/${slot}.wav is missing (slot list: firmware/logic/sound.h)")
  endif()
  list(APPEND SOUND_FILES ${REPO}/sounds/${slot}.wav)
endforeach()
list(LENGTH SOUND_FILES SOUND_COUNT)
message(STATUS "Sound clips embedded: ${SOUND_COUNT}")

idf_component_register(
    SRCS main.c display.c audio.c car_link.c trip_log.c
         ${LOGIC_SOURCES} ${UI_SOURCES} ${FONT_SOURCES} ${REPO}/sim/sim_data.c
    INCLUDE_DIRS . ${REPO}/firmware/logic ${REPO}/firmware/ui ${REPO}/firmware/fonts ${REPO}/sim
    EMBED_FILES ${SOUND_FILES}
    PRIV_REQUIRES esp_lcd esp_driver_i2s esp_driver_gpio esp_wifi esp_netif esp_event nvs_flash
                  lwip esp_timer esp_psram heap esp_partition)

# our own code is held to -Wall -Wextra (the generated font tables are data, not code)
set(OWN main.c display.c audio.c car_link.c trip_log.c ${LOGIC_SOURCES} ${UI_SOURCES} ${REPO}/sim/sim_data.c)
set_source_files_properties(${OWN} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")

# Optional: force the mode from the command line instead of editing board_config.h, e.g.
#   idf.py -DDASH_MODE=DEMO build      (AUTO, DEMO or CAR; -DDASH_MODE= goes back to board_config.h)
set(DASH_MODE "" CACHE STRING "AUTO, DEMO or CAR; empty: board_config.h decides")
if(DASH_MODE)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE DASH_MODE=DASH_MODE_${DASH_MODE})
  message(STATUS "Dashboard mode forced: ${DASH_MODE}")
endif()

# Portrait: the 480x800 layouts, turned onto the panel in software (display.c; which edge is up:
# DASH_PORTRAIT_ROTATION in board_config.h).   ./board/build.sh portrait   or   idf.py -DDASH_PORTRAIT=ON build
option(DASH_PORTRAIT "Portrait UI, 480x800, turned onto the 800x480 panel in software" OFF)
if(DASH_PORTRAIT)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE DASH_PORTRAIT=1)
  message(STATUS "Dashboard orientation: portrait")
endif()

# Test builds for Espressif's QEMU only (it has no LCD peripheral): see display.c
option(DASH_NO_VSYNC "Do not wait for the panel's vertical blank (QEMU smoke test only)" OFF)
if(DASH_NO_VSYNC)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE DASH_NO_VSYNC=1)
endif()
