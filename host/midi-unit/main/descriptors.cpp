/*
 * descriptors.cpp
 * Description: finds the MIDI part of a USB device in its configuration
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: descriptors.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "descriptors.h"

namespace descriptors {
namespace {

constexpr uint8_t kInterface = 4, kEndpoint = 5, kClassInterface = 0x24, kClassEndpoint = 0x25;
constexpr uint8_t kAudio = 1, kMidiStreaming = 3, kOwn = 0xff;
constexpr uint8_t kBulk = 2, kInterrupt = 3;

// Calls what(descriptor, length) for each one that is whole
template <typename What>
void each(const uint8_t *p, size_t total, What what)
{
    for (size_t at = 0; at + 2 <= total;) {
        const uint8_t length = p[at];
        if (length < 2 || at + length > total) return;
        what(p + at, length);
        at += length;
    }
}

int worth(const Target &t) { return (t.out ? 2 : 0) + (t.in ? 1 : 0); }

}  // namespace

bool find(const uint8_t *configuration, size_t length, Target &out)
{
    Target best = {}, now = {};
    bool midi = false, last_is_out = false;
    const auto done = [&] {
        // With an only way out it is enough: worth more than any that has none
        if (midi && worth(now) > worth(best) && worth(best) < 2) best = now;
    };
    each(configuration, length, [&](const uint8_t *d, uint8_t size) {
        if (d[1] == kInterface && size >= 9) {
            done();
            midi = d[5] == kAudio && d[6] == kMidiStreaming;
            last_is_out = false;
            now = {};
            now.interface = d[2];
            now.alternate = d[3];
            now.cables = 1;
        } else if (!midi) {
            return;
        } else if (d[1] == kClassInterface && size >= 5 && d[2] == 1) {
            // Version 2 is the MIDI 2.0 packet format. Such a device offers version 1 in another
            // alternate setting
            midi = (d[3] | d[4] << 8) < 0x0200;
        } else if (d[1] == kEndpoint && size >= 7) {
            last_is_out = false;
            const uint8_t type = d[3] & 3;
            const uint16_t packet = (d[4] | d[5] << 8) & 0x7ff;
            if (!(d[2] & 0x0f) || packet < 8 || packet > 64 || (type != kBulk && type != kInterrupt)) return;
            if ((d[2] & 0x80) && !now.in) {
                now.in = d[2];
                now.in_packet = packet;
            } else if (!(d[2] & 0x80) && !now.out) {
                now.out = d[2];
                now.out_packet = packet;
                last_is_out = true;
            }
        } else if (d[1] == kClassEndpoint && size >= 4 && d[2] == 1 && last_is_out) {
            now.cables = d[3] < 1 ? 1 : d[3] > 16 ? 16 : d[3];  // one for each socket behind it
        }
    });
    done();
    if (!worth(best)) return false;
    out = best;
    return true;
}

bool has_own_kind(const uint8_t *configuration, size_t length)
{
    bool found = false;
    each(configuration, length, [&](const uint8_t *d, uint8_t size) {
        found = found || (d[1] == kInterface && size >= 9 && d[5] == kOwn);
    });
    return found;
}

}  // namespace descriptors
