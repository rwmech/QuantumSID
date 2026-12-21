/*
 * port.cpp
 * Description: one way out to the gear: what waits to be sent, what is thinned out when there is no
 *              time for it, and how every key that went down comes up again
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: port.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "port.h"

#include <string.h>

namespace {

constexpr uint8_t kOff = 0x80, kOn = 0x90, kController = 0xb0, kProgram = 0xc0, kPressure = 0xd0, kBend = 0xe0;
constexpr uint8_t kSoundOff = 120, kReset = 121, kLocal = 122, kNotesOff = 123;
constexpr uint8_t kPlainRelease = 64;  // for gear that takes no notice of how fast a key comes up

uint8_t kind(uint8_t status) { return status & 0xf0; }
int length(uint8_t status) { return kind(status) == kProgram || kind(status) == kPressure ? 2 : 3; }
bool is_pedal(uint8_t number) { return number >= 64 && number <= 69; }

// 6, 38 and 96 to 101 set parameters of the gear, such as its tuning and how far the wheel bends.
// Nothing here would put those back, and some gear keeps them.
// 122 takes the sound away from the keys of the piano itself, and who sits there would not know why.
// The ones above 123 change which channels it hears.
bool stays_here(uint8_t number)
{
    return number == 6 || number == 38 || (number >= 96 && number <= 101) || number >= kLocal;
}

// Only the newest place of these counts. The rest has a meaning of its own each time: banks,
// buttons, and 88, which belongs to the note behind it
bool only_newest(uint8_t status, uint8_t number)
{
    if (kind(status) == kBend || kind(status) == kPressure) return true;
    if (kind(status) != kController || number == 32) return false;
    return (number >= 1 && number < 64) || (number >= 70 && number < 80) || (number >= 91 && number <= 95);
}

}  // namespace

// Volume stays where it is. Somebody may sit at the piano
const Port::Rest Port::kRest[kRests] = {
    {kController, 64, 0}, {kController, 66, 0}, {kController, 67, 0}, {kController, 65, 0},
    {kController, 68, 0}, {kController, 69, 0}, {kController, 1, 0},  {kController, 2, 0},
    {kController, 11, 127}, {kPressure, 0, 0},  {kBend, 0, 8192},
};

int Port::rest_of(uint8_t status, uint8_t d1)
{
    for (int i = 0; i < kRests; i++) {
        if (kRest[i].kind == kind(status) && (kRest[i].kind != kController || kRest[i].number == d1)) return i;
    }
    return -1;
}

uint16_t Port::position(uint8_t status, uint8_t d1, uint8_t d2)
{
    return kind(status) == kBend ? d1 | d2 << 7 : kind(status) == kPressure ? d1 : d2;
}

int Port::owed() const
{
    int n = sounding_ + 2;  // all notes off, and the pedal even if it is up
    for (int i = 0; i < kRests; i++) n += value_[i] != kRest[i].value;
    return n;
}

void Port::append(uint8_t status, uint8_t d1, uint8_t d2, uint8_t cable, uint32_t now)
{
    if (count_ >= kRoom) return;  // cannot be, see owed()
    items_[count_++] = {status, d1, d2, cable, now};
}

void Port::remove(int index)
{
    count_--;
    memmove(items_ + index, items_ + index + 1, (count_ - index) * sizeof items_[0]);
}

// Where an older place of the same wheel waits that may go, or -1. The new one goes to the end, so
// it never overtakes a note. A pedal that is pressed and released is two things and not one: there
// only a step goes that changes nothing between the one before and the one after.
int Port::replaceable(uint8_t status, uint8_t d1, uint8_t d2) const
{
    const bool pedal = kind(status) == kController && is_pedal(d1);
    if (!pedal && !only_newest(status, d1)) return -1;
    const auto same = [&](const Item &i) {
        return i.status == status && i.cable == cable_ && (kind(status) != kController || i.d1 == d1);
    };
    int at = count_ - 1;
    while (at >= 0 && !same(items_[at])) at--;
    if (at < 0 || !pedal) return at;
    int before = at - 1;
    while (before >= 0 && !same(items_[before])) before--;
    const int was = before >= 0 ? items_[before].d2 : wire_[rest_of(status, d1)];
    const int middle = items_[at].d2;
    return middle && (middle >= 64) == (d2 >= 64) && (middle >= 64) == (was >= 64) ? at : -1;
}

bool Port::put(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now)
{
    const int old = replaceable(status, d1, d2);
    const int rest = rest_of(status, d1);
    const uint16_t before = rest < 0 ? 0 : value_[rest];
    if (rest >= 0) value_[rest] = position(status, d1, d2);
    if (free() + (old >= 0) < 1 + owed()) {
        if (rest >= 0) value_[rest] = before;
        figures_.refused++;
        return false;
    }
    if (old >= 0) {
        remove(old);
        figures_.thinned++;
    }
    append(status, d1, d2, now);
    return true;
}

void Port::note_on(uint8_t note, uint8_t velocity, uint32_t now)
{
    if (!open_) return;
    // Itself, and either its end later or the one of its first start now
    if (free() < 2 + owed()) {
        figures_.refused++;
        note_off(note, kPlainRelease, now);  // its first one, if there was one
        return;
    }
    // Some gear counts and would want two ends for two starts
    note_off(note, kPlainRelease, now);
    append(kOn | channel_, note, velocity, now);
    last_[note] = 1;
    sounding_++;
}

void Port::note_off(uint8_t note, uint8_t velocity, uint32_t now)
{
    if (!open_ || !last_[note]) return;
    append(kOff | channel_, note, velocity, now);
    last_[note] = 0;
    sounding_--;
}

void Port::controller(uint8_t number, uint8_t value, uint32_t now)
{
    if (!open_) return;
    switch (number) {
    case kSoundOff:
        release(now);
        put(kController | channel_, number, 0, now);
        return;
    case kReset:
        put_to_rest(now);
        put(kController | channel_, number, 0, now);
        return;
    case kNotesOff:
        end_notes(now);
        put(kController | channel_, number, 0, now);
        return;
    default:
        if (stays_here(number)) return;
        put(kController | channel_, number, value, now);
    }
}

void Port::bend(uint16_t value, uint32_t now)
{
    if (open_) put(kBend | channel_, value & 0x7f, value >> 7, now);
}

void Port::pressure(uint8_t value, uint32_t now)
{
    if (open_) put(kPressure | channel_, value, 0, now);
}

void Port::program(uint8_t number, uint32_t now)
{
    if (open_) put(kProgram | channel_, number, 0, now);
}

// Starts that wait are dropped, and what has started ends
void Port::end_notes(uint32_t now)
{
    bool ends[128] = {};
    int kept = 0;
    for (int i = 0; i < count_; i++) {
        if (kind(items_[i].status) == kOn) continue;
        if (kind(items_[i].status) == kOff) ends[items_[i].d1] = true;
        items_[kept++] = items_[i];
    }
    count_ = kept;
    for (int n = 0; n < 128; n++) {
        if (!held_[n] || ends[n]) continue;
        const int at = held_[n] - 1;
        append(kOff | (at & 15), n, kPlainRelease, at >> 4, now);
    }
    memset(last_, 0, sizeof last_);
    sounding_ = 0;
}

// Not with put(): the room for these was kept since each of them was moved
void Port::put_to_rest(uint32_t now)
{
    for (int i = 0; i < kRests; i++) {
        const Rest &r = kRest[i];
        if (i && value_[i] == r.value) continue;
        value_[i] = r.value;
        if (r.kind == kBend) append(r.kind | channel_, r.value & 0x7f, r.value >> 7, now);
        else if (r.kind == kPressure) append(r.kind | channel_, r.value, 0, now);
        else append(r.kind | channel_, r.number, r.value, now);
    }
}

void Port::release(uint32_t now)
{
    if (!open_) return;
    end_notes(now);
    append(kController | channel_, kNotesOff, 0, now);
    put_to_rest(now);
}

void Port::aim(uint8_t channel, uint8_t cable, uint32_t now)
{
    if (channel == channel_ && cable == cable_) return;
    release(now);
    channel_ = channel;
    cable_ = cable;
    const int here = where(channel, cable);
    if (todo_[here]) {  // now and not later: what is played next must not be swept away
        if (sweep_ >= 0) todo_[sweep_where_] = true;
        sweep_at(here);
    }
}

void Port::sweep_at(int where)
{
    todo_[where] = false;
    sweep_where_ = where;
    sweep_ = 0;
}

// The channel in use first, then the others that may still hold something
void Port::sweep(bool hard)
{
    const int here = where(channel_, cable_);
    used_[here] = true;  // who knows
    todo_ = used_;
    hard_ = hard;
    sweep_at(here);
}

// One channel is done, on to the next
void Port::swept()
{
    sweep_ = -1;
    bool holds = sweep_where_ == where(channel_, cable_);
    for (const uint16_t h : held_) holds = holds || h == sweep_where_ + 1;
    if (!holds) used_[sweep_where_] = sounded_[sweep_where_] = false;
    for (int w = 0; w < 256; w++) {
        if (todo_[w]) {
            sweep_at(w);
            return;
        }
    }
}

bool Port::unswept(int where, int note) const
{
    return todo_[where] || (sweep_ >= 0 && sweep_where_ == where && sweep_ <= kHead + note);
}

void Port::open(uint32_t)
{
    close();
    open_ = true;
    sweep(false);
}

void Port::close()
{
    open_ = ask_ = false;
    count_ = realtimes_ = sounding_ = 0;
    sweep_ = -1;
    todo_.reset();
    memset(last_, 0, sizeof last_);
    memset(held_, 0, sizeof held_);
    for (int i = 0; i < kRests; i++) value_[i] = wire_[i] = kRest[i].value;
}

void Port::panic(uint32_t now)
{
    if (!open_) return;
    release(now);  // what is known goes first, on whichever channel it is
    sweep(true);
}

void Port::realtime(uint8_t byte)
{
    if (!open_) return;
    if (byte != 0xf8) realtimes_ = 0;  // start or stop: what waited before it means nothing any more
    if (realtimes_ < kRealtime) realtime_[realtimes_++] = byte;
    else figures_.refused++;
}

// What nobody knows the state of: first the pedal and the wheels, at once, and later every key,
// whenever there is nothing better to do. A key that is down by then is a new one and stays.
bool Port::next_of_sweep(Message &out, bool head)
{
    if (sweep_ < 0) return false;
    const uint8_t channel = sweep_where_ & 15, cable = sweep_where_ >> 4;
    const uint8_t control = kController | channel;
    while (head && sweep_ < kHead) {
        const int i = sweep_++;
        if (i == 0) {
            out = {{control, 64, 0}, 3, 0};
        } else if (i == 1) {
            out = {{control, kNotesOff, 0}, 3, 0};
        } else if (i == 2) {
            if (!hard_) continue;
            out = {{control, kSoundOff, 0}, 3, 0};
        } else {
            const Rest &r = kRest[i - 2];
            const uint8_t status = r.kind | channel;
            if (r.kind == kBend) out = {{status, uint8_t(r.value & 0x7f), uint8_t(r.value >> 7)}, 3, 0};
            else if (r.kind == kPressure) out = {{status, uint8_t(r.value)}, 2, 0};
            else out = {{status, r.number, uint8_t(r.value)}, 3, 0};
        }
        out.cable = cable;
        return true;
    }
    while (!head && sweep_ >= kHead) {
        const int note = sweep_++ - kHead;
        const bool held = held_[note] == sweep_where_ + 1;
        if (note == 127) swept();
        if (!held) {
            out = {{uint8_t(kOff | channel), uint8_t(note), kPlainRelease}, 3, cable};
            return true;
        }
    }
    return false;
}

void Port::sent(const Item &i, uint32_t now)
{
    used_[where(i.status, i.cable)] = true;
    if (kind(i.status) == kOn || (kind(i.status) == kController && is_pedal(i.d1) && i.d2 >= 64)) {
        sounded_[where(i.status, i.cable)] = true;
    }
    const int rest = rest_of(i.status, i.d1);
    if (rest >= 0) wire_[rest] = position(i.status, i.d1, i.d2);
    if (kind(i.status) == kOn) {
        held_[i.d1] = where(i.status, i.cable) + 1;
        figures_.notes++;
        if (now - i.at > figures_.slowest) figures_.slowest = now - i.at;
    } else {
        if (kind(i.status) == kOff) held_[i.d1] = 0;
        figures_.others++;
    }
}

uint32_t Port::behind(uint32_t now) const
{
    const uint32_t gone = now - behind_at_;
    return behind_ > gone ? behind_ - gone : 0;
}

uint32_t Port::too_early(int bytes, uint32_t most, uint32_t now) const
{
    const uint32_t then = behind(now) + bytes * kByte;
    return then > most ? then - most : 0;
}

void Port::on_wire(int bytes, uint32_t now)
{
    behind_ = behind(now) + bytes * kByte;
    behind_at_ = now;
}

uint32_t Port::pause(uint32_t now) const
{
    if (realtimes_) return 0;
    if (sweep_ >= 0 && sweep_ < kHead) return too_early(3, kAhead, now);
    if (ask_) return too_early(6, kAhead, now);
    if (count_) return too_early(3, only_newest(items_[0].status, items_[0].d1) ? kAheadWheel : kAhead, now);
    return sweep_ >= 0 ? behind(now) : kNothing;  // the keys of a sweep never make others wait
}

bool Port::next(Message &out, uint32_t now)
{
    out = {};
    if (pause(now)) return false;  // kNothing too
    if (realtimes_) {
        out.data[0] = realtime_[0];
        out.size = 1;
        memmove(realtime_, realtime_ + 1, --realtimes_);
        on_wire(1, now);
        return true;
    }
    if (next_of_sweep(out, true)) {
        on_wire(out.size, now);
        figures_.others++;
        return true;
    }
    if (ask_) {
        ask_ = false;
        out = {{0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7}, 6, cable_};
        on_wire(6, now);
        figures_.others++;
        return true;
    }
    while (count_) {
        const Item i = items_[0];
        // It may still sound from before, and two starts would want two ends
        const int here = where(i.status, i.cable);
        if (kind(i.status) == kOn && now - i.at <= kLate && unswept(here, i.d1) && ended_ != (here << 8 | i.d1)) {
            ended_ = here << 8 | i.d1;
            out = {{uint8_t(kOff | (i.status & 15)), i.d1, kPlainRelease}, 3, i.cable};
            on_wire(out.size, now);
            figures_.others++;
            return true;
        }
        if (kind(i.status) == kOn) ended_ = -1;
        remove(0);
        if (kind(i.status) == kOn && now - i.at > kLate) {
            figures_.late++;
            continue;
        }
        // The end of one that was too late. What held_ does not know, a sweep ends
        if (kind(i.status) == kOff && !held_[i.d1]) continue;
        sent(i, now);
        out = {{i.status, i.d1, i.d2}, uint8_t(length(i.status)), i.cable};
        on_wire(out.size, now);
        return true;
    }
    if (behind(now)) return false;
    if (next_of_sweep(out, false)) {
        on_wire(out.size, now);
        figures_.others++;
        return true;
    }
    return false;
}
