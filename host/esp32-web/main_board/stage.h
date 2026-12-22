/*
 * stage.h
 * Description: runs the band on the main board: the radio, the keyboard, the light and what is stored
 * Status: complete for live playing. The loops are in loop_task.h
 * Required: band_json.h, main/band_radio.h, main/midi.h, main/usb_midi.h, ESP-IDF 5.4
 *
 * A key comes in on the task of the USB keyboard, goes through the Conductor there, and the task
 * of the radio, which is next in line on the same core, sends it. The page and the Wi-Fi run on
 * the other core.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"

class Json;

namespace stage {

// Before the keyboard and after wifi::start(). Also does what midi.h asks for: input(),
// release(), stalled() and drain()
void start();
void tick();          // housekeeping task, a few times a second
void save_at_once();  // before a restart
bool in_use();        // a unit is here, so the radio may not leave its channel by itself
// The hotspot is about to go to that channel: call it until it says true, then they all know.
// 0 if the channel is not known
bool move_to(uint8_t channel);
bool playing();       // one of them plays, so it may not even if somebody asks for it

// For the web server, which is one task
void state_json(Json &j);    // "band", "clock" and "midi"
void knobs_json(Json &j);
void targets_json(Json &j);
bool unit_json(Json &j, int place);  // false if that unit has told nothing
// The address of that unit on our hotspot, 0 if it has none. id: as in state_json()
uint32_t address_of(int place, const char *id);
void radio_json(Json &j);    // "bad", "restarts" and "units"
int slowest_key_us();        // from the keyboard to the radio, 0 before the first one
int key_wait_us();           // the longest a key waited for the lock of the band
int radio_hold_us();         // the longest the task of the radio held it in one round
uint8_t take_notes();        // a bit for each place that has started a note since

// Null, or what is wrong in words. page: who asks, 1 and up, or band_json::kNobody
const char *change_band(const cJSON *body);
const char *change_clock(const cJSON *body);
const char *change_knobs(const cJSON *body, int page);

// The setups of the mapper, see setups.h. setups_json() is for /api/setups, setups_serial() goes
// with every state. change_setups() takes {"do":"use"|"new"|"delete","name":...}. put_setup() a
// whole text, and `mistakes` gets "mistakes" and "count" for the page
void setups_json(Json &j);
uint32_t setups_serial();
const char *change_setups(const cJSON *body);
const char *put_setup(const char *name, const char *text, size_t len, Json &mistakes);
size_t get_setup(const char *name, char *out, size_t room);  // 0 if there is none

}  // namespace stage
