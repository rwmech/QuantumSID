# CMakeLists.txt
# Description: sources and component requirements of the MIDI bridge
# Status: complete
# Required: ESP-IDF 5.4.0, main/ of host/esp32-web, common/ of this repo
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

# The code of a unit, the radio, the Wi-Fi, the light and the text helpers are used from where they
# are. Our own files find our board.h first, because they name it in quotes and it lies beside
# them. Those of host/esp32-web find the one beside them in the same way.
get_filename_component(web "${CMAKE_CURRENT_LIST_DIR}/../../esp32-web/main" ABSOLUTE)
get_filename_component(common "${CMAKE_CURRENT_LIST_DIR}/../../../common" ABSOLUTE)

idf_component_register(
    SRCS
        "bridge.cpp"
        "bridge_web.cpp"
        "commands.cpp"
        "console.cpp"
        "descriptors.cpp"
        "gear.cpp"
        "keeper.cpp"
        "main.cpp"
        "member.cpp"
        "packets.cpp"
        "played.cpp"
        "port.cpp"
        "usb_gear.cpp"
        "${web}/band_ear.cpp"
        "${web}/band_radio.cpp"
        "${web}/band_unit.cpp"
        "${web}/chip_sensor.cpp"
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
    INCLUDE_DIRS "." "${web}" "${common}"
    REQUIRES
        app_update
        esp_app_format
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
        usb
)

target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wall -Wextra)
# ESP-IDF shortens the paths in __FILE__ only inside this project, and these folders lie beside it.
# Without this the image would carry the path of the computer it was built on, see tools/check_image.py
target_compile_options(${COMPONENT_LIB} PRIVATE "-fmacro-prefix-map=${web}=esp32-web/main" "-fmacro-prefix-map=${common}=common")
# A crash leaves a trace first (crash_trace.cpp), and the wait for the temperature sensor has an end
# (chip_sensor.cpp). tools/check_wraps.py of host/esp32-web looks whether it worked
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler"
    "-Wl,--wrap=temp_sensor_get_raw_value" "-Wl,--wrap=temp_sensor_sync_tsens_idx")
# The names of this instrument on its own hotspot and on the network of a main board
target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_HOST_NAME="quantummidi" QSID_HOTSPOT_PREFIX="QuantumMIDI-")
