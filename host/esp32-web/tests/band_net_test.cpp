/*
 * band_net_test.cpp
 * Description: PC tests for band_net.h: a unit of a band can always be reached on one of two networks
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <algorithm>
#include <random>

#include "band_net.h"
#include "test.h"

namespace {

constexpr int64_t kStep = 200000;  // the housekeeping loop
constexpr int64_t kSecond = 1000000;

// The radio around the unit, and what the Wi-Fi driver does with what BandNet wants
struct World {
    BandNet net;
    int64_t now = 5 * kSecond;
    bool main_on = true;      // the hotspot of the main board
    bool main_speaks = true;  // and its HERE
    bool takes_us = true;     // it has room
    bool gives_address = true;
    bool other_channel = false;  // HERE is then only heard once joined
    bool busy = false;
    bool searching = true;  // somebody lets it look on other channels
    int64_t next_search = 0;

    bool associated = false, address = false, dropped = false, trying = false;
    bool hotspot = false;
    int64_t tried_at = 0, heard = 0;
    int64_t dark = 0, longest_dark = 0;  // nobody could open the page
    int connects = 0;

    bool reachable() const { return hotspot || (associated && address && main_on); }

    void step()
    {
        now += kStep;
        if (associated && (!main_on || !takes_us)) {
            associated = address = false;
            dropped = true;
        }
        if (trying && now - tried_at >= kSecond) {
            trying = false;
            if (main_on && takes_us) {
                associated = true;
            } else {
                dropped = true;
            }
        } else if (associated && gives_address && now - tried_at >= 2 * kSecond) {
            address = true;
        }
        if (main_on && main_speaks && (associated || !other_channel)) {
            heard = now;
        }
        const bool search = searching && now >= next_search;
        next_search = search ? now + 60 * kSecond : next_search;
        const BandNet::Out out = net.step({now, associated, address, dropped, heard, busy, search});
        dropped = false;
        hotspot = out.hotspot;
        if (out.leave) {
            associated = address = trying = false;
        }
        if (out.connect) {
            trying = true;
            tried_at = now;
            connects++;
        }
        dark = reachable() ? 0 : dark + kStep;
        longest_dark = std::max(longest_dark, dark);
    }
    void run(int64_t us)
    {
        for (const int64_t end = now + us; now < end;) {
            step();
        }
    }
    BandNet::State state() const { return net.state(); }
};

using State = BandNet::State;

}  // namespace

TEST(band_net_joins_the_main_board)
{
    World w;
    w.net.start(w.now);
    w.run(10 * kSecond);
    CHECK(w.state() == State::Joined && !w.hotspot);
    CHECK_EQ(w.connects, 1);
    w.run(3600 * kSecond);
    CHECK(w.state() == State::Joined && !w.hotspot);
    CHECK_EQ(w.connects, 1);
    // The main board starts again: everybody is put out and joins once more
    w.main_on = false;
    w.run(4 * kSecond);
    w.main_on = true;
    w.run(5 * kSecond);
    CHECK(w.state() == State::Joined && !w.hotspot && w.address);
}

TEST(band_net_keeps_the_hotspot_of_who_chose)
{
    // Somebody on the own hotspot has chosen a main board, which is not there
    World w;
    w.main_on = false;
    w.net.start(w.now, true);
    for (int i = 0; i < 300; i++) {
        w.step();
        CHECK(w.hotspot);
    }
    w.main_on = true;
    w.run(10 * kSecond);
    CHECK(w.state() == State::Joined && !w.hotspot);
}

TEST(band_net_opens_its_own_hotspot_without_a_main_board)
{
    World w;
    w.main_on = false;
    w.net.start(w.now);
    w.run(16 * kSecond);
    CHECK(w.state() == State::Alone && w.hotspot);
    CHECK(w.longest_dark <= 16 * kSecond);
    w.run(600 * kSecond);
    CHECK(w.hotspot);  // looking for it does not take the hotspot away
    // It comes back
    w.main_on = true;
    w.run(5 * kSecond);
    CHECK(w.state() == State::Joined && !w.hotspot);
    // And goes
    w.run(100 * kSecond);
    w.main_on = false;
    w.run(BandNet::kSilent + kSecond);
    CHECK(w.state() == State::Alone && w.hotspot);
    // On another channel only a look around finds it
    w.main_on = w.other_channel = true;
    w.searching = false;
    w.run(300 * kSecond);
    CHECK(w.state() == State::Alone);
    w.searching = true;
    w.run(70 * kSecond);
    CHECK(w.state() == State::Joined);
}

TEST(band_net_does_not_leave_while_somebody_plays)
{
    World w;
    w.main_on = false;
    w.net.start(w.now);
    w.run(20 * kSecond);
    CHECK(w.state() == State::Alone);
    w.busy = true;
    w.main_on = true;
    const int before = w.connects;
    w.run(600 * kSecond);
    CHECK(w.state() == State::Alone && w.hotspot);
    CHECK_EQ(w.connects, before);
    w.busy = false;
    w.run(4 * kSecond);
    CHECK(w.state() == State::Joined);
}

TEST(band_net_is_reachable_when_the_main_board_does_not_work)
{
    // Its hotspot takes nobody, or gives no address, or nothing comes from its radio
    for (int fault = 0; fault < 3; fault++) {
        World w;
        w.takes_us = fault != 0;
        w.gives_address = fault != 1;
        w.main_speaks = fault != 2;
        w.net.start(w.now);
        w.run(60 * kSecond);
        CHECK(w.longest_dark <= 16 * kSecond);
        CHECK(w.reachable());
        // A phone on the own hotspot has some minutes before that goes away again
        int64_t on = 0, off = 0;
        for (int i = 0; i < 5 * 3600; i++) {
            w.step();
            (w.hotspot ? on : off) += kStep;
        }
        CHECK(on > 3 * off);
        CHECK(w.longest_dark <= 16 * kSecond);
    }
}

TEST(band_net_never_locks_anybody_out)
{
    std::mt19937 random(7);
    const auto maybe = [&](int percent) { return static_cast<int>(random() % 100) < percent; };
    int64_t longest = 0;
    for (int round = 0; round < 200; round++) {
        World w;
        w.main_on = maybe(50);
        w.net.start(w.now);
        for (int i = 0; i < 3000; i++) {
            if (maybe(1)) {
                w.main_on = maybe(60);
                w.main_speaks = maybe(80);
                w.takes_us = maybe(80);
                w.gives_address = maybe(80);
                w.other_channel = maybe(20);
                w.busy = maybe(20);
            }
            w.step();
        }
        longest = std::max(longest, w.longest_dark);
    }
    // kJoin, or kSilent after the last connection, and a step or two. One can follow the other
    CHECK(longest <= BandNet::kJoin + BandNet::kSilent + kSecond);
}
