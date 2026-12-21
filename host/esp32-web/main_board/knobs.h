/*
 * knobs.h
 * Description: the knobs, pads and keys that belong to the main board itself: matching,
 *              ranges, learning and soft takeover. What is not in here goes to the chosen unit
 * Status: complete, tested on a PC by main_board/tests/knobs_test.cpp
 * Required: main/mapping.h for the parts both kinds of board share, common/band_protocol.h.
 *           No ESP-IDF, so that the PC can test it
 *
 * A knob belongs to a unit and not to its place in the band: the unit keeps its knobs wherever
 * it comes back, and the next one at that place gets none of them.
 *
 * Nothing in here waits, locks or allocates. conductor.h owns the one Knobs.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mapping.h"

namespace knobs {

using mapping::Added;
using mapping::kFull;
using mapping::kJump;
using mapping::kReversed;
using mapping::Mode;
using mapping::Source;

constexpr int kMaxKnobs = 64;
constexpr int kMaxPerSource = 8;  // things one knob can move
constexpr int kNameLen = 32;
constexpr int kSlowest = 30, kFastest = 300;  // tempo in beats a minute, for knobs and the page

enum class Target : uint8_t {
    Unit,  // the keyboard plays this one
    NextUnit,
    PreviousUnit,
    Setting,  // of one unit, whichever has the keyboard
    Tune,     // play or pause
    TuneStop,
    Tempo,
    Tap,
    Run,  // or stop, if it runs
    Stop,
    // Of one unit, or of the one that has the keyboard if none is named
    LoopRecord,  // or end it, if it records
    LoopStop,    // or play, if it does not
    LoopMute,
    LoopTake,
    LoopUndo,
    Count  // what is stored depends on these numbers, so new ones come right before this one
};

// Stored in NVS as it is
struct Knob {
    Source source;    // Controller or Key
    uint8_t number;   // of the controller or key
    uint8_t channel;  // 1 to 16, 0 for any
    Target target;
    uint8_t unit[6];  // which one, nothing but 0 for a target without
    Mode mode;
    uint8_t flags;  // mapping::kReversed, mapping::kJump
    // Setting: positions from 0 to kFull, so that they also fit a unit that is away.
    // Tempo: beats a minute
    int16_t low, high;
    uint16_t setting;
    char name[kNameLen];  // Setting: what the unit called it, for the page
};
static_assert(sizeof(Knob) == 50, "what is stored depends on this");

// As it was stored until 2026-12-20, with the place of the unit in the band
struct KnobBefore {
    Source source;
    uint8_t number, channel;
    Target target;
    uint8_t place;
    Mode mode;
    uint8_t flags, reserved;
    int16_t low, high;
    uint16_t setting, reserved2;
    char name[kNameLen];
};
static_assert(sizeof(KnobBefore) == 48, "what is stored depends on this");
// Takes over those whose unit is known. id: of the unit at each of the `places`, all 0 for none.
// Returns how many
int from_before(const KnobBefore *in, int count, const uint8_t (*id)[6], int places, Knob *out);

const char *name_of(Target t);
bool from_name(const char *name, Target &t);
bool has_unit(Target t);    // it needs one
bool takes_unit(Target t);  // or can have one
bool is_press(Target t);  // a press does it once. A Setting can also be one, the unit knows

// Makes a knob fit to use, whatever it came from. False if there is nothing to save.
bool clean(Knob &k);
void set_defaults(Knob &k);  // the range. target has to be set
bool same_target(const Knob &a, const Knob &b);
bool same_source(const Knob &a, const Knob &b);

// What a knob makes happen, and what it has to know for that
class Out {
public:
    struct Setting {
        uint8_t kind;  // band::SettingKind
        uint16_t steps, value;
    };
    virtual ~Out() = default;
    virtual void press(const Knob &k) = 0;
    // False if that unit is away or has not told about this setting
    virtual bool about(const uint8_t unit[6], uint16_t setting, Setting &s) = 0;
    virtual void set(const uint8_t unit[6], uint16_t setting, uint16_t value) = 0;
    virtual int tempo() = 0;  // whole beats a minute
    virtual void set_tempo(int tempo) = 0;
};

class Knobs {
public:
    void load(const Knob *list, int count);
    int count() const { return count_; }
    const Knob &at(int i) const { return slot_[i].knob; }
    bool waiting(int i) const;  // it has not reached the present value yet

    // learned: takes the place of the knob that had this target before
    Added add(const Knob &k, bool learned, int *where = nullptr);
    // What a pad holds down that loses its knob goes back first, as if it was let go
    Added replace(int i, const Knob &k, Out &out);
    bool remove(int i, Out &out);
    void only(int i, Out &out);  // removes all others with the same knob

    // One channel message. True if it is used up.
    bool feed(uint8_t status, uint8_t data1, uint8_t data2, Out &out);
    void released(Out &out);  // the keyboard is gone, with whatever was pressed

    // The next knob, button or pad gets `what`. A key counts once it is let go.
    void learn(const Knob &what);
    void stop_learning() { learning_ = false; }
    bool learning() const { return learning_; }
    const Knob &learning_what() const { return what_; }
    int learning_key() const { return learning_ ? candidate_ : -1; }
    uint32_t learned() const { return learned_; }  // goes up each time learning came to an end
    int learned_index() const { return learned_index_; }
    Added learned_result() const { return learned_result_; }

private:
    struct Slot {
        Knob knob;
        mapping::Pickup pickup;
        bool down;
    };
    bool hear(Source s, uint8_t number, uint8_t channel, int pos, Out &out);
    void run(Slot &slot, int pos, Out &out, bool quiet = false);
    void let_go(Slot &slot, Out &out);
    void drop(int i);

    Slot slot_[kMaxKnobs] = {};
    int count_ = 0;
    bool learning_ = false;
    Knob what_ = {};
    int candidate_ = -1;
    uint8_t candidate_channel_ = 0;
    uint32_t learned_ = 0;
    int learned_index_ = -1;
    Added learned_result_ = Added::Ok;
};

}  // namespace knobs
