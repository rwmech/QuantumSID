/*
 * bridge.cpp
 * Description: what the band plays, put on the channel, the keys and the sound of the gear
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: bridge.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "bridge.h"

#include <math.h>
#include <string.h>

namespace {

constexpr uint8_t kClock = 0xf8, kStart = 0xfa, kGoOn = 0xfb, kStop = 0xfc;
constexpr int kFixed = 100;

bool seven_bits(int v) { return v >= 0 && v <= 127; }
bool or_none(uint8_t v) { return v <= 127 || v == Settings::kNone; }

}  // namespace

bool Settings::good() const
{
    return channel <= 15 && low <= high && high <= 127 && transpose >= -48 && transpose <= 48 &&
           curve < Curve::Count && cable <= 15 && or_none(bank_high) && or_none(bank_low) && or_none(program) &&
           or_none(volume);
}

bool Settings::operator==(const Settings &o) const
{
    return channel == o.channel && low == o.low && high == o.high && transpose == o.transpose && curve == o.curve &&
           cable == o.cable && clock == o.clock && bank_high == o.bank_high && bank_low == o.bank_low &&
           program == o.program && volume == o.volume;
}

// Soft makes light playing louder, hard makes it quieter. Both keep the ends
uint8_t shaped(Curve curve, uint8_t velocity)
{
    if (curve == Curve::AsPlayed || velocity < 1 || velocity > 127) return velocity;
    if (curve == Curve::Fixed) return kFixed;
    return 1 + lroundf(126 * powf((velocity - 1) / 126.0f, curve == Curve::Soft ? 0.6f : 1.6f));
}

void Bridge::forget() { memset(notes_, 0, sizeof notes_); }

bool Bridge::use(const Settings &s, uint32_t now)
{
    if (!s.good()) return false;
    const Settings before = settings_;
    // A new channel lets go in aim()
    if (s.transpose != before.transpose || s.low != before.low || s.high != before.high || s.cable != before.cable) {
        release(now);
    } else if (s.channel != before.channel) {
        forget();
    }
    if (before.clock && !s.clock && running_) realtime(kStop);
    settings_ = s;
    aim(now);
    const bool sound = s.bank_high != before.bank_high || s.bank_low != before.bank_low || s.program != before.program;
    if (sound) {
        bank_high_ = s.bank_high;
        bank_low_ = s.bank_low;
        program_ = s.program;
    }
    if (sound || s.channel != before.channel || s.cable != before.cable) {
        choose(now);
    }
    if (s.volume != before.volume || s.channel != before.channel || s.cable != before.cable) {
        set_volume(now);
    }
    return true;
}

// Banks count with the next program, so they go in front of it. A program without a bank is one of
// bank 0: else it came from the bank the gear is in now, and after its next start from another
void Bridge::choose(uint32_t now)
{
    if (program_ <= 127) {
        if (bank_high_ > 127) bank_high_ = 0;
        if (bank_low_ > 127) bank_low_ = 0;
    }
    if (bank_high_ <= 127) out.controller(0, bank_high_, now);
    if (bank_low_ <= 127) out.controller(32, bank_low_, now);
    if (program_ <= 127) out.program(program_, now);
}

void Bridge::set_volume(uint32_t now)
{
    if (settings_.volume <= 127) out.controller(7, settings_.volume, now);
}

// Gear without that many cables would take no notice of what comes on one it does not have
void Bridge::aim(uint32_t now)
{
    out.aim(settings_.channel, cable(), now);
}

void Bridge::opened(int cables, uint32_t now)
{
    out.close();  // before it is aimed: nothing more goes to what was there before
    cables_ = cables;
    aim(now);
    out.open(now);
    choose(now);
    set_volume(now);
}

void Bridge::note_on(int key, int velocity, uint32_t now)
{
    if (velocity == 0) {
        note_off(key, 64, now);
        return;
    }
    if (key < settings_.low || key > settings_.high || velocity < 0 || velocity > 127) return;
    const int note = key + settings_.transpose;
    if (!seven_bits(note)) return;
    notes_[key] = note + 1;
    const uint8_t v = shaped(settings_.curve, velocity);
    out.note_on(note, v, now);
}

void Bridge::note_off(int key, int velocity, uint32_t now)
{
    if (!seven_bits(key) || !seven_bits(velocity) || !notes_[key]) return;
    const uint8_t note = notes_[key] - 1;
    notes_[key] = 0;
    out.note_off(note, velocity, now);
}

void Bridge::controller(int number, int value, uint32_t now)
{
    if (!seven_bits(number) || !seven_bits(value)) return;
    if (number == 0) bank_high_ = value;
    if (number == 32) bank_low_ = value;
    if (number == 7) settings_.volume = value;  // whoever moved it last
    if (number == 120 || number == 123) forget();
    out.controller(number, value, now);
}

void Bridge::bend(int value, uint32_t now)
{
    if (value < -8192 || value > 8191) return;
    out.bend(value + 8192, now);
}

void Bridge::pressure(int value, uint32_t now)
{
    if (!seven_bits(value)) return;
    out.pressure(value, now);
}

void Bridge::program(int number, uint32_t now)
{
    if (!seven_bits(number)) return;
    program_ = number;
    if (bank_high_ > 127 || bank_low_ > 127) choose(now);
    else out.program(number, now);
}

void Bridge::release(uint32_t now)
{
    forget();
    out.release(now);
}

void Bridge::panic(uint32_t now)
{
    forget();
    out.panic(now);
}

void Bridge::realtime(uint8_t byte)
{
    if (!settings_.clock || (byte != kClock && byte != kStart && byte != kGoOn && byte != kStop)) return;
    running_ = byte == kStart || byte == kGoOn || (byte == kClock && running_);
    out.realtime(byte);
}
