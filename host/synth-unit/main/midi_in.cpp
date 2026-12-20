/*
 * midi_in.cpp
 * Description: what the USB MIDI host of host/esp32-web calls, passed on to the synth
 * Status: complete, not yet run on hardware
 * Required: midi.h of host/esp32-web for the declarations, synth.h, member.h
 *
 * usb_midi.cpp is built from host/esp32-web as it is. These are three of the four functions it needs
 * from the firmware around it, app::changed() is in main.cpp. Every channel plays the same sound.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "member.h"
#include "midi.h"
#include "synth.h"

void midi::input(int, const uint8_t *msg, int len, int64_t)
{
    if (len < 2 || (msg[1] & 0x80) || (len > 2 && (msg[2] & 0x80))) return;
    const uint8_t kind = msg[0] & 0xf0;
    if (kind == 0xc0) {
        synth::choose(msg[1]);
        return;
    }
    if (len < 3) return;
    switch (kind) {
    case 0x80:
        synth::note_off(msg[1]);
        break;
    case 0x90:
        synth::note_on(msg[1], msg[2]);
        if (msg[2]) Member::keyboard_note();
        break;
    case 0xb0:
        synth::controller(msg[1], msg[2]);
        break;
    case 0xe0:
        synth::bend((msg[2] << 7 | msg[1]) - 8192);
        break;
    }
}

void midi::release(int) { synth::release(); }
void midi::stalled() { synth::controller(123, 0); }
