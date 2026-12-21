/*
 * board.h
 * Description: pins and task placement of the synth unit, for an ESP32-S3 N16R8 and for an
 *              original ESP32 without PSRAM
 * Status: complete
 * Required: ESP-IDF 5.4
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"
#include "sdkconfig.h"

#ifdef CONFIG_IDF_TARGET_ESP32
// MAX98357A. Side by side on the usual boards with 30 and 38 pins. Not for the amplifier: 6 to 11
// are the flash, 0, 2, 5, 12 and 15 decide how the chip starts, 34 to 39 are inputs only, 1 and 3
// are the console, 16 and 17 the PSRAM of a WROVER
constexpr gpio_num_t kPinLrclk = GPIO_NUM_25;
constexpr gpio_num_t kPinBclk = GPIO_NUM_26;
constexpr gpio_num_t kPinDin = GPIO_NUM_27;
constexpr int kPinLight = -1;  // these boards have no RGB light
#else
// MAX98357A. GPIO19 and 20 are the USB port for the keyboard, GPIO33 to 37 belong to the PSRAM
constexpr gpio_num_t kPinBclk = GPIO_NUM_4;
constexpr gpio_num_t kPinLrclk = GPIO_NUM_5;
constexpr gpio_num_t kPinDin = GPIO_NUM_6;
constexpr int kPinLight = 48;  // the RGB light on the board
#endif

constexpr uart_port_t kConsole = UART_NUM_0;

// The two audio tasks go before everything, like AMY's own. The USB tasks of the keyboard run
// on core 1 with priority 20 and 21, and the task of the band with 18, all set in
// host/esp32-web/main/board.h, which the files from there find beside them. The page and the
// housekeeping are on core 0 with the Wi-Fi.
constexpr int kPrioAudio = 24;
constexpr int kPrioPlayer = 12;
constexpr int kPrioWeb = 5;
constexpr int kPrioConsole = 3;
constexpr int kPrioHouse = 2;
constexpr int kCorePlayer = 0;
constexpr int kCoreRest = 0;
