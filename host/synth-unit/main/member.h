/*
 * member.h
 * Description: the synth as a member of a band: what it says about itself, its settings on the
 *              page of the main board, and the way of a key from the radio to the sound
 * Status: complete for live playing, tested on a PC by tests/band_test.cpp against the code of the
 *         main board. Not run between two boards
 * Required: synth.h, instrument.h of host/esp32-web, common/band_protocol.h
 *
 * unit.cpp of host/esp32-web owns the radio. All of it is for the task of the band and nothing in
 * here waits: synth.h only leaves messages. look() is the exception, it is for the housekeeping,
 * and about() may come from there.
 *
 * Mute is only ever set by a main board, so it ends with the band: at once when the synth is
 * removed or leaves, and a minute after the main board was last heard (keeper.cpp), as on the SID.
 *
 * The keys, the pedal and the wheels of the band are its own. When the band lets go, only what it
 * holds is let go, and a keyboard plugged in here plays on.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <atomic>

#include "band_protocol.h"
#include "instrument.h"

class Member : public unit::Instrument {
public:
    static constexpr uint8_t kKind = band::UNIT_SYNTH;

    void about(band::Hello &hello) override;  // kind, channels, voices, name and what it can
    void midi(const uint8_t msg[3], uint16_t age) override;
    void rest() override;     // keys, pedal and wheels of the band, for now
    void gone() override;     // the same
    void release() override;  // and the knobs it has moved too
    int sounds() override;
    int rows() override;
    void row(int index, band::SettingRow &out) override;
    void values(uint16_t *out) override;
    void set(uint16_t number, uint16_t value) override;
    void played(uint16_t &notes, uint8_t &who) override;

    // A few times a second. True if about() says something else since the last call
    bool look();

    // A key of the keyboard that is plugged in here, from midi_in.cpp. From any task
    static void keyboard_note();

    // What a main board has made silent is heard again. From any task. Keeper::tick() calls it a
    // minute after the main board was last heard, and at once on Solo. Not release(): that comes
    // when the main board is out of reach for a few seconds too
    static void hear_again();

private:
    void let_go(bool knobs);
    static void values_of(int first, int end, uint16_t *out);  // rows first to end - 1

    // Only the task of the band uses these
    uint32_t down_[4] = {};  // a bit for each key that the band holds
    bool pedal_ = false, bent_ = false;
    uint8_t moved_ = 0;  // controllers the band has moved, see member.cpp
    uint16_t notes_ = 0, told_radio_ = 0;
    uint32_t told_keyboard_ = 0;

    std::atomic<int> voices_{-1};  // as look() saw them last
};
