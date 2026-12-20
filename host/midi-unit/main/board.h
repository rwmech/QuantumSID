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

#include "driver/gpio.h"
#include "driver/uart.h"

// GPIO19 and 20 are the USB port for the gear, GPIO33 to 37 belong to the PSRAM, 43 and 44 to the
// console. The other units use 4 to 6 and 16 to 18. GPIO15 is left free for a MIDI IN socket.
constexpr uart_port_t kDinUart = UART_NUM_1;
constexpr gpio_num_t kPinDin = GPIO_NUM_7;
constexpr int kDinBaud = 31250;
constexpr int kPinLight = 48;  // the RGB light on the board

constexpr uart_port_t kConsole = UART_NUM_0;

// The way to the gear has core 1 to itself, the radio gets core 0 later
constexpr int kCoreOut = 1;
constexpr int kCoreRest = 0;
constexpr int kPrioUsbClient = 21;
constexpr int kPrioUsbLib = 20;
constexpr int kPrioDin = 19;
constexpr int kPrioConsole = 3;
constexpr int kPrioHouse = 2;
