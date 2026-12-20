/*
 * both.h
 * Description: the code of the main board and the code of a real unit, main/band_unit.cpp, in one
 *              program, joined by a radio that loses, repeats and delays
 * Status: complete for live playing and loops
 * Required: conductor.h, main/band_unit.h, common/band_protocol.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <string.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "band_unit.h"
#include "conductor.h"
#include "test.h"

namespace both {

using Bytes = std::vector<uint8_t>;
using Result = Conductor::Result;

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0};
constexpr uint32_t kBand = 0x1234567;

// As main/unit.cpp has it, with three settings if wanted. Today it has none
struct Unit : BandUnit::Host {
    explicit Unit(uint8_t last) : id{0xa0, 0xb0, 0xc0, 0, 0, last} {}
    uint8_t id[6];
    std::unique_ptr<BandUnit> me{new BandUnit(*this)};
    bool on = true;
    bool deaf = false;  // what is sent to it gets lost
    bool settings = false;
    uint16_t abilities = band::CAN_TUNES;
    int value[3] = {180, 0, 900};
    bool down[16][128] = {};
    uint8_t controller[16][128] = {};
    int rests = 0, gones = 0;
    int started = 0;
    int keyboards = 0;
    band::Keyboard keyboard_is = {};
    std::vector<Bytes> all;  // every message
    band::TuneState tune_now = {};
    std::vector<uint8_t> orders;
    std::vector<Bytes> out;

    int sounds() const
    {
        int n = 0;
        for (const auto &channel : down) {
            n += static_cast<int>(std::count(std::begin(channel), std::end(channel), true));
        }
        return n;
    }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        CHECK(memcmp(to, kMain, 6) == 0);
        out.push_back(Bytes(frame, frame + len));
        return true;
    }
    uint64_t clock() override { return 0; }
    void describe(band::Hello &h) override
    {
        memcpy(h.id, id, sizeof h.id);
        h.kind = band::UNIT_SID;
        h.abilities = abilities;
        strcpy(h.name, id[5] == 1 ? "SID unit" : "Other unit");
    }
    void keyboard(const band::Keyboard &k) override { keyboards++, keyboard_is = k; }
    void left() override {}
    int rows() override { return settings ? 3 : 0; }
    void row(int i, band::SettingRow &r) override
    {
        static const uint16_t kNumbers[] = {1, 2, 16};
        static const int16_t kHigh[] = {255, 1, 2047};
        r = {};
        r.number = kNumbers[i];
        r.kind = i == 1 ? band::SETTING_SWITCH : band::SETTING_VALUE;
        r.high = kHigh[i];
        r.value = static_cast<uint16_t>(value[i]);
        strcpy(r.name, "Setting");
    }
    void values(uint16_t *to) override { std::copy(std::begin(value), std::end(value), to); }
    void set(uint16_t number, uint16_t v) override { value[number == 1 ? 0 : number == 2 ? 1 : 2] = v; }
    void tune(const band::Tune &t) override
    {
        orders.push_back(t.action);
        tune_now.phase = t.action == band::TUNE_STOP ? band::TUNE_NONE : t.action == band::TUNE_PAUSE ? band::TUNE_PAUSED : band::TUNE_PLAYING;
    }
    void tune_state(band::TuneState &t) override { t = tune_now; }
    void played(uint16_t &notes, uint8_t &who) override { notes = static_cast<uint16_t>(started), who = 0; }

    void midi(const uint8_t msg[3], uint16_t) override
    {
        all.push_back(Bytes(msg, msg + 3));
        const int kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0x80 || kind == 0x90) {
            down[channel][msg[1]] = kind == 0x90 && msg[2];
            started += down[channel][msg[1]];
        } else if (kind == 0xb0 && msg[1] >= 120) {
            memset(down[channel], 0, sizeof down[channel]);
        } else if (kind == 0xb0) {
            controller[channel][msg[1]] = msg[2];
        }
    }
    void quiet()
    {
        memset(down, 0, sizeof down);
        memset(controller, 0, sizeof controller);
    }
    void rest() override { rests++, quiet(); }
    void gone() override { gones++, quiet(); }
};

struct Both : Conductor::Radio {
    Unit unit{1}, other{2};
    const bool two;
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    std::unique_ptr<Conductor> main;
    int64_t now = 1000000;
    int lost = 0, twice = 0;  // of a hundred
    int delay = 800;          // microseconds, at most that much more
    test::Random random{2026};

    explicit Both(bool two = false) : two(two)
    {
        main_starts(77, nullptr);
        unit_starts(unit);
        other.on = two;
        if (two) {
            unit_starts(other);
        }
    }
    void main_starts(uint32_t run, const Conductor::Kept *kept, const Conductor::More &more = {})
    {
        main.reset(new Conductor(*this, *rows));
        main->begin(kBand, run, kMain, "QuantumBand", "QuantumBand-1A2B", 6);
        if (kept) {
            main->restore(*kept, more);
        }
        air_.clear();
    }
    void unit_starts(Unit &u, bool forgets = false)  // forgets: as one that nobody has had yet
    {
        const BandUnit::Home before = u.me->home();
        BandUnit::Home home = {};
        home.magic = BandUnit::Home::kMagic;
        strcpy(home.ssid, "QuantumBand-1A2B");
        memcpy(home.main, kMain, 6);  // chosen by its address
        u.me.reset(new BandUnit(u));
        u.me->start(before.band && !forgets ? before : home, random.next(), now);
        memset(u.down, 0, sizeof u.down);
        u.out.clear();
    }
    bool join()
    {
        pass(1500);
        CHECK(main->add(unit.id, now) == Result::Ok);
        pass(1500);
        if (two) {
            CHECK(main->add(other.id, now) == Result::Ok);
            pass(1500);
            CHECK(other.me->state(now) == BandUnit::State::In);
        }
        return CHECK(here()) && CHECK(unit.me->state(now) == BandUnit::State::In);
    }
    bool here()
    {
        main->view(view, now);
        return view.unit[0].here;
    }
    void play(uint8_t status, uint8_t d1, uint8_t d2)
    {
        const uint8_t msg[3] = {status, d1, d2};
        main->key(msg, sizeof msg, now);
    }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        Unit &u = memcmp(to, other.id, 6) == 0 ? other : unit;
        CHECK(memcmp(to, u.id, 6) == 0);
        fly(u, kToUnit, Bytes(frame, frame + len));
        return true;
    }
    void send_all(const uint8_t *frame, size_t len) override
    {
        fly(unit, kToAll, Bytes(frame, frame + len));
        if (two) {
            fly(other, kToAll, Bytes(frame, frame + len));
        }
    }
    // What is sent meanwhile is lost, also what `act` sends
    void nothing_arrives(int ms, const std::function<void()> &act = [] {})
    {
        const int before = lost;
        lost = 100;
        act();
        pass(ms);
        lost = before;
    }

    void pass(int ms)
    {
        for (const int64_t end = now + ms * 1000LL; now < end; now += 500) {
            if (each) {
                each();
            }
            while (!air_.empty() && air_.front().at <= now) {
                const Event e = air_.front();
                air_.pop_front();
                if (e.what == kToUnit || e.what == kToAll) {
                    if (e.unit->on) {
                        e.unit->me->received(kMain, e.what == kToAll, e.data.data(), e.data.size(), now, now);
                    }
                } else if (e.what == kToMain) {
                    main->received(e.unit->id, e.data.data(), e.data.size(), now);
                } else if (e.what == kMainHears) {
                    main->sent(e.unit->id, e.good, now);
                } else {
                    e.unit->me->sent(kMain, e.good);
                }
            }
            if (now % 10000 == 0) {
                main->tick(now);
                unit.me->tick(now);
                if (two) {
                    other.me->tick(now);
                }
            }
            for (Unit *u : {&unit, &other}) {
                const std::vector<Bytes> out = std::move(u->out);
                u->out.clear();
                for (const Bytes &b : out) {
                    fly(*u, kToMain, b);
                }
            }
        }
    }
    // The start of a key can get lost, and is not sent again: late is worse than never
    bool holds(uint8_t note)
    {
        for (int i = 0; i < 20 && !unit.down[0][note]; i++) {
            play(0x80, note, 0);
            play(0x90, note, 100);
            pass(100);
        }
        return unit.sounds() == 1 && unit.down[0][note];
    }
    Conductor::View view;
    std::function<void()> each;  // called twice a millisecond

private:
    enum What { kToUnit, kToAll, kToMain, kMainHears, kUnitHears };
    struct Event {
        int64_t at;
        Unit *unit;  // at the other end
        What what;
        bool good;
        Bytes data;
    };
    bool hit(int percent) { return static_cast<int>(random.below(100)) < percent; }
    void fly(Unit &u, What what, Bytes data)
    {
        last_ = std::max(last_, now + 300 + static_cast<int64_t>(random.below(static_cast<uint32_t>(delay))));  // in order
        const bool arrives = u.on && !(u.deaf && (what == kToUnit || what == kToAll)) && !hit(lost);
        for (int n = arrives ? 1 + hit(twice) : 0; n > 0; n--) {
            air_.push_back({last_, &u, what, true, data});
        }
        if (what != kToAll) {  // a confirmation gets lost too
            air_.push_back({last_, &u, what == kToUnit ? kMainHears : kUnitHears, arrives && !hit(lost / 2), {}});
        }
    }

    std::deque<Event> air_;
    int64_t last_ = 0;
};

inline void bad_radio(Both &b)
{
    b.lost = 20;
    b.twice = 15;
    b.delay = 9000;
}

}  // namespace both
