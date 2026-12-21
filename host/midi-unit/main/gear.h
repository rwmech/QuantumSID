/*
 * gear.h
 * Description: the interface of the bridge. The radio, a page or a looper only need this file
 * Status: complete, tested on a PC, not yet run on hardware
 * Required: bridge.h for Settings, played.h, usb_gear.h for Info
 *
 * Every call is safe from any task, not from an interrupt, and returns at once. Values out of range
 * are ignored.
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
#include "played.h"
#include "usb_gear.h"

namespace gear {

void start();  // after nvs_flash_init(). Reads the settings, starts the USB port

void note_on(int key, int velocity);  // 0 to 127 each, velocity 0 is a key up
void note_off(int key, int velocity = 64);
void controller(int number, int value);  // 6, 38, 96 to 101, 122 and 124 to 127 are not passed on, see README.md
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

// What is played on the USB gear, without what it only gives back of ours. Channel messages as they
// come, with the channels of the gear. For one task that takes them, see played.h. A change of
// pass_on() and a pulled plug let go of everything: next() then says so once
void pass_on(bool on);  // off from the start
Played::Next next(Played::Message &out);
// Called from the USB task when next() has something, only while pass_on() is on, so it has to be
// quick and must not wait. Set it before start()
void listen(void (*heard)());

// Asks the gear who it is, which makes no sound. Some gear answers, and how long that takes is a
// round trip. Through an adapter it only works with both of its cables plugged in
void ask();
struct Answer {
    bool here;
    bool own;  // our question itself came back, through a cable
    uint32_t us;
    uint8_t maker[3];  // the first is 0 for a number of three bytes
};
Answer answer();  // to the last ask()

struct State {
    usb_gear::Info usb;
    Port::Figures out;
    int waiting, sounding;
    int cable;  // the one in use, from 0. Another one than chosen if it has not got that many
    uint32_t notes_in, others_in, realtime_in;  // played on the gear
    Played::Figures played;
    uint8_t last_in[3];
};
State state();
void take_slowest();  // the longest times start anew

}  // namespace gear
