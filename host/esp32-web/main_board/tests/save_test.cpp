/*
 * save_test.cpp
 * Description: when the band is written to the flash
 * Status: complete
 * Required: fake_band.h, save_when.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "fake_band.h"
#include "save_when.h"

namespace {

constexpr int64_t kLook = 100000;  // as in main.cpp

struct Writer {
    SaveWhen when;
    int64_t now = 1000000;
    uint32_t changes = 7, urgent = 3;
    bool playing = false;

    Writer() { when.start(changes, urgent); }
    bool look() { return when.due(now += kLook, changes, urgent, playing); }
    // Looks until it is written, -1 if it is not
    int looks(int most = 100)
    {
        for (int i = 1; i <= most; i++) {
            if (look()) {
                return i;
            }
        }
        return -1;
    }
};

}  // namespace

TEST(who_is_in_the_band_is_written_at_once)
{
    Writer w;
    CHECK_EQ(w.looks(), -1);  // nothing has changed
    w.changes++;
    w.urgent++;
    CHECK_EQ(w.looks(), 1);
    CHECK_EQ(w.looks(), -1);  // and only once
}

TEST(everything_else_is_written_when_it_has_rested)
{
    Writer w;
    for (int i = 0; i < 100; i++) {  // a fader that moves
        w.changes++;
        CHECK(!w.look());
    }
    CHECK_EQ(w.looks(), 21);
    CHECK_EQ(w.looks(), -1);
}

// Writing stops both cores, which is heard
TEST(nothing_is_written_at_once_while_somebody_plays)
{
    Writer w;
    w.playing = true;
    w.changes++;
    w.urgent++;
    CHECK_EQ(w.looks(), 22);  // as before
    w.changes++;
    w.urgent++;
    for (int i = 0; i < 5; i++) {
        CHECK(!w.look());
    }
    w.playing = false;
    CHECK(w.looks() <= 16);
}

// A page that does nothing else must not wear out the flash
TEST(a_flood_of_presses_is_not_written_each_time)
{
    Writer w;
    int writes = 0;
    for (int i = 0; i < 600; i++) {  // a minute
        w.changes++;
        w.urgent++;
        writes += w.look();
    }
    CHECK(writes >= 25 && writes <= 31);
}

TEST(add_remove_and_always_are_urgent)
{
    fake::Band b(2);
    b.gather();
    const uint8_t id[6] = {};
    const auto urgent = [&](auto act) {
        const uint32_t before = b.main->urgent(), changes = b.main->changes();
        act();
        const bool yes = b.main->urgent() != before;
        CHECK(!yes || b.main->changes() != changes);  // or it would not be written at all
        return yes;
    };
    CHECK(urgent([&] { b.main->always(1, false, b.now); }));
    CHECK(!urgent([&] { b.main->always(1, false, b.now); }));  // as it was
    CHECK(urgent([&] { b.main->always(1, true, b.now); }));
    CHECK(!urgent([&] { b.main->rename(1, "Bass"); }));
    CHECK(!urgent([&] { b.main->clock_kept(); }));
    CHECK(!urgent([&] { b.main->add(id, b.now); }));  // nobody
    uint8_t second[6];
    memcpy(second, b.view().unit[1].id, sizeof second);
    CHECK(urgent([&] { b.main->remove(2, b.now); }));
    CHECK(!urgent([&] { b.main->remove(2, b.now); }));  // it has gone
    // It asks to be let in again, or says that it is free
    b.units[1]->start_again();
    b.units[1]->home = 0;
    b.pass(4000);
    CHECK_EQ(b.view().found_count, 1);
    CHECK(urgent([&] { CHECK(b.main->add(second, b.now) == Conductor::Result::Ok); }));
    b.pass(4000);
    CHECK(!urgent([&] { b.main->add(second, b.now); }));  // it is here already
    b.units[1]->on = false;
    b.pass(8000);
    CHECK(!b.view().unit[1].here);
    CHECK(urgent([&] { b.main->add(second, b.now); }));  // one that is away is called
}
