/*
 * queue.h
 * Description: a queue without tasks
 * Status: complete, only what main/ uses in the tests
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <string.h>

#include <deque>
#include <vector>

#include "freertos/FreeRTOS.h"

struct FakeQueue {
    size_t length, size;
    std::deque<std::vector<char>> items;
};
using QueueHandle_t = FakeQueue *;

inline QueueHandle_t xQueueCreate(size_t length, size_t size) { return new FakeQueue{length, size, {}}; }
inline int xQueueSend(QueueHandle_t q, const void *item, uint32_t)
{
    if (q->items.size() >= q->length) {
        return 0;
    }
    const char *p = static_cast<const char *>(item);
    q->items.emplace_back(p, p + q->size);
    return pdTRUE;
}
inline size_t uxQueueSpacesAvailable(QueueHandle_t q) { return q->length - q->items.size(); }
extern int64_t fake_time;  // us
inline int xQueueReceive(QueueHandle_t q, void *item, uint32_t ms)
{
    if (q->items.empty()) {
        fake_time += ms * 1000LL;  // nobody else runs meanwhile
        return 0;
    }
    memcpy(item, q->items.front().data(), q->size);
    q->items.pop_front();
    return pdTRUE;
}
inline int xQueuePeek(QueueHandle_t q, void *item, uint32_t)
{
    if (q->items.empty()) {
        return 0;
    }
    memcpy(item, q->items.front().data(), q->size);
    return pdTRUE;
}
inline int xQueueReset(QueueHandle_t q)
{
    q->items.clear();
    return pdTRUE;
}
