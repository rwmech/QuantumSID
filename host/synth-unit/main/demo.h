/*
 * demo.h
 * Description: a short piece of music for each kind of sound
 * Status: complete, tested on a PC by tests/
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace demo {

enum class Style : uint8_t { Chords, Bass, Arpeggio, Brass, Pad, Drums, Hello };

// Called for every key. velocity 0 lets go of it.
using Key = void (*)(uint8_t note, uint8_t velocity);

class Player {
public:
    void start(Style style, uint32_t now_ms);
    void stop(Key key);  // lets go of what is held
    bool tick(uint32_t now_ms, Key key);  // false when the piece is over
    bool playing() const { return steps_ != nullptr; }

    struct Step {
        uint16_t at;      // sixteenth notes from the start
        uint8_t note;
        uint8_t length;   // sixteenth notes
        uint8_t velocity;
    };

private:
    static constexpr int kMaxHeld = 16;
    struct Held {
        uint8_t note;
        uint32_t end;
    };
    const Step *steps_ = nullptr;
    int count_ = 0, next_ = 0, held_count_ = 0;
    uint32_t start_ = 0, sixteenth_ = 100;
    Held held_[kMaxHeld];
};

}  // namespace demo
