/*
 * both_test.cpp
 * Description: the code of the main board against the code of a real unit, main/band_unit.cpp, over
 *              a radio that loses, repeats and delays
 * Status: complete for live playing
 * Required: conductor.h, main/band_unit.h, common/band_protocol.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <algorithm>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "band_unit.h"
#include "conductor.h"
#include "test.h"

namespace {

using Bytes = std::vector<uint8_t>;
using Result = Conductor::Result;

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0};
constexpr uint32_t kBand = 0x1234567;

// As main/unit.cpp has it, with three settings if wanted. Today it has none
struct Unit : BandUnit::Host {
    uint8_t id[6] = {0xa0, 0xb0, 0xc0, 0, 0, 1};
    std::unique_ptr<BandUnit> me{new BandUnit(*this)};
    bool on = true;
    bool settings = false;
    uint16_t abilities = band::CAN_TUNES;
    int value[3] = {180, 0, 900};
    bool down[16][128] = {};
    int started = 0;
    int keyboards = 0;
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
        strcpy(h.name, "SID unit");
    }
    void keyboard(const band::Keyboard &) override { keyboards++; }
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
        const int kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0x80 || kind == 0x90) {
            down[channel][msg[1]] = kind == 0x90 && msg[2];
            started += down[channel][msg[1]];
        } else if (kind == 0xb0 && msg[1] >= 120) {
            memset(down[channel], 0, sizeof down[channel]);
        }
    }
    void rest() override { memset(down, 0, sizeof down); }
    void gone() override { memset(down, 0, sizeof down); }
};

struct Both : Conductor::Radio {
    Unit unit;
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    std::unique_ptr<Conductor> main;
    int64_t now = 1000000;
    int lost = 0, twice = 0;  // of a hundred
    int delay = 800;          // microseconds, at most that much more
    test::Random random{2026};

    Both()
    {
        main_starts(77, nullptr);
        unit_starts();
    }
    void main_starts(uint32_t run, const Conductor::Kept *kept)
    {
        main.reset(new Conductor(*this, *rows));
        main->begin(kBand, run, "QuantumBand", "QuantumBand-1A2B", 6);
        if (kept) {
            main->restore(*kept);
        }
        air_.clear();
    }
    void unit_starts()
    {
        const BandUnit::Home before = unit.me->home();
        BandUnit::Home home = {};
        home.magic = BandUnit::Home::kMagic;
        strcpy(home.ssid, "QuantumBand-1A2B");
        memcpy(home.main, kMain, 6);  // chosen by its address
        unit.me.reset(new BandUnit(unit));
        unit.me->start(before.band ? before : home, random.next(), now);
        memset(unit.down, 0, sizeof unit.down);
        unit.out.clear();
    }
    bool join()
    {
        pass(1500);
        CHECK(main->add(unit.id, now) == Result::Ok);
        pass(1500);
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
        CHECK(memcmp(to, unit.id, 6) == 0);
        fly(kToUnit, Bytes(frame, frame + len), unit.on);
        return true;
    }
    void send_all(const uint8_t *frame, size_t len) override { fly(kToAll, Bytes(frame, frame + len), unit.on); }

    void pass(int ms)
    {
        for (const int64_t end = now + ms * 1000LL; now < end; now += 500) {
            while (!air_.empty() && air_.front().at <= now) {
                const Event e = air_.front();
                air_.pop_front();
                if (e.what == kToUnit || e.what == kToAll) {
                    if (unit.on) {
                        unit.me->received(kMain, e.what == kToAll, e.data.data(), e.data.size(), now, now);
                    }
                } else if (e.what == kToMain) {
                    main->received(unit.id, e.data.data(), e.data.size(), now);
                } else if (e.what == kMainHears) {
                    main->sent(unit.id, e.good, now);
                } else {
                    unit.me->sent(kMain, e.good);
                }
            }
            if (now % 10000 == 0) {
                main->tick(now);
                unit.me->tick(now);
            }
            const std::vector<Bytes> out = std::move(unit.out);
            unit.out.clear();
            for (const Bytes &b : out) {
                fly(kToMain, b, unit.on);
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

private:
    enum What { kToUnit, kToAll, kToMain, kMainHears, kUnitHears };
    struct Event {
        int64_t at;
        What what;
        bool good;
        Bytes data;
    };
    bool hit(int percent) { return static_cast<int>(random.below(100)) < percent; }
    void fly(What what, Bytes data, bool reaches)
    {
        last_ = std::max(last_, now + 300 + static_cast<int64_t>(random.below(static_cast<uint32_t>(delay))));  // in order
        const bool arrives = reaches && !hit(lost);
        for (int n = arrives ? 1 + hit(twice) : 0; n > 0; n--) {
            air_.push_back({last_, what, true, data});
        }
        if (what != kToAll) {  // a confirmation gets lost too
            air_.push_back({last_, what == kToUnit ? kMainHears : kUnitHears, arrives && !hit(lost / 2), {}});
        }
    }

    std::deque<Event> air_;
    int64_t last_ = 0;
};

void bad_radio(Both &b)
{
    b.lost = 20;
    b.twice = 15;
    b.delay = 9000;
}

}  // namespace

TEST(a_real_unit_joins_and_plays)
{
    Both b;
    b.pass(1500);
    b.here();
    CHECK_EQ(b.view.found_count, 1);
    CHECK(strcmp(b.view.found[0].name, "SID unit") == 0);
    b.play(0x90, 60, 100);
    b.pass(50);
    CHECK_EQ(b.unit.sounds(), 0);  // nobody has added it yet
    b.play(0x80, 60, 0);
    if (!b.join()) {
        return;
    }
    CHECK(b.unit.keyboards > 0);
    b.play(0x92, 60, 100);
    b.pass(10);
    CHECK(b.unit.down[2][60]);
    b.play(0x82, 60, 0);
    b.pass(10);
    CHECK_EQ(b.unit.sounds(), 0);
    CHECK(b.main->forget(1, b.now) == Result::Ok);
    b.pass(100);
    CHECK(b.unit.me->removed());
    b.pass(1500);
    b.here();
    CHECK_EQ(b.view.found_count, 0);  // it says nothing more here. unit.cpp sets it to Solo, and there a CALL finds it
}

// One that says so in its HELLO, and one that answers with an empty list
TEST(a_real_unit_without_settings)
{
    for (const uint16_t more : {0, band::CAN_SETTINGS | band::CAN_VOLUME}) {
        Both b;
        b.unit.abilities |= more;
        if (!b.join()) {
            return;
        }
        b.pass(3000);
        CHECK(b.here());
        CHECK_EQ(b.view.unit[0].list, 0u);
        CHECK(!b.view.unit[0].fixed[1].known);
        int count;
        uint32_t list;
        CHECK(b.main->settings(1, count, list) == nullptr);
        CHECK(b.main->change(1, 1, 5, b.now) == Result::Refused);
        // It is asked once, and not again and again
        Conductor::Figures before[Conductor::kPlaces], after[Conductor::kPlaces];
        b.main->figures(before);
        b.pass(5000);
        b.main->figures(after);
        CHECK(after[0].sent - before[0].sent <= 22);  // the pings
    }
}

TEST(a_real_unit_tells_and_takes_settings)
{
    Both b;
    b.unit.settings = true;
    b.unit.abilities |= band::CAN_SETTINGS | band::CAN_VOLUME;
    if (!b.join()) {
        return;
    }
    bad_radio(b);
    b.here();
    CHECK_EQ(b.view.unit[0].fixed[1].value, 180);
    for (int i = 0; i < 200; i++) {
        b.main->change(1, 16, i * 10, b.now);
        b.pass(15);
    }
    b.unit.value[0] = 77;  // somebody turns it at the unit
    b.pass(2000);
    CHECK_EQ(b.unit.value[2], 1990);
    b.here();
    CHECK_EQ(b.view.unit[0].fixed[1].value, 77);
}

TEST(a_real_unit_starts_and_stops_its_tune)
{
    Both b;
    if (!b.join()) {
        return;
    }
    bad_radio(b);
    for (int i = 0; i < 20; i++) {
        CHECK(b.main->tune(1, Conductor::TuneAction::Toggle, b.now) == Result::Ok);
        b.pass(1500);
        b.here();
        CHECK_EQ(b.unit.tune_now.phase, i % 2 ? band::TUNE_PAUSED : band::TUNE_PLAYING);
        CHECK_EQ(b.view.unit[0].tune.phase, b.unit.tune_now.phase);
    }
    b.main->tune(1, Conductor::TuneAction::Stop, b.now);
    b.pass(1500);
    CHECK_EQ(b.unit.tune_now.phase, band::TUNE_NONE);
}

TEST(a_real_unit_never_hangs_over_a_bad_radio)
{
    Both b;
    bad_radio(b);
    if (!b.join()) {
        return;
    }
    for (int round = 0; round < 30; round++) {
        bool down[128] = {};
        for (int i = 0; i < 300; i++) {
            const uint8_t note = static_cast<uint8_t>(40 + b.random.below(30));
            down[note] = !down[note];
            b.play(down[note] ? 0x90 : 0x80, note, down[note] ? 100 : 0);
            b.pass(static_cast<int>(b.random.below(25)));
        }
        b.pass(400);
        for (int n = 0; n < 128; n++) {
            CHECK(down[n] || !b.unit.down[0][n]);  // a lost start stays lost, that is meant. A lost end does not
            if (down[n]) {
                b.play(0x80, static_cast<uint8_t>(n), 0);
            }
        }
        b.pass(700);
        CHECK_EQ(b.unit.sounds(), 0);
    }
    CHECK(b.here());
}

TEST(the_main_board_restarts_while_a_real_unit_holds_a_key)
{
    for (const bool bad : {false, true}) {
        Both b;
        if (!b.join()) {
            return;
        }
        if (bad) {
            bad_radio(b);
        }
        CHECK(b.holds(60));
        Conductor::Kept kept;
        b.main->keep(kept);
        b.main_starts(78, &kept);
        b.pass(600);
        CHECK_EQ(b.unit.sounds(), 0);  // that key is let go on no keyboard any more
        b.pass(bad ? 6000 : 400);
        CHECK(b.here());
        CHECK(b.unit.me->state(b.now) == BandUnit::State::In);
        CHECK_EQ(b.unit.me->home().place, 1);
        CHECK(b.holds(62));
        b.play(0x80, 62, 0);
        b.pass(500);
        CHECK_EQ(b.unit.sounds(), 0);
    }
}

TEST(a_real_unit_restarts_and_plays_on)
{
    for (const bool bad : {false, true}) {
        Both b;
        if (!b.join()) {
            return;
        }
        if (bad) {
            bad_radio(b);
        }
        for (int i = 0; i < 20; i++) {  // its numbers start anywhere, also close to the old ones
            CHECK(b.holds(60));
            b.unit_starts();
            b.pass(bad ? 6000 : 1200);
            CHECK(b.here());
            CHECK(b.unit.me->state(b.now) == BandUnit::State::In);
            b.play(0x80, 60, 0);
            b.pass(500);
            CHECK_EQ(b.unit.sounds(), 0);
            CHECK(b.holds(64));
            b.play(0x80, 64, 0);
            b.pass(500);
            CHECK_EQ(b.unit.sounds(), 0);
        }
    }
}

// Longer than the main board waits for it, and shorter than it waits for the main board
TEST(a_real_unit_out_of_reach_for_a_moment_comes_back)
{
    Both b;
    if (!b.join()) {
        return;
    }
    b.unit.on = false;
    b.pass(7000);
    CHECK(!b.here());
    b.unit.on = true;
    b.unit.tune_now.phase = band::TUNE_PLAYING;  // so it has something to say
    b.pass(1500);
    CHECK(b.here());
    b.play(0x90, 60, 100);
    b.pass(20);
    CHECK_EQ(b.unit.sounds(), 1);
}
