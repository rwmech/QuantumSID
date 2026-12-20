/*
 * din_out.h
 * Description: the 5-pin MIDI OUT socket, 31250 baud on a UART
 * Status: complete, tested on a PC with a made-up UART, not yet run on hardware
 * Required: ESP-IDF 5.4 (esp_driver_uart, esp_driver_gpio), board.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "port.h"

namespace din_out {

bool start();
void wake();  // there is something to send. From any task

// What gear.cpp provides, called from the task of the socket. False if nothing waits
bool on_next(Message &out);

}  // namespace din_out
