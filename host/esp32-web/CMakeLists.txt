# CMakeLists.txt
# Description: ESP-IDF project file for the QuantumSID web player and MIDI host
# Status: complete
# Required: ESP-IDF 5.4.0
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "0.1.0")
if(QSID_FAULT_TEST)
    set(PROJECT_VER "0.1.0-fault")  # so that the page shows which image this is
endif()
# The compiler crashes on a file of this one again and again, and nobody here needs it. If you copy
# this file for an instrument with a display, delete the next line
set(EXCLUDE_COMPONENTS esp_lcd)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# A board only takes an update with its own name in it, see check_image() in main/web.cpp
if(QSID_MAIN_BOARD)
    list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.defaults" "main_board/sdkconfig.defaults")
    project(quantumsid-main)
else()
    project(quantumsid-web)
endif()
