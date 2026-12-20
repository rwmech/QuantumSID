# CMakeLists.txt
# Description: sources and component requirements of the MIDI bridge
# Status: complete
# Required: ESP-IDF 5.4.0, main/ of host/esp32-web
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

# The light and the text helpers are used from where they are. Our own files find our board.h
# first, because they name it in quotes and it lies beside them.
get_filename_component(web "${CMAKE_CURRENT_LIST_DIR}/../../esp32-web/main" ABSOLUTE)

idf_component_register(
    SRCS
        "bridge.cpp"
        "commands.cpp"
        "console.cpp"
        "descriptors.cpp"
        "din_out.cpp"
        "gear.cpp"
        "main.cpp"
        "packets.cpp"
        "port.cpp"
        "usb_gear.cpp"
        "${web}/status_light.cpp"
        "${web}/text.cpp"
    INCLUDE_DIRS "." "${web}"
    REQUIRES
        esp_app_format
        esp_driver_gpio
        esp_driver_rmt
        esp_driver_uart
        esp_timer
        nvs_flash
        usb
)

target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wall -Wextra)
