/*
 * task.h
 * Description: tasks for the PC tests: the test runs one by hand until it would wait
 * Status: complete, only what main/ uses in the tests
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "freertos/FreeRTOS.h"

using TaskHandle_t = int *;
struct Waits {};  // thrown where the task would sleep

extern void (*fake_task)(void *);
extern int fake_notes;  // notifications nobody has taken yet

#define pdMS_TO_TICKS(ms) (ms)
inline int xTaskCreatePinnedToCore(void (*run)(void *), const char *, int, void *, int, TaskHandle_t *task, int)
{
    static int handle;
    fake_task = run;
    *task = &handle;
    return pdTRUE;
}
inline void xTaskNotifyGive(TaskHandle_t) { fake_notes++; }
inline uint32_t ulTaskNotifyTake(int, uint32_t)
{
    if (fake_notes == 0) {
        throw Waits();
    }
    fake_notes = 0;
    return 1;
}
inline void vTaskDelay(uint32_t) {}
