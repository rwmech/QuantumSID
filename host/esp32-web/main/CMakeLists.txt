# CMakeLists.txt
# Description: sources and component requirements of the web player and MIDI host
# Status: complete
# Required: ESP-IDF 5.4.0, common/ from this repo, tools/build_web.py run first
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

get_filename_component(common "${CMAKE_CURRENT_LIST_DIR}/../../../common" ABSOLUTE)

idf_component_register(
    SRCS
        "demo.cpp"
        "library.cpp"
        "link.cpp"
        "main.cpp"
        "mapping.cpp"
        "midi.cpp"
        "name_service.cpp"
        "player.cpp"
        "portal.cpp"
        "profile.cpp"
        "profiles.cpp"
        "settings.cpp"
        "sound.cpp"
        "stats.cpp"
        "storage.cpp"
        "text.cpp"
        "usb_midi.cpp"
        "util.cpp"
        "web.cpp"
        "wifi.cpp"
        "generated/web_files.cpp"
        "${common}/qsid_crc.cpp"
        "${common}/qsid_frame.cpp"
        "${common}/qsid_instrument.cpp"
        "${common}/qsid_presets.cpp"
        "${common}/qsid_protocol.cpp"
    INCLUDE_DIRS "." "${common}"
    REQUIRES
        app_update
        esp_app_format
        esp_driver_gpio
        esp_driver_tsens
        esp_driver_uart
        esp_event
        esp_http_server
        esp_littlefs
        esp_netif
        esp_timer
        esp_wifi
        json
        lwip
        nvs_flash
        spi_flash
        usb
)

target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wall -Wextra)
