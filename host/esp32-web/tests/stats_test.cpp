/*
 * stats_test.cpp
 * Description: PC tests for stats.h: when the module is asked for its figures, and the load of
 *              a core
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
