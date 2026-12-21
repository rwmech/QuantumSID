/*
 * port.cpp
 * Description: what usb_midi.cpp of the SID asks about the keyboard here, for the synth: it plays
 *              the synth only, never the band
 * Status: complete
 * Required: sid_unit.h of host/esp32-web
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "sid_unit.h"

// usb_midi.cpp is the SID's and hands each message of its keyboard to sid_unit first, since the
// keyboard of a SID can play the band (e101fbb). The synth does not do that yet, so its keyboard
// plays here as before, and there is nothing to look after on a round or when it is gone
// This is where the synth's own keyboard joins the band later, as host/esp32-web/main/sid_unit.cpp
// does it for the SID
namespace sid_unit {

bool from_port(const uint8_t *, int, int64_t) { return true; }
void port_round() {}
void port_lost() {}

}  // namespace sid_unit
