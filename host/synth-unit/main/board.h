/*
 * board.h
 * Description: pins and task placement of the synth unit, ESP32-S3 N16R8
 * Status: complete
 * Required: ESP-IDF 5.4
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"

// MAX98357A. GPIO19 and 20 are the USB port for the keyboard, GPIO33 to 37 belong to the PSRAM
constexpr gpio_num_t kPinBclk = GPIO_NUM_4;
constexpr gpio_num_t kPinLrclk = GPIO_NUM_5;
constexpr gpio_num_t kPinDin = GPIO_NUM_6;
constexpr int kPinLight = 48;  // the RGB light on the board

constexpr uart_port_t kConsole = UART_NUM_0;

// The two audio tasks go before everything, like AMY's own. The USB tasks of the keyboard run
// on core 1 with priority 20 and 21, set in host/esp32-web/main/board.h.
constexpr int kPrioAudio = 24;
constexpr int kPrioPlayer = 12;
constexpr int kPrioConsole = 3;
constexpr int kCorePlayer = 0;
