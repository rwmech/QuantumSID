/*
 * instrument.h
 * Description: what an instrument brings along to be a unit of a band: how it sounds and what it
 *              is, and how it keeps its settings. The rest is the same for all and is in unit.cpp
 * Status: complete
 * Required: band_unit.h, common/band_protocol.h, util.h
 *
 * Two classes, because their calls come from two tasks. sid_unit.cpp is the example.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "band_protocol.h"
#include "band_unit.h"
#include "util.h"

namespace unit {

// Called from the task of the radio, on the core of the keys. Nothing in here may wait: not for
// flash, not for a bus, and for a lock only if it is held for a copy
class Instrument : public BandUnit::Host {
public:
    // Kind, channels, voices, abilities and name. From tick() as well, while it is on Solo, so only
    // what never changes or may be read from there. unit.cpp adds the id, the firmware and the address
    virtual void about(band::Hello &h) = 0;

    // midi(), rest() and gone() come from BandUnit::Host, as do rows(), row(), values(), set() and
    // played(). An instrument with nothing to set says 0 rows and leaves the other three empty.
    // For one with CAN_PORT also port(), next() and plugged(): what is played on its own USB port,
    // for the main board when it asks for that. Call band_radio::wake() when something waits

    virtual void begins(bool) {}  // the band has this instrument now, or not any more
    // It is out of the band, or the main board has not been heard for 10 s (band::kMainGoneMs):
    // let go of every key it has from there
    virtual void release() = 0;

    // For instruments with sounds to choose from. Another number than before is told by itself,
    // for everything else there is introduce() in unit.h
    virtual int sounds() { return 0; }

    // For instruments with CAN_TUNES, with tune()
    void tune_state(band::TuneState &) override {}
    virtual uint32_t stops() { return 0; }  // goes up when somebody here stops a tune, which also calls off one that waits
    virtual void tune_waits() {}            // all the time while a tune waits for its moment

    // The band's skin, band::SET_SKIN. unit.cpp keeps it for every instrument, in flash, and says
    // CAN_SKIN in HELLO. One that has a setting of its own for it takes both over, as the SID does
    bool set_skin(uint8_t number) override;
    uint8_t skin() override;

private:
    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) final;
    uint64_t clock() final;
    void new_clock() final;
    void describe(band::Hello &h) final;
    void keyboard(const band::Keyboard &k) final;
    void left() final;
};

// Called from the task that calls tick(), so it may write to flash. Only json() is not
class Keeper {
public:
    // The switch between Solo and Band. set_band() counts at once, and store_now() writes it to
    // flash if it has changed: it is called together with writing the record of the main board,
    // so that the power cannot go off with only one of the two stored
    virtual bool band() = 0;
    virtual void set_band(bool on) = 0;
    virtual void store_now() = 0;

    virtual bool holding() = 0;  // a key is down here
    virtual bool busy() = 0;     // that, or something else that is heard. No search for networks then

    virtual void tick(bool in, bool wanted) = 0;  // in the band, and to be in one
    virtual void keyboard(const band::Keyboard &) {}  // the one at the main board is another one, or gone

    // More for the page, into the object of the band. From the web task.
    // held: a key of the main board is down here
    virtual void json(Json &, bool /*held*/) {}
};

}  // namespace unit
