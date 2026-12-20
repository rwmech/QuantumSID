/*
 * keeper.cpp
 * Description: the bridge's part of the housekeeping of a unit: the switch between Solo and Band,
 *              kept in flash, and whether a key is held on the gear
 * Status: complete, not yet run on hardware
 * Required: keeper.h, gear.h, ESP-IDF 5.4
 *
 * All of it is called from the housekeeping task, so a plain bool will do.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "keeper.h"

#include "esp_log.h"
#include "gear.h"
#include "nvs.h"

namespace {

const char *TAG = "keeper";
const char *kSpace = "unit";  // the gear's settings are in another one
const char *kKey = "band";

}  // namespace

void Keeper::load()
{
    nvs_handle_t nvs;
    uint8_t on = 0;
    if (nvs_open(kSpace, NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_u8(nvs, kKey, &on) != ESP_OK) {
            on = 0;
        }
        nvs_close(nvs);
    }
    band_ = stored_ = on == 1;
}

bool Keeper::band() { return band_; }

void Keeper::set_band(bool on) { band_ = on; }

void Keeper::store_now()
{
    if (band_ == stored_) {
        return;
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(kSpace, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, kKey, band_ ? 1 : 0);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err == ESP_OK) {
        stored_ = band_;
    } else {
        ESP_LOGE(TAG, "Solo or Band could not be stored: %s", esp_err_to_name(err));
    }
}

// What the band holds down on the gear. The gear's own keys are not ours to count
bool Keeper::holding() { return gear::state().sounding > 0; }
