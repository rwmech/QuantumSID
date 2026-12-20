# CMakeLists.txt
# Description: sources and component requirements of the synth unit, for an ESP32-S3 and an ESP32
# Status: complete
# Required: ESP-IDF 5.4.0, components/amy, main/ of host/esp32-web, common/ of this repo
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

get_filename_component(common "${CMAKE_CURRENT_LIST_DIR}/../../../common" ABSOLUTE)
# The USB MIDI host and the light are used from where they are. They find their own headers
# first, because they name them in quotes and they lie beside them. Ours find ours first for the
# same reason, so board.h and demo.h may exist in both folders.
get_filename_component(web "${CMAKE_CURRENT_LIST_DIR}/../../esp32-web/main" ABSOLUTE)

# Only the S3 can be a USB host, so a keyboard can only be plugged in there
set(keyboard "")
set(keyboard_needs "")
if(IDF_TARGET STREQUAL "esp32s3")
    set(keyboard "midi_in.cpp" "${web}/text.cpp" "${web}/usb_midi.cpp")
    set(keyboard_needs usb)
endif()

idf_component_register(
    SRCS
        "audio.cpp"
        "commands.cpp"
        "console.cpp"
        "demo.cpp"
        "engine.cpp"
        "main.cpp"
        "sound_table.cpp"
        "synth.cpp"
        "${web}/status_light.cpp"
        ${keyboard}
    INCLUDE_DIRS "." "${web}" "${common}"
    REQUIRES
        amy
        esp_app_format
        esp_driver_gpio
        esp_driver_i2s
        esp_driver_rmt
        esp_driver_uart
        esp_timer
        nvs_flash
        ${keyboard_needs}
)

target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wall -Wextra)
# A crash stops the sound first, see audio.cpp
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
if(QSID_UPSTREAM_SOUNDS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_UPSTREAM_SOUNDS)
endif()
