/*
 * profile.h
 * Description: what is kept for one MIDI keyboard, and the checks for a file that says it is one
 * Status: complete, tested on a PC by tests/profile_test.cpp
 * Required: mapping.h, text.h, common/ instrument tables and presets, cJSON. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mapping.h"
#include "qsid_instrument.h"

struct cJSON;
class Json;

namespace profile {

constexpr int kParts = mapping::kParts;
constexpr int kFirstSavedId = 1000;  // sounds with a lower number are the built-in ones
constexpr size_t kDeviceLen = 64;
constexpr size_t kNameLen = 32;

enum SetupMode : uint8_t { kSingle, kSplit, kChannels };

struct Setup {
    uint8_t mode;
    uint8_t voices;    // single: voices the sound may take
    uint8_t split[2];  // split: first key of parts 2 and 3
    uint8_t channel[kParts];
    int8_t transpose[kParts];
    uint8_t on;  // bit mask of the parts that play, not used with one sound
    uint8_t reserved;
};
static_assert(sizeof(Setup) == 12, "profile files depend on this");

// A sound as something that outlives a new list of built-in sounds
struct SoundRef {
    int16_t id;  // as in sound.h, -1 if this board does not have it
    int16_t reserved;
    uint32_t print;  // fingerprint of a built-in sound, 0 for a saved one
    char name[qsid::kNameSize];
};

// The sounds being played, with the changes nobody has saved as a sound
struct Play {
    Setup setup;
    uint8_t edited[kParts];
    uint8_t reserved;
    SoundRef from[kParts];
    qsid::Instrument instrument[kParts];
};
static_assert(sizeof(Play) == 12 + 4 + 3 * 24 + 3 * 100, "profile files depend on this");

struct Profile {
    uint32_t version;
    uint32_t id;
    uint32_t used;  // counts up, the highest is the one that was used last
    uint16_t vendor, product;
    char device[kDeviceLen];  // what the keyboard calls itself, "" if this belongs to none
    char name[kNameLen];
    uint8_t channel;   // 0 for all
    int8_t transpose;  // of the whole keyboard
    uint8_t count;
    uint8_t reserved;
    Play play;
    mapping::Map maps[mapping::kMaxMaps];
};
constexpr uint32_t kVersion = 1;

bool setup_ok(const Setup &s);

// Standard controls and three different sounds
void set_defaults(Profile &p);
void default_controls(Profile &p);

// Makes a profile from storage fit to use. False if it is none.
bool clean(Profile &p);

// Two keyboards with the same numbers are told apart by their name. One whose name could
// not be read goes by the numbers alone.
bool same_device(const Profile &p, uint16_t vendor, uint16_t product, const char *device);

uint32_t fingerprint(const qsid::Instrument &i);
void refer_to_built_in(int id, SoundRef &ref);
// Where a built-in sound is now: by its name, or if that changed by how it sounds. -1 if gone.
int find_built_in(const char *name, uint32_t print);

// From a request or a file. Null, or what is wrong in words for the page. Fields the JSON
// does not have keep what is in the target.
const char *map_from_json(const cJSON *json, mapping::Map &m);
const char *setup_from_json(const cJSON *json, Setup &s);
const char *profile_from_json(const cJSON *json, Profile &p);

void targets_to_json(Json &j, const char *key);  // what a control can be tied to
void map_to_json(Json &j, const mapping::Map &m);
void setup_to_json(Json &j, const char *key, const Setup &s);

}  // namespace profile
