/*
 * gear.h
 * Description: the interface of the bridge. The radio, a page or a looper only need this file
 * Status: complete, tested on a PC, not yet run on hardware
 * Required: bridge.h for Settings, usb_gear.h for Info
 *
 * Every call is safe from any task, not from an interrupt, and returns at once. Values out of range
 * are ignored. Everything goes to the USB gear and to the 5-pin socket alike.
 *
 *     gear::start();
 *     gear::note_on(60, 100);
 *     gear::note_off(60);
 *     gear::release();  // the band is gone: whoever notices that has to say so
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "bridge.h"
#include "usb_gear.h"

namespace gear {

void start();  // after nvs_flash_init(). Reads the settings, starts both ways out

void note_on(int key, int velocity);  // 0 to 127 each, velocity 0 is a key up
void note_off(int key, int velocity = 64);
void controller(int number, int value);  // 122 and 124 to 127 are not passed on, see README.md
void sustain(bool down);
void bend(int value);      // -8192 to 8191
void pressure(int value);  // of the channel
void program(int number);  // 0 to 127, a sound of the gear, until the next restart
void release();  // ends every note for real, pedals up, wheels back. For a band that is gone
void panic();    // the same with the sound off at once, and an end for all 128 keys

// These do nothing while settings().clock is off
void clock();  // 24 to a quarter note
enum class Run { Start, GoOn, Stop };
void run(Run what);

Settings settings();
bool use(const Settings &s);  // false if not good(). Kept over a restart

// What is played on the USB gear, whole messages, also realtime ones. Called from the USB task, so
// it has to be quick and must not wait. Set it before start()
using Listener = void (*)(const uint8_t *message, int length, int64_t at);
void listen(Listener listener);

// Asks the gear who it is, which makes no sound. Some gear answers, and how long that takes is a
// round trip. Through the socket it only works with a way back over USB
enum class Way : uint8_t { Usb, Din };
void ask(Way way);
struct Answer {
    bool here;
    bool own;  // our question itself came back, through a cable
    uint32_t us;
    uint8_t maker[3];  // the first is 0 for a number of three bytes
};
Answer answer();  // to the last ask()

struct State {
    usb_gear::Info usb;
    Port::Figures usb_out, din_out;
    int usb_waiting, din_waiting;
    int usb_sounding, din_sounding;
    uint32_t notes_in, others_in, realtime_in;  // from the gear
    uint8_t last_in[3];
};
State state();
void take_slowest();  // the longest times start anew

}  // namespace gear
