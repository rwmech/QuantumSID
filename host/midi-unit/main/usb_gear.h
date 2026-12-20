/*
 * usb_gear.h
 * Description: USB host for one class compliant MIDI device on GPIO19/20, both ways
 * Status: complete, tested on a PC against a made-up device, not yet run on hardware
 * Required: ESP-IDF 5.4 (usb)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace usb_gear {

enum class State : uint8_t {
    Empty,     // nothing there
    NotMidi,   // a device answered, but it has no standard MIDI
    Ready,
    Retrying,  // transfers failed, recovering
    Resting,   // it kept failing. Tried again every 30 seconds
    Failed     // the USB host did not start
};

struct Info {
    State state;
    char name[64];
    uint16_t vid, pid;
    bool takes, gives;    // has a way in for what we send, and one for what is played on it
    bool own_kind;        // has something that only the maker's own driver understands
    uint8_t cables;       // ports behind its way in, 1 to 16
    uint32_t errors;      // failed transfers
    uint32_t timeouts;    // of those, the ones it did not take within half a second
    uint32_t recoveries;  // times everything was set up anew after a failure
    uint32_t slowest_us;  // the longest it took to take a transfer, since take_slowest()
};

void start();
Info info();
void take_slowest();
void wake();  // there is something to send. From any task

// What gear.cpp provides. All of it is called from the USB task
void on_open(int cables);  // ready to be sent to. Not called for a device that takes nothing
void on_close();           // not any more, and what was on its way may not have arrived
int on_room(uint8_t *packets, int room);  // fills in what is to be sent, returns the bytes
uint32_t on_pause();  // microseconds until on_room() has something, 0xffffffff for nothing at all
void on_packets(const uint8_t *packets, int length, int64_t at);

}  // namespace usb_gear
