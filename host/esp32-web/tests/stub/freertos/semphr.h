/*
 * semphr.h
 * Description: locks that count how often they are taken
 * Status: complete, only what main/midi.cpp and main/util.h use
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "freertos/FreeRTOS.h"

struct StaticSemaphore_t {
    int depth;
};
using SemaphoreHandle_t = StaticSemaphore_t *;
extern int fake_locks;  // taken since the test set it to 0

inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutexStatic(StaticSemaphore_t *s)
{
    s->depth = 0;
    return s;
}
inline void xSemaphoreTakeRecursive(SemaphoreHandle_t s, uint32_t)
{
    s->depth++;
    fake_locks++;
}
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t s) { s->depth--; }
