/*
 * FreeRTOS.h
 * Description: stands in for FreeRTOS in the PC tests, where there is one task
 * Status: complete, only what main/midi.cpp and main/util.h use
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define portMAX_DELAY 0xffffffffu
#define pdTRUE 1
#define pdFALSE 0
using TickType_t = uint32_t;
