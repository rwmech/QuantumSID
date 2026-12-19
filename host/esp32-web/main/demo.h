/*
 * demo.h
 * Description: the short phrases that show what a sound is for, and the clock that plays them
 * Status: complete
 * Required: common/ instrument tables. No ESP-IDF, so the PC tests run all of it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "qsid_instrument.h"

namespace demo {

constexpr int kNotes = 3;  // the SID has three voices
constexpr int8_t kRest = -128;

struct Step {
    int8_t note[kNotes];  // from the key of the phrase, or kRest
    uint8_t velocity;
    uint16_t ms;  // until the next step
};

struct Phrase {
    const Step *step;
    uint8_t count;
    uint8_t key;
    uint8_t hold;  // how much of a step its notes last, in percent. 100 ties them together
    uint16_t tail;  // what the last note needs to fade, in ms
};

// What suits this sound. group: the kind of a built-in sound, or null for one of the user's,
// which goes by its settings.
Phrase phrase_for(const qsid::Instrument &sound, const char *group);

// Keys that differ from the one of their group are found by name. The n-th of those names, or
// null, so that a test can tell when a sound was renamed.
const char *named(int n);

class Out {
public:
    virtual void note(uint8_t key, uint8_t velocity) = 0;  // velocity 0 ends it

protected:
    ~Out() = default;
};

// Plays a phrase. The caller brings the time in ms, and silence() at any point ends every note
// that tick() has begun.
class Run {
public:
    void start(const Phrase &phrase, int64_t now);
    void tick(int64_t now, Out &out);
    void silence(Out &out);
    bool running() const { return running_; }
    int64_t next() const { return next_; }  // when tick() has something to do again

private:
    void begin(const Step &step, Out &out);

    Phrase phrase_ = {};
    int64_t next_ = 0, began_ = 0;
    uint8_t at_ = 0;  // the next step
    uint8_t down_[kNotes] = {};
    uint8_t count_ = 0;  // of those
    bool running_ = false, held_ = false;
};

}  // namespace demo
