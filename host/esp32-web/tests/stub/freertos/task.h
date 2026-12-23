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
extern uint32_t fake_sleep;  // how long the task wanted to sleep when it threw Waits
extern bool fake_timeout;    // that time is over

#define pdMS_TO_TICKS(ms) (ms)
inline int xTaskCreatePinnedToCore(void (*run)(void *), const char *, int, void *, int, TaskHandle_t *task, int)
{
    static int handle;
    if (!fake_task) {  // the sound task is the first. Of any other the tests call what it calls
        fake_task = run;
    }
    if (task) {
        *task = &handle;
    }
    return pdTRUE;
}
inline void xTaskNotifyGive(TaskHandle_t) { fake_notes++; }
inline uint32_t ulTaskNotifyTake(int, uint32_t ticks)
{
    if (fake_notes == 0) {
        if (fake_timeout) {
            fake_timeout = false;
            return 0;
        }
        fake_sleep = ticks;
        throw Waits();
    }
    fake_notes = 0;
    return 1;
}
extern int64_t fake_time;  // us
struct TaskStatus_t {
    uint32_t ulRunTimeCounter;
};
inline uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 4321; }
enum eTaskState { eReady };
inline void vTaskGetInfo(TaskHandle_t, TaskStatus_t *s, int, eTaskState) { s->ulRunTimeCounter = static_cast<uint32_t>(fake_time); }
inline void vTaskDelay(uint32_t ms) { fake_time += ms * 1000LL; }
