/*
 * mutes.cpp
 * Description: which of the three voices of a tune are switched off, remembered for each of its songs
 * Status: complete, tested on a PC by tests/board_test.cpp. Not run on hardware
 * Required: library.h, settings.h, link.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "mutes.h"

#include <algorithm>
#include <string>

#include "esp_timer.h"
#include "library.h"
#include "link.h"
#include "qsid_protocol.h"
#include "settings.h"
#include "storage.h"

namespace mutes {
namespace {

// Also how often the flash is written at most. Somebody would have to switch voices every 2 s for
// years to wear it out: LittleFS spreads its blocks of 4 KB over what is free, so with a tenth of
// the 12 MB free that is 300 blocks of 100,000 erases each, 30 million. A change takes 4 of them
// at most, two for the file under its other name and two to rename it. 7 million changes, half a
// year without a pause, and ten times as long with an empty storage.
constexpr int64_t kQuiet = 2000000;
constexpr size_t kMaxSongs = 256;
constexpr uint8_t kAll = 7;

uint32_t g_id = 0, g_crc = 0;
uint16_t g_song = 0;  // counted from 1, 0 before the first one starts
std::string g_off;    // a byte of bits for each song, as in the file after the checksum
int g_seen = 0;       // what Set::Mute was when it was looked at last
bool g_unsaved = false;
int64_t g_changed_at = 0;

// What was moved since the last look belongs to the song that is still chosen
void notice()
{
    const int now = settings::get(Set::Mute);
    if (now == g_seen) {
        return;
    }
    g_seen = now;
    if (!g_id || !g_song || g_song > kMaxSongs) {
        return;
    }
    if (g_off.size() < g_song) {
        g_off.resize(g_song, 0);
    }
    g_off[g_song - 1] = static_cast<char>(now);
    g_unsaved = true;
    g_changed_at = esp_timer_get_time();
}

bool store()
{
    if (!g_unsaved) {
        return true;
    }
    g_unsaved = false;
    library::Tune t;
    if (!library::get(g_id, t)) {
        return true;  // deleted, and this went with it
    }
    std::string data;
    if (std::any_of(g_off.begin(), g_off.end(), [](char bits) { return bits != 0; })) {
        data.resize(4);
        qsid::put_u32(reinterpret_cast<uint8_t *>(&data[0]), g_crc);
        data += g_off;
        storage::count_if_tight(data.size());
    }
    return library::save_beside(g_id, library::Beside::Muted, data);
}

}  // namespace

void tune(uint32_t id, uint32_t crc)
{
    notice();
    if (id && id == g_id && crc == g_crc) {
        return;  // it starts again. What is in memory is at least as new as the file
    }
    store();
    g_id = id;
    g_crc = crc;
    g_song = 0;
    g_off.clear();
    const std::string data = id ? library::load_beside(id, library::Beside::Muted) : "";
    if (data.size() > 4 && data.size() <= 4 + kMaxSongs &&
        qsid::get_u32(reinterpret_cast<const uint8_t *>(data.data())) == crc) {
        g_off = data.substr(4);
    }
}

void song(uint16_t number)
{
    notice();
    g_song = number;
    const uint8_t off = number >= 1 && number <= g_off.size() ? g_off[number - 1] & kAll : 0;
    // The sound task would send it too, but perhaps after the first notes
    const uint8_t config[] = {qsid::CFG_MUTE_VOICES, off, 0};
    modlink::command(qsid::CMD_CONFIG, config, sizeof config);
    g_seen = off;
    settings::set(Set::Mute, off);
}

bool tick()
{
    notice();
    return esp_timer_get_time() - g_changed_at < kQuiet || store();
}

}  // namespace mutes
