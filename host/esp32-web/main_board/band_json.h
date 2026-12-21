/*
 * band_json.h
 * Description: the band, the clock and the knobs of the main board as the page gets them, and
 *              what the page asks for
 * Status: complete for live playing
 * Required: conductor.h, main/text.h, cJSON
 *
 * No hardware and no lock in here, so that a PC can test it. Whoever calls the functions that
 * take a Conductor holds its lock. The ones that write JSON get copies, because building text
 * takes too long to hold up a key.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "cJSON.h"
#include "conductor.h"
#include "text.h"

namespace band_json {

constexpr int kNobody = -1;

// What goes with the list of knobs and is not the business of the knobs
struct Book {
    static constexpr int64_t kLearnTime = 60000000;

    uint32_t serial = 1;  // another one whenever the page has to ask for the list again
    bool dirty = false;   // there is something to store
    int learner = kNobody;  // the page that waits for a knob
    int64_t learn_until = 0;
    uint32_t learned = 0;  // the last one that was noticed

    void changed()
    {
        serial++;
        dirty = true;
    }
    // After a message of the keyboard, and now and then. True if the page has something new to show
    bool follow(knobs::Knobs &k, int64_t now);
    // That page is gone, or kNobody for the keyboard. True as above
    bool gone(knobs::Knobs &k, int page);
};

// Twelve hex digits, as the page names a unit
bool id_from(const char *s, uint8_t id[6]);

// Whether a unit with that address has joined the hotspot of this board. Nothing else is asked for
// anything, whatever a message by radio says
bool on_hotspot(uint32_t ip, uint32_t hotspot, uint32_t mask);
// Where to ask the unit at that place. 0 if it is another one by now, away, or not on that network
uint32_t address_of(const Conductor &c, int place, const char *id, uint32_t hotspot, uint32_t mask);
// hotspot and mask: the network of this board. The address of a unit on any other is not shown
void band(Json &j, const char *key, const Conductor::View &v, uint32_t hotspot, uint32_t mask);
void clock(Json &j, const char *key, const Conductor::View &v);
void knobs_state(Json &j, const char *key, const knobs::Knobs &k, const Book &book);
void knob_list(Json &j, const knobs::Knobs &k, uint32_t serial);
void targets(Json &j);
void settings(Json &j, const uint8_t id[6], const Conductor::Row *rows, int count, uint32_t list);
void radio(Json &j, const char *key, const Conductor::Figures *f, int count);

// A request to change what the keys of a device play: {"do":"plays","device":d,"parts":[...]}.
// False if it is not one, or does not fit. stage.cpp writes it into the setup in use first
bool plays_of(const cJSON *body, int &device, devices::Setup &s);

// What the page asks for. Null, or what is wrong in words
const char *change_band(Conductor &c, const cJSON *body, int64_t now);
const char *change_clock(Conductor &c, const cJSON *body, int64_t now);
const char *change_knobs(Conductor &c, Book &book, const cJSON *body, int page, int64_t now);

}  // namespace band_json
