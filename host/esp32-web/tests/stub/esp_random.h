/*
 * esp_random.h
 * Description: stands in for the one of ESP-IDF in the PC tests: the same numbers each time
 * Status: complete, only what main/ uses in the tests
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

inline uint32_t esp_random()
{
    static uint32_t state = 1;
    state = state * 1103515245u + 12345u;
    return state >> 8;
}
