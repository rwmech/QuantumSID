/*
 * sid_unit.h
 * Description: the SID board as an instrument of the band, for unit::network()
 * Status: complete for live playing, without loops
 * Required: instrument.h
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "instrument.h"

namespace sid_unit {

unit::Instrument &instrument();
unit::Keeper &keeper();

// For usb_midi::use_port(). From the USB task, for each message of the keyboard here. False if it is not to be played here,
// because the main board wants it elsewhere
bool from_port(const uint8_t *msg, int len, int64_t at);
// From the USB task: on each of its rounds, and when the keyboard is gone or its stream failed
void port_round();
void port_lost();

}  // namespace sid_unit
