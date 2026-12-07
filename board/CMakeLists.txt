# Firmware for the GUITION / Sunton ESP32-8048S050 (ESP32-S3, 5 inch 800x480 RGB panel).
# ESP-IDF v5.5.x.  Build:  ./board/build.sh   (see FLASHING.md)
cmake_minimum_required(VERSION 3.16)

set(REPO_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
if(NOT EXISTS ${REPO_ROOT}/third_party/lvgl/lvgl.h)
  message(FATAL_ERROR "LVGL is missing. Run: git submodule update --init --depth 1")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# One lv_conf.h for LVGL, for esp_lvgl_port and for our own code: board/main/lv_conf.h
idf_build_set_property(COMPILE_DEFINITIONS "LV_CONF_PATH=\"${CMAKE_CURRENT_LIST_DIR}/main/lv_conf.h\"" APPEND)

set(PROJECT_VER "0.1.0-untested")
project(eva_dash)
