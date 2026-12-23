/*
 * shelf.h
 * Description: which keyboards have knobs stored on the main board, and whose place is taken next
 * Status: complete
 * Required: none. Nothing of the hardware, so that a PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <string.h>

// Stored in NVS as it is
class Shelf {
public:
    static constexpr int kPlaces = 8;
    static constexpr uint32_t kMagic = 0x3153484b;

    // What a keyboard is known by. Two of the same make and model share their knobs.
    static uint32_t id_of(uint16_t vendor, uint16_t product, const char *name)
    {
        uint32_t h = 2166136261u;  // FNV-1a
        const auto add = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
        for (const uint16_t v : {vendor, product}) {
            add(static_cast<uint8_t>(v));
            add(static_cast<uint8_t>(v >> 8));
        }
        while (*name) {
            add(static_cast<uint8_t>(*name++));
        }
        return h ? h : 1;
    }

    bool good() const { return magic_ == kMagic; }  // after reading it from somewhere
    // The place it has, or -1
    int find(uint32_t id) const
    {
        for (int i = 0; i < kPlaces; i++) {
            if (id && id_[i] == id) {
                return i;
            }
        }
        return -1;
    }
    // The one that was used last, 0 for none
    uint32_t newest() const
    {
        int best = 0;
        for (int i = 1; i < kPlaces; i++) {
            best = used_[i] > used_[best] ? i : best;
        }
        return id_[best];
    }
    // Its place from now on. Without a free one it gets that of the one not used for the longest
    int take(uint32_t id)
    {
        int at = find(id);
        if (at < 0) {
            at = 0;
            for (int i = 1; i < kPlaces; i++) {
                at = used_[i] < used_[at] ? i : at;
            }
        }
        uint32_t last = 0;
        for (const uint32_t u : used_) {
            last = u > last ? u : last;
        }
        id_[at] = id;
        used_[at] = last + 1;
        return at;
    }

private:
    uint32_t magic_ = kMagic;
    uint32_t id_[kPlaces] = {};
    uint32_t used_[kPlaces] = {};  // counts up, 0 for a free place
};

// Stores the knobs of a keyboard, and the shelf when it is new there. take() puts it on the shelf in
// memory before anything is written, so whether the flash knows it too is kept here.
class ShelfWriter {
public:
    // `knobs(place)` and `list()` write and return whether that worked. False: call it again later
    template <typename Knobs, typename List>
    bool save(Shelf &shelf, uint32_t id, Knobs knobs, List list)
    {
        behind_ = behind_ || shelf.find(id) < 0;
        if (!knobs(shelf.take(id))) {
            return false;
        }
        return !behind_ || save_list(list);
    }
    template <typename List>
    bool save_list(List list)
    {
        behind_ = !list();
        return !behind_;
    }

private:
    bool behind_ = false;  // a keyboard is on the shelf that the flash does not have there
};
