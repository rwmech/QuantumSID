/*
 * band_both_test.cpp
 * Description: PC tests for the two real sides of a band together: the BandUnit of a unit and
 *              the Conductor of the main board, over a radio that loses, repeats and delays
 * Status: complete
 * Required: main_board/conductor.h, band_air.h, tests/test.h and tests/main.cpp from the top
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "../main_board/conductor.h"
#include "band_air.h"
#include "test.h"

namespace {

using namespace air;

struct Both : Conductor::Radio {
    Air air;
    Unit unit{air};
    std::unique_ptr<Conductor::Rows> rows = std::make_unique<Conductor::Rows>();
    std::unique_ptr<Conductor> main;
    uint32_t run_number = 1;
    uint32_t calls = 0;  // a unit that does not know CALL yet counts each as bad, and that is all

    Both() { new_main(); }
    void new_main()
    {
        main = std::make_unique<Conductor>(*this, *rows);
        main->begin(0x1234567, run_number++, kMain, "The band", "QuantumBand-12AB", 6);
    }
    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        CHECK(memcmp(to, kUnit, 6) == 0);
        air.put(true, false, frame, len);
        return true;
    }
    void send_all(const uint8_t *frame, size_t len) override
    {
        calls += frame[3] == band::MSG_CALL;
        air.put(true, true, frame, len);
    }

    void run(int ms)
    {
        for (int i = 0; i < ms; i++) {
            air.now += kMs;
            main->tick(air.now);
            unit.me.tick(air.now);
            std::vector<Packet> packets;
            packets.swap(air.packets);
            std::stable_sort(packets.begin(), packets.end(), [](const Packet &a, const Packet &b) { return a.at < b.at; });
            for (const Packet &p : packets) {
                const auto *data = reinterpret_cast<const uint8_t *>(p.data.data());
                if (p.at > air.now) {
                    air.packets.push_back(p);
                } else if (p.to_unit) {
                    unit.me.received(kMain, p.to_all, data, p.data.size(), p.at, air.now);
                } else {
                    main->received(kUnit, data, p.data.size(), air.now);
                }
            }
            std::vector<Report> reports;
            reports.swap(air.reports);
            std::stable_sort(reports.begin(), reports.end(), [](const Report &a, const Report &b) { return a.at < b.at; });
            for (const Report &r : reports) {
                if (r.at > air.now) {
                    air.reports.push_back(r);
                } else if (r.to_unit) {
                    main->sent(kUnit, r.arrived, air.now);
                } else {
                    unit.me.sent(kMain, r.arrived);
                }
            }
        }
    }
    void gather()
    {
        BandUnit::Home h = {};
        h.magic = BandUnit::Home::kMagic;
        strcpy(h.ssid, "QuantumBand-12AB");
        memcpy(h.main, kMain, 6);
        unit.me.start(h, 1234, air.now);
        run(1500);
        CHECK(unit.me.state(air.now) == BandUnit::State::Waiting);
        CHECK(main->add(kUnit, air.now) == Conductor::Result::Ok);
        run(2500);
        main->choose(1, air.now);
    }
    void key(uint8_t note, bool on)
    {
        const uint8_t m[3] = {static_cast<uint8_t>(on ? 0x90 : 0x80), note, 100};
        main->key(m, 3, air.now);
    }
    std::unique_ptr<Conductor::View> view() const
    {
        auto v = std::make_unique<Conductor::View>();
        main->view(*v, air.now);
        return v;
    }
    // Both think that the unit is in, and the main board knows every setting as it is
    bool together()
    {
        int count = 0;
        uint32_t list;
        const Conductor::Row *r = main->settings(1, count, list);
        bool same = r && count == unit.rows();
        for (int i = 0; same && i < count; i++) {
            same = r[i].number == 100 + 3 * i && (i == 5 || r[i].value == unit.value[i]);
        }
        return same && view()->unit[0].here && unit.me.state(air.now) == BandUnit::State::In;
    }
};

}  // namespace

TEST(both_play_together)
{
    const auto b = std::make_unique<Both>();
    b->gather();
    CHECK(b->together());
    CHECK(b->unit.me.home().place == 1);
    b->key(60, true);
    b->key(64, true);
    b->run(10);
    CHECK_EQ(b->unit.held(), 2);
    b->run(3000);
    CHECK(b->unit.held() == 2 && b->unit.rests == 0);
    b->key(60, false);
    b->key(64, false);
    b->run(10);
    CHECK_EQ(b->unit.held(), 0);
    // A setting from either side
    CHECK(b->main->change(1, 100 + 3 * 7, 200, b->air.now) == Conductor::Result::Ok);
    b->run(50);
    CHECK_EQ(b->unit.value[7], 200);
    b->unit.value[8] = 33;
    b->run(500);
    CHECK(b->together());
    // A tune
    b->unit.state.phase = band::TUNE_PLAYING;
    strcpy(b->unit.state.name, "A tune");
    b->run(100);
    const auto v = b->view();
    CHECK(v->unit[0].knows_tune && v->unit[0].tune.phase == band::TUNE_PLAYING &&
          strcmp(v->unit[0].tune.name, "A tune") == 0);
    CHECK(b->main->tune(1, Conductor::TuneAction::Toggle, b->air.now) == Conductor::Result::Ok);
    b->run(50);
    CHECK(b->unit.orders.size() == 1 && b->unit.orders[0].action == band::TUNE_PAUSE);
    CHECK_EQ(b->main->bad_frames(), 0);
    CHECK(b->unit.me.figures().bad <= b->calls);
}

TEST(both_know_a_list_as_long_as_the_real_one)
{
    const auto b = std::make_unique<Both>();
    b->unit.value.resize(BandUnit::kMostRows);
    for (size_t i = 0; i < b->unit.value.size(); i++) {
        b->unit.value[i] = static_cast<int>(i);
    }
    b->gather();
    b->run(1000);
    CHECK(b->together());
    const int last = static_cast<int>(b->unit.value.size()) - 1;
    CHECK(b->main->change(1, static_cast<uint16_t>(100 + 3 * last), 300, b->air.now) == Conductor::Result::Ok);
    b->unit.value[last - 1] = 299;
    b->run(500);
    CHECK_EQ(b->unit.value[last], 300);
    CHECK(b->together());
}

TEST(both_find_each_other_after_any_gap)
{
    for (int gap = 500; gap <= 16000; gap += 250) {
        const auto b = std::make_unique<Both>();
        b->gather();
        b->air.loss = 100;
        b->run(gap);
        if (gap % 500 == 0) {  // else the unit has nothing to tell by itself
            b->unit.value[3] = 250;
        }
        b->air.loss = 0;
        b->run(4000);
        CHECK(b->together());
        b->key(60, true);
        b->run(20);
        CHECK_EQ(b->unit.held(), 1);
    }
}

TEST(both_survive_a_restart_of_the_other)
{
    const auto b = std::make_unique<Both>();
    b->gather();
    Conductor::Kept kept;
    Conductor::More more;
    b->main->keep(kept, more);
    b->key(60, true);
    b->run(20);
    b->new_main();  // at once, so that nobody noticed it was away
    b->main->restore(kept, more);
    b->run(3000);
    CHECK(b->together() && b->unit.held() == 0);
    const BandUnit::Home home = b->unit.me.home();
    b->unit.me.start(home, 77, b->air.now);
    b->run(3000);
    CHECK(b->together());
}

TEST(both_play_over_a_bad_radio)
{
    const auto b = std::make_unique<Both>();
    b->gather();
    b->air.loss = 20;
    b->air.repeat = 10;
    b->air.delay_ms = 4;
    bool down[128] = {};
    for (int i = 0; i < 4000; i++) {
        const uint8_t note = static_cast<uint8_t>(40 + b->air.random() % 12);
        down[note] = !down[note];
        b->key(note, down[note]);
        if (i % 5 == 0) {
            b->unit.value[b->air.random() % 90] = static_cast<int>(b->air.random() % 300);
            b->main->change(1, static_cast<uint16_t>(100 + 3 * (b->air.random() % 90)), static_cast<int>(b->air.random() % 300), b->air.now);
        }
        b->run(1 + static_cast<int>(b->air.random() % 40));
    }
    b->run(1500);
    for (int n = 0; n < 128; n++) {
        CHECK(!b->unit.down[n] || down[n]);
    }
    b->air.loss = 0;
    b->run(6000);
    CHECK(b->together());
    CHECK_EQ(b->main->bad_frames(), 0);
    CHECK(b->unit.me.figures().bad <= 2 * b->calls);  // some came twice
}
