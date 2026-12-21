/*
 * usb_midi.h
 * Description: USB host for a class compliant MIDI keyboard on GPIO19/20
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (usb)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace usb_midi {

enum class State : uint8_t {
    Empty,     // nothing enumerated
    NotMidi,   // a device answered, but it has no standard MIDI input
    Ready,     // keyboard is streaming
    Retrying,  // transfers failed, recovering
    Stuck,     // gave up, the device has to be unplugged
    Failed     // the USB host did not start
};

struct Info {
    State state;
    char name[64];
    uint16_t vid, pid;
    bool ever;            // a device has answered on this port at some time
    uint32_t errors;      // failed transfers
    uint32_t recoveries;  // times the stream was rebuilt after a failure
};

void start();
Info info();
void wake();  // from any task: the USB task looks at once what has changed, see sid_unit::port_round()
void save_if_needed();  // housekeeping task, keeps NVS writes off the USB task

}  // namespace usb_midi
