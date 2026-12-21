/*
 * played.cpp
 * Description: what is played on the gear, on its way to the band: without what the gear only gives
 *              back, and in a queue that never loses the end of a note
 * Status: complete, tested on a PC by tests/played_test.cpp
 * Required: played.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "played.h"

#include <string.h>

#include <algorithm>

namespace {

constexpr uint8_t kOff = 0x80, kOn = 0x90, kController = 0xb0, kPressure = 0xd0, kBend = 0xe0;
constexpr int kAny = -1;

uint8_t kind(uint8_t status) { return status & 0xf0; }

// How far it is from where it rests. For a pedal only which half counts
uint16_t off_rest(uint8_t status, uint8_t d1, uint8_t d2)
{
    if (kind(status) == kBend) return d1 + (d2 << 7) - 8192;  // anything but 0
    if (kind(status) == kPressure) return d1;
    return d1 >= 64 && d1 <= 69 ? d2 >= 64 : d2;
}

}  // namespace

// What went out ---------------------------------------------------------------------------------------

void Played::forget_oldest()
{
    const Sent &s = out_[out_first_];
    if (!s.back) {
        in_row_ = 0;
        // Its start came back and it did not. Nobody waits for it any more, or it would take away
        // the end of what somebody plays later
        if (kind(s.status) == kOff && owed_[s.d1]) owed_[s.d1]--;
    }
    out_first_ = (out_first_ + 1) % kOut;
    out_count_--;
}

void Played::expire(uint32_t now)
{
    while (out_count_ && (out_[out_first_].back || now - out_[out_first_].at > kBack)) forget_oldest();
}

void Played::sent(const uint8_t *d, int length, uint32_t now)
{
    if (length < 2 || d[0] < 0x80 || d[0] >= 0xf0) return;
    expire(now);
    if (out_count_ == kOut) forget_oldest();
    out_[(out_first_ + out_count_++) % kOut] = {d[0], d[1], length > 2 ? d[2] : uint8_t(0), false, now};
}

// The channel does not count: some gear sends on another one than it listens to
Played::Sent *Played::find(uint8_t want, uint8_t d1, int d2)
{
    for (int i = 0; i < out_count_; i++) {
        Sent &s = out_[(out_first_ + i) % kOut];
        if (!s.back && kind(s.status) == want && s.d1 == d1 && (d2 == kAny || s.d2 == d2)) return &s;
    }
    return nullptr;
}

void Played::take(Sent &s)
{
    s.back = true;
    in_row_ = std::min(in_row_ + 1, 1000);
}

// What comes in ---------------------------------------------------------------------------------------

// Whether this is one of ours, or nobody's
bool Played::back_key(uint8_t status, uint8_t key, uint8_t velocity)
{
    const uint16_t channel = 1 << (status & 15);
    if (kind(status) == kOn && velocity) {
        if (Sent *const s = find(kOn, key, velocity)) {
            take(*s);
            owed_[key] = std::min(owed_[key] + 1, 255);
            return true;
        }
        down_[key] |= channel;
        return false;
    }
    Sent *const end = find(kOff, key, kAny);
    if (!(owed_[key] && end) && (down_[key] & channel)) {
        down_[key] &= ~channel;
        return false;
    }
    if (owed_[key]) owed_[key]--;
    if (end) take(*end);
    return true;
}

uint16_t *Played::place(uint8_t status, uint8_t d1)
{
    switch (kind(status)) {
    case kController: return &knob_[d1];
    case kPressure: return &pressure_;
    case kBend: return &bend_;
    default: return nullptr;
    }
}

bool Played::back_other(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint16_t *const now = place(status, d1);
    const uint16_t to = off_rest(status, d1, d2);
    Sent *const s = find(kind(status), d1, d2);
    // The pedal goes up here and there at the same time: with gear that gives nothing back this is
    // the one that somebody played. Taken for ours, his pedal would stay down in the band
    if (s && (gives_all_back() || !now || to || !*now)) {
        take(*s);
        return true;
    }
    if (now) *now = to;
    return false;
}

bool Played::came(const uint8_t *d, int length, int64_t at)
{
    if (length < 2 || length > 3 || d[0] < 0x80 || d[0] >= 0xf0 || d[1] > 127 || (length > 2 && d[2] > 127)) return false;
    expire(static_cast<uint32_t>(at));
    const uint8_t d2 = length > 2 ? d[2] : 0;
    const bool key = kind(d[0]) == kOff || kind(d[0]) == kOn;
    if (key ? back_key(d[0], d[1], d2) : back_other(d[0], d[1], d2)) {
        figures_.echoes++;
        return false;
    }
    const bool ends = kind(d[0]) == kOff || (kind(d[0]) == kOn && !d2) ||
                      (!key && place(d[0], d[1]) && !off_rest(d[0], d[1], d2));
    put(d, length, at, ends);
    return true;
}

void Played::gone()
{
    out_count_ = 0;
    in_row_ = 0;
    memset(owed_, 0, sizeof owed_);
    memset(down_, 0, sizeof down_);
    memset(knob_, 0, sizeof knob_);
    bend_ = pressure_ = 0;
    let_go();
}

// The queue -------------------------------------------------------------------------------------------

void Played::let_go()
{
    let_go_ = let_go_ || any_;
    any_ = false;
    count_ = 0;
}

void Played::pass_on(bool on)
{
    if (on == on_) return;
    on_ = on;
    let_go();
}

// The last quarter is for ends
void Played::put(const uint8_t *d, int length, int64_t at, bool ends)
{
    if (!on_) return;
    if (count_ >= (ends ? kRoom : kRoom * 3 / 4)) {
        if (ends) {
            figures_.broken++;
            let_go();
        } else {
            figures_.refused++;
        }
        return;
    }
    any_ = true;
    queue_[(first_ + count_++) % kRoom] = {{d[0], d[1], length > 2 ? d[2] : uint8_t(0)}, at};
}

Played::Next Played::next(Message &out)
{
    if (!on_) return Next::Nothing;  // a let-go that waits goes once the band asks again
    if (let_go_) {
        let_go_ = false;
        return Next::LetGo;
    }
    if (!count_) return Next::Nothing;
    out = queue_[first_];
    first_ = (first_ + 1) % kRoom;
    count_--;
    return Next::Message;
}
