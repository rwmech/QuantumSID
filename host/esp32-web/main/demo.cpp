/*
 * demo.cpp
 * Description: the short phrases that show what a sound is for, and the clock that plays them
 * Status: complete, still to be judged by ear on the real module
 * Required: demo.h, common/ instrument tables
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "demo.h"

#include <string.h>

#include <algorithm>

namespace demo {
namespace {

constexpr int8_t R = kRest;
constexpr uint16_t kLongestTail = 1500;
constexpr int64_t kLate = 200;  // ms. After a longer stall the phrase goes on from there
// Values of an envelope's attack: 250 ms, and 500 ms for the filter's
constexpr uint8_t kSlowAttack = 9;
constexpr uint8_t kSlowSweep = 10;
constexpr uint8_t kSlowGlide = 15;  // 150 ms
constexpr uint8_t kLongDecay = 10;

// First, sixth, fourth, fifth and home, with as little movement between them as there can be
constexpr Step kChords[] = {
    {{0, 4, 7}, 105, 600}, {{-3, 0, 4}, 95, 600}, {{-3, 0, 5}, 100, 600}, {{-1, 2, 7}, 105, 600}, {{0, 4, 7}, 110, 1100}};
constexpr Step kSlowChords[] = {
    {{0, 4, 7}, 105, 1900}, {{-3, 0, 5}, 100, 1700}, {{-1, 2, 7}, 100, 1700}, {{0, 4, 7}, 105, 2000}};
constexpr Step kLine[] = {
    {{0, R, R}, 105, 260}, {{4, R, R}, 90, 260}, {{7, R, R}, 100, 260}, {{12, R, R}, 110, 520},
    {{11, R, R}, 95, 260}, {{7, R, R}, 90, 260}, {{9, R, R}, 100, 260}, {{7, R, R}, 105, 1000}};
constexpr Step kSlowLine[] = {{{0, R, R}, 100, 1400}, {{7, R, R}, 105, 1400}, {{5, R, R}, 100, 2200}};
constexpr Step kBass[] = {
    {{0, R, R}, 115, 380}, {{0, R, R}, 85, 190}, {{12, R, R}, 110, 190}, {{0, R, R}, 100, 380},
    {{7, R, R}, 100, 190}, {{10, R, R}, 105, 190}, {{12, R, R}, 95, 380}, {{0, R, R}, 115, 760}};
// Every key is a chord by itself here, or an octave, and those go together
constexpr Step kArps[] = {{{0, R, R}, 105, 850}, {{5, R, R}, 100, 850}, {{7, R, R}, 100, 850}, {{0, R, R}, 105, 1100}};
constexpr Step kBeat[] = {
    {{0, R, R}, 120, 400}, {{0, R, R}, 80, 200}, {{0, R, R}, 110, 400}, {{0, R, R}, 70, 200},
    {{0, R, R}, 95, 200}, {{0, R, R}, 70, 200}, {{0, R, R}, 120, 600}};
constexpr Step kSlowBeat[] = {{{0, R, R}, 120, 900}, {{0, R, R}, 95, 600}, {{0, R, R}, 120, 1200}};
constexpr Step kShots[] = {{{0, R, R}, 115, 800}, {{0, R, R}, 115, 1000}};
constexpr Step kHeld[] = {{{0, R, R}, 115, 2800}};

struct Key {
    const char *name;
    uint8_t key;
};
constexpr Key kGroupKeys[] = {
    {"Basses", 43}, {"Reeds and pipes", 67}, {"Mallets and bells", 72}};
constexpr Key kNamedKeys[] = {
    {"Dist Guitar", 45}, {"Church Organ", 55}, {"Violin", 67}, {"Cello", 48}, {"Trombone", 50},
    {"French Horn", 53}, {"Tuba", 36}, {"Bassoon", 43}, {"Ocarina", 62}, {"Whistle", 60},
    {"Steel Drum", 62}, {"Tubular Bells", 60}, {"Timpani", 43}, {"Slow Pad", 50}, {"Filter Sweep", 43}};
constexpr uint8_t kMiddleC = 60;
constexpr uint8_t kLowKey = 43;

template <int N>
Phrase make(const Step (&steps)[N], uint8_t key, uint8_t hold)
{
    return {steps, N, key, hold, 0};
}

Phrase choose(const qsid::Instrument &s, const char *group)
{
    const auto is = [group](const char *name) { return group && strcmp(group, name) == 0; };
    const qsid::Oscillator &first = s.osc[0];
    uint8_t key = kMiddleC;
    for (const Key &k : kGroupKeys) {
        key = is(k.name) ? k.key : key;
    }
    for (const Key &k : kNamedKeys) {
        key = strncmp(s.name, k.name, sizeof s.name) == 0 ? k.key : key;
    }
    if (is("Effects")) {
        return first.sustain ? make(kHeld, key, 100) : make(kShots, key, 60);
    }
    const bool noise = !group && first.wave == qsid::WAVE_NOISE;
    if (is("Drums") || noise) {
        if (first.sustain) {
            return make(kHeld, key, 100);
        }
        return first.decay >= kLongDecay ? make(kSlowBeat, key, 90) : make(kBeat, key, 90);
    }
    if (is("Basses") || ((!group || is("SID classics")) && first.semitones <= -12)) {
        return make(kBass, key == kMiddleC ? kLowKey : key, s.glide ? 100 : 85);
    }
    if (s.arp_pattern != qsid::ARP_OFF && s.arp_pattern != qsid::ARP_OCTAVE) {
        return make(kArps, key, 85);
    }
    const bool slow = first.attack >= kSlowAttack || s.glide >= kSlowGlide ||
                      (s.filter_amount && s.filter_attack >= kSlowSweep);
    if (s.mode == qsid::MODE_POLY) {
        return slow ? make(kSlowChords, key, 92) : make(kChords, key, 88);
    }
    // With a glide, a key slides only if it is pressed before the one in front of it is let go
    return slow ? make(kSlowLine, key, s.glide ? 100 : 92) : make(kLine, key, s.glide ? 100 : 88);
}

}  // namespace

Phrase phrase_for(const qsid::Instrument &sound, const char *group)
{
    Phrase p = choose(sound, group);
    for (int o = 0; o <= std::min<int>(sound.mode, qsid::MODE_STACK3); o++) {
        if (sound.osc[o].wave != qsid::WAVE_SILENT) {
            p.tail = std::max(p.tail, std::min(qsid::decay_time_ms(sound.osc[o].release), kLongestTail));
        }
    }
    return p;
}

const char *named(int n)
{
    return n >= 0 && n < static_cast<int>(sizeof kNamedKeys / sizeof kNamedKeys[0]) ? kNamedKeys[n].name : nullptr;
}

void Run::start(const Phrase &phrase, int64_t now)
{
    phrase_ = phrase;
    next_ = began_ = now;
    at_ = count_ = 0;
    held_ = false;
    running_ = true;
}

void Run::silence(Out &out)
{
    while (count_) {
        out.note(down_[--count_], 0);
    }
    running_ = held_ = false;
}

void Run::begin(const Step &step, Out &out)
{
    uint8_t before[kNotes];
    const uint8_t old = count_;
    std::copy_n(down_, old, before);
    count_ = 0;
    for (const int8_t n : step.note) {
        const int key = phrase_.key + n;
        if (n == kRest || key < 0 || key > 127) {
            continue;
        }
        for (uint8_t i = 0; i < old; i++) {
            if (before[i] == key) {  // the same key again has to come up first
                out.note(before[i], 0);
                before[i] = 0xff;
            }
        }
        down_[count_++] = key;
        out.note(key, step.velocity);
    }
    for (uint8_t i = 0; i < old; i++) {
        if (before[i] != 0xff) {
            out.note(before[i], 0);
        }
    }
}

void Run::tick(int64_t now, Out &out)
{
    while (running_ && now >= next_) {
        next_ = now - next_ > kLate ? now : next_;
        if (held_) {  // the end of the notes of a step
            while (count_) {
                out.note(down_[--count_], 0);
            }
            held_ = false;
            next_ = at_ < phrase_.count ? began_ + phrase_.step[at_ - 1].ms : next_ + phrase_.tail;
        } else if (at_ < phrase_.count) {
            const Step &step = phrase_.step[at_++];
            began_ = next_;
            begin(step, out);
            held_ = phrase_.hold < 100 || at_ == phrase_.count;
            next_ = began_ + (held_ ? step.ms * std::min<int>(phrase_.hold, 100) / 100 : step.ms);
        } else {
            running_ = false;
        }
    }
}

}  // namespace demo
