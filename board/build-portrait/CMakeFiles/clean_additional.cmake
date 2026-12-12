# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "")
  file(REMOVE_RECURSE
  "alarm.wav.S"
  "boot.wav.S"
  "bootloader/bootloader.bin"
  "bootloader/bootloader.elf"
  "bootloader/bootloader.map"
  "caution.wav.S"
  "check_engine.wav.S"
  "config/sdkconfig.cmake"
  "config/sdkconfig.h"
  "confirm.wav.S"
  "esp-idf/esptool_py/flasher_args.json.in"
  "esp-idf/mbedtls/x509_crt_bundle"
  "eva_dash.bin"
  "eva_dash.map"
  "flash_app_args"
  "flash_bootloader_args"
  "flash_project_args"
  "flasher_args.json"
  "high_rev.wav.S"
  "ldgen_libraries"
  "ldgen_libraries.in"
  "link_lost.wav.S"
  "link_restored.wav.S"
  "project_elf_src_esp32s3.c"
  "warning.wav.S"
  "x509_crt_bundle.S"
  )
endif()
