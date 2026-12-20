/*
 * band_heal_test.cpp
 * Description: PC tests for band_heal.h: the shared clock without the network it comes from, and
 *              when the radio starts again
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdint.h>
#include <stdlib.h>

#include "band_heal.h"
#include "test.h"

namespace {

constexpr int64_t kStep = 10000;  // the task of the band
constexpr int64_t kSecond = 1000000;

// The clock of a hotspot and what the driver tells of it. This board's crystal is 40 ppm slow
struct World {
    SharedClock clock;
    int64_t now = 5 * kSecond;
    int64_t real = 900 * kSecond;
    bool linked = true;
    int64_t wrong = 0;  // added to what the driver tells
    uint64_t seen = 0;
    int64_t worst = 0;     // how far off, while there was any answer
    int64_t backwards = 0;  // and how far it ever went back

    void run(int64_t us)
    {
        for (const int64_t end = now + us; now < end;) {
            now += kStep;
            real += kStep + (now / kStep % 5 < 2);  // 0.4 us in 10 ms
            const uint64_t t = clock.at(linked ? static_cast<uint64_t>(real + wrong) : 0, now);
            if (t) {
                worst = std::max<int64_t>(worst, llabs(static_cast<int64_t>(t) - real));
            }
            if (t && t < seen) {
                backwards = std::max(backwards, static_cast<int64_t>(seen - t));
            }
            seen = t;
        }
    }
};

struct Radio {
    RadioHealth health;
    RadioHealth::In in = {100 * kSecond, true, false, 0, 1000, 10};
    int restarts = 0;
    int64_t last = 0, closest = INT64_MAX;
    bool hears = true, sends = true;  // some traffic, unless it is broken
    bool here = false;

    Radio() { health.start(in.now, in.through, in.stuck); }
    void run(int64_t us)
    {
        for (const int64_t end = in.now + us; in.now < end;) {
            in.now += 100000;
            in.through += hears;
            in.stuck += !sends;
            in.heard = here ? in.now : in.heard;
            if (health.restart(in)) {
                closest = last ? std::min(closest, in.now - last) : closest;
                last = in.now;
                restarts++;
            }
        }
    }
};

}  // namespace

TEST(the_shared_clock_runs_on_without_the_network)
{
    World w;
    w.run(10 * kSecond);
    CHECK(w.seen != 0 && w.worst == 0);
    for (const int gap : {1, 5, 20, 60}) {
        w.linked = false;
        w.run(gap * kSecond);
        CHECK(w.seen != 0);
        w.linked = true;
        w.run(kSecond);
        CHECK(w.seen != 0 && w.worst <= 3000 && w.backwards == 0);
        CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
    }
    // Not for ever, as it gets worse all the time
    w.linked = false;
    w.run(299 * kSecond);
    CHECK(w.seen != 0 && w.worst <= 13000);
    w.run(2 * kSecond);
    CHECK(w.seen == 0);
    w.linked = true;
    w.run(kSecond);
    CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
}

TEST(the_shared_clock_does_not_believe_a_wrong_reading)
{
    World w;
    w.run(kSecond);
    for (const int64_t wrong : {-300 * kSecond, int64_t{80000}, int64_t{6000}}) {
        w.wrong = wrong;  // for example before the first beacon of a new connection
        w.run(250000);
        w.wrong = 0;
        w.run(kSecond);
        CHECK(w.worst <= 50 && w.backwards == 0);
    }
    // A different one each time does not add up
    for (int i = 0; i < 100; i++) {
        w.wrong = (i + 1) * kSecond;
        w.run(kStep);
    }
    CHECK(w.worst <= 100);
    // But the hotspot may have another clock now
    w.wrong = 0;
    w.real = 3 * kSecond;
    w.run(300000 + 2 * kStep);
    CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
}

TEST(the_shared_clock_starts_again_with_the_main_board)
{
    // It says so over the radio before the connection to its old hotspot has ended
    World w;
    w.run(20 * kSecond);
    w.clock.restart(w.now);
    w.run(3 * kSecond);
    CHECK_EQ(w.seen, 0);
    w.linked = false;
    w.run(kSecond);
    CHECK_EQ(w.seen, 0);
    w.real = 4 * kSecond;
    w.linked = true;
    w.run(kStep);
    CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
    // Or the connection has the new one first
    w.run(20 * kSecond);
    w.real = kSecond;
    w.run(400000);
    CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
    w.clock.restart(w.now);
    w.run(kStep);
    CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
    // If the clock of the hotspot has not changed at all, it counts again after a while
    w.run(20 * kSecond);
    w.clock.restart(w.now);
    w.run(11 * kSecond);
    CHECK_EQ(static_cast<int64_t>(w.seen), w.real);
}

TEST(a_radio_that_works_is_left_alone)
{
    Radio r;
    r.run(600 * kSecond);
    r.in.linked = r.here = true;
    r.run(600 * kSecond);
    // Some messages never go out, and others do
    r.sends = false;
    r.run(600 * kSecond);
    CHECK_EQ(r.restarts, 0);
    // The main board is off, so nothing is heard and nothing confirmed
    r.in.linked = r.here = r.hears = false;
    r.sends = true;
    r.run(3600 * kSecond);
    CHECK_EQ(r.restarts, 0);
}

TEST(a_radio_that_does_not_send_starts_again)
{
    Radio r;
    r.run(60 * kSecond);
    r.hears = r.sends = false;
    r.run(4 * kSecond);
    CHECK_EQ(r.restarts, 0);
    r.run(2 * kSecond);
    CHECK_EQ(r.restarts, 1);
    r.run(60 * kSecond);  // it does not help
    CHECK(r.restarts >= 6 && r.closest >= 10 * kSecond);
    CHECK_EQ(r.health.count(), r.restarts);
    r.hears = r.sends = true;
    const int then = r.restarts;
    r.run(600 * kSecond);
    CHECK_EQ(r.restarts, then);
}

TEST(a_radio_that_hears_nothing_starts_again)
{
    // It is on the hotspot of the main board, and that says HERE four times a second
    Radio r;
    r.in.linked = r.here = true;
    r.run(60 * kSecond);
    r.here = false;
    r.run(4 * kSecond);
    CHECK_EQ(r.restarts, 0);
    r.run(2 * kSecond);
    CHECK_EQ(r.restarts, 1);
    r.here = true;
    r.run(60 * kSecond);
    CHECK_EQ(r.restarts, 1);
    // Just joined: nothing was heard for long, and that is all right
    r.in.linked = r.here = false;
    r.run(100 * kSecond);
    r.in.linked = true;
    r.run(3 * kSecond);
    r.here = true;
    r.run(10 * kSecond);
    CHECK_EQ(r.restarts, 1);
}

TEST(a_radio_that_did_not_start_is_tried_again)
{
    Radio r;
    r.run(60 * kSecond);
    r.in.runs = false;
    r.run(10 * kSecond);
    CHECK(r.restarts >= 9 && r.restarts <= 10);
    r.in.runs = true;
    r.run(60 * kSecond);
    CHECK(r.restarts <= 10);
}
