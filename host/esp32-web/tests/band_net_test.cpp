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
    bool no_hotspot = false;  // the hotspot alone is gone
    bool holding = false;
    bool takes_us = true;     // it has room
    bool gives_address = true;
    bool other_channel = false;  // HERE is then only heard once joined
    bool busy = false;
    bool searching = true;  // somebody lets it look on other channels
    int64_t speaks_from = 0;  // the radio of this board has started then
    int64_t next_search = 0;

    bool associated = false, address = false, dropped = false, trying = false;
    bool hotspot = false;
    int64_t tried_at = 0, heard = 0;
    int64_t dark = 0, longest_dark = 0;  // nobody could open the page
    int connects = 0;
    int64_t back = 0;  // the next HERE comes a moment after a try has ended

    bool open() const { return main_on && !no_hotspot; }
    bool reachable() const { return hotspot || (associated && address && open()); }

    void step()
    {
        now += kStep;
        if (associated && (!open() || !takes_us)) {
            associated = address = false;
            dropped = true;
        }
        if (trying && now - tried_at >= (open() ? 1 : 2) * kSecond) {
            trying = false;
            if (open() && takes_us) {
                associated = true;
            } else {
                dropped = true;
                back = now + kStep;
            }
        } else if (associated && gives_address && now - tried_at >= 2 * kSecond) {
            address = true;
        }
        // A try that finds nothing is on other channels for most of the time
        if (main_on && main_speaks && (associated || !other_channel) && (!trying || open()) && now >= back &&
            now >= speaks_from) {
            heard = now;
        }
        const bool search = searching && now >= next_search;
        next_search = search ? now + 60 * kSecond : next_search;
        const BandNet::Out out = net.step({now, associated, address, dropped, heard, busy || holding, holding, search});
        dropped = false;
        hotspot = out.hotspot;
        if (out.leave) {
            associated = address = trying = false;
        }
        if (out.connect) {
            CHECK(!trying && !associated);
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

TEST(band_net_joins_again_while_the_main_board_is_heard)
{
    // Only its hotspot is gone, or the connection to it. The keys still come
    for (const int gap : {1, 5, 20, 50, 60}) {
        World w;
        w.net.start(w.now);
        w.run(100 * kSecond);
        CHECK_EQ(w.connects, 1);
        w.no_hotspot = true;
        w.run(gap * kSecond);
        // Each try that finds nothing is deaf for 2 s
        const int tries = w.connects - 1;
        CHECK(tries >= 1 && tries <= (gap <= 5 ? 2 : gap <= 20 ? 6 : 12));
        w.no_hotspot = false;
        if (gap != 60) {
            // A try that found nothing is no reason to give up for a minute. At 50 s it is on
            // its own network, and joins from there
            w.run(10 * kSecond);
            CHECK(w.state() == State::Joined && w.address);
        }
        w.run(75 * kSecond);
        CHECK(w.state() == State::Joined && w.address && !w.hotspot);
        CHECK(w.longest_dark <= BandNet::kHeardAlone + kSecond);  // the main board is heard all the time
    }
}

TEST(band_net_keeps_its_own_network_off_while_the_main_board_is_heard)
{
    World w;
    w.net.start(w.now);
    w.run(100 * kSecond);
    w.no_hotspot = true;
    for (int64_t t = 0; t < 40 * kSecond; t += kStep) {
        w.step();
        CHECK(!w.hotspot);
    }
    w.no_hotspot = false;
    w.run(10 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
    // Not for ever, or nobody could open the page
    w.no_hotspot = true;
    w.run(BandNet::kHeardAlone + kSecond);
    CHECK(w.hotspot);
    w.no_hotspot = false;
    w.run(90 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
}

TEST(band_net_joins_again_soon_after_it_was_in)
{
    World w;
    w.net.start(w.now);
    w.run(100 * kSecond);
    // Long enough for the pauses to grow
    w.no_hotspot = true;
    w.run(30 * kSecond);
    w.no_hotspot = false;
    w.run(100 * kSecond);
    CHECK(w.state() == State::Joined && w.address);
    // After a good connection the pauses start small again
    const int before = w.connects;
    w.no_hotspot = true;
    w.run(5 * kSecond);
    CHECK(w.connects - before >= 2);
}

TEST(band_net_waits_for_keys_that_are_held)
{
    // From the start, with the main board there: a try would make the radio deaf
    World w;
    w.holding = true;
    w.net.start(w.now);
    for (int64_t t = 0; t < 30 * kSecond; t += kStep) {
        w.step();
        CHECK(!w.hotspot);
    }
    CHECK_EQ(w.connects, 0);
    w.holding = false;
    w.run(5 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
    // For ever: the own network comes all the same
    World x;
    x.holding = true;
    x.net.start(x.now);
    x.run(BandNet::kHeardAlone + kSecond);
    CHECK(x.hotspot);
    x.holding = false;
    x.run(10 * kSecond);
    CHECK(x.state() == State::Joined && x.address);
    // At power-up the radio is not heard at first, and the main board has no room for the try
    // made then: that is no refusal by a main board that was heard
    World y;
    y.holding = true;
    y.takes_us = false;
    y.speaks_from = y.now + 3 * kStep;
    y.net.start(y.now);
    for (int64_t t = 0; t < 30 * kSecond; t += kStep) {
        y.step();
        CHECK(!y.hotspot);
    }
    CHECK_EQ(y.connects, 1);
    y.holding = false;
    y.takes_us = true;
    y.run(10 * kSecond);
    CHECK(y.state() == State::Joined && y.address);
}

TEST(band_net_does_not_try_while_a_key_is_held)
{
    World w;
    w.net.start(w.now);
    w.run(100 * kSecond);
    w.holding = w.no_hotspot = true;
    w.run(6 * kSecond);
    CHECK_EQ(w.connects, 1);
    w.holding = w.no_hotspot = false;
    w.run(kSecond);
    CHECK_EQ(w.connects, 2);
    w.run(4 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
    // Held for longer: the own hotspot comes, and the keys go on
    w.holding = w.no_hotspot = true;
    w.run(60 * kSecond);
    CHECK_EQ(w.connects, 2);
    CHECK(w.state() == State::Alone && w.hotspot);
    w.holding = w.no_hotspot = false;
    w.run(5 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
    CHECK(w.longest_dark <= BandNet::kHeardAlone + kSecond);
}

TEST(band_net_follows_to_another_channel)
{
    // The main board is not heard from one moment to the next, and then the connection ends too
    World w;
    w.net.start(w.now);
    w.run(100 * kSecond);
    w.main_speaks = false;
    w.run(3 * kSecond);
    w.main_speaks = w.other_channel = true;
    w.no_hotspot = true;
    w.step();
    w.no_hotspot = false;
    w.run(4 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
    CHECK_EQ(w.connects, 2);
    // A key held here is no reason to wait when the main board is not heard at all
    w.other_channel = w.main_speaks = false;
    w.run(kSecond);
    w.holding = w.no_hotspot = true;
    w.main_speaks = false;
    w.run(6 * kSecond);
    w.main_speaks = w.other_channel = true;
    w.no_hotspot = false;
    w.run(3 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
    w.holding = false;
    // It takes longer to open its hotspot there
    w.main_on = false;
    w.run(8 * kSecond);
    w.main_on = true;
    w.run(5 * kSecond);
    CHECK(w.state() == State::Joined && w.address && !w.hotspot);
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
                w.holding = maybe(10);
                w.no_hotspot = maybe(20);
            }
            w.step();
        }
        longest = std::max(longest, w.longest_dark);
    }
    // kJoin and kSilent after the last connection can follow each other. Or kHeardAlone, and the
    // main board is not heard any more just before its end
    CHECK(longest <= std::max(BandNet::kJoin + BandNet::kSilent, BandNet::kHeardAlone + BandNet::kNear) + kSecond);
}
