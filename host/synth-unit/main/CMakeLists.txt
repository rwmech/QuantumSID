# CMakeLists.txt
# Description: sources and component requirements of the synth unit, for an ESP32-S3 and an ESP32
# Status: complete
# Required: ESP-IDF 5.4.0, components/amy, main/ of host/esp32-web, common/ of this repo
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

get_filename_component(common "${CMAKE_CURRENT_LIST_DIR}/../../../common" ABSOLUTE)
# The code of a unit, the radio, the Wi-Fi, the light, the text helpers and the USB MIDI host are
# used from where they are, as the MIDI bridge does it. They find their own headers first, because
# they name them in quotes and they lie beside them. Ours find ours first for the same reason, so
# board.h and demo.h may exist in both folders.
get_filename_component(web "${CMAKE_CURRENT_LIST_DIR}/../../esp32-web/main" ABSOLUTE)

# Only the S3 can be a USB host, so a keyboard can only be plugged in there
set(keyboard "")
set(sensor "")
set(keyboard_needs "")
if(IDF_TARGET STREQUAL "esp32s3")
    set(keyboard "midi_in.cpp" "port.cpp" "${web}/usb_midi.cpp")
    set(keyboard_needs usb)
    # The sensor of the ESP32 is another one, and nothing waits for it without a limit
    set(sensor "${web}/chip_sensor.cpp")
endif()

idf_component_register(
    SRCS
        "audio.cpp"
        "commands.cpp"
        "console.cpp"
        "demo.cpp"
        "engine.cpp"
        "keeper.cpp"
        "main.cpp"
        "member.cpp"
        "sound_table.cpp"
        "synth.cpp"
        "synth_web.cpp"
        "${web}/band_ear.cpp"
        "${web}/band_radio.cpp"
        "${web}/band_unit.cpp"
        "${web}/crash_trace.cpp"
        "${web}/health.cpp"
        "${web}/name_service.cpp"
        "${web}/portal.cpp"
        "${web}/status_light.cpp"
        "${web}/text.cpp"
        "${web}/unit.cpp"
        "${web}/util.cpp"
        "${web}/wifi.cpp"
        "${common}/band_protocol.cpp"
        "${common}/qsid_crc.cpp"
        ${keyboard}
        ${sensor}
    INCLUDE_DIRS "." "${web}" "${common}"
    REQUIRES
        amy
        app_update
        esp_app_format
        esp_driver_gpio
        esp_driver_i2s
        esp_driver_rmt
        esp_driver_uart
        esp_event
        esp_http_server
        esp_netif
        esp_timer
        esp_wifi
        json
        lwip
        nvs_flash
        ${keyboard_needs}
)

target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wall -Wextra)
# ESP-IDF shortens the paths in __FILE__ only inside this project, and these folders lie beside it.
# Without this the image would carry the path of the computer it was built on, see tools/check_image.py
target_compile_options(${COMPONENT_LIB} PRIVATE "-fmacro-prefix-map=${web}=esp32-web/main" "-fmacro-prefix-map=${common}=common")
# The names of this instrument on its own hotspot and on the network of a main board. Open for the
# owner, see README.md
target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_HOST_NAME="quantumsynth" QSID_HOTSPOT_PREFIX="QuantumSynth-")
# A crash stops the sound and leaves a trace first (audio.cpp and crash_trace.cpp), and the wait for the
# temperature sensor has an end (chip_sensor.cpp). tools/check_wraps.py of host/esp32-web looks whether it worked
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
if(sensor)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=temp_sensor_get_raw_value" "-Wl,--wrap=temp_sensor_sync_tsens_idx")
endif()
if(QSID_UPSTREAM_SOUNDS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_UPSTREAM_SOUNDS)
endif()
