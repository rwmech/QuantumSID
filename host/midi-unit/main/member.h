/*
 * member.h
 * Description: the bridge as a member of a band: what it says about itself, its settings on the page
 *              of the main board, and the way of a key to the gear
 * Status: complete for live playing, tested on a PC by tests/band_test.cpp against the code of the
 *         main board. Not run between two boards
 * Required: gear.h, band_unit.h of host/esp32-web, common/band_protocol.h
 *
 * Whoever owns the radio adds send() and clock(). All of it is for the task of the band and nothing
 * in here waits. look() is the exception, it is for the housekeeping.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "band_protocol.h"
#include "band_unit.h"
#include "util.h"

class Member : public BandUnit::Host {
public:
    static constexpr uint8_t kKind = 4;  // MIDI gear, see docs/band-protocol.md
    static constexpr int64_t kGoneFor = 3000000;  // gear that drops out for a moment keeps its name here

    void describe(band::Hello &hello) override;  // kind, channels, name and what it can
    void midi(const uint8_t msg[3], uint16_t age) override;
    // A piano has no timeout of its own, so each of the three ends every note for real
    void rest() override;
    void gone() override;
    void left() override;
    void keyboard(const band::Keyboard &) override {}  // its knobs go to the gear as they are
    int rows() override;
    void row(int index, band::SettingRow &out) override;
    void values(uint16_t *out) override;
    void set(uint16_t number, uint16_t value) override;
    void played(uint16_t &notes, uint8_t &who) override;

    // A few times a second. True if describe() says something else since the last call
    bool look(int64_t now);

private:
    struct Who {
        char name[band::kNameSize];
        bool takes;  // notes
        bool operator==(const Who &o) const;
    };
    static Who nobody();

    Lock lock_;
    Who who_ = nobody();  // under lock_
    int64_t seen_ = 0;    // the gear, by look()
    uint16_t notes_ = 0;  // that came by radio
    uint16_t told_radio_ = 0;
    uint32_t told_gear_ = 0;
};
