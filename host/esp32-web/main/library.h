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

#include "util.h"

namespace library {

constexpr int kMaxTunes = 2000;
constexpr size_t kMaxFile = 124 + 2 + 65536;  // header, load address, all of C64 memory
constexpr size_t kMaxName = 100;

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

void to_json(Json &j, const Tune &t);

}  // namespace library
