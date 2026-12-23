/*
 * settings.cpp
 * Description: every numeric setting in one table, with its range, default and storage in NVS
 * Status: complete
 * Required: ESP-IDF 5.4 (nvs_flash)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "settings.h"

#include <string.h>

#include <algorithm>
#include <atomic>

#include "app.h"
#include "band_protocol.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "light_mix.h"
#include "nvs.h"
#include "status_light.h"

namespace settings {
namespace {

const char *TAG = "settings";

struct Def {
    const char *key;  // JSON and NVS key, 15 characters at most
    int16_t min, max, def;
    bool keep;
    uint8_t config_id;  // module CONFIG id, 0 for a setting the module does not have
};

const Def kDefs[kSettingCount] = {
    {"volume", 0, 255, kStartVolume, true, 1},
    {"chip", 0, 2, 0, true, 2},
    {"curve", 0, 19, 0, true, 3},
    {"digiboost", 0, 1, 0, true, 4},
    {"mute", 0, 7, 0, false, 5},
    {"songlength", 5, 3600, 180, true, 0},
    {"autonext", 0, 1, 1, true, 0},
    {"shuffle", 0, 1, 0, true, 0},
    {"repeat", 0, 2, 1, true, 0},
    {"midichannel", 0, 16, 0, false, 0},
    {"transpose", -36, 36, 0, false, 0},
    {"light", 0, 100, light::kStartPercent, true, 0},
    {"band", 0, 1, 0, true, 0},
    {"silent", 0, 1, 0, false, 0},
    {"bandkeys", 0, 1, 1, true, 0},  // the owner, 2026-12-21: the band has it from the start
    {"skin", 0, band::kMostSkin, 0, true, 0},  // band::SET_SKIN
};

std::atomic<int16_t> g_value[kSettingCount];
std::atomic<bool> g_volume_chosen{false};
std::atomic<uint32_t> g_unsaved{0};
std::atomic<uint32_t> g_unsent{0};
std::atomic<int64_t> g_changed_at{0};
std::atomic<int> g_volume_lift{0};

}  // namespace

void start()
{
    nvs_handle_t h;
    const bool open = nvs_open("settings", NVS_READONLY, &h) == ESP_OK;
    for (int i = 0; i < kSettingCount; i++) {
        int16_t v = kDefs[i].def;
        int16_t stored;
        if (open && kDefs[i].keep && nvs_get_i16(h, kDefs[i].key, &stored) == ESP_OK &&
            stored >= kDefs[i].min && stored <= kDefs[i].max) {
            v = stored;
            if (i == static_cast<int>(Set::Volume)) {
                g_volume_chosen = true;
            }
        }
        g_value[i] = v;
    }
    if (open) {
        nvs_close(h);
    }
    status_light::brightness(get(Set::Light));
    mark_all_for_module();
}

int get(Set id) { return g_value[static_cast<int>(id)]; }

bool set(Set id, int value)
{
    const int i = static_cast<int>(id);
    if (i < 0 || i >= kSettingCount || value < kDefs[i].min || value > kDefs[i].max) {
        return false;
    }
    if (g_value[i].exchange(static_cast<int16_t>(value)) == value) {
        return true;
    }
    if (id == Set::Volume) {
        g_volume_chosen = true;
    }
    if (id == Set::Light) {
        status_light::brightness(value);
    }
    if (kDefs[i].keep) {
        g_changed_at = esp_timer_get_time();
        g_unsaved |= 1u << i;
    }
    const uint8_t config = id == Set::Silent ? kDefs[static_cast<int>(Set::Volume)].config_id : kDefs[i].config_id;
    if (config) {
        g_unsent |= 1u << config;
        app::wake_sound();
    }
    app::changed();
    return true;
}

const char *change(const cJSON *body, const Set *allowed, int count)
{
    constexpr const char *kNo = "That setting does not take this value";
    // First all of them are looked at, then set, so that a bad one changes nothing
    bool any = false;
    const cJSON *v;
    cJSON_ArrayForEach(v, body)
    {
        const int id = v->string ? find(v->string) : -1;
        const bool ours = id >= 0 && std::find(allowed, allowed + count, static_cast<Set>(id)) != allowed + count;
        if (!ours || !cJSON_IsNumber(v) || v->valuedouble != v->valueint || v->valueint < kDefs[id].min || v->valueint > kDefs[id].max) {
            return kNo;
        }
        any = true;
    }
    if (!any) {
        return kNo;
    }
    cJSON_ArrayForEach(v, body)
    {
        set(static_cast<Set>(find(v->string)), v->valueint);
    }
    return nullptr;
}

int find(const char *key)
{
    for (int i = 0; i < kSettingCount; i++) {
        if (strcmp(kDefs[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

void to_json(Json &j, const char *key)
{
    j.obj(key);
    for (int i = 0; i < kSettingCount; i++) {
        j.num(kDefs[i].key, g_value[i]);
    }
    j.end_obj();
}

// At most once in 2 s, and that for years without a pause would not wear out the flash: a value
// takes 32 bytes in NVS, 126 of them fit in a page, and 15 of the 16 pages of partitions.csv take
// turns. With 100,000 erases for each that is 189 million values, 12 years of one every 2 s.
void save_if_quiet(bool at_once)
{
    if (g_unsaved == 0 || (!at_once && esp_timer_get_time() - g_changed_at < 2000000)) {
        return;
    }
    const uint32_t mask = g_unsaved.exchange(0);
    const auto again = [mask] {  // after another two seconds, so no more often than said above
        g_changed_at = esp_timer_get_time();
        g_unsaved |= mask;
    };
    nvs_handle_t h;
    if (nvs_open("settings", NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "cannot open NVS, settings are not saved");
        again();
        return;
    }
    esp_err_t err = ESP_OK;
    for (int i = 0; i < kSettingCount && err == ESP_OK; i++) {
        if (mask & (1u << i)) {
            err = nvs_set_i16(h, kDefs[i].key, g_value[i]);
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
        again();
    }
}

uint32_t take_module_changes() { return g_unsent.exchange(0); }

void put_back_module_change(uint8_t config_id) { g_unsent |= 1u << config_id; }

uint16_t module_value(uint8_t config_id)
{
    for (int i = 0; i < kSettingCount; i++) {
        if (i == static_cast<int>(Set::Volume) && config_id == kDefs[i].config_id && get(Set::Silent)) {
            return 0;
        }
        if (kDefs[i].config_id == config_id) {
            const int lift = i == static_cast<int>(Set::Volume) ? g_volume_lift.load() : 0;
            return static_cast<uint16_t>(std::clamp<int>(g_value[i] + lift, kDefs[i].min, kDefs[i].max));
        }
    }
    return 0;
}

void lift_volume(int by)
{
    if (g_volume_lift.exchange(by) != by) {
        g_unsent |= 1u << kDefs[static_cast<int>(Set::Volume)].config_id;
        app::wake_sound();
    }
}

void mark_all_for_module()
{
    uint32_t mask = 0;
    for (const Def &d : kDefs) {
        const bool leave = &d == &kDefs[static_cast<int>(Set::Volume)] && !g_volume_chosen && !get(Set::Silent);
        if (d.config_id && !leave) {
            mask |= 1u << d.config_id;
        }
    }
    g_unsent |= mask;
}

}  // namespace settings
