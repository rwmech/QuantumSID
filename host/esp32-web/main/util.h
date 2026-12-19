/*
 * util.h
 * Description: power-loss-safe file writing, small lock helper
 * Status: complete
 * Required: ESP-IDF 5.4 (FreeRTOS)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "text.h"

// Mutex with priority inheritance and a scope guard. Created on first use is not
// safe across tasks, so every Lock is a global built before the tasks start.
class Lock {
public:
    Lock() : handle_(xSemaphoreCreateRecursiveMutexStatic(&storage_)) {}
    void take() { xSemaphoreTakeRecursive(handle_, portMAX_DELAY); }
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

// Writes to a temporary name on the same file system, then renames. After a power
// loss the old file or the new file is there, never half of one.
bool write_file_atomic(const char *path, const void *data, size_t len);

// Reads a whole file. Fails if it is larger than max.
bool read_file(const char *path, std::string &out, size_t max);
