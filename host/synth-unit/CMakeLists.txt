# CMakeLists.txt
# Description: ESP-IDF project file of the synth unit
# Status: complete
# Required: ESP-IDF 5.4.0
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "0.1.0")
# The compiler crashes on a file of this one again and again, and nobody here needs it. If you copy
# this file for an instrument with a display, delete the next line
set(EXCLUDE_COMPONENTS esp_lcd)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(quantumsid-synth)
