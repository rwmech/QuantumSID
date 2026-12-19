/*
 * midi.h
 * Description: takes MIDI from the keyboard and the web page, applies channel, transpose
 *              and learned controls, and passes it to the module
 * Status: complete
 * Required: link.h, sound.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "util.h"

namespace midi {

enum class Source : uint8_t { Usb, Web };

// One received message as the page's monitor shows it
struct Event {
    uint8_t source, status, data1, data2;
};

// What a learned control does
enum class Action : uint8_t {
    Field,       // value: an instrument field of one part
    Volume,      // value: output volume
    NextPreset,  // press
    PrevPreset,  // press
    Preset,      // press: one preset
    Panic,       // press
    Count
};

struct Control {
    uint8_t is_note;  // 0 for a controller, 1 for a key or pad
    uint8_t number;
    uint8_t channel;  // 1 to 16
    Action action;
    uint8_t part;     // 0 to 2
    uint16_t preset;  // number as in sound.h
    char field[20];   // key from the field table, or the name of a factory preset
};

constexpr int kMaxControls = 32;
constexpr uint16_t kNoPreset = 0xffff;

void start();
void save_if_needed();

// Safe from the USB task and the web server task. t0 is the time the message
// arrived, used for the latency figure.
void input(Source src, const uint8_t *msg, int len, int64_t t0);

// Ends every note this source still holds, for an unplugged keyboard or a closed page.
void release(Source src);

size_t drain(Event *out, size_t max);  // monitor, called by the web task only

// Silence, and forget every held key.
void panic();

// Waits for the next knob, button or pad and assigns it.
void learn(const Control &what);
void stop_learning();
bool learning();
bool remove(int index);
void to_json(Json &j, const char *key);

const char *action_name(Action a);
bool action_from_name(const char *name, Action &a);

}  // namespace midi
