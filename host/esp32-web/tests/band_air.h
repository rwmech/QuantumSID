/*
 * band_air.h
 * Description: for the tests of the band: a radio that loses, repeats and delays messages, and
 *              what a BandUnit needs around it
 * Status: complete
 * Required: band_unit.h, port_copy.h, common/band_protocol.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <deque>
#include <random>
#include <string>
#include <vector>

#include "band_unit.h"
#include "port_copy.h"
#include "test.h"

namespace air {

constexpr uint8_t kMain[6] = {2, 0, 0, 0, 1, 1};
constexpr uint8_t kUnit[6] = {2, 0, 0, 0, 2, 2};
constexpr uint8_t kOther[6] = {2, 0, 0, 0, 3, 3};
constexpr int64_t kMs = 1000;

struct Packet {
    int64_t at;
    bool to_unit, to_all;
    std::string data;
};

struct Report {
    int64_t at;
    bool to_unit, arrived;
    uint16_t number;  // of the frame it is the word for, as band::Frame has it in bytes 8 and 9
};

// What is in the air between the two
struct Air {
    std::mt19937 random{1};
    int loss = 0, repeat = 0, delay_ms = 1;  // percent, percent, at most
    std::vector<Packet> packets;
    std::vector<Report> reports;
    int64_t unit_order = 0, main_order = 0;
    int64_t unit_last = 0, main_last = 0;
    int64_t now = kMs;

    bool maybe(int percent) { return static_cast<int>(random() % 100) < percent; }
    void put(bool to_unit, bool to_all, const uint8_t *frame, size_t len)
    {
        const std::string data(reinterpret_cast<const char *>(frame), len);
        // Late, but never past the one before: band_radio has one in the air at a time
        int64_t &last = to_unit ? main_last : unit_last;
        const int64_t at = std::max(last + 1, now + 500 + static_cast<int64_t>(random() % (delay_ms * kMs)));
        last = at + (repeat ? 701 : 0);
        const bool arrives = !maybe(loss);
        if (arrives) {
            packets.push_back({at, to_unit, to_all, data});
            if (maybe(repeat)) {
                packets.push_back({at + 700, to_unit, to_all, data});
            }
        }
        if (!to_all) {
            // The confirmation can get lost too. Then it arrived and the sender thinks it did not
            int64_t &order = to_unit ? main_order : unit_order;
            order = std::max(order + 1, at + 100);
            const uint16_t number = len >= 10 ? static_cast<uint16_t>(frame[8] | frame[9] << 8) : 0;
            reports.push_back({order, to_unit, arrives && !maybe(loss / 2), number});
        }
    }
};

struct Unit : BandUnit::Host {
    explicit Unit(Air &a) : air(a), me(*this) {}
    Air &air;
    BandUnit me;

    std::vector<int> value = std::vector<int>(90, 0);
    bool down[128] = {};
    uint32_t address = 0;
    int rests = 0, gones = 0, lefts = 0, begun = 0;
    band::Keyboard far = {};  // the keyboard at the main board
    band::TuneState state = {};
    std::vector<band::Tune> orders;

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        CHECK(memcmp(to, kMain, 6) == 0);
        air.put(false, false, frame, len);
        return true;
    }
    uint64_t time = 777;
    uint64_t clock() override { return time; }
    int clocks = 0;
    void new_clock() override { clocks++; }
    void describe(band::Hello &h) override
    {
        memcpy(h.id, kUnit, 6);
        h.kind = band::UNIT_SID;
        h.ip = address;
        h.channels = 3;
        h.abilities = band::CAN_TUNES | band::CAN_SETTINGS;
        strcpy(h.name, "A unit");
    }
    void keyboard(const band::Keyboard &k) override { far = k; }
    void left() override { lefts++; }
    int rows() override { return static_cast<int>(value.size()); }
    void row(int i, band::SettingRow &r) override
    {
        r = {};
        r.number = static_cast<uint16_t>(100 + 3 * i);
        r.kind = i == 5 ? band::SETTING_PRESS : band::SETTING_VALUE;
        r.low = -10;
        r.high = 300;
        r.value = i == 5 ? 0 : static_cast<uint16_t>(value[i]);
        snprintf(r.name, sizeof r.name, "Setting %d of it", i % 1000);
    }
    bool too_many = false;  // values() was asked for more than a BandUnit has room for
    void values(uint16_t *out) override
    {
        too_many = too_many || value.size() > BandUnit::kMostRows;
        for (size_t i = 0; i < value.size() && i < BandUnit::kMostRows; i++) {
            out[i] = i == 5 ? BandUnit::kNoValue : static_cast<uint16_t>(value[i]);
        }
    }
    void set(uint16_t number, uint16_t v) override
    {
        if (number >= 100 && (number - 100) % 3 == 0 && (number - 100) / 3 < rows() && v <= 310) {
            value[(number - 100) / 3] = v;
        }
    }
    // The band's skin, as unit.cpp keeps it. takes_skin false: as an instrument that does not
    bool takes_skin = true;
    int skin_is = 0, skins = 0;  // skins: how often it was set
    bool set_skin(uint8_t number) override
    {
        skins++;
        skin_is = takes_skin ? number : skin_is;
        return takes_skin;
    }
    uint8_t skin() override { return static_cast<uint8_t>(skin_is); }
    void tune(const band::Tune &t) override { orders.push_back(t); }
    void tune_state(band::TuneState &t) override { t = state; }
    void played(uint16_t &notes, uint8_t &who) override
    {
        notes = static_cast<uint16_t>(begun);
        who = band::PLAYED_PAGE;
    }
    void midi(const uint8_t m[3], uint16_t) override
    {
        const bool on = (m[0] & 0xf0) == 0x90 && m[2];
        if (on || (m[0] & 0xe0) == 0x80) {
            down[m[1]] = on;
            begun += on;
        }
    }
    void rest() override
    {
        rests++;
        std::fill_n(down, 128, false);
    }
    void gone() override
    {
        gones++;
        std::fill_n(down, 128, false);
    }
    int held() const { return static_cast<int>(std::count(down, down + 128, true)); }

    // Its own port, with the same PortCopy as the SID
    PortCopy copy;
    std::vector<int> uses;  // port(), as it came
    band::Keyboard gear = {};
    bool learning = false;  // the page waits for a knob
    int stalls = 0;         // what the keyboard holds here was let go
    bool share = true;      // the switch of the instrument, band::SET_SHARES_PORT
    bool shares_port() override { return share; }
    void port(uint8_t use) override
    {
        uses.push_back(use);
        copy.use(use);
    }
    Next next(uint8_t msg[3], int64_t &at) override
    {
        switch (copy.next(msg, at)) {
        case PortCopy::Next::Message: return Next::Message;
        case PortCopy::Next::LetGo: return Next::LetGo;
        default: return Next::Nothing;
        }
    }
    void plugged(band::Keyboard &k) override { k = gear; }
    // What the USB task does, as in sid_unit.cpp. True if it is played here
    bool play(uint8_t status, uint8_t note, uint8_t velocity)
    {
        stalls += copy.changed();
        const uint8_t m[3] = {status, note, velocity};
        return copy.heard(m, 3, air.now, [this] { return learning; });
    }
};

}  // namespace air
