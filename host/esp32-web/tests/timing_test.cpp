/*
 * timing_test.cpp
 * Description: PC tests for timing.h: the queue in front of the wire, and slow requests
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "timing.h"

#include "test.h"

TEST(wire_counts_everything_that_waits)
{
    Wire w(10);
    int64_t done = 0;
    CHECK(w.take(1000, 10, 0, done));
    CHECK_EQ(done, 1100);
    CHECK_EQ(w.waiting(1000), 10);
    CHECK_EQ(w.waiting(1045), 6);  // the byte being sent counts as waiting
    CHECK_EQ(w.waiting(1100), 0);
    CHECK(!w.take(1000, 10, 9, done));
    CHECK(w.take(1000, 10, 10, done));
    CHECK_EQ(done, 1200);
    CHECK(w.take(5000, 10, 0, done));  // an idle wire does not save up time
    CHECK_EQ(done, 5100);
}

TEST(wire_stays_bounded_in_a_flood)
{
    // A page sends notes far faster than 1 Mbit/s can carry them, a key comes in between
    Wire w(10);
    int64_t done = 0;
    int sent = 0;
    for (int i = 0; i < 1365; i++) {
        sent += w.take(i, 10, 64, done);
        if (!CHECK(w.waiting(i) <= 74)) return;
    }
    CHECK(sent >= 13 && sent <= 21);  // what the wire carries in that time
    CHECK(w.take(1365, 10, 600, done));
    CHECK(done - 1365 <= 840);  // the key waits for less than a millisecond
}

TEST(the_volume_gets_through_wherever_a_panic_does)
{
    for (size_t before = 0; before < 1000; before++) {
        Wire w(10);
        int64_t done = 0;
        w.take(0, before, 0, done);
        if (!w.take(0, 8, Wire::kKeyUp, done)) {
            continue;
        }
        for (int part = 0; part < 3; part++) {
            if (!CHECK(w.take(0, 10, Wire::kMust, done))) return;
        }
        // Nothing but that ever goes beyond the limit for the end of a note
        CHECK(!w.take(0, 10, Wire::kKey, done) || before <= Wire::kKey - 38);
    }
}

TEST(one_byte_now_and_then_is_not_enough)
{
    // The read itself waits up to 5 seconds, so the byte comes just in time every time
    Patience p;
    int64_t now = 1000000;
    p.expect(now, 1000);
    const int64_t start = now;
    int reads = 0;
    while (p.wait(now) && reads < 100) {
        now += 4900000;
        p.arrived(now);
        reads++;
    }
    CHECK(reads < 6);
    CHECK(now - start < 21000000);
}

TEST(a_header_that_drips_ends_too)
{
    Patience p;
    int64_t now = 1;
    int reads = 0;
    while (p.wait(now) && reads < 100) {
        now += 4900000;
        p.arrived(now);
        reads++;
    }
    CHECK(reads < 6);
}

TEST(normal_requests_have_the_time_they_need)
{
    Patience p;
    int64_t now = 1;
    p.expect(now, 2000000);  // an update at 25 KB a second
    for (int i = 0; i < 80; i++) {
        if (!CHECK(p.wait(now))) return;
        now += 1000000;
        p.arrived(now);
    }
    p.done();
    CHECK(p.wait(now + 1));  // the next request on the same connection
    now += 60000000;
    CHECK(p.wait(now));  // and one after a minute of silence, also without done()
    now += 60000000;
    CHECK(p.wait(now));
}

TEST(a_firmware_is_kept_once_it_has_proven_itself)
{
    Proof p;
    CHECK(!p.given(30000000, true));
    CHECK(!p.given(31000000, false));
    CHECK(p.given(40000000, true));
    CHECK(!p.given(41000000, true));
}

TEST(a_new_firmware_gets_no_mark_from_the_old_one)
{
    Proof p;
    CHECK(!p.given(29900000, true));
    p.replaced();
    CHECK(!p.given(30100000, true));
}
