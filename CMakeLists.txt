cmake_minimum_required(VERSION 3.16)
project(estima_eva_dash C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(LVGL_DIR ${CMAKE_SOURCE_DIR}/third_party/lvgl)
if(NOT EXISTS ${LVGL_DIR}/lvgl.h)
  message(FATAL_ERROR "LVGL is missing. Run: git submodule update --init --depth 1")
endif()

# --- the warning state machine: plain C, no LVGL -------------------------------------------
add_library(dash_logic STATIC firmware/logic/warn.c firmware/logic/sound.c firmware/logic/dtc.c
  firmware/logic/elm327.c firmware/logic/triplog.c)
target_include_directories(dash_logic PUBLIC firmware/logic)
target_compile_options(dash_logic PRIVATE -Wall -Wextra)

add_library(dash_simdata STATIC sim/sim_data.c)
target_link_libraries(dash_simdata PUBLIC dash_logic m)
target_compile_options(dash_simdata PRIVATE -Wall -Wextra)

# --- unit tests and the rule-table printer need nothing else --------------------------------
add_executable(dash_tests tests/test_warn.c)
target_link_libraries(dash_tests dash_simdata)
target_compile_options(dash_tests PRIVATE -Wall -Wextra)
add_executable(dash_rules tools/print_rules.c)
target_link_libraries(dash_rules dash_logic)
# the ELM327 reply parser and init / poll sequence, against a made-up adapter
add_executable(dash_elm_tests tests/test_elm.c)
target_link_libraries(dash_elm_tests dash_logic m)
target_compile_options(dash_elm_tests PRIVATE -Wall -Wextra)
add_executable(dash_triplog_tests tests/test_triplog.c)
target_link_libraries(dash_triplog_tests dash_logic m)
target_compile_options(dash_triplog_tests PRIVATE -Wall -Wextra)
enable_testing()
add_test(NAME warn_state_machine COMMAND dash_tests)
add_test(NAME elm327_link COMMAND dash_elm_tests)
add_test(NAME trip_log COMMAND dash_triplog_tests)

option(DASH_TESTS_ONLY "Build only the state-machine tests (no LVGL, no SDL)" OFF)
if(DASH_TESTS_ONLY)
  return()
endif()

# --- LVGL v9 (pinned git submodule), configured by sim/lv_conf.h ----------------------------
file(GLOB_RECURSE LVGL_SOURCES ${LVGL_DIR}/src/*.c)
add_library(lvgl STATIC ${LVGL_SOURCES})
target_include_directories(lvgl PUBLIC ${LVGL_DIR} ${CMAKE_SOURCE_DIR}/sim)
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
target_compile_options(lvgl PRIVATE -w)

if(EMSCRIPTEN)
  # browser build (./build-web.sh): Emscripten's own SDL2 port
  target_compile_options(lvgl PUBLIC -sUSE_SDL=2)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
  target_include_directories(lvgl PRIVATE ${SDL2_INCLUDE_DIRS} ${SDL2_INCLUDE_DIRS}/..)
endif()

# --- the UI: portable LVGL C plus the converted fonts ---------------------------------------
file(GLOB UI_SOURCES firmware/ui/*.c)
file(GLOB FONT_SOURCES firmware/fonts/*.c)
add_library(dash_ui STATIC ${UI_SOURCES} ${FONT_SOURCES})
target_link_libraries(dash_ui PUBLIC lvgl dash_logic m)
set_source_files_properties(${UI_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
# 480x800 portrait layouts instead of the 800x480 landscape mock-up (./run-sim.sh --portrait ...)
option(DASH_PORTRAIT "Portrait UI, 480x800" OFF)
if(DASH_PORTRAIT)
  target_compile_definitions(dash_ui PUBLIC DASH_PORTRAIT=1)
endif()

# --- headless PNG exporter (no SDL) ----------------------------------------------------------
if(NOT EMSCRIPTEN)
  # (SDL here only reads the WAV files for the recorder's sound track; there is still no window)
  add_executable(dash_export sim/export.c sim/sim_sound.c)
  target_link_libraries(dash_export dash_ui dash_simdata PkgConfig::SDL2)
  target_include_directories(dash_export PRIVATE ${SDL2_INCLUDE_DIRS}/..)
endif()

# --- simulator (LVGL's SDL driver): a Mac window, or with Emscripten one JS file with the wasm inside
add_executable(dash_sim sim/main_sdl.c sim/sim_sound.c)
if(EMSCRIPTEN)
  target_link_libraries(dash_sim dash_ui dash_simdata)
  target_link_options(dash_sim PRIVATE -sUSE_SDL=2 -sSINGLE_FILE=1 -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=web
    -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString)
else()
  target_link_libraries(dash_sim dash_ui dash_simdata PkgConfig::SDL2)
  target_include_directories(dash_sim PRIVATE ${SDL2_INCLUDE_DIRS}/..)
endif()
