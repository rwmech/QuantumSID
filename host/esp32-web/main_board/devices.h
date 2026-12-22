/*
 * devices.h
 * Description: what the keys of each MIDI device at the main board play: parts of the keyboard,
 *              each to the chosen instrument, to fixed ones with a transpose each, or to none
 * Status: complete, tested on a PC by main_board/tests/devices_test.cpp
 * Required: nothing but the C library. No ESP-IDF, so that the PC can test it
 *
 * The design is docs/mapper.md. A setup names instruments by their address, not by their place,
 * so that it stays right when the band changes. Every setup is hostile until clean() has been.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <string.h>

namespace devices {

constexpr int kDevices = 4;  // at the main board at one time
constexpr int kParts = 4;    // of one keyboard
constexpr int kTargets = 4;  // instruments one part plays
constexpr int kMostTranspose = 48;

struct Target {
    uint8_t chosen;  // 1: whichever is chosen, and id is all 0
    uint8_t id[6];
    int8_t transpose;  // in half tones
};

struct Part {
    uint8_t low, high;  // MIDI note numbers, both in the part
    uint8_t count;      // 0: it plays nothing
    Target target[kTargets];
};

// Stored as it is
struct Setup {
    uint8_t parts;
    Part part[kParts];
};
static_assert(sizeof(Setup) == 141, "what is stored depends on this");

inline Setup start()  // all keys to the chosen one
{
    Setup s = {};
    s.parts = 1;
    s.part[0].high = 127;
    s.part[0].count = 1;
    s.part[0].target[0].chosen = 1;
    return s;
}

// The same instrument with the same transpose. One instrument may be in a part twice an octave
// apart, as a layer with itself
inline bool same(const Target &a, const Target &b)
{
    return a.chosen == b.chosen && memcmp(a.id, b.id, sizeof a.id) == 0 && a.transpose == b.transpose;
}

// Makes a setup fit to use, whatever it came from. False if it was not: then it is start().
// Parts are sorted by their lowest key and may not overlap. The same target twice in one part
// is refused. "The one you play" and an instrument by name may still be the same one at times:
// the Conductor then plays the key there once.
inline bool clean(Setup &s)
{
    bool ok = s.parts >= 1 && s.parts <= kParts;
    for (int p = 0; ok && p < s.parts; p++) {
        Part &part = s.part[p];
        ok = part.low <= part.high && part.high <= 127 && part.count <= kTargets &&
             (p == 0 || part.low > s.part[p - 1].high);
        for (int t = 0; ok && t < part.count && t < kTargets; t++) {
            Target &target = part.target[t];
            static const uint8_t kNone[6] = {};
            const bool none = memcmp(target.id, kNone, sizeof kNone) == 0;
            ok = target.chosen <= 1 && none == (target.chosen == 1) && target.transpose >= -kMostTranspose &&
                 target.transpose <= kMostTranspose;
            for (int before = 0; ok && before < t; before++) {
                ok = !same(part.target[before], target);
            }
        }
        for (int t = part.count; ok && t < kTargets; t++) {
            part.target[t] = {};
        }
    }
    for (int p = s.parts; ok && p < kParts; p++) {
        s.part[p] = {};
    }
    if (!ok) {
        s = start();
    }
    return ok;
}

// The part a key is in, or -1
inline int part_of(const Setup &s, uint8_t note)
{
    for (int p = 0; p < s.parts && p < kParts; p++) {
        if (note >= s.part[p].low && note <= s.part[p].high) {
            return p;
        }
    }
    return -1;
}

// The key a target plays, -1 if the transpose takes it out of MIDI
inline int moved(uint8_t note, const Target &t)
{
    const int n = note + t.transpose;
    return n >= 0 && n <= 127 ? n : -1;
}

}  // namespace devices
