/*
 * keeper.cpp
 * Description: the synth's part of the housekeeping of a unit: the switch between Solo and Band,
 *              kept in flash, and whether a key is held or something else is heard
 * Status: complete, tested on a PC by tests/band_test.cpp. Not yet run on hardware
 * Required: keeper.h, synth.h, ESP-IDF 5.4
 *
 * All of it is called from the housekeeping task, so a plain bool will do. The same as the one
 * of the MIDI bridge, but for what is heard.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "keeper.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "member.h"
#include "nvs.h"
#include "synth.h"

namespace {

const char *TAG = "keeper";
const char *kSpace = "unit";  // the record of the main board is in "band", of the keyboard in "usb"
const char *kKey = "band";
constexpr int64_t kSilentFor = 60000000;  // microseconds, as kSilentFor in offers.cpp of the SID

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

// What a main board made silent is heard again a minute after it was last heard, and at once on
// Solo (decision of 2026-12-20, the same as the SID)
void Keeper::tick(bool in, bool wanted)
{
    const int64_t now = esp_timer_get_time();
    if (in) {
        in_at_ = now;
    } else if (!wanted || now - in_at_ > kSilentFor) {
        Member::hear_again();
    }
}

bool Keeper::holding() { return synth::state().held > 0; }

bool Keeper::busy()
{
    const synth::State s = synth::state();
    return s.held > 0 || s.demo || s.testing;
}
