/*
 * library.h
 * Description: the tune library. One .sid file per tune, the list order is the playlist order
 * Status: complete
 * Required: storage.h mounted
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "length.h"
#include "util.h"

namespace library {

constexpr int kMaxTunes = 2000;
constexpr size_t kMaxFile = 124 + 2 + 65536;  // header, load address, all of C64 memory
constexpr size_t kMaxName = 100;

// What lengths.cpp still has to do for a tune
enum Todo : uint8_t {
    kUnread = 1,  // look for what was worked out before
    kFirst = 2,   // the song that starts first
    kRest = 4,    // one or more of the other songs
    kFresh = 8,   // uploaded just now, so it goes before the others
    kGivenUp = 16,  // it cannot be read, or the result cannot be kept. Until a tune is deleted
};

struct Tune {
    uint32_t id;
    uint32_t size;
    uint16_t songs;
    uint16_t first;
    uint8_t chip;   // 0 not stated, 1 6581, 2 8580, 3 either
    uint8_t clock;  // 0 not stated, 1 PAL, 2 NTSC, 3 either
    uint8_t sids;
    bool rsid;
    uint8_t title[32], author[32], year[32];  // Latin-1 from the file header
    char name[kMaxName + 1];                  // file name as uploaded or renamed, UTF-8
    uint8_t todo;            // of Todo
    Length length;           // of the song that starts first
    uint32_t length_serial;  // when that or todo last changed
    uint32_t crc;            // of the whole file, once crc_known
    bool crc_known;
};

// Checks a whole file. Returns null and fills in t, or returns what is wrong in
// words for the page.
const char *parse(const uint8_t *data, size_t len, Tune &t);

void start();   // reads the directory, at boot and after an erase
void stop();    // waits for a file that is being read, then refuses everything until start()
bool ready();
int count();
uint32_t serial();  // goes up whenever the list changes

const char *add(const std::string &name, const uint8_t *data, size_t len, uint32_t *id);
bool remove(uint32_t id);
bool rename(uint32_t id, const std::string &name);
bool reorder(const std::vector<uint32_t> &ids);

bool get(uint32_t id, Tune &t);
bool at(int index, Tune &t);
int index_of(uint32_t id);
size_t load(uint32_t id, uint8_t *buf, size_t max);  // 0 if it fails

// Two files for each tune that lengths.cpp fills, and one of mutes.cpp. They go away with the
// tune, and the lock is held meanwhile, so none is left over.
enum class Beside : char { Found = 'f', Typed = 't', Muted = 'v' };
bool identify(uint32_t id, Tune &t);  // reads the file if its checksum is not known yet
// Nothing in it removes the file. Call storage::count_if_tight() first, without any lock.
bool save_beside(uint32_t id, Beside kind, const std::string &data);
std::string load_beside(uint32_t id, Beside kind);                    // empty if there is none
void note(uint32_t id, const Length &length, uint8_t todo);
uint32_t waiting(uint8_t todo);  // the first in the list that has all of these to do, or 0
int how_many(uint8_t todo);      // have any of these to do
uint32_t length_serial();        // goes up with every note()

void to_json(Json &j, const Tune &t);

}  // namespace library
