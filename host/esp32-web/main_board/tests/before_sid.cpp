/*
 * before_sid.cpp
 * Description: see before.h. Built with the code of the SID unit of e5c5b7e
 * Status: complete for before_test.cpp
 * Required: before.h, run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "before.h"

#include <string.h>

#include <algorithm>

#include "band_unit.h"

namespace {

struct One : before::Sid, BandUnit::Host {
    uint8_t id[6], main[6];
    uint32_t seed = 99;
    std::unique_ptr<BandUnit> me;
    bool down[16][128] = {};
    int started = 0;

    void start(const BandUnit::Home &home, int64_t now)
    {
        me.reset(new BandUnit(*this));
        me->start(home, seed += 7919, now);
        rest();
        out.clear();
    }

    void received(bool to_all, const before::Bytes &f, int64_t now) override
    {
        me->received(main, to_all, f.data(), f.size(), now, now);
    }
    void sent(bool arrived) override { me->sent(main, arrived); }
    void tick(int64_t now) override { me->tick(now); }
    void restart(int64_t now) override { start(BandUnit::Home(me->home()), now); }
    bool in(int64_t now) const override { return me->state(now) == BandUnit::State::In; }
    bool removed() const override { return me->removed(); }
    int place() const override { return me->home().place; }
    int sounds() const override
    {
        int n = 0;
        for (const auto &c : down) {
            n += static_cast<int>(std::count(std::begin(c), std::end(c), true));
        }
        return n;
    }

    bool send(const uint8_t *, const uint8_t *frame, size_t len) override
    {
        out.push_back(before::Bytes(frame, frame + len));
        return true;
    }
    uint64_t clock() override { return 0; }
    void describe(band::Hello &h) override
    {
        memcpy(h.id, id, sizeof h.id);
        h.kind = band::UNIT_SID;
        h.abilities = band::CAN_TUNES;
        strcpy(h.name, "QuantumSID-0001");
    }
    void keyboard(const band::Keyboard &) override {}
    void left() override {}
    int rows() override { return 0; }
    void row(int, band::SettingRow &r) override { r = {}; }
    void values(uint16_t *) override {}
    void set(uint16_t, uint16_t) override {}
    void tune(const band::Tune &) override {}
    void tune_state(band::TuneState &t) override { t = {}; }
    void played(uint16_t &notes, uint8_t &who) override { notes = static_cast<uint16_t>(started), who = 0; }
    void midi(const uint8_t m[3], uint16_t) override
    {
        const int kind = m[0] & 0xf0;
        if (kind == 0x80 || kind == 0x90) {
            down[m[0] & 15][m[1]] = kind == 0x90 && m[2];
            started += kind == 0x90 && m[2];
        }
    }
    void rest() override { memset(down, 0, sizeof down); }
    void gone() override { rest(); }
};

}  // namespace

std::unique_ptr<before::Sid> before::sid(const uint8_t id[6], const uint8_t main[6], const char *hotspot, int64_t now)
{
    auto s = std::make_unique<One>();
    memcpy(s->id, id, 6);
    memcpy(s->main, main, 6);
    BandUnit::Home home = {};
    home.magic = BandUnit::Home::kMagic;
    strcpy(home.ssid, hotspot);
    memcpy(home.main, main, 6);
    s->start(home, now);
    return s;
}
