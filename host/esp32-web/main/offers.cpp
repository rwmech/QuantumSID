/*
 * offers.cpp
 * Description: the settings of this board that a main board can see and move
 * Status: complete, tested on a PC by tests/board_test.cpp. Not run between two boards
 * Required: settings.h, sound.h, player.h, midi.h, common/band_protocol.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "offers.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "esp_timer.h"
#include "midi.h"
#include "player.h"
#include "settings.h"
#include "sound.h"

namespace offers {
namespace {

using band::SettingKind;
using player::Cmd;

constexpr uint16_t kNoValue = 0xffff;

enum class What : uint8_t { Setting, TuneVoice, PartOn, Which, Player, Panic, Octave };

struct Fixed {
    uint16_t number;
    SettingKind kind;
    int16_t low, high;
    const char *name;  // 31 bytes at most
    What what;
    int8_t arg;
};

constexpr int8_t of(Set s) { return static_cast<int8_t>(s); }
constexpr int8_t of(Cmd c) { return static_cast<int8_t>(c); }

const Fixed kFixed[] = {
    {band::SET_VOLUME, band::SETTING_VALUE, 0, 255, "Volume", What::Setting, of(Set::Volume)},
    {band::SET_MUTE, band::SETTING_SWITCH, 0, 1, "Silent", What::Setting, of(Set::Silent)},
    {band::SET_VOICE1, band::SETTING_SWITCH, 0, 1, "Voice 1 of the tune", What::TuneVoice, 0},
    {band::SET_VOICE2, band::SETTING_SWITCH, 0, 1, "Voice 2 of the tune", What::TuneVoice, 1},
    {band::SET_VOICE3, band::SETTING_SWITCH, 0, 1, "Voice 3 of the tune", What::TuneVoice, 2},
    {band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, "Band uses the keyboard here", What::Setting, of(Set::BandKeys)},
    {16, band::SETTING_CHOICE, 0, 2, "Chip model", What::Setting, of(Set::Chip)},
    {17, band::SETTING_CHOICE, 0, 19, "6581 filter curve", What::Setting, of(Set::Curve)},
    {18, band::SETTING_VALUE, -36, 36, "Transpose", What::Setting, of(Set::Transpose)},
    {19, band::SETTING_SWITCH, 0, 1, "Sound 1 on", What::PartOn, 0},
    {20, band::SETTING_SWITCH, 0, 1, "Sound 2 on", What::PartOn, 1},
    {21, band::SETTING_SWITCH, 0, 1, "Sound 3 on", What::PartOn, 2},
    {22, band::SETTING_CHOICE, 0, 0, "Sound 1", What::Which, 0},  // the highest is the last of the list
    {23, band::SETTING_CHOICE, 0, 0, "Sound 2", What::Which, 1},
    {24, band::SETTING_CHOICE, 0, 0, "Sound 3", What::Which, 2},
    {25, band::SETTING_PRESS, 0, 1, "Stop all sound", What::Panic, 0},
    {26, band::SETTING_PRESS, 0, 1, "Play or pause the tune", What::Player, of(Cmd::PlayPause)},
    {27, band::SETTING_PRESS, 0, 1, "Stop the tune", What::Player, of(Cmd::Stop)},
    {28, band::SETTING_PRESS, 0, 1, "Next tune", What::Player, of(Cmd::Next)},
    {29, band::SETTING_PRESS, 0, 1, "Previous tune", What::Player, of(Cmd::Previous)},
    {30, band::SETTING_PRESS, 0, 1, "Next song of the tune", What::Player, of(Cmd::NextSong)},
    {31, band::SETTING_PRESS, 0, 1, "Octave up", What::Octave, 12},
    {32, band::SETTING_PRESS, 0, 1, "Octave down", What::Octave, -12},
};
constexpr int kFixedRows = sizeof kFixed / sizeof kFixed[0];

// The settings of the three sounds follow. Their number is made from the place in the blob,
// which is stored in files and so never changes either.
constexpr uint16_t kFieldNumber = 0x1000;
constexpr uint16_t kPartStep = 0x100;

sound::Now g_now = {};  // what look() gave last

constexpr int64_t kSilentFor = 60000000;
std::atomic<bool> g_silenced{false};  // by a main board

const qsid::FieldTable &table()
{
    static const qsid::FieldTable t = qsid::instrument_fields();
    return t;
}

// The places in the table of those with a number. The name of a sound has none.
struct Places {
    uint8_t at[sound::kMaxFields];
    int count = 0;
    Places()
    {
        for (int i = 0; i < static_cast<int>(table().count); i++) {
            if (table().fields[i].type != qsid::FIELD_TEXT) {
                at[count++] = static_cast<uint8_t>(i);
            }
        }
    }
};

const Places &places()
{
    static const Places p;
    return p;
}

// "2 Filter cutoff", for the second sound. The groups of the page are too long for 31 bytes
void name_field(int part, const qsid::Field &f, char (&out)[band::kSettingNameSize])
{
    static const struct {
        const char *group, *name;
    } kGroups[] = {{"Sound", ""},
                   {"Oscillator 1", "Osc 1 "},
                   {"Oscillator 2", "Osc 2 "},
                   {"Oscillator 3", "Osc 3 "},
                   {"Playing hard or soft", "Hard or soft: "},
                   {"Vibrato and glide", ""}};
    char group[band::kSettingNameSize];
    snprintf(group, sizeof group, "%.28s ", f.group);
    for (const auto &g : kGroups) {
        if (strcmp(f.group, g.group) == 0) {
            snprintf(group, sizeof group, "%s", g.name);
        }
    }
    const int n = snprintf(out, sizeof out, "%d %s", part + 1, group);
    snprintf(out + n, sizeof out - n, "%s", f.label);
    if (group[0] && n < static_cast<int>(sizeof out)) {
        out[n] = static_cast<char>(tolower(static_cast<unsigned char>(out[n])));
    }
}

int highest(const Fixed &f) { return f.what == What::Which ? std::max(g_now.sounds - 1, 0) : f.high; }

uint16_t value_of(const Fixed &f)
{
    switch (f.what) {
    case What::Setting: return static_cast<uint16_t>(settings::get(static_cast<Set>(f.arg)) - f.low);
    case What::TuneVoice: return ~settings::get(Set::Mute) >> f.arg & 1;  // 1 is heard
    case What::PartOn: return g_now.on >> f.arg & 1;
    case What::Which: return static_cast<uint16_t>(g_now.which[f.arg]);
    default: return kNoValue;
    }
}

uint16_t field_value(int index)  // counted from the first row of a sound's field
{
    const int field = places().at[index % places().count];
    return static_cast<uint16_t>(g_now.field[index / places().count][field] - table().fields[field].min);
}

void set_fixed(const Fixed &f, int value)
{
    switch (f.what) {
    case What::Setting:
        settings::set(static_cast<Set>(f.arg), value);
        if (f.number == band::SET_MUTE) {
            g_silenced = value != 0;
        }
        break;
    case What::TuneVoice: {
        const int bit = 1 << f.arg;
        settings::set(Set::Mute, (settings::get(Set::Mute) & ~bit) | (value ? 0 : bit));
        break;
    }
    case What::PartOn:
        sound::control_set(f.arg, sound::kOn, value);
        break;
    case What::Which:
        sound::control_set(f.arg, sound::kWhich, value);
        break;
    case What::Player:
        player::send(static_cast<Cmd>(f.arg));
        break;
    case What::Panic:
        midi::panic();
        break;
    case What::Octave:
        settings::set(Set::Transpose, settings::get(Set::Transpose) + f.arg);  // refuses what is out of range
        break;
    }
}

}  // namespace

void start() { sound::look(g_now, true); }

void tick(bool in, bool wanted)
{
    static int64_t in_at = 0;
    const int64_t now = esp_timer_get_time();
    if (in) {
        in_at = now;
    } else if ((!wanted || now - in_at > kSilentFor) && g_silenced.exchange(false)) {
        settings::set(Set::Silent, 0);
    }
}

int rows() { return kFixedRows + profile::kParts * places().count; }
int sounds() { return g_now.sounds; }

void row(int index, band::SettingRow &out)
{
    out = {};
    if (index < 0 || index >= rows()) {
        return;
    }
    if (index < kFixedRows) {
        const Fixed &f = kFixed[index];
        out.number = f.number;
        out.kind = f.kind;
        out.low = f.low;
        out.high = static_cast<int16_t>(highest(f));
        out.value = f.kind == band::SETTING_PRESS ? 0 : value_of(f);
        snprintf(out.name, sizeof out.name, "%s", f.name);
        return;
    }
    index -= kFixedRows;
    const int part = index / places().count;
    const qsid::Field &f = table().fields[places().at[index % places().count]];
    out.number = static_cast<uint16_t>(kFieldNumber + part * kPartStep + f.offset);
    out.kind = f.control == qsid::CTRL_TOGGLE ? band::SETTING_SWITCH
               : f.names                      ? band::SETTING_CHOICE
                                              : band::SETTING_VALUE;
    out.low = f.min;
    out.high = f.max;
    out.value = field_value(index);
    name_field(part, f, out.name);
}

void values(uint16_t *out)
{
    sound::look(g_now);
    for (const Fixed &f : kFixed) {
        *out++ = value_of(f);
    }
    for (int i = 0; i < profile::kParts * places().count; i++) {
        *out++ = field_value(i);
    }
}

void set(uint16_t number, uint16_t value)
{
    for (const Fixed &f : kFixed) {
        if (f.number == number) {
            if (f.kind == band::SETTING_PRESS ? value == 1 : value <= highest(f) - f.low) {
                set_fixed(f, f.low + value);
            }
            return;
        }
    }
    const int part = (number - kFieldNumber) / kPartStep;
    if (number < kFieldNumber) {
        return;
    }
    for (int i = 0; i < places().count; i++) {
        const qsid::Field &f = table().fields[places().at[i]];
        if (f.offset == number % kPartStep && value <= f.max - f.min) {
            sound::control_set(part, places().at[i], f.min + value);  // knows how many parts there are
        }
    }
}

}  // namespace offers
