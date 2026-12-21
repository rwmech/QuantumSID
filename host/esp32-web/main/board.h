/*
 * board.h
 * Description: pin map and fixed limits for the ESP32-S3 N16R8 host board
 * Status: complete
 * Required: ESP-IDF 5.4 (driver/gpio.h)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"

// Link to the sound module. GPIO19 and 20 are the USB MIDI port and GPIO33 to 37
// belong to the octal PSRAM, so neither may be used here.
constexpr uart_port_t kModuleUart = UART_NUM_1;
constexpr gpio_num_t kPinModuleRx = GPIO_NUM_16;
constexpr gpio_num_t kPinModuleTx = GPIO_NUM_17;
constexpr gpio_num_t kPinModuleBusy = GPIO_NUM_18;
constexpr int kModuleBaud = 1000000;
constexpr int kPinLight = 48;  // the RGB light on the board

// Task placement. Wi-Fi and the web server stay on core 0, the key-to-module
// path has core 1 to itself.
constexpr int kCoreWeb = 0;
constexpr int kCoreMidi = 1;
constexpr int kPrioUsbLib = 20;
constexpr int kPrioUsbClient = 21;
constexpr int kPrioLinkRx = 19;
constexpr int kPrioBand = 18;
constexpr int kPrioLoops = 17;  // of the main board, after its radio
constexpr int kPrioLink = 8;
constexpr int kPrioSound = 7;
constexpr int kPrioPlayer = 6;
constexpr int kPrioWeb = 5;
constexpr int kPrioHouse = 3;
// Working out how long tunes are takes whatever time is left over. On the core of the web
// page, where everything else goes first, and not on the one that carries the keys.
constexpr int kPrioLengths = 1;
