/*
 * storage.cpp
 * Description: mounts the LittleFS partition that holds tunes and sounds
 * Status: complete
 * Required: ESP-IDF 5.4, esp_littlefs (submodule in components/)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "storage.h"

#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <string>
#include <vector>

#include "app.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "util.h"

namespace storage {
namespace {

const char *TAG = "storage";
const char *kLabel = "tunes";
constexpr uint32_t kBlock = 4096;
volatile bool g_ok = false;
volatile bool g_tried = false;
Lock g_lock;  // nobody counts or writes while the file system is being replaced
std::atomic<uint32_t> g_total{0};
std::atomic<uint32_t> g_used{0};
std::atomic<bool> g_exact{false};  // nothing was written or removed since the last count

// Whole blocks, and one more for the directory entry. Too much rather than too little.
uint32_t on_disk(size_t bytes) { return (bytes / kBlock + 2) * kBlock; }

void count()
{
    Guard g(g_lock);
    g_exact = true;
    size_t total = 0, used = 0;
    if (g_ok && esp_littlefs_info(kLabel, &total, &used) == ESP_OK) {
        g_total = total;
        g_used = used;
    }
}

bool mount()
{
    esp_vfs_littlefs_conf_t conf = {};
    conf.base_path = "/fs";
    conf.partition_label = kLabel;
    conf.format_if_mount_failed = false;
    const esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mount: %s", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

bool was_used()
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("storage", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "used", &v);
        nvs_close(h);
    }
    return v != 0;
}

void mark_used()
{
    nvs_handle_t h;
    if (!was_used() && nvs_open("storage", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "used", 1);
        nvs_commit(h);
        nvs_close(h);
    }
}

// Uploads are written here and renamed when complete. Whatever is left at boot was
// cut short by a power loss.
void empty_new_dir()
{
    mkdir("/fs/new", 0775);
    std::vector<std::string> names;
    if (DIR *d = opendir("/fs/new")) {
        while (const dirent *e = readdir(d)) {
            names.push_back(e->d_name);
        }
        closedir(d);
    }
    for (const std::string &n : names) {
        if (unlink(("/fs/new/" + n).c_str()) == 0) {
            ESP_LOGW(TAG, "removed an unfinished upload");
        }
    }
}

bool prepare()
{
    empty_new_dir();
    mkdir("/fs/t", 0775);
    mkdir("/fs/i", 0775);
    mkdir("/fs/k", 0775);
    for (int i = 0; i < 16; i++) {
        char path[16];
        snprintf(path, sizeof path, "/fs/t/%x", i);
        mkdir(path, 0775);
    }
    struct stat st;
    return stat("/fs/t/f", &st) == 0 && stat("/fs/i", &st) == 0 && stat("/fs/k", &st) == 0;
}

}  // namespace

void start()
{
    Guard g(g_lock);
    g_ok = mount();
    if (!g_ok && !was_used()) {
        ESP_LOGI(TAG, "first start, preparing the tune storage. This takes a few seconds.");
        g_ok = esp_littlefs_format(kLabel) == ESP_OK && mount();
    }
    if (g_ok) {
        g_ok = prepare();
    }
    if (g_ok) {
        mark_used();
        count();
        ESP_LOGI(TAG, "%u of %u KB used", unsigned(g_used / 1024), unsigned(g_total / 1024));
    } else {
        ESP_LOGE(TAG, "tune storage does not open. It was not erased. The page offers to erase it.");
    }
    g_tried = true;
    app::changed();
}

bool starting() { return !g_tried; }
bool ok() { return g_ok; }
bool failed() { return g_tried && !g_ok; }

// Until start() is done, which takes seconds the first time, these three say no at once. The
// web server would hang on the lock otherwise.
bool save(const char *path, const void *data, size_t len)
{
    if (!g_tried) {
        return false;
    }
    Guard g(g_lock);
    g_exact = false;
    return g_ok && write_file_atomic(path, data, len);
}

bool drop(const char *path)
{
    if (!g_tried) {
        return false;
    }
    Guard g(g_lock);
    g_exact = false;
    return g_ok && unlink(path) == 0;
}

bool move(const char *from, const char *to)
{
    if (!g_tried) {
        return false;
    }
    Guard g(g_lock);
    return g_ok && ::rename(from, to) == 0;
}

bool make_folder(const char *path)
{
    if (!g_tried) {
        return false;
    }
    Guard g(g_lock);
    struct stat st;
    return g_ok && (mkdir(path, 0775) == 0 || stat(path, &st) == 0);
}

bool erase()
{
    Guard g(g_lock);
    g_ok = false;
    if (esp_littlefs_mounted(kLabel)) {
        esp_vfs_littlefs_unregister(kLabel);
    }
    g_ok = esp_littlefs_format(kLabel) == ESP_OK && mount() && prepare();
    if (g_ok) {
        mark_used();
        count();
    }
    app::changed();
    return g_ok;
}

void usage(size_t *total, size_t *used)
{
    *total = g_total;
    *used = g_used;
}

bool room(size_t bytes) { return g_used + bytes + kReserve <= g_total; }

void count_if_tight(size_t bytes)
{
    if (g_ok && !g_exact && !room(bytes)) {
        count();
    }
}

void written(size_t bytes) { g_used += on_disk(bytes); }
void removed(size_t bytes) { g_used -= std::min(g_used.load(), on_disk(bytes)); }

void count_after_change(uint32_t serial)
{
    static uint32_t seen = 0, counted = 0;
    static int64_t seen_at = 0;
    const int64_t now = esp_timer_get_time();
    if (serial != seen) {
        seen = serial;
        seen_at = now;
    } else if (seen != counted && now - seen_at >= 2000000) {
        counted = seen;
        count();
        app::changed();
    }
}

}  // namespace storage
