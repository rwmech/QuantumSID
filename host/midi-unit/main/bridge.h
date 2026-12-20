/*
 * bridge.h
 * Description: what the band plays, put on the channel, the keys and the sound of the gear
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: port.h. No ESP-IDF in here
 *
 * Not safe across tasks, gear.cpp has the lock.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "port.h"

enum class Curve : uint8_t { AsPlayed, Soft, Hard, Fixed, Count };

struct Settings {
    static constexpr uint8_t kNone = 0xff;
    static constexpr int kUsualVolume = 100;  // what General MIDI starts with
    uint8_t channel = 0;             // 0 to 15, shown as 1 to 16
    uint8_t low = 0, high = 127;     // keys it takes, before transpose
    int8_t transpose = 0;            // -48 to 48
    Curve curve = Curve::AsPlayed;
    uint8_t cable = 0;               // 0 to 15, an adapter can have several ports in one
    bool clock = false;              // pass on clock, start and stop
    uint8_t bank_high = kNone, bank_low = kNone, program = kNone;  // the sound, 0 to 127 each
    uint8_t volume = kNone;  // controller 7. Nobody has moved it: it stays as the gear has it

    bool good() const;  // for what comes from storage
    bool operator==(const Settings &o) const;
};

uint8_t shaped(Curve curve, uint8_t velocity);  // 1 to 127 gives 1 to 127

class Bridge {
public:
    Port out;

    const Settings &settings() const { return settings_; }
    // Lets go of everything first if that decides where a key goes. False and no change if not good()
    bool use(const Settings &s, uint32_t now);

    void opened(int cables, uint32_t now);  // gear is there, and how many cables it has
    int cable() const { return settings_.cable < cables_ ? settings_.cable : 0; }  // the one in use

    // As in gear.h, and out of range does nothing
    void note_on(int key, int velocity, uint32_t now);
    void note_off(int key, int velocity, uint32_t now);
    void controller(int number, int value, uint32_t now);
    void bend(int value, uint32_t now);
    void pressure(int value, uint32_t now);
    void program(int number, uint32_t now);
    void release(uint32_t now);
    void panic(uint32_t now);
    void realtime(uint8_t byte);  // 0xf8 clock, 0xfa start, 0xfb go on, 0xfc stop

private:
    void aim(uint32_t now);
    void choose(uint32_t now);
    void set_volume(uint32_t now);
    void forget();

    Settings settings_;
    uint8_t bank_high_ = Settings::kNone, bank_low_ = Settings::kNone, program_ = Settings::kNone;
    uint8_t notes_[128] = {};  // what was sent for a key that is down, + 1
    bool running_ = false;
    int cables_ = 16;
};
