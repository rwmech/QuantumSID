/*
 * board.h
 * Description: pins and task placement of the MIDI bridge, ESP32-S3 N16R8
 * Status: complete
 * Required: ESP-IDF 5.4
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "driver/uart.h"

// GPIO19 and 20 are the USB port for the gear, GPIO33 to 37 belong to the PSRAM, 43 and 44 to the
// console. The other units use 4 to 6 and 16 to 18.
constexpr int kPinLight = 48;  // the RGB light on the board

constexpr uart_port_t kConsole = UART_NUM_0;

// The way to the gear is on core 1, with the task of the band below it (unit.cpp of host/esp32-web
// places that one by the board.h beside it: priority 18, core 1). Wi-Fi and the page are on core 0
constexpr int kCoreOut = 1;
constexpr int kCoreRest = 0;
constexpr int kPrioUsbClient = 21;
constexpr int kPrioUsbLib = 20;
constexpr int kPrioWeb = 5;
constexpr int kPrioConsole = 3;
constexpr int kPrioHouse = 2;
