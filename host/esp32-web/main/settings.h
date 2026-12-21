/*
 * settings.h
 * Description: every numeric setting in one table, with its range, default and storage in NVS
 * Status: complete
 * Required: ESP-IDF 5.4 (nvs_flash)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "util.h"

struct cJSON;

enum class Set : uint8_t {
    Volume,      // CONFIG 1
    Chip,        // CONFIG 2
    Curve,       // CONFIG 3
    DigiBoost,   // CONFIG 4
    Mute,        // CONFIG 5, bit mask, not kept over a restart
    SongLength,  // seconds before the player moves on
    AutoNext,
    Shuffle,
    Repeat,      // 0 off, 1 whole list, 2 one tune
    MidiChannel, // 0 for all 16. This one and the next are kept in the keyboard's profile
    Transpose,   // semitones, USB keyboard only
    Light,       // brightness of the light on this board in percent, 0 is off
    Band,        // 0 Solo, 1 a unit of the main board that was chosen
    Silent,      // 1: nothing is heard, whatever the volume is. Not kept over a restart
    BandKeys,    // 1: the band may have what the keyboard in the USB port here plays. band::SET_SHARES_PORT
    Skin,        // the look of the pages of the band, by its number in web/skin.js. 0 is none
    Count
};

constexpr int kSettingCount = static_cast<int>(Set::Count);

// What the module starts with on its own, kStartVolume in firmware/src/board_config.h.
// The two must be equal, or the page shows the wrong number. This board only sends a
// volume once somebody has chosen one.
constexpr int kStartVolume = 180;

namespace settings {

void start();                    // loads from NVS, call after nvs_flash_init
int get(Set id);
bool set(Set id, int value);     // false if out of range
int find(const char *key);       // index or -1
// Sets those of `allowed` that the JSON object names, all or none: each must be one of them, a
// whole number and in range, and one at least must be there. nullptr when they are set, else why not
const char *change(const cJSON *body, const Set *allowed, int count);
void to_json(Json &j, const char *key);

// Called by the housekeeping task: writes changed values to NVS once they have
// been quiet for two seconds, so dragging a slider is one flash write.
void save_if_quiet(bool at_once = false);

// Bits 1 to 5 are the module CONFIG ids with a value that was not sent yet.
uint32_t take_module_changes();
void put_back_module_change(uint8_t config_id);  // sending it failed, try again later
uint16_t module_value(uint8_t config_id);
void lift_volume(int by);  // added on the way to the module only, 0 to take it back
void mark_all_for_module();

}  // namespace settings
