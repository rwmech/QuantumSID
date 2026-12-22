/*
 * member.cpp
 * Description: the bridge as a member of a band: what it says about itself, its settings on the page
 *              of the main board, and the way of a key to the gear
 * Status: complete for live playing, tested on a PC by tests/band_test.cpp
 * Required: member.h, gear.h, instrument.h and text.h of host/esp32-web
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "member.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "band_song.h"
#include "gear.h"

namespace {

constexpr uint16_t kPress = BandUnit::kNoValue;

// Main boards store these numbers, so one never gets another meaning. New ones go to the end
enum Number : uint16_t {
    kVolume = band::SET_VOLUME,
    kChannel = 16,
    kTranspose = 17,
    kLowest = 18,
    kHighest = 19,
    kCable = 20,
    kSound = 21,
    kBankHigh = 22,
    kBankLow = 23,
    kPanic = 24
};
// A song on the main board leaves these two out, as they say how the bridge is wired, by number
static_assert(kChannel == band::kGearChannel && kCable == band::kGearCable, "band::in_song() in common/band_song.h names them");

const struct {
    uint16_t number;
    band::SettingKind kind;
    int16_t low, high;
    const char *name;  // 31 bytes at most
} kRows[] = {
    {kVolume, band::SETTING_VALUE, 0, 127, "Volume"},
    {kChannel, band::SETTING_VALUE, 1, 16, "MIDI channel of the gear"},
    {kTranspose, band::SETTING_VALUE, -48, 48, "Transpose"},
    {kLowest, band::SETTING_VALUE, 0, 127, "Lowest key it takes"},
    {kHighest, band::SETTING_VALUE, 0, 127, "Highest key it takes"},
    {kCable, band::SETTING_VALUE, 1, 16, "Port of the adapter"},
    {kSound, band::SETTING_VALUE, 0, 128, "Sound (program), 0 for none"},
    {kBankHigh, band::SETTING_VALUE, 0, 127, "Bank of the sound, MSB"},
    {kBankLow, band::SETTING_VALUE, 0, 127, "Bank of the sound, LSB"},
    {kPanic, band::SETTING_PRESS, 0, 1, "Stop all sound"},
};
constexpr int kCount = sizeof kRows / sizeof kRows[0];

int or_else(uint8_t value, int other) { return value == Settings::kNone ? other : value; }

// As people count, so from 1 where the gear does
int value_of(uint16_t number, const Settings &s)
{
    switch (number) {
    case kVolume: return or_else(s.volume, Settings::kUsualVolume);
    case kChannel: return s.channel + 1;
    case kTranspose: return s.transpose;
    case kLowest: return s.low;
    case kHighest: return s.high;
    case kCable: return s.cable + 1;
    case kSound: return s.program == Settings::kNone ? 0 : s.program + 1;
    case kBankHigh: return or_else(s.bank_high, 0);
    case kBankLow: return or_else(s.bank_low, 0);
    default: return 0;
    }
}

}  // namespace

bool Member::Who::operator==(const Who &o) const { return takes == o.takes && strcmp(name, o.name) == 0; }

Member::Who Member::nobody()
{
    Who w = {};
    snprintf(w.name, sizeof w.name, "MIDI bridge");
    return w;
}

bool Member::look(int64_t now)
{
    const usb_gear::Info usb = gear::state().usb;
    band::Keyboard gives = {};
    if (usb.state == usb_gear::State::Ready && usb.gives) {
        gives.plugged = true;
        gives.vendor = usb.vid;
        gives.product = usb.pid;
        snprintf(gives.name, sizeof gives.name, "%s", clean_utf8(usb.name, sizeof gives.name - 1).c_str());
    }
    {
        Guard g(lock_);
        gives_ = gives;
    }
    Who is = nobody();
    switch (usb.state) {
    case usb_gear::State::Empty:
        if (seen_ && now - seen_ < kGoneFor) return false;  // it may only be set up anew
        break;
    case usb_gear::State::NotMidi:
    case usb_gear::State::Failed: break;
    default:
        seen_ = now;
        is.takes = usb.takes;
        snprintf(is.name, sizeof is.name, "%s", clean_utf8(usb.name, sizeof is.name - 1).c_str());
    }
    Guard g(lock_);
    const bool other = !(is == who_);
    who_ = is;
    return other;
}

void Member::about(band::Hello &h)
{
    h.kind = kKind;
    h.voices = 0;  // nobody knows
    h.abilities = band::CAN_VOLUME | band::CAN_SETTINGS | band::CAN_PORT;
    Guard g(lock_);
    h.channels = who_.takes;
    memcpy(h.name, who_.name, sizeof h.name);
}

void Member::midi(const uint8_t m[3], uint16_t)
{
    switch (m[0] & 0xf0) {
    case 0x80: gear::note_off(m[1], m[2]); break;
    case 0x90:
        gear::note_on(m[1], m[2]);
        notes_ += m[2] != 0;
        break;
    case 0xb0: gear::controller(m[1], m[2]); break;
    case 0xc0: gear::program(m[1]); break;
    case 0xd0: gear::pressure(m[1]); break;
    case 0xe0: gear::bend((m[1] | m[2] << 7) - 8192); break;
    default: break;  // the pressure of a single key, which hardly any gear knows
    }
}

void Member::rest() { gear::release(); }
void Member::gone() { gear::release(); }
void Member::release()
{
    gear::release();
    gear::pass_on(false);
}

void Member::port(uint8_t use) { gear::pass_on(use != band::PORT_KEEP); }

Member::Next Member::next(uint8_t msg[3], int64_t &at)
{
    Played::Message m;
    switch (gear::next(m)) {
    case Played::Next::Message:
        memcpy(msg, m.data, 3);
        at = m.at;
        return Next::Message;
    case Played::Next::LetGo: return Next::LetGo;
    default: return Next::Nothing;
    }
}

void Member::plugged(band::Keyboard &k)
{
    Guard g(lock_);
    k = gives_;
}

int Member::rows() { return kCount; }

void Member::row(int index, band::SettingRow &out)
{
    out = {};
    if (index < 0 || index >= kCount) return;
    const auto &r = kRows[index];
    out.number = r.number;
    out.kind = r.kind;
    out.low = r.low;
    out.high = r.high;
    out.value = r.kind == band::SETTING_PRESS ? 0 : static_cast<uint16_t>(value_of(r.number, gear::settings()) - r.low);
    snprintf(out.name, sizeof out.name, "%s", r.name);
}

void Member::values(uint16_t *out)
{
    const Settings s = gear::settings();
    for (const auto &r : kRows) {
        *out++ = r.kind == band::SETTING_PRESS ? kPress : static_cast<uint16_t>(value_of(r.number, s) - r.low);
    }
}

void Member::set(uint16_t number, uint16_t steps)
{
    const auto r = std::find_if(std::begin(kRows), std::end(kRows), [&](const auto &k) { return k.number == number; });
    if (r == std::end(kRows) || steps > r->high - r->low) return;
    const int value = r->low + steps;
    Settings s = gear::settings();
    switch (number) {
    case kVolume: s.volume = value; break;
    case kChannel: s.channel = value - 1; break;
    case kTranspose: s.transpose = value; break;
    case kLowest:  // the other end goes along, so that both can be moved in any order
        s.low = value;
        s.high = std::max<int>(s.high, value);
        break;
    case kHighest:
        s.high = value;
        s.low = std::min<int>(s.low, value);
        break;
    case kCable: s.cable = value - 1; break;
    case kSound: s.program = value ? value - 1 : Settings::kNone; break;
    case kBankHigh: s.bank_high = value; break;
    case kBankLow: s.bank_low = value; break;
    case kPanic:
        if (value) gear::panic();
        return;
    }
    gear::use(s);
}

void Member::played(uint16_t &notes, uint8_t &who)
{
    const uint32_t own = gear::state().notes_in;  // on the keys of the gear itself
    notes = static_cast<uint16_t>(notes_ + own);
    who = (notes_ != told_radio_ ? band::PLAYED_RADIO : 0) | (own != told_gear_ ? band::PLAYED_KEYBOARD : 0);
    told_radio_ = notes_;
    told_gear_ = own;
}
