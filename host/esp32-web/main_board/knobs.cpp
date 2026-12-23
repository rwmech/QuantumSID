/*
 * knobs.cpp
 * Description: the knobs, pads and keys that belong to the main board itself, see knobs.h
 * Status: complete, tested on a PC by main_board/tests/knobs_test.cpp
 * Required: main/mapping.h, common/band_protocol.h. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "knobs.h"

#include <string.h>

#include <algorithm>

#include "band_protocol.h"

namespace knobs {
namespace {

struct TargetInfo {
    const char *name;  // in requests
    bool press;
    bool unit;
    bool maybe = false;  // a unit, or the one that has the keyboard
};
constexpr TargetInfo kTargets[] = {
    {"unit", true, true},   {"nextunit", true, false}, {"previousunit", true, false}, {"setting", false, true},
    {"tune", true, true},   {"tunestop", true, true},  {"tempo", false, false},       {"tap", true, false},
    {"run", true, false},   {"stop", true, false},
    {"looprecord", true, false, true}, {"loopstop", true, false, true}, {"loopmute", true, false, true},
    {"looptake", true, false, true},   {"loopundo", true, false, true},
};
static_assert(sizeof kTargets / sizeof kTargets[0] == static_cast<size_t>(Target::Count), "one row for each target");

const TargetInfo &info(Target t) { return kTargets[static_cast<int>(t)]; }

// What mapping::decide() needs to know, with the range in the units of the value
mapping::Map as_map(const Knob &k, int low, int high)
{
    mapping::Map m = {};
    m.mode = k.mode;
    m.flags = k.flags;
    m.low = static_cast<int16_t>(low);
    m.high = static_cast<int16_t>(high);
    return m;
}

}  // namespace

const char *name_of(Target t) { return t < Target::Count ? info(t).name : ""; }
bool has_unit(Target t) { return info(t).unit; }
bool takes_unit(Target t) { return info(t).unit || info(t).maybe; }
bool is_press(Target t) { return info(t).press; }

bool from_name(const char *name, Target &t)
{
    for (int i = 0; i < static_cast<int>(Target::Count); i++) {
        if (strcmp(name, kTargets[i].name) == 0) {
            t = static_cast<Target>(i);
            return true;
        }
    }
    return false;
}

void set_defaults(Knob &k)
{
    k.low = k.target == Target::Tempo ? 60 : 0;
    k.high = k.target == Target::Tempo ? 180 : k.target == Target::Setting ? kFull : 0;
}

int from_before(const KnobBefore *in, int count, const uint8_t (*id)[6], int places, Knob *out)
{
    int n = 0;
    for (int i = 0; i < count; i++) {
        const KnobBefore &b = in[i];
        Knob k = {};
        k.source = b.source;
        k.number = b.number;
        k.channel = b.channel;
        k.target = b.target;
        if (b.place >= 1 && b.place <= places) {
            memcpy(k.unit, id[b.place - 1], sizeof k.unit);
        }
        k.mode = b.mode;
        k.flags = b.flags;
        k.low = b.low;
        k.high = b.high;
        k.setting = b.setting;
        memcpy(k.name, b.name, sizeof k.name);
        if (clean(k)) {  // not if there is no such unit any more
            out[n++] = k;
        }
    }
    return n;
}

bool clean(Knob &k)
{
    if ((k.source != Source::Controller && k.source != Source::Key) || k.target >= Target::Count ||
        k.mode >= Mode::Count || k.number > 127 || k.channel > 16) {
        return false;
    }
    if (!takes_unit(k.target)) {
        memset(k.unit, 0, sizeof k.unit);
    } else if (has_unit(k.target) && std::all_of(k.unit, k.unit + sizeof k.unit, [](uint8_t b) { return b == 0; })) {
        return false;
    }
    if (k.target == Target::Setting && k.setting == 0) {
        return false;
    }
    k.flags &= kReversed | kJump;
    k.name[kNameLen - 1] = 0;
    memset(k.name + strlen(k.name), 0, kNameLen - strlen(k.name));
    if (k.target != Target::Setting) {
        k.setting = 0;
        memset(k.name, 0, sizeof k.name);
    }
    if (is_press(k.target)) {
        k.mode = Mode::Knob;
        k.flags = 0;
        k.low = k.high = 0;
        return true;
    }
    if (k.source == Source::Key && k.mode == Mode::Knob) {
        k.mode = Mode::Toggle;
    }
    const bool tempo = k.target == Target::Tempo;
    if (k.low < (tempo ? kSlowest : 0) || k.high > (tempo ? kFastest : kFull) || k.low >= k.high) {
        set_defaults(k);
    }
    return true;
}

bool same_target(const Knob &a, const Knob &b)
{
    return a.target == b.target && memcmp(a.unit, b.unit, sizeof a.unit) == 0 && a.setting == b.setting;
}

bool same_source(const Knob &a, const Knob &b)
{
    return a.source == b.source && a.number == b.number &&
           (a.channel == b.channel || a.channel == 0 || b.channel == 0);
}

// The list ------------------------------------------------------------------------

void Knobs::load(const Knob *list, int count)
{
    count_ = 0;
    learning_ = false;
    for (int i = 0; i < count && i < kMaxKnobs; i++) {
        add(list[i], false);
    }
}

bool Knobs::waiting(int i) const { return slot_[i].knob.mode == Mode::Knob && slot_[i].pickup.waiting(); }

Added Knobs::add(const Knob &k, bool learned, int *where)
{
    Knob fit = k;
    if (!clean(fit)) {
        return Added::Useless;
    }
    int of_source = 0, stays = 0;
    for (int i = 0; i < count_; i++) {
        const bool gone = same_target(slot_[i].knob, fit) && (learned || same_source(slot_[i].knob, fit));
        stays += !gone;
        of_source += !gone && same_source(slot_[i].knob, fit);
    }
    if (of_source >= kMaxPerSource) {
        return Added::TooMany;
    }
    if (stays >= kMaxKnobs) {
        return Added::Full;
    }
    for (int i = count_ - 1; i >= 0; i--) {
        if (same_target(slot_[i].knob, fit) && (learned || same_source(slot_[i].knob, fit))) {
            drop(i);
        }
    }
    slot_[count_] = Slot();
    slot_[count_].knob = fit;
    if (where) {
        *where = count_;
    }
    count_++;
    return Added::Ok;
}

Added Knobs::replace(int i, const Knob &k, Out &out)
{
    Knob fit = k;
    if (i < 0 || i >= count_ || !clean(fit)) {
        return Added::Useless;
    }
    int of_source = 0;
    for (int n = 0; n < count_; n++) {
        if (n != i && same_source(slot_[n].knob, fit)) {
            of_source++;
            if (same_target(slot_[n].knob, fit)) {
                return Added::Useless;  // twice the same
            }
        }
    }
    if (of_source >= kMaxPerSource) {
        return Added::TooMany;
    }
    const bool down = slot_[i].down;
    if (fit.mode != Mode::Hold || !same_target(slot_[i].knob, fit) || !same_source(slot_[i].knob, fit)) {
        let_go(slot_[i], out);
    }
    slot_[i] = Slot();
    slot_[i].knob = fit;
    slot_[i].down = down;
    return Added::Ok;
}

bool Knobs::remove(int i, Out &out)
{
    if (i < 0 || i >= count_) {
        return false;
    }
    let_go(slot_[i], out);
    drop(i);
    return true;
}

void Knobs::drop(int i)
{
    for (int n = i; n + 1 < count_; n++) {
        slot_[n] = slot_[n + 1];
    }
    count_--;
}

void Knobs::only(int i, Out &out)
{
    if (i < 0 || i >= count_) {
        return;
    }
    const Knob stays = slot_[i].knob;
    for (int n = count_ - 1; n >= 0; n--) {
        if (same_source(slot_[n].knob, stays) && !same_target(slot_[n].knob, stays)) {
            remove(n, out);
        }
    }
}

// Messages --------------------------------------------------------------------------

// As if it was let go, or a setting would stay as pressed
void Knobs::let_go(Slot &s, Out &out)
{
    if (s.down && s.knob.mode == Mode::Hold) {
        run(s, 0, out);
    }
    s.down = false;
}

void Knobs::released(Out &out)
{
    candidate_ = -1;
    for (int i = 0; i < count_; i++) {
        let_go(slot_[i], out);
    }
}

void Knobs::run(Slot &slot, int pos, Out &out, bool quiet)
{
    const Knob &k = slot.knob;
    const bool down = pos > kFull / 2;
    const bool changed = down != slot.down;
    const bool pressed = down && changed;
    slot.down = down;
    if (is_press(k.target)) {
        if (pressed && !quiet) {
            out.press(k);
        }
        return;
    }
    int low = k.low, high = k.high, current;
    bool jump = false;
    if (k.target == Target::Setting) {
        Out::Setting s;
        if (!out.about(k.unit, k.setting, s)) {
            return;
        }
        if (s.kind == band::SETTING_PRESS) {
            if (pressed && !quiet) {
                out.set(k.unit, k.setting, 1);
            }
            return;
        }
        low = band::value_at(k.low, 0, s.steps);
        high = band::value_at(k.high, 0, s.steps);
        current = s.value;
        jump = s.kind == band::SETTING_LEVEL;  // it is kept nowhere, so there is nothing to meet
    } else {
        current = out.tempo();
    }
    // Of a button only the press counts, or with Hold the press and the release
    if (k.mode == Mode::Knob ? false : k.mode == Mode::Hold ? !changed : !pressed) {
        return;
    }
    mapping::Map m = as_map(k, low, high);
    m.flags |= jump ? kJump : 0;
    int value;
    if (!mapping::decide(m, slot.pickup, pos, pressed, current, value) || quiet) {
        return;
    }
    if (k.target == Target::Setting) {
        out.set(k.unit, k.setting, static_cast<uint16_t>(value));
    } else {
        out.set_tempo(value);
    }
}

bool Knobs::feed(uint8_t status, uint8_t data1, uint8_t data2, Out &out)
{
    Source source;
    int pos;
    switch (status & 0xf0) {
    case 0x80:
        source = Source::Key;
        pos = 0;
        break;
    case 0x90:
        source = Source::Key;
        pos = data2 ? kFull : 0;
        break;
    case 0xb0:
        source = Source::Controller;
        pos = (data2 & 127) * (kFull / 127);
        break;
    default:
        return false;
    }
    const uint8_t number = data1 & 127;
    const uint8_t channel = (status & 15) + 1;
    if (learning_ && hear(source, number, channel, pos, out)) {
        return true;
    }
    bool used = false;
    for (int i = 0; i < count_; i++) {
        const Knob &k = slot_[i].knob;
        if (k.source == source && k.number == number && (k.channel == 0 || k.channel == channel)) {
            run(slot_[i], pos, out);
            used = true;
        }
    }
    return used;
}

void Knobs::learn(const Knob &what)
{
    what_ = what;
    candidate_ = -1;
    learning_ = true;
}

bool Knobs::hear(Source s, uint8_t number, uint8_t channel, int pos, Out &out)
{
    if (s == Source::Key) {
        if (pos) {
            candidate_ = number;
            candidate_channel_ = channel;
            return true;
        }
        if (candidate_ != number || candidate_channel_ != channel) {
            return false;  // it was down before learning started
        }
    } else if (number >= 120) {
        return false;  // not a knob: all notes off and its like
    } else if (pos == 0) {
        // Letting go of a button that was down before is not a choice
        for (int i = 0; i < count_; i++) {
            if (slot_[i].down && slot_[i].knob.source == s && slot_[i].knob.number == number) {
                return false;
            }
        }
    }
    Knob k = what_;
    k.source = s;
    k.number = number;
    k.channel = channel;
    k.flags = 0;
    // A button sends its full value at once, a knob passes other values first
    k.mode = s == Source::Key || (pos == kFull && number != 1) ? Mode::Toggle : Mode::Knob;
    set_defaults(k);
    learning_ = false;
    candidate_ = -1;
    learned_index_ = -1;
    for (int i = 0; i < count_; i++) {
        if (same_target(slot_[i].knob, k)) {
            let_go(slot_[i], out);  // the new one takes its place
        }
    }
    learned_result_ = add(k, true, &learned_index_);
    learned_++;
    if (learned_result_ == Added::Ok) {
        Slot &slot = slot_[learned_index_];
        run(slot, pos, out, true);  // so that it knows where the knob stands
        slot.down = s == Source::Controller && pos > kFull / 2;
    }
    return true;
}

}  // namespace knobs
