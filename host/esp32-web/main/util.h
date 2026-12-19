/*
 * util.h
 * Description: JSON writer, text clean-up, power-loss-safe file writing, small lock helper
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

// Appends JSON to a string. Strings must be valid UTF-8 (see clean_utf8 and
// latin1_to_utf8); quotes, backslashes and control characters are escaped here.
class Json {
public:
    Json &obj(const char *key = nullptr) { return open(key, '{'); }
    Json &arr(const char *key = nullptr) { return open(key, '['); }
    Json &end_obj() { return close('}'); }
    Json &end_arr() { return close(']'); }
    Json &num(const char *key, long long v);
    Json &num(long long v) { return num(nullptr, v); }
    Json &flag(const char *key, bool v);
    Json &str(const char *key, const char *v);
    Json &str(const char *key, const std::string &v) { return str(key, v.c_str()); }
    Json &str(const std::string &v) { return str(nullptr, v.c_str()); }
    const std::string &text() const { return out_; }
    std::string take() { return std::move(out_); }
    size_t size() const { return out_.size(); }
    void clear() { out_.clear(); }

private:
    Json &open(const char *key, char c);
    Json &close(char c);
    void lead(const char *key);
    void quote(const char *s);
    std::string out_;
    bool comma_ = false;
};

// A .sid text field: up to len bytes of Latin-1, not always terminated.
std::string latin1_to_utf8(const uint8_t *p, size_t len);

// Drops bytes that are not valid UTF-8 and control characters, trims spaces at both
// ends and cuts at max_bytes on a character boundary.
std::string clean_utf8(const char *s, size_t max_bytes);

// Percent-decodes a URL query value.
std::string url_decode(const char *s);

// Writes to a temporary name on the same file system, then renames. After a power
// loss the old file or the new file is there, never half of one.
bool write_file_atomic(const char *path, const void *data, size_t len);

// Reads a whole file. Fails if it is larger than max.
bool read_file(const char *path, std::string &out, size_t max);
