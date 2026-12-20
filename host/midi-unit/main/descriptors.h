/*
 * descriptors.h
 * Description: finds the MIDI part of a USB device in its configuration
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: none. No ESP-IDF in here
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace descriptors {

struct Target {
    uint8_t interface, alternate;
    uint8_t in, out;  // endpoint addresses, 0 for none
    uint16_t in_packet, out_packet;
    uint8_t cables;  // of the way out, 1 to 16
};

// The first MIDI interface that can be sent to, or else one that only sends. Every length in there
// comes from the device and is checked. False if there is none.
bool find(const uint8_t *configuration, size_t length, Target &out);

// It has an interface of its maker's own kind. Some pianos hide their MIDI in one, until a setting
// of theirs is changed
bool has_own_kind(const uint8_t *configuration, size_t length);

}  // namespace descriptors
