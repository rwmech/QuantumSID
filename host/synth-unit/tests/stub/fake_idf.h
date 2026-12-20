/*
 * fake_idf.h
 * Description: as much of ESP-IDF as main/synth.cpp uses, for the tests on a PC. One task, and a
 *              clock that only moves while that task waits
 * Status: complete
 * Required: synth_test.cpp, which has the variables
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

namespace fake {
extern uint32_t now_ms;
extern void (*task)(void *);
void wait(int ms);  // moves the clock, runs what is due and throws Done at the end
struct Done {};
}  // namespace fake

// Log lines go to stderr, which run.py hides. What the code prints itself stays visible
#define ESP_LOGE(tag, ...) ((void)(tag), fprintf(stderr, __VA_ARGS__), fprintf(stderr, "\n"))
#define ESP_LOGW(tag, ...) ((void)(tag), fprintf(stderr, __VA_ARGS__), fprintf(stderr, "\n"))

inline int64_t esp_timer_get_time() { return fake::now_ms * 1000ll; }

using gpio_num_t = int;
using uart_port_t = int;
enum { GPIO_NUM_4 = 4, GPIO_NUM_5, GPIO_NUM_6 };
enum { UART_NUM_0 };

using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) (void)(lock)
#define portEXIT_CRITICAL(lock) (void)(lock)
#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)

struct FakeQueue {
    size_t length, size;
    std::deque<std::vector<char>> waiting;
};
using QueueHandle_t = FakeQueue *;

inline QueueHandle_t xQueueCreate(int length, int size) { return new FakeQueue{size_t(length), size_t(size), {}}; }

inline int xQueueSend(QueueHandle_t q, const void *item, int)
{
    if (q->waiting.size() >= q->length) return 0;
    const char *from = static_cast<const char *>(item);
    q->waiting.emplace_back(from, from + q->size);
    return pdTRUE;
}

inline int xQueueReceive(QueueHandle_t q, void *item, int ticks)
{
    if (q->waiting.empty() && ticks) fake::wait(ticks);
    if (q->waiting.empty()) return 0;
    memcpy(item, q->waiting.front().data(), q->size);
    q->waiting.pop_front();
    return pdTRUE;
}

inline int uxQueueMessagesWaiting(QueueHandle_t q) { return static_cast<int>(q->waiting.size()); }
inline void xQueueReset(QueueHandle_t q) { q->waiting.clear(); }
inline void vTaskDelay(int ticks) { fake::wait(ticks); }

inline int xTaskCreatePinnedToCore(void (*task)(void *), const char *, int, void *, int, void *, int)
{
    fake::task = task;
    return pdPASS;
}
