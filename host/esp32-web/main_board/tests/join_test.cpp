/*
 * join_test.cpp
 * Description: how an instrument that nobody has gets into the band, stays there and gets out of
 *              it, with the real code of both sides and a bad radio between them
 * Status: complete
 * Required: both.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "both.h"

namespace {

using Is = Conductor::Is;

constexpr int kStored = 2500;  // ms until the unit has stored its place and for how long

// A free unit, found and added. False if one of that did not happen
bool add_one(Both &b)
{
    b.unpack(b.unit);
    return CHECK(b.until(8000, [&] { return b.finds(*b.main, b.unit); }) >= 0) &&
           CHECK(b.main->add(b.unit.id, b.now) == Result::Ok) && CHECK(b.until(8000, [&] { return b.here(); }) >= 0);
}

bool sounds(Both &b)
{
    b.play(0x90, 60, 100);
    b.pass(30);
    const bool yes = b.unit.sounds() == 1;
    b.play(0x80, 60, 0);
    b.pass(30);
    return yes && b.unit.sounds() == 0;
}

}  // namespace

TEST(a_free_real_unit_is_found_added_and_plays)
{
    Both b;
    b.unpack(b.unit);
    b.pass(1000);
    CHECK(!b.unit.me->on());
    const int seen = b.until(5000, [&] { return b.finds(*b.main, b.unit); });
    CHECK(seen >= 0 && seen < 3500);
    CHECK(!sounds(b));
    CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
    CHECK(b.is(*b.main, 1) == Is::Joining);
    const int came = b.until(5000, [&] { return b.here(); });
    CHECK(came >= 0 && came < 1000);
    b.pass(100);
    CHECK(sounds(b));
    CHECK(b.unit.stored_band && !b.unit.stored.for_now());
}

TEST(a_real_unit_joins_over_a_bad_radio)
{
    for (int i = 0; i < 40; i++) {
        Both b;
        for (int n = 0; n < i; n++) {
            b.random.next();
        }
        bad_radio(b);
        if (!add_one(b)) {
            return;
        }
        b.pass(3000);
        CHECK(b.here() && b.unit.in(b.now));
        CHECK(b.holds(60));
    }
}

TEST(an_invitation_that_gets_lost_comes_again)
{
    Both b;
    b.unpack(b.unit);
    CHECK(b.until(5000, [&] { return b.finds(*b.main, b.unit); }) >= 0);
    b.nothing_arrives(4000, [&] { CHECK(b.main->add(b.unit.id, b.now) == Result::Ok); });
    CHECK(!b.unit.me->on());
    CHECK(b.is(*b.main, 1) == Is::Joining);
    CHECK(b.until(2500, [&] { return b.here(); }) >= 0);  // the gaps between them grow to 2 s
    b.pass(100);
    CHECK(sounds(b));
}

// So the same one arrives again and again, also while the unit is already on its way
TEST(a_real_unit_comes_although_no_confirmation_does)
{
    Both b;
    b.unpack(b.unit);
    CHECK(b.until(5000, [&] { return b.finds(*b.main, b.unit); }) >= 0);
    b.silent = true;
    CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
    CHECK(b.until(3000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
    b.silent = false;
    b.pass(1000);
    CHECK(b.here() && b.unit.in(b.now));
    CHECK_EQ(b.unit.me->home().place, 1);
    CHECK(sounds(b));
}

TEST(a_real_unit_restarts_on_its_way_into_the_band)
{
    for (const bool knows : {false, true}) {
        Both b;
        b.unpack(b.unit);
        CHECK(b.until(5000, [&] { return b.finds(*b.main, b.unit); }) >= 0);
        CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
        b.until(1000, [&] { return b.unit.me->on(); });
        if (!knows) {  // it was too quick for what it had stored
            b.unit.stored = {};
            b.unit.stored_band = false;
        }
        b.unit.on = false;
        b.pass(2000);
        b.unit.on = true;
        b.unit_starts(b.unit);
        CHECK(b.until(9000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
        b.pass(500);
        CHECK(sounds(b));
    }
}

// Add is stored at once, so it knows the unit that it has just called
TEST(the_main_board_restarts_right_after_add)
{
    for (const int later : {0, 2, 50, 300, 1000}) {
        Both b;
        b.unpack(b.unit);
        CHECK(b.until(5000, [&] { return b.finds(*b.main, b.unit); }) >= 0);
        const uint32_t urgent = b.main->urgent();
        CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
        CHECK(b.main->urgent() != urgent);
        Conductor::Kept kept;
        Conductor::More more;
        b.main->keep(kept, more);
        b.pass(later);
        b.main_starts(79, &kept, more);
        if (!later) {  // the INVITE did not get out. The page says that it has not come
            b.pass(5000);
            CHECK(b.is(*b.main, 1) == Is::Late);
            CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
        }
        CHECK(b.until(9000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
        CHECK_EQ(b.unit.me->home().place, 1);
        b.pass(500);
        CHECK(sounds(b));
    }
}

// The power went off before that, or somebody played. The unit has stored it, and waits
TEST(a_main_board_that_has_forgotten_a_unit_gets_it_back_with_one_press)
{
    Both b;
    b.unpack(b.unit);
    CHECK(b.until(5000, [&] { return b.finds(*b.main, b.unit); }) >= 0);
    Conductor::Kept kept;
    Conductor::More more;
    b.main->keep(kept, more);
    CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
    CHECK(b.until(5000, [&] { return b.here(); }) >= 0);
    b.pass(kStored);
    b.main_starts(79, &kept, more);
    CHECK(b.until(5000, [&] { return b.main->add(b.unit.id, b.now) == Result::Ok; }) >= 0);
    CHECK(b.until(2000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
    b.pass(500);
    CHECK(sounds(b));
}

TEST(two_main_boards_want_the_same_unit)
{
    for (const int later : {0, 1, 5, 2000}) {
        Both b;
        b.next.power_up(88);
        b.unpack(b.unit);
        CHECK(b.until(9000, [&] { return b.finds(*b.main, b.unit) && b.finds(*b.next.me, b.unit); }) >= 0);
        CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
        b.pass(later);
        b.next.me->add(b.unit.id, b.now);
        b.pass(12000);
        const bool ours = b.is(*b.main, 1) == Is::Here, theirs = b.is(*b.next.me, 1) == Is::Here;
        CHECK(ours != theirs);
        CHECK(b.unit.in(b.now));
        CHECK(memcmp(b.unit.me->home().main, ours ? kMain : kNext, 6) == 0);
        Conductor &without = ours ? *b.next.me : *b.main;
        Conductor &with = ours ? *b.main : *b.next.me;
        CHECK(!b.finds(without, b.unit));
        b.pass(20000);
        CHECK(b.is(without, 1) != Is::Here && b.is(without, 1) != Is::Joining);  // it says so in the end
        CHECK(b.is(with, 1) == Is::Here);
        // The one that has it lets it go, and the other one gets it with one press
        CHECK(with.remove(1, b.now) == Result::Ok);
        b.pass(6000);
        CHECK(without.add(b.unit.id, b.now) == Result::Ok);
        CHECK(b.until(5000, [&] { return b.is(without, 1) == Is::Here; }) >= 0);
    }
}

TEST(a_real_unit_is_removed_while_it_plays)
{
    for (const bool bad : {false, true}) {
        Both b;
        if (!add_one(b)) {
            return;
        }
        b.pass(200);
        if (bad) {
            bad_radio(b);
        }
        b.unit.tune_now.phase = band::TUNE_PLAYING;  // it speaks now and then, and not just now
        b.pass(100);
        CHECK(b.holds(60));
        CHECK(b.main->remove(1, b.now) == Result::Ok);
        CHECK(b.until(bad ? 400 : 20, [&] { return b.unit.sounds() == 0; }) >= 0);
        CHECK(b.until(2500, [&] { return !b.unit.me->on(); }) >= 0);
        CHECK(b.unit.life.removed() && !b.unit.stored_band);
        CHECK(b.until(8000, [&] { return b.finds(*b.main, b.unit); }) >= 0);
        CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
        CHECK(b.until(8000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
        CHECK(!b.unit.life.removed());
    }
}

// It is told when it comes back, and does not get in by itself
TEST(a_real_unit_is_removed_while_it_is_off)
{
    for (const bool restart : {false, true}) {
        Both b;
        if (!add_one(b)) {
            return;
        }
        b.pass(kStored);
        b.unit.on = false;
        b.pass(7000);
        CHECK(b.main->remove(1, b.now) == Result::Ok);
        b.pass(3000);
        if (restart) {
            b.main_restarts(79);
        }
        b.unit.on = true;
        b.unit_starts(b.unit);
        CHECK(b.until(4000, [&] { return !b.unit.me->on(); }) >= 0);
        b.pass(5000);
        CHECK(!b.here());
        CHECK(b.finds(*b.main, b.unit));
    }
}

TEST(both_come_together_again_whichever_starts_first)
{
    for (const bool unit_first : {false, true}) {
        for (const int between : {0, 3000, 12000, 25000, 70000}) {  // after 15 s the unit is free for all
            Both b;
            if (!add_one(b)) {
                return;
            }
            b.pass(500);
            Conductor::Kept kept;
            Conductor::More more;
            b.main->keep(kept, more);
            b.main.reset();
            b.unit.on = false;
            b.pass(1000);
            for (const bool unit : {unit_first, !unit_first}) {
                if (unit) {
                    b.unit.on = true;
                    b.unit_starts(b.unit);
                } else {
                    b.main_starts(90, &kept, more);
                }
                b.pass(between);
            }
            CHECK(b.until(9000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
            CHECK_EQ(b.unit.me->home().place, 1);
            b.pass(500);
            CHECK(sounds(b));
        }
    }
}

// Always connect is off: it is in the band for as long as both are on, and a short loss of the
// radio changes nothing
TEST(a_real_unit_that_is_in_only_for_now)
{
    for (const bool unit_restarts : {false, true}) {
        Both b;
        if (!add_one(b)) {
            return;
        }
        CHECK(b.main->always(1, false, b.now) == Result::Ok);
        b.pass(kStored);
        CHECK(b.unit.stored.for_now());
        b.nothing_arrives(20000);
        CHECK(b.until(3000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
        if (unit_restarts) {
            b.unit_starts(b.unit);
        } else {
            b.main_restarts(79);
        }
        b.pass(8000);
        CHECK(!b.here() && !b.unit.in(b.now));
        CHECK(!b.unit.stored_band);
        CHECK(b.finds(*b.main, b.unit));
        b.pass(20000);
        CHECK(!b.here());
        CHECK(b.main->add(b.unit.id, b.now) == Result::Ok);
        CHECK(b.until(5000, [&] { return b.here() && b.unit.in(b.now); }) >= 0);
        CHECK(b.unit.stored.for_now());  // as it was set before
    }
}

// Its own main board is off for longer than it waits. Then that one returns
TEST(another_band_takes_a_real_unit)
{
    Both b;
    if (!add_one(b)) {
        return;
    }
    b.pass(kStored);
    Conductor::Kept kept;
    Conductor::More more;
    b.main->keep(kept, more);
    b.main.reset();
    b.unit_starts(b.unit);
    b.next.power_up(88);
    b.pass(13000);
    CHECK(!b.finds(*b.next.me, b.unit));  // it looks for its own first
    CHECK(b.until(8000, [&] { return b.finds(*b.next.me, b.unit); }) >= 0);
    CHECK(b.next.me->add(b.unit.id, b.now) == Result::Ok);
    CHECK(b.until(5000, [&] { return b.is(*b.next.me, 1) == Is::Here; }) >= 0);
    b.main_starts(91, &kept, more);
    CHECK(b.until(3000, [&] { return b.is(*b.main, 1) == Is::Elsewhere; }) >= 0);
    b.pass(10000);
    CHECK(b.is(*b.main, 1) == Is::Elsewhere);
    CHECK(b.is(*b.next.me, 1) == Is::Here);
    CHECK(b.unit.in(b.now));
}
