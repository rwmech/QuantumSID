/*
 * util.h
 * Description: power-loss-safe file writing, small lock helper, objects in the external memory
 * Status: complete
 * Required: ESP-IDF 5.4 (FreeRTOS)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <new>
#include <string>
#include <vector>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "text.h"

// Mutex with priority inheritance and a scope guard. Created on first use is not
// safe across tasks, so every Lock is a global built before the tasks start.
class Lock {
public:
    Lock() : handle_(xSemaphoreCreateRecursiveMutexStatic(&storage_)) {}
    void take() { xSemaphoreTakeRecursive(handle_, portMAX_DELAY); }
    bool try_take() { return xSemaphoreTakeRecursive(handle_, 0) == pdTRUE; }  // never waits
    void give() { xSemaphoreGiveRecursive(handle_); }

private:
    StaticSemaphore_t storage_;
    SemaphoreHandle_t handle_;
};

class Guard {
public:
    explicit Guard(Lock &l) : lock_(l) { lock_.take(); }
    ~Guard() { lock_.give(); }
    Guard(const Guard &) = delete;
    Guard &operator=(const Guard &) = delete;

private:
    Lock &lock_;
};

// For what is large and no radio, DMA or interrupt touches: built in the external memory, and in
// the internal one only if there is no other. It stays for good. For globals too: the external
// memory is there before they are built.
// The heap (TLSF in ESP-IDF 5.4) hands out a large block rounded up to 1/32 of its size class:
// 6,202,336 bytes for the loops of the main board took 6,291,456. Asked again for the same size it
// trims the block in place and gives the rest back, see host/esp32-web/main_board/README.md.
template <typename T, typename... Args>
T &in_psram(Args &&...args)
{
    void *room = heap_caps_calloc(1, sizeof(T), MALLOC_CAP_SPIRAM);
    if (room) {
        void *const trimmed = heap_caps_realloc(room, sizeof(T), MALLOC_CAP_SPIRAM);
        room = trimmed ? trimmed : room;  // the same place, as a smaller size never moves it
    }
    if (!room) {
        room = calloc(1, sizeof(T));
        ESP_ERROR_CHECK(room ? ESP_OK : ESP_ERR_NO_MEM);
    }
    return *new (room) T{static_cast<Args &&>(args)...};
}

// Writes to a temporary name on the same file system, then renames. After a power
// loss the old file or the new file is there, never half of one.
bool write_file_atomic(const char *path, const void *data, size_t len);

// Reads a whole file. Fails if it is larger than max.
bool read_file(const char *path, std::string &out, size_t max);
