/*
 * member.h
 * Description: the bridge as a member of a band: what it says about itself, its settings on the page
 *              of the main board, and the way of a key to the gear
 * Status: complete for live playing, tested on a PC by tests/band_test.cpp against the code of the
 *         main board. Not run between two boards
 * Required: gear.h, instrument.h of host/esp32-web, common/band_protocol.h
 *
 * unit.cpp of host/esp32-web owns the radio. All of it is for the task of the band and nothing in
 * here waits. look() is the exception, it is for the housekeeping, and about() may come from there.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "band_protocol.h"
#include "instrument.h"
#include "util.h"

class Member : public unit::Instrument {
public:
    static constexpr uint8_t kKind = band::UNIT_GEAR;
    static constexpr int64_t kGoneFor = 3000000;  // gear that drops out for a moment keeps its name here

    void about(band::Hello &hello) override;  // kind, channels, name and what it can
    void midi(const uint8_t msg[3], uint16_t age) override;
    // A piano has no timeout of its own, so each of the three ends every note for real
    void rest() override;
    void gone() override;
    void release() override;
    int rows() override;
    void row(int index, band::SettingRow &out) override;
    void values(uint16_t *out) override;
    void set(uint16_t number, uint16_t value) override;
    void played(uint16_t &notes, uint8_t &who) override;
    // What is played on the gear, for the main board while it wants that. The bridge plays nothing
    // itself, so a copy and sending alone are the same here
    void port(uint8_t use) override;
    Next next(uint8_t msg[3], int64_t &at) override;
    void plugged(band::Keyboard &k) override;  // the gear, if it gives notes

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
    band::Keyboard gives_ = {};  // under lock_
    int64_t seen_ = 0;    // the gear, by look()
    uint16_t notes_ = 0;  // that came by radio
    uint16_t told_radio_ = 0;
    uint32_t told_gear_ = 0;
};
