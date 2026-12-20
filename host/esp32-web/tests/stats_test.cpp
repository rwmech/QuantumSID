/*
 * stats_test.cpp
 * Description: PC tests for stats.h: when the module is asked for its figures, the load of a core,
 *              and which faults of the link count
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "stats.h"

#include "test.h"

namespace {
constexpr int64_t kSecond = 1000000;
using State = ModuleFigures::State;

// What link.cpp does each time it comes round, with a module that gives this answer
enum class Says { Figures, UnknownCommand, Nothing };
int asked_in(ModuleFigures &f, int64_t from, int64_t to, Says says)
{
    int times = 0;
    for (int64_t now = from; now < to; now += kSecond / 4) {
        if (f.due(now)) {
            times++;
            f.asked(now);
            if (says == Says::Figures) f.board(now, {2350, 2, 2, 150000000, 313, 540, 7, 0, 0, 0});
            if (says == Says::UnknownCommand) f.refused();
        }
    }
    return times;
}
}  // namespace

TEST(the_module_is_asked_only_while_somebody_looks)
{
    ModuleFigures f;
    CHECK_EQ(asked_in(f, kSecond, 60 * kSecond, Says::Figures), 0);
    CHECK(f.state(60 * kSecond) == State::Waiting);
    f.watch(60 * kSecond);
    CHECK_EQ(asked_in(f, 60 * kSecond, 100 * kSecond, Says::Figures), 3);  // the page went away
    CHECK(f.state(63 * kSecond) == State::Known);
    CHECK_EQ(f.board().temperature_x10, 313);
    CHECK(f.state(100 * kSecond) == State::Waiting);  // too old to show
    int times = 0;
    for (int64_t s = 100; s < 110; s++) {
        f.watch(s * kSecond);
        f.watch(s * kSecond + 1);  // a second page
        times += asked_in(f, s * kSecond, (s + 1) * kSecond, Says::Figures);
    }
    CHECK_EQ(times, 10);
}

TEST(an_older_module_is_asked_once)
{
    ModuleFigures f;
    f.watch(kSecond);
    CHECK_EQ(asked_in(f, kSecond, 4 * kSecond, Says::UnknownCommand), 1);
    for (int64_t s = 5; s < 100; s++) {
        f.watch(s * kSecond);
        if (!CHECK(!f.due(s * kSecond))) return;
    }
    CHECK(f.state(99 * kSecond) == State::TooOld);
    f.forget();  // it got new firmware
    CHECK(f.state(99 * kSecond) == State::Waiting);
    CHECK(f.due(99 * kSecond));  // whoever looked still does
}

TEST(a_lost_answer_is_not_a_refusal)
{
    ModuleFigures f;
    f.watch(kSecond);
    CHECK_EQ(asked_in(f, kSecond, 4 * kSecond, Says::Nothing), 3);
    CHECK(f.state(4 * kSecond) == State::Waiting);
    f.watch(4 * kSecond);
    CHECK(f.due(4 * kSecond));
}

TEST(the_load_of_a_core)
{
    CoreLoad c;
    CHECK_EQ(c.percent(kSecond, 500), -1);
    CHECK_EQ(c.percent(2 * kSecond, 750500), 25);
    CHECK_EQ(c.percent(2 * kSecond + 1000, 750500), 25);  // another page, a moment later
    CHECK_EQ(c.percent(3 * kSecond, 1780500), 0);         // counted a little late
    CHECK_EQ(c.percent(4 * kSecond, 1780500), 100);
    CHECK_EQ(c.percent(20 * kSecond, 2000000), -1);  // nobody looked, so this is not a load of now
    CHECK_EQ(c.percent(21 * kSecond, 2500000), 50);
}

TEST(the_load_goes_on_when_the_counter_comes_round)
{
    CoreLoad c;
    c.percent(kSecond, 0xffffff00u);
    CHECK_EQ(c.percent(2 * kSecond, 600000 - 256), 40);
}

TEST(the_noise_of_a_start_is_no_fault)
{
    LinkErrors e;
    e.bad_frames(40);  // both boards start, and the module has not said a word yet
    CHECK_EQ(e.frames(), 0);
    e.answered();
    CHECK_EQ(e.frames(), 0);
    // Only the module starts again. Three tries of a command first, as on the real boards
    e.timeout();
    e.timeout();
    e.timeout();
    e.lost();
    e.bad_frames(352);
    CHECK_EQ(e.frames(), 0);  // nor for the moment until it is known
    CHECK_EQ(e.timeouts(), 0);
    e.restarted();
    e.answered();
    CHECK_EQ(e.frames(), 0);
    CHECK_EQ(e.timeouts(), 0);
    // So quick that no answer was missed
    e.bad_frames(360);
    e.restarted();
    e.bad_frames(365);
    e.answered();
    CHECK_EQ(e.frames(), 0);
    e.bad_frames(366);  // and this is one
    CHECK_EQ(e.frames(), 1);
}

TEST(a_bad_wire_still_counts)
{
    LinkErrors e;
    e.answered();
    e.bad_frames(3);
    e.timeout();
    CHECK_EQ(e.frames(), 3);
    CHECK_EQ(e.timeouts(), 1);
    e.answered();
    e.timeout();
    e.timeout();
    e.timeout();
    e.lost();
    e.bad_frames(20);
    e.answered();  // it is back, and has not been away
    CHECK_EQ(e.frames(), 20);
    CHECK_EQ(e.timeouts(), 4);
    e.restarted();  // what was there before stays
    e.bad_frames(400);
    e.answered();
    CHECK_EQ(e.frames(), 20);
    CHECK_EQ(e.timeouts(), 4);
    e.lost();
    e.bad_frames(405);
    e.answered();
    CHECK_EQ(e.frames(), 25);
}
