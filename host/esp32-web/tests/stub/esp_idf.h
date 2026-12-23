/*
 * esp_idf.h
 * Description: the small pieces of ESP-IDF that sound.cpp, storage.cpp and profiles.cpp call, for a PC
 * Status: complete, only what main/ uses in the tests
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <stdlib.h>

#include <map>
#include <string>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
constexpr esp_err_t ESP_ERR_NO_MEM = 0x101;
constexpr esp_err_t ESP_ERR_INVALID_SIZE = 0x104;
inline const char *esp_err_to_name(esp_err_t) { return "an error"; }
#define ESP_ERROR_CHECK(x) do { if ((x) != ESP_OK) abort(); } while (0)

// The log is not looked at. The arguments still count as used.
template <typename... T>
void no_log(const T &...) {}
#define ESP_LOGI(...) no_log(__VA_ARGS__)
#define ESP_LOGW(...) no_log(__VA_ARGS__)
#define ESP_LOGE(...) no_log(__VA_ARGS__)

#define MALLOC_CAP_SPIRAM 0
inline void *heap_caps_calloc(size_t n, size_t size, int) { return calloc(n, size); }
inline void *heap_caps_realloc(void *p, size_t size, int) { return realloc(p, size); }
inline int fake_blocks = 0;        // taken with heap_caps_malloc() and not given back
inline bool fake_no_memory = false;
inline void *heap_caps_malloc(size_t size, int)
{
    fake_blocks += !fake_no_memory;
    return fake_no_memory ? nullptr : malloc(size);
}
inline void heap_caps_free(void *p)
{
    fake_blocks -= p != nullptr;
    free(p);
}

// Settings memory that is always empty, or takes numbers of 16 bits once a test sets fake_nvs
using nvs_handle_t = int;
enum { NVS_READONLY, NVS_READWRITE };
inline bool fake_nvs = false;
inline bool fake_nvs_full = false;  // it opens, but takes nothing
inline std::map<std::string, int16_t> fake_numbers;
inline esp_err_t nvs_open(const char *, int, nvs_handle_t *) { return fake_nvs ? ESP_OK : ESP_FAIL; }
inline void nvs_close(nvs_handle_t) {}
inline esp_err_t nvs_commit(nvs_handle_t) { return fake_nvs ? ESP_OK : ESP_FAIL; }
inline esp_err_t nvs_erase_key(nvs_handle_t, const char *) { return ESP_FAIL; }
inline esp_err_t nvs_get_u8(nvs_handle_t, const char *, uint8_t *) { return ESP_FAIL; }
inline esp_err_t nvs_set_u8(nvs_handle_t, const char *, uint8_t) { return ESP_FAIL; }
inline esp_err_t nvs_get_i16(nvs_handle_t, const char *, int16_t *) { return ESP_FAIL; }
inline esp_err_t nvs_set_i16(nvs_handle_t, const char *key, int16_t value)
{
    if (!fake_nvs || fake_nvs_full) {
        return ESP_FAIL;
    }
    fake_numbers[key] = value;
    return ESP_OK;
}
inline esp_err_t nvs_get_i32(nvs_handle_t, const char *, int32_t *) { return ESP_FAIL; }
inline esp_err_t nvs_set_i32(nvs_handle_t, const char *, int32_t) { return ESP_FAIL; }

// The file system of fake_files.h
struct esp_vfs_littlefs_conf_t {
    const char *base_path;
    const char *partition_label;
    bool format_if_mount_failed;
};
esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t *);
esp_err_t esp_vfs_littlefs_unregister(const char *);
bool esp_littlefs_mounted(const char *);
esp_err_t esp_littlefs_format(const char *);
inline size_t fake_used = 0;  // of 12000000
inline int fake_counts = 0;   // how often somebody asked
extern int fake_held;         // of freertos/semphr.h
inline int fake_held_then = 0;  // locks held by whoever asked, the most since a test set it to 0
inline esp_err_t esp_littlefs_info(const char *, size_t *total, size_t *used)
{
    *total = 12000000;
    *used = fake_used;
    fake_counts++;
    fake_held_then = fake_held > fake_held_then ? fake_held : fake_held_then;
    return ESP_OK;
}

// Why the board started
enum esp_reset_reason_t {
    ESP_RST_POWERON = 1,
    ESP_RST_SW = 3,
    ESP_RST_PANIC,
    ESP_RST_INT_WDT,
    ESP_RST_TASK_WDT,
    ESP_RST_WDT,
    ESP_RST_BROWNOUT = 9,
    ESP_RST_CPU_LOCKUP = 15
};
inline esp_reset_reason_t fake_reset = ESP_RST_POWERON;
inline esp_reset_reason_t esp_reset_reason() { return fake_reset; }
#define RTC_NOINIT_ATTR

// Pins and ports, only their names
enum gpio_num_t { GPIO_NUM_16 = 16, GPIO_NUM_17, GPIO_NUM_18 };
enum uart_port_t { UART_NUM_1 = 1 };
