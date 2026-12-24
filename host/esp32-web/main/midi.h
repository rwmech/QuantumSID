/*
 * midi.h
 * Description: takes MIDI from the keyboard and the web pages, applies channel, transpose and
 *              what the controls are tied to, and passes it to the module
 * Status: complete, tested on a PC by tests/midi_test.cpp, not yet run against a module
 * Required: mapping.h, link.h, sound.h, player.h, cJSON
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mapping.h"
#include "util.h"

struct cJSON;

namespace profile {
struct Play;
}

namespace midi {

// Who sends: the USB keyboard, 1 and up for an open page, or the main board of the band by radio.
// Each has its own held keys.
constexpr int kKeyboard = 0;
constexpr int kMaxPages = 6;
constexpr int kBand = kMaxPages + 1;
constexpr int kNobody = -1;

// One received message as the page's monitor shows it
struct Event {
    uint8_t source, status, data1, data2;  // source 0 is the keyboard, 1 a page, 2 the main board
};

void start();  // with the standard controls
void tick();   // housekeeping task

// From the USB task, the web server task or the task of the band radio, one for each kind of
// sender. t0 is the time the message arrived, used for the latency figure.
void input(int who, const uint8_t *msg, int len, int64_t t0);

// Two keyboards from now on, the one here and the one at the main board, or only the one here
// again. Each then has its own keys, pedal, wheels and knobs. The module has one pedal for all
// of them, so with two of them the pedals are worked out in here, and it only hears which notes
// end. What it has one of, such as the volume or the place of a wheel, follows who moved it last.
void shared(bool two);

// Ends every note `who` still holds, for an unplugged keyboard or a closed page. For a
// keyboard also every wheel, pedal and the pressure, and the volume goes back to normal, or to
// where the other keyboard has it. With one keyboard, if the volume was turned down, notes from a
// page are cut off too, or they would get louder. With two nothing of anybody else is touched.
// Learning ends too when the keyboard here goes, or the page that asked for it.
void release(int who);
// The keyboard is still plugged in but its messages stopped for a moment. The same for what it
// holds, but the volume stays, and learning goes on.
void stalled();
void band_quiet();  // the same for what came by radio
// The task of the USB keyboard, on each of its rounds: what shared() left to it
void keyboard_round();
bool learning();    // the page waits for a knob to map

// How many notes anybody has started, and when each kind of player last did, 0 for never
struct Played {
    uint16_t notes;
    int64_t keyboard, page, band;
};
Played played();

// The keyboard went while its volume was down, and nothing has been played since. owes_volume()
// is one atomic read. pay_volume() sends the normal one on a channel where a part listens. Only
// when nothing has sounded for 80 ms, the module needs that long to fade what a sound off cuts.
bool owes_volume();
void pay_volume(uint8_t channel);

// A key that sound::key_waits() has kept back, if it is still down. From the sound task.
void play_late(uint8_t channel, uint8_t note, uint8_t velocity);

// Silence, and forget every held key. The volume is back to normal, or where the player left a
// control that is still tied to it.
void panic();
bool quiet();  // no key of a keyboard is down and nothing has moved for a second
bool resting();  // the same, and no page holds a key

size_t drain(Event *out, size_t max);  // monitor, called by the web task only

// The list of controls -------------------------------------------------------

// parts_follow: sound::use() comes next, and with it parts(), which sends everything
void use(const mapping::Map *maps, int count, bool parts_follow = false);
int snapshot(mapping::Map out[mapping::kMaxMaps]);
// What a profile keeps is what is set without the buttons in Hold mode that are held now: puts
// that into a copy of what plays, if there is one, and returns the transpose
int without_held(profile::Play *play);
bool take_dirty();     // true once after the list changed
uint32_t serial();     // goes up when the page has to ask for the list again
void list_changed();   // the same for a change in the list of profiles

// What /api/midi takes, apart from profiles. Returns null, or what is wrong in words.
// page: who asks, 1 and up. Learning for kNobody ends with whichever page closes first.
const char *action(const cJSON *body, int page = kNobody);
bool takes(const char *what);  // whether action() knows this one
void to_json(Json &j, const char *key);

// For the sound task ------------------------------------------------------------

int take(mapping::Job *out, int max);
void settle(const mapping::Job *jobs, int count);
void lift(int part, bool single, qsid::Instrument &instrument);
void parts(uint16_t channels, uint16_t on, uint16_t came);  // see Mapper::parts()
// What a part hears and how many notes it plays at once, 0 while it is off. With shared() the
// module does not know which notes only a pedal holds, so in here those are ended first.
struct Room {
    uint8_t channel;    // 1 to 16, 0 for all
    uint8_t low, high;  // keys
    uint8_t notes;
};
void room(int part, const Room &r);

}  // namespace midi
