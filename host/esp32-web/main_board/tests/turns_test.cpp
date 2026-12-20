/*
 * turns_test.cpp
 * Description: the lists that the page asks for: one slow instrument holds up nobody else
 * Status: complete
 * Required: turns.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "test.h"
#include "turns.h"

TEST(a_slow_instrument_holds_up_only_its_own_lists)
{
    Turns<int, 6> turns;
    uint32_t who = 0;
    int work = 0;
    CHECK(!turns.next(who, work));
    CHECK(turns.add(10, 1));
    CHECK(turns.add(10, 2));
    CHECK(turns.add(20, 3));
    CHECK(turns.next(who, work));  // the first worker, and this one takes long
    CHECK_EQ(who, 10u);
    CHECK_EQ(work, 1);
    CHECK(turns.next(who, work));  // the second one goes past the list that waits for the same
    CHECK_EQ(who, 20u);
    CHECK_EQ(work, 3);
    turns.done(20);
    CHECK(!turns.next(who, work));
    turns.done(10);
    CHECK(turns.next(who, work));
    CHECK_EQ(work, 2);
    turns.done(10);
    CHECK(!turns.next(who, work));
}

TEST(one_instrument_does_not_take_all_the_room)
{
    Turns<int, 6> turns;
    uint32_t who = 0;
    int work = 0, taken = 0;
    for (int i = 0; i < 10; i++) {
        taken += turns.add(10, i);
    }
    CHECK_EQ(taken, 3);
    CHECK(turns.next(who, work));
    CHECK(!turns.add(10, 11));  // one that is being worked on has not left its room yet
    CHECK(turns.add(20, 20));
    CHECK(turns.add(20, 21));
    CHECK(turns.add(30, 30));
    CHECK(!turns.add(30, 31));  // full
    turns.done(10);
    CHECK(turns.add(30, 31));
    // In the order they came, as far as the customers allow it
    const int right[] = {1, 2, 20, 21, 30, 31};
    int n = 0;
    while (n < 6 && turns.next(who, work)) {
        CHECK_EQ(work, right[n]);
        n++;
        turns.done(who);
    }
    CHECK_EQ(n, 6);
    CHECK(!turns.next(who, work));
}
