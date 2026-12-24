/*
 * member.cpp
 * Description: the synth as a member of a band: what it says about itself, its settings on the
 *              page of the main board, and the way of a key from the radio to the sound
 * Status: complete for live playing, tested on a PC by tests/band_test.cpp
 * Required: member.h, synth.h, instrument.h of host/esp32-web
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "member.h"

#include <string.h>

#include <algorithm>
#include <iterator>
#include <mutex>

#include "synth.h"

namespace {

constexpr uint16_t kPress = BandUnit::kNoValue;
std::atomic<uint32_t> g_keyboard_notes{0};
// A mute by a main board, which is the only one that mutes, and the mute itself go together: set()
// on the task of the band and hear_again() on the housekeeping must not cross. Held for two stores
std::mutex g_silence_lock;
bool g_silenced = false;  // under g_silence_lock

// Main boards store these numbers, so one never gets another meaning. New ones go to the end
enum Number : uint16_t {
    kVolume = band::SET_VOLUME,
    kMute = band::SET_MUTE,
    kSound = 16,
    kVoices = 17,
    kBrightness = 18,
    kDemo = 19,
    kStop = 20
};

const struct {
    uint16_t number;
    band::SettingKind kind;
    int16_t low, high;  // of the sound: the last one of the list
    const char *name;   // 31 bytes at most
} kRows[] = {
    {kVolume, band::SETTING_VALUE, 0, 100, "Volume"},
    {kMute, band::SETTING_SWITCH, 0, 1, "Mute"},
    {kSound, band::SETTING_CHOICE, 0, 0, "Sound"},
    {kVoices, band::SETTING_VALUE, 1, 32, "Voices"},
    {kBrightness, band::SETTING_LEVEL, 0, 127, "Brightness"},
    {kDemo, band::SETTING_PRESS, 0, 1, "Play the demo of the sound"},
    {kStop, band::SETTING_PRESS, 0, 1, "Stop all sound"},
};
constexpr int kCount = sizeof kRows / sizeof kRows[0];

int highest(uint16_t number, int high) { return number == kSound ? std::max(synth::count() - 1, 0) : high; }

// Controllers the band has moved, and where they go back to
constexpr struct {
    uint8_t controller, rest;
} kKnobs[] = {{1, 0}, {7, 127}, {11, 127}, {74, 64}};
constexpr uint8_t kWheel = 1;  // the bit of the first one, a wheel and not a knob

uint8_t bit_of(uint8_t controller)
{
    for (size_t i = 0; i < std::size(kKnobs); i++) {
        if (kKnobs[i].controller == controller) return 1 << i;
    }
    return 0;
}

}  // namespace

void Member::keyboard_note() { g_keyboard_notes++; }

void Member::hear_again()
{
    const std::lock_guard<std::mutex> g(g_silence_lock);
    if (g_silenced) synth::mute(false);
    g_silenced = false;
}

bool Member::look()
{
    const int voices = synth::state().voices;
    return voices_.exchange(voices) != voices;
}

void Member::about(band::Hello &h)
{
    const int voices = synth::state().voices;
    h.kind = kKind;
    h.channels = 1;  // every channel plays the same sound
    h.voices = static_cast<uint8_t>(std::clamp(voices, 0, 255));
    h.abilities = band::CAN_VOLUME | band::CAN_MUTE | band::CAN_SOUNDS | band::CAN_SETTINGS;
    strlcpy(h.name, "Synth", sizeof h.name);
}

void Member::midi(const uint8_t m[3], uint16_t)
{
    const uint8_t a = m[1], b = m[2];
    if (a > 127 || b > 127) return;
    uint32_t &word = down_[a >> 5];
    const uint32_t key = 1u << (a & 31);
    switch (m[0] & 0xf0) {
    case 0x90:
        if (b) {
            synth::note_on(a, b);
            word |= key;
            notes_++;
            break;
        }
        [[fallthrough]];
    case 0x80:
        synth::note_off(a);
        word &= ~key;
        break;
    case 0xb0:
        synth::controller(a, b);
        moved_ |= bit_of(a);
        if (a == 64) pedal_ = b >= 64;
        if (a == 123) pedal_ = false;  // the synth lets go of it too
        if (a == 120 || a == 123) std::fill(std::begin(down_), std::end(down_), 0);
        if (a == 121) {  // all of them back, but the volume and the brightness
            pedal_ = bent_ = false;
            moved_ &= ~(kWheel | bit_of(11));
        }
        break;
    case 0xc0:  // a program that is no sound of this synth is left alone
        if (a < synth::count()) synth::choose(a);
        break;
    case 0xe0:
        synth::bend((b << 7 | a) - 8192);
        bent_ = a || b != 64;
        break;
    default: break;  // pressure, which the sounds do not use
    }
}

// What the band holds, and nothing that the keyboard here holds
void Member::let_go(bool knobs)
{
    for (int i = 0; i < 128; i++) {
        if (down_[i >> 5] & 1u << (i & 31)) synth::note_off(i);
    }
    std::fill(std::begin(down_), std::end(down_), 0);
    if (pedal_) synth::sustain(false);
    if (bent_) synth::bend(0);
    pedal_ = bent_ = false;
    const uint8_t back = knobs ? moved_ : moved_ & kWheel;
    for (size_t i = 0; i < std::size(kKnobs); i++) {
        if (back & 1 << i) synth::controller(kKnobs[i].controller, kKnobs[i].rest);
    }
    moved_ &= ~back;
}

void Member::rest() { let_go(false); }
void Member::gone() { let_go(false); }
void Member::release() { let_go(true); }

int Member::sounds() { return synth::count(); }

int Member::rows() { return kCount; }

void Member::row(int index, band::SettingRow &out)
{
    out = {};
    if (index < 0 || index >= kCount) return;
    const auto &r = kRows[index];
    out.number = r.number;
    out.kind = r.kind;
    out.low = r.low;
    out.high = static_cast<int16_t>(highest(r.number, r.high));
    uint16_t now;
    values_of(index, index + 1, &now);
    out.value = now == kPress ? 0 : now;
    strlcpy(out.name, r.name, sizeof out.name);
}

void Member::values_of(int first, int end, uint16_t *out)
{
    const synth::State s = synth::state();
    for (int i = first; i < end; i++) {
        const auto &r = kRows[i];
        int value = -1;
        switch (r.number) {
        case kVolume: value = s.volume; break;
        case kMute: value = s.muted; break;
        case kSound: value = s.sound; break;  // -1 for one of AMY's own, on the bench image
        case kVoices: value = s.voices; break;
        default: break;  // a level or a press
        }
        *out++ = value < r.low ? kPress : static_cast<uint16_t>(value - r.low);
    }
}

void Member::values(uint16_t *out) { values_of(0, kCount, out); }

void Member::set(uint16_t number, uint16_t steps)
{
    const auto r = std::find_if(std::begin(kRows), std::end(kRows), [&](const auto &k) { return k.number == number; });
    if (r == std::end(kRows) || steps > highest(r->number, r->high) - r->low) return;
    const int value = r->low + steps;
    switch (number) {
    case kVolume: synth::volume(value); break;
    case kMute: {
        const std::lock_guard<std::mutex> g(g_silence_lock);
        synth::mute(value);
        g_silenced = value;
        break;
    }
    case kSound: synth::choose(value); break;
    case kVoices: synth::voices(value); break;
    case kBrightness:
        synth::controller(74, value);
        moved_ |= bit_of(74);
        break;
    case kDemo:
        if (value && synth::state().sound >= 0) synth::demo(synth::state().sound);
        break;
    case kStop:
        if (value) synth::stop();
        break;
    }
}

void Member::played(uint16_t &notes, uint8_t &who)
{
    const uint32_t own = g_keyboard_notes;
    notes = static_cast<uint16_t>(notes_ + own);
    who = (notes_ != told_radio_ ? band::PLAYED_RADIO : 0) | (own != told_keyboard_ ? band::PLAYED_KEYBOARD : 0) |
          (synth::state().demo ? band::PLAYED_DEMO : 0);
    told_radio_ = notes_;
    told_keyboard_ = own;
}
