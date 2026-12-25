# CMakeLists.txt
# Description: sources and component requirements of the web player and MIDI host
# Status: complete
# Required: ESP-IDF 5.4.0, common/ from this repo, tools/build_web.py run first
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

get_filename_component(common "${CMAKE_CURRENT_LIST_DIR}/../../../common" ABSOLUTE)

# The part of the engine that runs a tune without sound, for lengths.cpp. reSID stays out.
get_filename_component(engine "${CMAKE_CURRENT_LIST_DIR}/../../../engine" ABSOLUTE)
set(silent_engine
    "${engine}/c64.cpp"
    "${engine}/player.cpp"
    "${engine}/psid.cpp"
    "${engine}/silent_sid.cpp"
    "${engine}/tune_length.cpp"
)

set(shared
    "band_radio.cpp"
    "chip_sensor.cpp"
    "crash_trace.cpp"
    "health.cpp"
    "mapping.cpp"
    "name_service.cpp"
    "portal.cpp"
    "settings.cpp"
    "stats.cpp"
    "status_light.cpp"
    "text.cpp"
    "usb_midi.cpp"
    "util.cpp"
    "web.cpp"
    "wifi.cpp"
    "${common}/band_protocol.cpp"
    "${common}/qsid_crc.cpp"
    "${common}/qsid_instrument.cpp"
)

if(QSID_FAULT_TEST)  # crashes on purpose, see tools/crash/README.md. Off in every normal image
    list(APPEND shared "fault_test.cpp")
endif()

# One of two firmwares, see platformio.ini. The requirements are the same for both, because
# ESP-IDF reads them at a time when it does not know this variable yet.
if(QSID_MAIN_BOARD)
    set(main_board "${CMAKE_CURRENT_LIST_DIR}/../main_board")
    set(silent_engine)
    set(own
        "${main_board}/band_json.cpp"
        "${main_board}/conductor.cpp"
        "${main_board}/errand.cpp"
        "${main_board}/knobs.cpp"
        "${main_board}/loop_task.cpp"
        "${main_board}/looping.cpp"
        "${main_board}/loops/loop_json.cpp"
        "${main_board}/loops/song_edit.cpp"
        "${main_board}/loops/song_json.cpp"
        "${main_board}/loops/song_list.cpp"
        "${main_board}/main.cpp"
        "${main_board}/notation.cpp"
        "${main_board}/setups.cpp"
        "${main_board}/stage.cpp"
        "${main_board}/generated/web_files.cpp"
        "net_memory.cpp"
        "storage.cpp"
        "${common}/band_looper.cpp"
        "${common}/band_pattern.cpp"
        "${common}/band_song.cpp"
        "${common}/band_midi_file.cpp"
    )
else()
    set(main_board)
    set(own
        "band_ear.cpp"
        "band_unit.cpp"
        "demo.cpp"
        "length.cpp"
        "lengths.cpp"
        "library.cpp"
        "link.cpp"
        "main.cpp"
        "midi.cpp"
        "mutes.cpp"
        "offers.cpp"
        "player.cpp"
        "profile.cpp"
        "profiles.cpp"
        "sid_unit.cpp"
        "sound.cpp"
        "storage.cpp"
        "unit.cpp"
        "generated/web_files.cpp"
        "${common}/qsid_frame.cpp"
        "${common}/qsid_presets.cpp"
        "${common}/qsid_protocol.cpp"
        ${silent_engine}
    )
endif()

idf_component_register(
    SRCS ${shared} ${own}
    INCLUDE_DIRS "." "${common}" "${engine}" ${main_board}  # in this order, engine/ has a player.h too
    REQUIRES
        app_update
        esp_app_format
        esp_driver_gpio
        esp_driver_rmt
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
target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_NO_RESID)
# Ours in front of ESP-IDF's: a crash leaves a trace first (crash_trace.cpp), and the wait for the
# temperature sensor has an end (chip_sensor.cpp). tools/check_wraps.py looks whether it worked
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler"
    "-Wl,--wrap=temp_sensor_get_raw_value" "-Wl,--wrap=temp_sensor_sync_tsens_idx")
if(QSID_FAULT_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_FAULT_TEST)
endif()
if(QSID_MAIN_BOARD)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE QSID_MAIN_BOARD)
    # What lwIP has to send waits in the external memory, see net_memory.cpp
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=mem_malloc")
    # The loops and the band run in tasks with 6 to 10 KB of stack. x = T() of something large builds
    # a T on the stack first, band_renew.h does it in place. The largest frame that is left has 1168.
    # For all of ours, as PlatformIO gives the options of one source file to every other one too
    target_compile_options(${COMPONENT_LIB} PRIVATE -Werror=frame-larger-than=1200)
else()
    # The rest of this firmware is built to be small to debug. Here the time is what counts.
    set_source_files_properties(${silent_engine} PROPERTIES COMPILE_OPTIONS "-O2")
endif()
