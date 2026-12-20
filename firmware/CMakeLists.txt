# CMakeLists.txt
# Builds the QuantumSID RP2350 image. Run build.py, which finds the tools and
# makes the UF2; this file alone leaves an ELF and a BIN.
# Status: complete
# Required libraries: pico-sdk 2.1.1 in third_party/pico-sdk, ARM GCC 14, Ninja
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.22)

set(QUANTUMSID_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
set(PICO_SDK_PATH ${QUANTUMSID_ROOT}/third_party/pico-sdk)
set(PICO_BOARD waveshare_rp2350_zero)
# The board file says 4 MB. Waveshare's schematic shows a 2 MB chip, so link for 2.
set(PICO_FLASH_SIZE_BYTES 2097152)
# No host compiler here, so the SDK cannot build its own tools; and nothing may be
# downloaded during a build.
set(PICO_NO_PICOTOOL 1)
set(FETCHCONTENT_FULLY_DISCONNECTED ON)

include(${PICO_SDK_PATH}/pico_sdk_init.cmake)

project(quantumsid C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)

pico_sdk_init()

set(FIRMWARE_SOURCES
    src/audio_core.cpp
    src/audio_out.cpp
    src/board_info.cpp
    src/console.cpp
    src/fault.cpp
    src/fault_handlers.cpp
    src/host_link.cpp
    src/main.cpp
    src/sound_names.cpp
    src/status_led.cpp
    src/temperature.cpp
    src/test_tone.cpp
)

# Frame codec, protocol and instrument tables, shared with the host.
file(GLOB SHARED_SOURCES CONFIGURE_DEPENDS ${QUANTUMSID_ROOT}/common/*.cpp)

file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS
    ${QUANTUMSID_ROOT}/engine/*.cpp
    ${QUANTUMSID_ROOT}/third_party/resid16/*.cc)

add_executable(quantumsid ${FIRMWARE_SOURCES} ${SHARED_SOURCES} ${ENGINE_SOURCES})
target_include_directories(quantumsid PRIVATE
    ${QUANTUMSID_ROOT}/common
    ${QUANTUMSID_ROOT}/engine
    ${QUANTUMSID_ROOT}/third_party/resid16)

# Only for the files in firmware/: the SDK compiles its own sources into the same target.
set_source_files_properties(${FIRMWARE_SOURCES} PROPERTIES COMPILE_OPTIONS
    "-Wall;-Wextra;-Wshadow;-Wconversion;-Wundef;-Wdouble-promotion;-Wold-style-cast")

# ON copies the whole image, code and tables, to RAM at start. The render path then
# never waits for flash, and a later write to flash cannot stall it. OFF leaves code
# and tables in flash, behind the 16 KB XIP cache. firmware/README.md has the sizes.
option(QUANTUMSID_RUN_FROM_RAM "Run all code and tables from RAM" ON)
if (QUANTUMSID_RUN_FROM_RAM)
    pico_set_binary_type(quantumsid copy_to_ram)
endif()

target_compile_definitions(quantumsid PRIVATE
    PICO_FLASH_SIZE_BYTES=${PICO_FLASH_SIZE_BYTES}
    PICO_PANIC_FUNCTION=qs_panic
    PICO_USE_STACK_GUARDS=1
    PICO_STACK_SIZE=0x1000
    PICO_PRINTF_SUPPORT_FLOAT=0      # nothing here prints one, and the code for it calls itself
    PICO_CORE1_STACK_SIZE=0          # audio_core.cpp brings its own
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=1000
    USBD_MANUFACTURER="Robert Mech"
    USBD_PRODUCT="QuantumSID"
)

target_link_libraries(quantumsid PRIVATE
    pico_stdlib
    pico_multicore
    pico_stdio_usb
    hardware_adc
    hardware_clocks
    hardware_dma
    hardware_flash
    hardware_irq
    hardware_pio
    hardware_sync
    hardware_timer
    hardware_uart
    hardware_vreg
    hardware_watchdog
)

# GP0 and GP1 belong to the host link, so nothing of the SDK's may print there.
pico_enable_stdio_uart(quantumsid 0)

pico_add_bin_output(quantumsid)
pico_add_map_output(quantumsid)
