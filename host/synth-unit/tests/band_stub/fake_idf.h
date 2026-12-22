/*
 * fake_idf.h
 * Description: the clock, the lock and the settings store of ESP-IDF for tests/band_test.cpp. Taken
 *              from the one of the MIDI bridge, without its tasks, which nothing here needs
 * Status: complete, only what the band test uses
 * Required: C++17
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <string>

namespace sim {
inline int64_t g_now = 1000000;  // microseconds. Only the test moves it
inline int g_locks_held = 0;
}  // namespace sim

using esp_err_t = int;
constexpr int ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NO_MEM = 0x101, ESP_ERR_INVALID_STATE = 0x103, ESP_ERR_NOT_FOUND = 0x105;
inline const char *esp_err_to_name(int) { return "error"; }
template <typename... All>
void fake_log(const All &...)
{
}
#define ESP_LOGI fake_log
#define ESP_LOGW fake_log
#define ESP_LOGE fake_log
#define ESP_ERROR_CHECK(what) \
    do {                      \
        if (what) abort();    \
    } while (0)

constexpr int MALLOC_CAP_SPIRAM = 1 << 10;
inline void *heap_caps_calloc(size_t count, size_t size, uint32_t) { return calloc(count, size); }
inline void *heap_caps_realloc(void *p, size_t size, uint32_t) { return realloc(p, size); }

inline int64_t esp_timer_get_time() { return sim::g_now; }

using TickType_t = uint32_t;
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(ms) (static_cast<TickType_t>(ms))
#define pdPASS 1
#define pdTRUE 1

struct StaticSemaphore_t {};
using SemaphoreHandle_t = StaticSemaphore_t *;
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutexStatic(StaticSemaphore_t *s) { return s; }
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t, TickType_t)
{
    sim::g_locks_held++;
    return pdTRUE;
}
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t) { sim::g_locks_held--; }

// The settings store. What is set counts after the commit
using nvs_handle_t = int;
constexpr int NVS_READONLY = 0, NVS_READWRITE = 1;
namespace fake_nvs {
inline std::map<std::string, std::string> kept, fresh;
inline int commits = 0;
inline bool broken = false;
}  // namespace fake_nvs
inline int nvs_open(const char *, int mode, nvs_handle_t *)
{
    return fake_nvs::broken || (mode == NVS_READONLY && fake_nvs::kept.empty()) ? ESP_FAIL : ESP_OK;
}
inline int nvs_get_u8(nvs_handle_t, const char *key, uint8_t *out)
{
    const auto at = fake_nvs::kept.find(key);
    if (at == fake_nvs::kept.end() || at->second.size() != 1) return ESP_FAIL;
    *out = static_cast<uint8_t>(at->second[0]);
    return ESP_OK;
}
inline int nvs_set_u8(nvs_handle_t, const char *key, uint8_t value)
{
    fake_nvs::fresh[key] = std::string(1, static_cast<char>(value));
    return ESP_OK;
}
inline int nvs_commit(nvs_handle_t)
{
    if (fake_nvs::broken) return ESP_FAIL;
    fake_nvs::kept = fake_nvs::fresh;
    fake_nvs::commits++;
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t) {}

inline size_t strlcpy(char *to, const char *from, size_t size)
{
    const size_t n = strlen(from);
    if (size) {
        const size_t m = std::min(n, size - 1);
        memcpy(to, from, m);
        to[m] = 0;
    }
    return n;
}
