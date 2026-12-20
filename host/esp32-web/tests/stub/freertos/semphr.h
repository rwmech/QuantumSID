/*
 * semphr.h
 * Description: locks that count how often they are taken, and know which one was taken last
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
extern int fake_held;   // held right now, all locks together
inline SemaphoreHandle_t fake_newest = nullptr;  // the one taken last

inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutexStatic(StaticSemaphore_t *s)
{
    s->depth = 0;
    return s;
}
inline bool fake_busy = false;  // another task has every lock, for who does not want to wait
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t s, uint32_t wait)
{
    if (fake_busy && wait == 0) {
        return pdFALSE;
    }
    s->depth++;
    fake_newest = s;
    fake_locks++;
    fake_held++;
    return pdTRUE;
}
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t s)
{
    s->depth--;
    fake_held--;
}
