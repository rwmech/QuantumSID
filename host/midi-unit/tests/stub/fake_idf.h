/*
 * fake_idf.h
 * Description: the tasks, the clock, the lock and the settings store of ESP-IDF for the PC tests
 * Status: complete, only what main/ uses
 * Required: C++17 with threads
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
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// The tasks are real threads of which one runs at a time, and the time only moves when all of them
// sleep. So a test has the same outcome every time.
namespace sim {

constexpr int64_t kNever = INT64_MAX;

struct Task {
    std::thread thread;
    int64_t wake = 0;
    bool runs = false;
};
inline std::mutex g_mutex;
inline std::condition_variable g_changed;
inline std::vector<std::unique_ptr<Task>> g_tasks;
inline thread_local Task *g_me = nullptr;
inline int64_t g_now = 1000000;
inline int g_locks_held = 0;
inline int g_slept_with_lock = 0;

inline void sleep_until(int64_t t)
{
    if (g_locks_held) g_slept_with_lock++;
    std::unique_lock<std::mutex> l(g_mutex);
    Task *me = g_me;
    me->wake = t;
    me->runs = false;
    g_changed.notify_all();
    g_changed.wait(l, [me] { return me->runs; });
}

inline Task *create(void (*run)(void *), void *arg)
{
    g_tasks.push_back(std::make_unique<Task>());
    Task *t = g_tasks.back().get();
    t->wake = g_now;
    t->thread = std::thread([=] {
        g_me = t;
        {
            std::unique_lock<std::mutex> l(g_mutex);
            g_changed.wait(l, [t] { return t->runs; });
        }
        run(arg);
        sleep_until(kNever);
    });
    return t;
}

// From the test: everybody works until then
inline void pass(int64_t us)
{
    const int64_t end = g_now + us;
    for (;;) {
        Task *next = nullptr;
        for (const auto &t : g_tasks) {
            if (t->wake <= end && (!next || t->wake < next->wake)) next = t.get();
        }
        if (!next) break;
        g_now = std::max(g_now, next->wake);
        std::unique_lock<std::mutex> l(g_mutex);
        next->runs = true;
        g_changed.notify_all();
        g_changed.wait(l, [next] { return !next->runs; });
    }
    g_now = std::max(g_now, end);
}

// A task that works and lets nobody else
inline void busy(int64_t us)
{
    if (g_me) g_now += us;
}

}  // namespace sim

using esp_err_t = int;
constexpr int ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NO_MEM = 0x101, ESP_ERR_INVALID_STATE = 0x103, ESP_ERR_NOT_FOUND = 0x105;
inline const char *esp_err_to_name(int) { return "error"; }
template <typename... All>
void fake_log(const All &...)
{
    sim::busy(2000);  // some 20 characters at 115200 baud
}
#define ESP_LOGI fake_log
#define ESP_LOGW fake_log
#define ESP_LOGE fake_log
#define ESP_INTR_FLAG_LEVEL1 2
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
using TaskHandle_t = sim::Task *;
inline int xTaskCreatePinnedToCore(void (*run)(void *), const char *, int, void *arg, int, TaskHandle_t *out, int)
{
    TaskHandle_t t = sim::create(run, arg);
    if (out) *out = t;
    return pdPASS;
}
inline void vTaskDelay(TickType_t ticks) { sim::sleep_until(sim::g_now + ticks * 1000LL); }
inline void vTaskDelete(TaskHandle_t) { sim::sleep_until(sim::kNever); }

struct StaticSemaphore_t {};
using SemaphoreHandle_t = StaticSemaphore_t *;
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutexStatic(StaticSemaphore_t *s) { return s; }
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t, TickType_t)
{
    sim::g_locks_held++;
    return pdTRUE;
}
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t) { sim::g_locks_held--; }

using uart_port_t = int;
constexpr int UART_NUM_0 = 0;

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
inline int nvs_get_blob(nvs_handle_t, const char *key, void *out, size_t *size)
{
    const auto at = fake_nvs::kept.find(key);
    if (at == fake_nvs::kept.end() || at->second.size() > *size) return ESP_FAIL;
    *size = at->second.size();
    memcpy(out, at->second.data(), *size);
    return ESP_OK;
}
inline int nvs_set_blob(nvs_handle_t, const char *key, const void *data, size_t size)
{
    fake_nvs::fresh[key] = std::string(static_cast<const char *>(data), size);
    return ESP_OK;
}
inline int nvs_commit(nvs_handle_t)
{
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
