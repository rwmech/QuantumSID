/*
 * clock_test.cpp
 * Description: PC tests of the clock of the band: tempo, taps, bars and what is told about it
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "clock.h"

#include "test.h"

namespace {
constexpr int64_t kT = 5000000;
}

TEST(beats_come_at_their_time)
{
    Clock c;
    c.set_tempo(12345, kT);
    c.run(kT);
    int64_t start;
    CHECK_EQ(c.beat(kT, start), 0);
    CHECK_EQ(start, kT + Clock::kLead);
    const int64_t hour = 3600LL * 1000000;
    const uint32_t n = c.beat(kT + Clock::kLead + hour, start);
    CHECK_EQ(n, 7407);  // 123.45 in each of 60 minutes
    CHECK_EQ(start, kT + Clock::kLead + 7407LL * 6000000000LL / 12345);
}

TEST(another_tempo_does_not_jump)
{
    Clock c;
    c.run(kT);
    int64_t now = kT + Clock::kLead + 10 * 500000 + 250000;  // in the middle of beat 10
    c.set_tempo(24000, now);
    int64_t start;
    CHECK_EQ(c.beat(now, start), 10);
    CHECK_NEAR(static_cast<double>(now - start), 125000, 2);  // still the middle
    test::Random r(5);
    uint32_t last = 10;
    for (int i = 0; i < 20000; i++) {
        now += r.below(30000);
        c.set_tempo(3000 + static_cast<int>(r.below(27000)), now);
        const uint32_t n = c.beat(now, start);
        CHECK(n == last || n == last + 1);
        CHECK(start <= now);
        last = n;
    }
}

TEST(another_tempo_before_the_first_beat_keeps_it)
{
    Clock c;
    c.run(kT);
    c.set_tempo(6000, kT + 10000);
    int64_t start;
    CHECK_EQ(c.beat(kT + 20000, start), 0);
    CHECK_EQ(start, kT + Clock::kLead);
}

TEST(taps_make_a_tempo)
{
    Clock c;
    c.tap(kT);
    CHECK_EQ(c.tempo(), 12000);
    c.tap(kT + 600000);
    CHECK_EQ(c.tempo(), 10000);
    for (int i = 2; i < 12; i++) {  // the early ones are forgotten
        c.tap(kT + 600000 + (i - 1) * 400000);
    }
    CHECK_EQ(c.tempo(), 15000);
    c.tap(kT + 60000000);  // a new start
    CHECK_EQ(c.tempo(), 15000);
    c.tap(kT + 60500000);
    CHECK_EQ(c.tempo(), 12000);
    for (int i = 0; i < 9; i++) {
        c.tap(kT + 60500000);  // a button that bounces
    }
    CHECK(c.tempo() >= Clock::kSlowest && c.tempo() <= Clock::kFastest);
}

TEST(limits)
{
    Clock c;
    c.set_tempo(1, kT);
    CHECK_EQ(c.tempo(), Clock::kSlowest);
    c.set_tempo(9999999, kT);
    CHECK_EQ(c.tempo(), Clock::kFastest);
    CHECK(!c.set_beats(0));
    CHECK(!c.set_beats(10));
    CHECK(c.set_beats(3));
    c.run(kT);
    CHECK(!c.set_beats(4));
    CHECK_EQ(c.beats(), 3);
    c.restore(0, 200);
    CHECK_EQ(c.tempo(), Clock::kSlowest);
    CHECK_EQ(c.beats(), Clock::kMostBeats);
}

TEST(a_beat_is_told_often_enough)
{
    Clock c;
    const auto count = [&](int64_t from, int64_t to) {
        int n = 0;
        for (int64_t t = from; t < to; t += 5000) {
            if (c.due(t)) {
                c.said(t);
                n++;
            }
        }
        return n;
    };
    count(0, kT);
    CHECK_NEAR(count(kT, kT + 10000000), 10, 1);
    c.run(kT + 10000000);
    CHECK(c.due(kT + 10000000));
    CHECK(count(kT + 10000000, kT + 10100000) >= 4);
    CHECK_NEAR(count(kT + 11000000, kT + 21000000), 80, 2);
    c.stop();
    CHECK(c.due(kT + 21000000));
}

TEST(the_message_is_on_the_shared_clock)
{
    Clock c;
    c.run(kT);
    const int64_t now = kT + Clock::kLead + 1700000;
    const band::Beat b = c.message(now, 1000000000);
    CHECK(b.running);
    CHECK_EQ(b.number, 3);
    CHECK_EQ(b.clock, 1000000000 + kT + Clock::kLead + 1500000);
    CHECK_EQ(b.tempo, 12000);
    CHECK_EQ(b.beats_in_bar, 4);
    uint8_t out[band::kMaxContent];
    band::Beat back;
    CHECK(band::decode(out, band::encode(b, out), back));
    c.stop();
    CHECK(!c.message(now, 0).running);
}
