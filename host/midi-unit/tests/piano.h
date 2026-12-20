/*
 * piano.h
 * Description: a made-up piano that keeps book of what it was sent. It is strict: two starts of a
 *              key want two ends, it knows no timeout, and all notes off means nothing to it
 * Status: complete
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <string.h>

#include <string>
#include <vector>

struct Piano {
    int down[16][128] = {};
    int controller[16][128];
    int bend[16], pressure[16] = {}, program[16];
    int nonsense = 0;  // messages that are none
    int notes = 0;
    std::vector<std::string> got;  // all but realtime
    std::string realtime;

    Piano()
    {
        for (int c = 0; c < 16; c++) {
            for (int &v : controller[c]) v = 0;
            controller[c][11] = 127;
            bend[c] = 8192;
            program[c] = -1;
        }
    }

    void take(const uint8_t *d, int length)
    {
        const int c = d[0] & 15, kind = d[0] & 0xf0;
        if (d[0] >= 0xf8 && length == 1) {
            realtime += static_cast<char>(d[0]);
            return;
        }
        got.emplace_back(reinterpret_cast<const char *>(d), length);
        if (d[0] == 0xf0) {
            nonsense += length != 6 || d[5] != 0xf7;
            return;
        }
        const int want = kind == 0xc0 || kind == 0xd0 ? 2 : 3;
        if (d[0] < 0x80 || d[0] >= 0xf0 || length != want || d[1] > 127 || (want == 3 && d[2] > 127)) {
            nonsense++;
            return;
        }
        switch (kind) {
        case 0x80:
            if (down[c][d[1]]) down[c][d[1]]--;
            break;
        case 0x90:
            if (!d[2]) nonsense++;  // we send real ends
            down[c][d[1]]++;
            notes++;
            break;
        case 0xb0: controller[c][d[1]] = d[2]; break;
        case 0xc0: program[c] = d[1]; break;
        case 0xd0: pressure[c] = d[1]; break;
        case 0xe0: bend[c] = d[1] | d[2] << 7; break;
        }
    }

    int sounding() const
    {
        int n = 0;
        for (const auto &channel : down) {
            for (const int d : channel) n += d;
        }
        return n;
    }

    // Nothing hangs: no key, no pedal, no wheel
    bool rests() const
    {
        for (int c = 0; c < 16; c++) {
            for (int p = 64; p <= 69; p++) {
                if (controller[c][p]) return false;
            }
            if (controller[c][1] || controller[c][2] || controller[c][11] != 127) return false;
            if (bend[c] != 8192 || pressure[c]) return false;
        }
        return sounding() == 0;
    }
};
