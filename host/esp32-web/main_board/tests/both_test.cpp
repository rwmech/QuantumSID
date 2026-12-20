/*
 * both_test.cpp
 * Description: the code of the main board against the code of a real unit, main/band_unit.cpp, over
 *              a radio that loses, repeats and delays
 * Status: complete for live playing
 * Required: both.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "both.h"

using namespace both;

TEST(a_real_unit_joins_and_plays)
{
    Both b;
    b.pass(1500);
    b.here();
    CHECK_EQ(b.view.found_count, 1);
    CHECK(strcmp(b.view.found[0].name, "SID unit") == 0);
    b.play(0x90, 60, 100);
    b.pass(50);
    CHECK_EQ(b.unit.sounds(), 0);  // nobody has added it yet
    b.play(0x80, 60, 0);
    if (!b.join()) {
        return;
    }
    CHECK(b.unit.keyboards > 0);
    b.play(0x92, 60, 100);
    b.pass(10);
    CHECK(b.unit.down[2][60]);
    b.play(0x82, 60, 0);
    b.pass(10);
    CHECK_EQ(b.unit.sounds(), 0);
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(100);
    CHECK(b.unit.me->removed());
}

// As if the keyboard were plugged into the unit: every kind of message, on every channel, and the
// name and numbers of the keyboard, by which the unit finds the knobs it has for it
TEST(the_whole_keyboard_goes_through_to_a_real_unit)
{
    Both b(true);
    band::Keyboard k = {true, 0x1234, 0x5678, {}};
    strcpy(k.name, "Example MPK 49");
    b.main->keyboard(k, b.now);
    if (!b.join()) {
        return;
    }
    b.unit.all.clear();
    std::vector<Bytes> want;
    for (const uint8_t channel : {0, 9, 15}) {
        for (const Bytes &m : {Bytes{0x90, 60, 1}, {0x90, 64, 127}, {0xa0, 60, 33}, {0xb0, 1, 99}, {0xb0, 74, 0}, {0xb0, 64, 127},
                               {0xc0, 5, 0}, {0xd0, 77, 0}, {0xe0, 1, 127}, {0x80, 60, 40}, {0xb0, 64, 0}, {0x80, 64, 0}, {0xe0, 0, 64}}) {
            want.push_back({static_cast<uint8_t>(m[0] | channel), m[1], m[2]});
            b.play(want.back()[0], m[1], m[2]);
            b.pass(10);
        }
    }
    CHECK(b.unit.all == want);
    CHECK(b.unit.keyboard_is.plugged && b.unit.keyboard_is.vendor == 0x1234 && b.unit.keyboard_is.product == 0x5678);
    CHECK(strcmp(b.unit.keyboard_is.name, "Example MPK 49") == 0);
    CHECK(!b.other.keyboard_is.plugged);  // it has nothing to look up before it is chosen
    b.main->choose(2, b.now);
    b.pass(20);
    CHECK(strcmp(b.other.keyboard_is.name, "Example MPK 49") == 0);
}

// One that says so in its HELLO, and one that answers with an empty list
TEST(a_real_unit_without_settings)
{
    for (const uint16_t more : {0, band::CAN_SETTINGS | band::CAN_VOLUME}) {
        Both b;
        b.unit.abilities |= more;
        if (!b.join()) {
            return;
        }
        b.pass(3000);
        CHECK(b.here());
        CHECK_EQ(b.view.unit[0].list, 0u);
        CHECK(!b.view.unit[0].fixed[1].known);
        int count;
        uint32_t list;
        CHECK(b.main->settings(1, count, list) == nullptr);
        CHECK(b.main->change(1, 1, 5, b.now) == Result::Refused);
        // It is asked once, and not again and again
        Conductor::Figures before[Conductor::kPlaces], after[Conductor::kPlaces];
        b.main->figures(before, b.now);
        b.pass(5000);
        b.main->figures(after, b.now);
        CHECK(after[0].sent - before[0].sent <= 22);  // the pings
    }
}

TEST(a_real_unit_tells_and_takes_settings)
{
    Both b;
    b.unit.settings = true;
    b.unit.abilities |= band::CAN_SETTINGS | band::CAN_VOLUME;
    if (!b.join()) {
        return;
    }
    bad_radio(b);
    b.here();
    CHECK_EQ(b.view.unit[0].fixed[1].value, 180);
    for (int i = 0; i < 200; i++) {
        b.main->change(1, 16, i * 10, b.now);
        b.pass(15);
    }
    b.unit.value[0] = 77;  // somebody turns it at the unit
    b.pass(2000);
    CHECK_EQ(b.unit.value[2], 1990);
    b.here();
    CHECK_EQ(b.view.unit[0].fixed[1].value, 77);
}

TEST(a_real_unit_starts_and_stops_its_tune)
{
    Both b;
    if (!b.join()) {
        return;
    }
    bad_radio(b);
    for (int i = 0; i < 20; i++) {
        CHECK(b.main->tune(1, Conductor::TuneAction::Toggle, b.now) == Result::Ok);
        b.pass(1500);
        b.here();
        CHECK_EQ(b.unit.tune_now.phase, i % 2 ? band::TUNE_PAUSED : band::TUNE_PLAYING);
        CHECK_EQ(b.view.unit[0].tune.phase, b.unit.tune_now.phase);
    }
    b.main->tune(1, Conductor::TuneAction::Stop, b.now);
    b.pass(1500);
    CHECK_EQ(b.unit.tune_now.phase, band::TUNE_NONE);
}

TEST(a_real_unit_never_hangs_over_a_bad_radio)
{
    Both b;
    bad_radio(b);
    if (!b.join()) {
        return;
    }
    for (int round = 0; round < 30; round++) {
        bool down[128] = {};
        for (int i = 0; i < 300; i++) {
            const uint8_t note = static_cast<uint8_t>(40 + b.random.below(30));
            down[note] = !down[note];
            b.play(down[note] ? 0x90 : 0x80, note, down[note] ? 100 : 0);
            b.pass(static_cast<int>(b.random.below(25)));
        }
        b.pass(400);
        for (int n = 0; n < 128; n++) {
            CHECK(down[n] || !b.unit.down[0][n]);  // a lost start stays lost, that is meant. A lost end does not
            if (down[n]) {
                b.play(0x80, static_cast<uint8_t>(n), 0);
            }
        }
        b.pass(700);
        CHECK_EQ(b.unit.sounds(), 0);
    }
    CHECK(b.here());
}

// The three ways in which a key ends at last, each where the others do not help: what got lost
// is sent again, the list of keys ends what nobody sends any more, and after 300 ms without a
// word everything is let go
TEST(a_real_unit_gets_what_was_lost_a_second_time)
{
    Both b;
    if (!b.join()) {
        return;
    }
    b.play(0x90, 60, 100);
    b.play(0xb0, 64, 127);
    b.pass(60);
    CHECK_EQ(b.unit.sounds(), 1);
    CHECK_EQ(b.unit.controller[0][64], 127);
    b.nothing_arrives(12, [&] {
        b.play(0x80, 60, 0);
        b.play(0xb0, 64, 0);
        b.play(0xb0, 74, 99);
    });
    b.pass(60);  // no list comes with all keys up, and it is too early for the 300 ms
    CHECK_EQ(b.unit.sounds(), 0);
    CHECK_EQ(b.unit.controller[0][64], 0);
    CHECK_EQ(b.unit.controller[0][74], 99);
    CHECK_EQ(b.unit.rests, 0);
}

TEST(the_list_of_keys_ends_what_had_no_room)
{
    Both b;
    if (!b.join()) {
        return;
    }
    for (const uint8_t status : {0x90, 0x91}) {
        b.play(status, 60, 100);
        b.play(status, 62, 100);
        b.pass(30);
    }
    b.play(0xb1, 64, 127);
    b.pass(30);
    CHECK_EQ(b.unit.sounds(), 4);
    CHECK_EQ(b.unit.controller[1][64], 127);
    b.nothing_arrives(40, [&] {
        for (int i = 0; i < 80; i++) {  // more than waits for the radio
            b.play(0xb0, static_cast<uint8_t>(20 + i % 2), static_cast<uint8_t>(i));
        }
        b.play(0x80, 60, 0);
        b.play(0x81, 60, 0);
        b.play(0xb1, 64, 0);
    });
    b.pass(150);
    CHECK_EQ(b.unit.rests, 0);
    CHECK_EQ(b.unit.sounds(), 2);  // on both channels, and the other one goes on
    CHECK(b.unit.down[0][62] && b.unit.down[1][62]);
    CHECK_EQ(b.unit.controller[1][64], 0);
}

TEST(a_real_unit_lets_go_300_ms_after_the_last_word)
{
    for (const bool pedal : {false, true}) {
        Both b;
        if (!b.join()) {
            return;
        }
        b.play(pedal ? 0xb0 : 0x90, pedal ? 64 : 60, 100);
        b.pass(500);
        const auto held = [&] { return pedal ? b.unit.controller[0][64] == 100 : b.unit.sounds() == 1; };
        CHECK(held());  // for as long as the list comes
        b.nothing_arrives(220);
        CHECK(held());
        b.nothing_arrives(150);
        CHECK(!held());
        CHECK_EQ(b.unit.rests, 1);
    }
}

TEST(another_unit_is_chosen_with_keys_and_pedal_down)
{
    Both b(true);
    if (!b.join()) {
        return;
    }
    const int gones = b.unit.gones;
    b.play(0x90, 60, 100);
    b.play(0x91, 60, 100);
    b.play(0xb0, 64, 127);
    b.pass(60);
    CHECK_EQ(b.unit.sounds(), 2);
    b.nothing_arrives(12, [&] { CHECK(b.main->choose(2, b.now) == Result::Ok); });
    b.play(0x90, 64, 100);
    b.pass(80);
    CHECK_EQ(b.unit.sounds(), 0);
    CHECK_EQ(b.unit.controller[0][64], 0);
    CHECK_EQ(b.unit.gones, gones + 1);
    CHECK_EQ(b.unit.rests, 0);
    CHECK_EQ(b.other.sounds(), 1);
    b.play(0x80, 60, 0);  // of the keys that were down before, nothing goes to the new one
    b.play(0x81, 60, 0);
    b.pass(400);
    CHECK(b.other.down[0][64]);
    CHECK_EQ(b.other.sounds(), 1);
    b.play(0x80, 64, 0);
    b.pass(60);
    CHECK_EQ(b.other.sounds(), 0);

    // Back and forth over a bad radio, with two channels and the pedal
    bad_radio(b);
    for (int round = 0; round < 60; round++) {
        Unit &now = round % 2 ? b.unit : b.other, &before = round % 2 ? b.other : b.unit;
        for (int i = 0; i < 12; i++) {
            const uint8_t channel = static_cast<uint8_t>(b.random.below(2));
            b.play(static_cast<uint8_t>(0x90 | channel), static_cast<uint8_t>(50 + b.random.below(12)), 100);
            b.pass(static_cast<int>(b.random.below(20)));
        }
        b.play(0xb1, 64, 127);
        b.pass(400);
        CHECK_EQ(before.sounds(), 0);
        CHECK_EQ(before.controller[1][64], 0);
        for (int i = 0; i < 10 && now.controller[1][64] != 127; i++) {
            b.pass(100);  // after many losses in a row the next try comes 320 ms later
        }
        CHECK_EQ(now.controller[1][64], 127);
        if (round % 3) {  // some let go of everything first
            for (int n = 50; n < 62; n++) {
                b.play(0x80, static_cast<uint8_t>(n), 0);
                b.play(0x81, static_cast<uint8_t>(n), 0);
            }
            b.play(0xb1, 64, 0);
            b.pass(400);
            CHECK_EQ(now.sounds(), 0);
            CHECK_EQ(now.controller[1][64], 0);
        }
        CHECK(b.main->choose(round % 2 ? 2 : 1, b.now) == Result::Ok);
    }
}

TEST(the_main_board_restarts_while_a_real_unit_holds_a_key)
{
    for (const bool bad : {false, true}) {
        Both b;
        if (!b.join()) {
            return;
        }
        if (bad) {
            bad_radio(b);
        }
        CHECK(b.holds(60));
        Conductor::Kept kept;
        Conductor::More more;
        b.main->keep(kept, more);
        b.main_starts(78, &kept);
        b.pass(600);
        CHECK_EQ(b.unit.sounds(), 0);  // that key is let go on no keyboard any more
        b.pass(bad ? 6000 : 400);
        CHECK(b.here());
        CHECK(b.unit.me->state(b.now) == BandUnit::State::In);
        CHECK_EQ(b.unit.me->home().place, 1);
        CHECK(b.holds(62));
        b.play(0x80, 62, 0);
        b.pass(500);
        CHECK_EQ(b.unit.sounds(), 0);
    }
}

TEST(a_real_unit_restarts_and_plays_on)
{
    for (const bool bad : {false, true}) {
        Both b;
        if (!b.join()) {
            return;
        }
        if (bad) {
            bad_radio(b);
        }
        for (int i = 0; i < 20; i++) {  // its numbers start anywhere, also close to the old ones
            CHECK(b.holds(60));
            b.unit_starts(b.unit);
            b.pass(bad ? 6000 : 1200);
            CHECK(b.here());
            CHECK(b.unit.me->state(b.now) == BandUnit::State::In);
            b.play(0x80, 60, 0);
            b.pass(500);
            CHECK_EQ(b.unit.sounds(), 0);
            CHECK(b.holds(64));
            b.play(0x80, 64, 0);
            b.pass(500);
            CHECK_EQ(b.unit.sounds(), 0);
        }
    }
}

// Longer than the main board waits for it, and shorter than it waits for the main board
TEST(a_real_unit_out_of_reach_for_a_moment_comes_back)
{
    Both b;
    if (!b.join()) {
        return;
    }
    b.unit.on = false;
    b.pass(7000);
    CHECK(!b.here());
    b.unit.on = true;
    b.unit.tune_now.phase = band::TUNE_PLAYING;  // so it has something to say
    b.pass(1500);
    CHECK(b.here());
    b.play(0x90, 60, 100);
    b.pass(20);
    CHECK_EQ(b.unit.sounds(), 1);
}

// What is lost comes back by itself ------------------------------------------------------------

// Out of reach, or off and on again, for so many seconds and over a bad radio. The place, the
// settings, the keyboard and the keys that are held are to be as before
TEST(a_real_unit_that_drops_out_gets_everything_back)
{
    for (const int seconds : {0, 1, 5, 20, 60}) {
        for (const bool off : {false, true}) {
            for (const int lost : {0, 15}) {
                Both b(true);
                b.unit.settings = true;
                b.unit.abilities |= band::CAN_SETTINGS;
                band::Keyboard k = {};
                k.plugged = true;
                k.vendor = 7;
                b.main->keyboard(k, b.now);
                if (!b.join()) {
                    return;
                }
                CHECK(b.main->choose(1, b.now) == Result::Ok);
                b.pass(100);
                b.play(0xb0, 64, 127);
                b.play(0xe0, 0, 96);
                b.play(0x93, 64, 90);
                CHECK(b.holds(60) || b.unit.sounds() == 2);
                b.nothing_arrives(seconds * 1000, [&] {
                    b.play(0x83, 64, 0);  // while it is away
                    b.play(0x92, 67, 80);
                });
                if (off) {
                    b.unit.quiet();
                    b.unit.keyboard_is = {};
                    b.unit_starts(b.unit);
                }
                b.lost = lost;
                b.pass(6000);
                CHECK(b.here());
                CHECK_EQ(b.view.chosen, 1);
                CHECK(b.unit.me->state(b.now) == BandUnit::State::In);
                CHECK_EQ(b.view.unit[0].fixed[1].value, 180);
                CHECK_EQ(b.unit.keyboard_is.vendor, 7);
                CHECK(b.unit.down[0][60]);
                CHECK(b.unit.down[2][67] || (seconds == 0 && !off));  // a start that gets lost is not made up for at once
                CHECK(!b.unit.down[3][64]);
                CHECK_EQ(b.unit.controller[0][64], 127);
                CHECK_EQ(b.other.sounds(), 0);
                b.lost = 0;
                b.play(0x80, 60, 0);
                b.play(0x82, 67, 0);
                b.play(0xb0, 64, 0);
                b.pass(400);
                CHECK_EQ(b.unit.sounds(), 0);
                CHECK_EQ(b.unit.controller[0][64], 0);
            }
        }
    }
}

// The messages to it all get lost, its own do not. The other one is played as if nothing were wrong
TEST(a_real_unit_that_hears_nothing_is_not_spoken_to_all_the_time)
{
    Both b(true);
    if (!b.join()) {
        return;
    }
    CHECK(b.main->choose(1, b.now) == Result::Ok);
    b.pass(100);
    b.other.deaf = true;
    Conductor::Figures before[Conductor::kPlaces], after[Conductor::kPlaces];
    b.main->figures(before, b.now);
    for (int i = 0; i < 50; i++) {
        b.play(0x90, 60, 100);
        b.pass(50);
        CHECK(b.unit.down[0][60]);
        b.main->tune(2, Conductor::TuneAction::Toggle, b.now);
        b.play(0x80, 60, 0);
        b.pass(50);
        CHECK(!b.unit.down[0][60]);
    }
    b.main->figures(after, b.now);
    CHECK(after[1].sent - before[1].sent <= 24);  // in 5 s
    b.other.deaf = false;
    b.pass(6000);
    b.here();
    CHECK(b.view.unit[1].here);
}
