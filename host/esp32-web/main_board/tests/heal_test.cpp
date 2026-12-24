/*
 * heal_test.cpp
 * Description: what is lost over the radio comes back by itself: instruments, keys and the radio
 * Status: complete
 * Required: fake_band.h, outgoing.h, radio_watch.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#include <algorithm>

#include "fake_band.h"
#include "outgoing.h"
#include "radio_watch.h"

namespace {

int starts(const fake::Unit &u, uint8_t note)
{
    return static_cast<int>(std::count_if(u.heard.begin(), u.heard.end(),
                                          [&](const fake::Bytes &m) { return (m[0] & 0xf0) == 0x90 && m[1] == note && m[2]; }));
}

Conductor::Figures figures(const fake::Band &b, int place)
{
    Conductor::Figures f[Conductor::kPlaces];
    const int n = b.main->figures(f, b.now);
    for (int i = 0; i < n; i++) {
        if (f[i].place == place) {
            return f[i];
        }
    }
    CHECK(false);
    return {};
}

}  // namespace

TEST(an_instrument_that_drops_out_gets_everything_back)
{
    for (const int seconds : {1, 5, 20, 60}) {
        for (const bool off : {false, true}) {  // out of reach, or switched off and on
            fake::Band b(2);
            b.gather();
            fake::Unit &u = *b.units[1];
            const int place = u.place;
            b.main->choose(place, b.now);
            band::Keyboard k = {};
            k.plugged = true;
            k.vendor = 7;
            b.main->keyboard(k, b.now);
            b.play(0x90, 60, 100);
            b.play(0x92, 64, 90);
            b.play(0xb0, 64, 127);
            b.play(0xe0, 0, 96);
            b.play(0xb0, 1, 33);
            b.pass(500);
            CHECK_EQ(u.sounds(), 2);
            CHECK_EQ(figures(b, place).drops, 0u);

            (off ? u.on : u.near) = false;
            b.pass(seconds * 500);
            b.play(0x82, 64, 0);   // let go while it is away
            b.play(0x90, 67, 80);  // and pressed
            b.pass(seconds * 500);
            if (off) {
                u.start_again();
                u.keyboard = {};
            }
            u.heard.clear();
            u.on = u.near = true;
            b.pass(3500);

            CHECK_EQ(u.place, place);
            CHECK_EQ(b.view().chosen, place);
            CHECK_EQ(b.view().unit[place - 1].is, Conductor::Is::Here);
            CHECK(b.view().unit[place - 1].list != 0);
            CHECK_EQ(u.keyboard.vendor, 7);
            CHECK(u.sounding[0][60]);
            CHECK(u.sounding[0][67]);
            CHECK_EQ(u.sounds(), 2);
            CHECK_EQ(starts(u, 60), 1);
            CHECK_EQ(starts(u, 67), 1);
            CHECK_EQ(starts(u, 64), 0);
            const auto came = [&](fake::Bytes m) { return std::find(u.heard.begin(), u.heard.end(), m) != u.heard.end(); };
            CHECK(came({0xb0, 64, 127}));
            CHECK(came({0xe0, 0, 96}));
            CHECK(came({0xb0, 1, 33}));
            CHECK_EQ(b.units[0]->sounds(), 0);
            CHECK_EQ(figures(b, place).drops, 1u);
            if (seconds < 5) {
                CHECK(figures(b, place).longest_ms >= static_cast<uint32_t>(seconds) * 1000 - 300);
                CHECK(figures(b, place).longest_ms <= static_cast<uint32_t>(seconds) * 1000 + 3500);
            } else {  // as long as being switched off is not the longest drop
                CHECK_EQ(figures(b, place).longest_ms, 0u);
            }
            CHECK_EQ(figures(b, b.units[0]->place).drops, 0u);

            b.play(0x80, 60, 0);
            b.play(0x80, 67, 0);
            b.play(0xb0, 64, 0);
            b.pass(300);
            CHECK_EQ(u.sounds(), 0);
        }
    }
}

TEST(a_restart_that_nobody_saw_gets_the_keys_back)
{
    for (const int lost_welcomes : {0, 1, 3}) {
        fake::Band b(1);
        b.gather();
        fake::Unit &u = *b.units[0];
        b.play(0x90, 60, 100);
        b.pass(200);
        u.start_again();
        u.heard.clear();
        b.lose_type = band::MSG_WELCOME;
        b.lose_next = lost_welcomes;
        b.pass(1000);
        CHECK(u.place != 0);
        CHECK(u.sounding[0][60]);
        CHECK_EQ(starts(u, 60), 1);
        CHECK_EQ(u.early, 0);
    }
}

TEST(what_is_given_back_is_not_lost_again)
{
    for (int i = 1; i < 6; i++) {
        fake::Band b(1);
        b.gather();
        fake::Unit &u = *b.units[0];
        b.play(0x90, 60, 100);
        b.pass(200);
        u.start_again();
        b.lose_type = band::MSG_MIDI;
        b.lose_next = i;
        b.pass(800);
        CHECK(u.sounding[0][60]);
    }
}

TEST(saying_hello_again_does_not_strike_the_keys_again)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    b.play(0x90, 60, 100);
    b.pass(200);
    u.asks_again = true;  // a tune was uploaded, or it has another name
    b.twice = 100;
    b.pass(1000);
    CHECK(u.sounding[0][60]);
    CHECK_EQ(starts(u, 60), 1);
}

TEST(a_bad_radio_does_not_strike_the_keys_again)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    b.play(0x90, 60, 100);
    b.pass(100);
    if (!u.sounding[0][60]) {
        return;
    }
    b.lost = 15;
    b.unsure = 10;
    b.pass(20000);
    CHECK(u.sounding[0][60]);
    CHECK_EQ(starts(u, 60), 1);
}

TEST(a_short_gap_costs_no_held_key)
{
    for (int gap = 50; gap <= 900; gap += 50) {
        fake::Band b(1);
        b.gather();
        fake::Unit &u = *b.units[0];
        b.play(0x90, 60, 100);
        b.pass(200);
        u.near = false;
        b.pass(gap);
        u.near = true;
        b.pass(800);
        CHECK(u.sounding[0][60]);
        CHECK(starts(u, 60) <= 2);
        CHECK_EQ(b.view().unit[0].is, Conductor::Is::Here);
    }
}

TEST(all_notes_off_is_not_taken_back_after_a_drop)
{
    for (const uint8_t cc : {120, 123}) {  // all sound off, all notes off
        for (const bool off : {false, true}) {
            fake::Band b(1);
            b.gather();
            fake::Unit &u = *b.units[0];
            b.play(0x90, 60, 100);
            b.play(0x90, 62, 100);
            b.play(0x92, 64, 90);  // another channel
            b.pass(200);
            CHECK_EQ(u.sounds(), 3);
            b.play(0xb0, cc, 0);
            b.pass(200);
            CHECK_EQ(u.sounds(), 1);
            (off ? u.on : u.near) = false;
            b.pass(2000);
            if (off) {
                u.start_again();
            }
            u.heard.clear();
            u.on = u.near = true;
            b.pass(3500);
            CHECK_EQ(b.view().unit[0].is, Conductor::Is::Here);
            CHECK(!u.sounding[0][60]);
            CHECK(!u.sounding[0][62]);
            CHECK(u.sounding[2][64]);
            CHECK_EQ(starts(u, 60), 0);
            CHECK_EQ(starts(u, 62), 0);
        }
    }
}

// The start of a note goes out once, also when it is pressed just before the instrument is back
TEST(a_key_pressed_as_a_drop_ends_is_struck_once)
{
    for (const int drop : {400, 1000, 2500}) {
        for (int before = 0; before <= 120; before += 10) {
            for (const bool held : {false, true}) {
                for (int lose = 0; lose <= 4; lose++) {  // 3 and 4: one arrives, then some are lost
                    fake::Band b(1);
                    b.gather();
                    fake::Unit &u = *b.units[0];
                    if (held) {
                        b.play(0x90, 60, 100);  // so that it has missed some when it is back
                    }
                    b.pass(1000);
                    u.near = false;
                    b.pass(drop - before);
                    b.play(0x90, 67, 80);
                    b.pass(before);
                    u.near = true;
                    b.lose_type = band::MSG_MIDI;
                    b.lose_next = lose <= 2 ? lose : lose - 2;
                    b.lose_skip = lose <= 2 ? 0 : 1;
                    b.pass(1500);
                    CHECK(u.sounding[0][67]);
                    CHECK_EQ(u.again, 0);  // started again only where it was cut, as by a restart
                    CHECK_EQ(u.sounding[0][60], held);
                    b.play(0x80, 67, 0);
                    b.play(0x80, 60, 0);
                    b.pass(300);
                    CHECK_EQ(u.sounds(), 0);
                }
            }
        }
    }
}

// Nothing went missing: a key after a long rest goes out once, also when the message with it
// arrives and is said to be lost, or a message after it is lost
TEST(a_key_after_a_rest_is_struck_once)
{
    for (int lose = 0; lose <= 3; lose++) {
        for (int wait = 0; wait <= 100; wait += 20) {
            fake::Band b(1);
            b.gather();
            fake::Unit &u = *b.units[0];
            b.pass(2000);  // nothing played, so nothing for it to miss
            b.lose_type = band::MSG_MIDI;
            b.doubt_next = !lose;
            b.play(0x90, 67, 80);
            b.pass(wait);
            b.lose_next = lose;
            b.pass(1500);
            CHECK(u.sounding[0][67]);
            CHECK_EQ(starts(u, 67), 1);
            CHECK_EQ(u.again, 0);
        }
    }
}

// Accepted in the review of 18f39dc, and held here so that it cannot get worse unseen: after a real
// drop, the message with a key pressed in its last 60 ms arrives but is said to be lost, and the
// next one is confirmed. The key is given again, struck twice a few ms apart, and ends with one end
TEST(a_key_at_the_end_of_a_drop_whose_message_is_doubted_is_struck_twice_at_most)
{
    int twice = 0, runs = 0;
    for (const int drop : {400, 1000, 2500}) {
        for (int at = -60; at <= 4; at += 2) {  // the key, in ms from the end of the drop
            for (const bool held : {false, true}) {
                fake::Band b(1);
                b.gather();
                fake::Unit &u = *b.units[0];
                if (held) {
                    b.play(0x90, 60, 100);
                }
                b.pass(1000);
                u.near = false;
                b.pass(drop + std::min(at, 0));
                if (at >= 0) {
                    u.near = true;
                    b.pass(at);
                }
                b.lose_type = band::MSG_MIDI;
                b.doubt_next = 1;
                b.play(0x90, 67, 80);
                if (at < 0) {
                    b.pass(-at);
                    u.near = true;
                }
                b.pass(1500);
                CHECK(u.sounding[0][67]);
                CHECK(u.again <= 1);
                CHECK(starts(u, 67) <= 2);
                CHECK_EQ(u.sounding[0][60], held);
                twice += u.again;
                runs++;
                b.play(0x80, 67, 0);
                b.play(0x80, 60, 0);
                b.pass(300);
                CHECK_EQ(u.sounds(), 0);
            }
        }
    }
    printf("struck twice in %d of %d\n", twice, runs);
    CHECK(twice <= 5);  // as on 2026-12-20
}

TEST(the_hands_are_empty_on_another_instrument)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &one = *b.units[0], &two = *b.units[1];
    b.main->choose(one.place, b.now);
    b.play(0x90, 60, 100);
    b.pass(100);
    two.near = false;
    b.pass(6000);
    b.main->choose(two.place, b.now);
    b.pass(100);
    two.near = true;
    b.pass(2000);
    CHECK_EQ(two.sounds(), 0);  // pressed for the other one
    one.near = false;
    b.main->choose(one.place, b.now);
    b.play(0x90, 72, 100);
    b.pass(6000);
    b.main->let_go(b.now);  // unplugged
    one.near = true;
    b.pass(2000);
    CHECK_EQ(one.sounds(), 0);
    one.near = false;
    b.play(0x90, 74, 100);
    b.pass(6000);
    b.main->panic(b.now);
    one.near = true;
    b.pass(2000);
    CHECK_EQ(one.sounds(), 0);
}

TEST(nothing_hangs_with_instruments_that_come_and_go)
{
    fake::Band b(2);
    b.gather();
    b.lost = 5;
    b.unsure = 3;
    bool down[128] = {};
    for (int i = 0; i < 1500; i++) {
        fake::Unit &u = *b.units[b.random.below(2)];
        if (b.random.below(20) == 0) {
            u.near = !u.near;
        }
        if (b.random.below(80) == 0) {
            b.main->choose(b.units[b.random.below(2)]->place, b.now);
        }
        const uint8_t note = static_cast<uint8_t>(40 + b.random.below(12));
        down[note] = !down[note];
        b.play(down[note] ? 0x90 : 0x80, note, 100);
        b.pass(static_cast<int>(b.random.below(400)));
    }
    b.lost = b.unsure = 0;
    b.units[0]->near = b.units[1]->near = true;
    b.pass(8000);
    for (int n = 0; n < 128; n++) {  // what is still held sounds, if it was pressed for this one
        for (const auto &u : b.units) {
            CHECK(!u->sounding[0][n] || down[n]);
        }
        if (down[n]) {
            b.play(0x80, static_cast<uint8_t>(n), 0);
        }
    }
    b.pass(500);
    CHECK_EQ(b.units[0]->sounds() + b.units[1]->sounds(), 0);
}

TEST(one_that_says_goodbye_has_not_dropped_out)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->hears = false;
    b.units[0]->say(band::MSG_BYE, band::Bye{band::BYE_REMOVED});
    b.pass(20);
    b.units[0]->near = false;
    b.pass(5000);
    CHECK(!b.view().unit[0].here);
    CHECK_EQ(figures(b, 1).drops, 0u);
}

TEST(a_drop_that_lasts_is_counted_too)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->near = false;
    b.pass(3000);
    CHECK_EQ(figures(b, 1).drops, 1u);
    CHECK(figures(b, 1).longest_ms > 2900);
    b.units[0]->near = true;
    b.pass(1000);
    b.units[0]->near = false;
    b.pass(30000);  // switched off, as far as anybody can tell
    CHECK_EQ(figures(b, 1).drops, 2u);
    CHECK(figures(b, 1).longest_ms > 2900);
    CHECK(figures(b, 1).longest_ms < 4000);
}

// It waits for longer than a value of ours counts more than what the instrument tells
TEST(a_value_set_while_nothing_arrives_is_not_taken_back)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    u.hears = false;
    b.pass(1000);
    CHECK(b.main->change(1, 1, 50, b.now) == Conductor::Result::Ok);
    u.change(1, 180);
    b.pass(1000);
    CHECK_EQ(b.view().unit[0].fixed[1].value, 50);
    u.hears = true;
    b.pass(1500);
    CHECK_EQ(u.value(1), 50);
    CHECK_EQ(b.view().unit[0].fixed[1].value, 50);
}

// The new channel is said before the hotspot goes there

TEST(everybody_hears_of_the_new_channel_first)
{
    fake::Band b(8);
    b.gather();
    CHECK_EQ(b.units[0]->channel, 6);
    CHECK(b.main->move_to(6, b.now));
    CHECK(b.main->move_to(0, b.now));  // it is not known
    b.lost = 50;
    const int64_t begin = b.now;
    while (!b.main->move_to(11, b.now)) {
        b.pass(10);
        b.main->channel(6);  // where it still is
        if (!CHECK(b.now - begin < 1000000)) {
            return;
        }
    }
    CHECK(b.now - begin >= 200000);
    for (const auto &u : b.units) {
        CHECK_EQ(u->channel, 11);
    }
    b.lost = 0;
    b.main->channel(11);
    b.pass(1000);
    CHECK_EQ(b.units[0]->channel, 11);
    b.main->channel(1);  // the home network takes it along
    b.pass(500);
    CHECK_EQ(b.units[0]->channel, 1);
}

TEST(a_move_that_comes_to_nothing_is_taken_back)
{
    fake::Band b(1);
    b.gather();
    while (!b.main->move_to(11, b.now)) {
        b.pass(10);
    }
    for (int i = 0; i < 24; i++) {
        b.main->channel(6);
        b.pass(250);
    }
    CHECK_EQ(b.units[0]->channel, 6);
    fake::Band empty(0);
    CHECK(empty.main->move_to(11, empty.now));  // nobody to tell
}

// One message in the air at a time, as band_radio does it -------------------------------------

namespace {

class OnAir {
public:
    int64_t now = 1000000;
    int good_us = 900, bad_us = 12000;  // until it is said how it went. Assumed for the second one
    int slow_next = 0;                  // the next one takes that long instead
    bool mute_next = false;             // the word on the next one never comes, which band_radio never does
    bool mute_all = false;              // nor on any
    std::vector<std::unique_ptr<fake::Unit>> units;
    std::vector<int> waited;  // of each key
    int off_books = 0;        // moments in which the Conductor waits for another number of words than are owed
    int to[8] = {};           // messages to each unit

    explicit OnAir(int count) : main(out, *rows)
    {
        main.begin(1, 2, fake::kMain, "QuantumBand", "QuantumBand-1A2B", 6);
        for (int i = 0; i < count; i++) {
            units.push_back(std::make_unique<fake::Unit>());
            const uint8_t id[6] = {0xa0, 0xb0, 0xc0, 0, 0, static_cast<uint8_t>(i + 1)};
            memcpy(units[static_cast<size_t>(i)]->id, id, sizeof id);
            units[static_cast<size_t>(i)]->settings = {{16, band::SETTING_VALUE, 0, 2047, 900, "Cutoff"}};
        }
        pass(1500);
        for (auto &u : units) {
            main.add(u->id, now);
        }
        pass(1500);
        for (auto &u : units) {
            CHECK(u->place != 0);
        }
        std::fill(std::begin(to), std::end(to), 0);
        books_ = true;  // all are in, so every message to them is waited for
    }
    int waiting_to(const uint8_t id[6]) const { return out.waiting_to(id); }
    uint16_t in_air() const { return Conductor::number_of(item_.frame, item_.len); }  // the number of the last one
    void key(uint8_t status, uint8_t note)
    {
        const uint8_t msg[3] = {status, note, 100};
        out.key_at = now;
        main.key(msg, sizeof msg, now);
        out.key_at = 0;
    }
    // As stage.cpp does it: heal_radio() stops the radio with a message in the air, then it
    // cannot be started for that long, and run() tries once a second
    void radio_stops(int ms)
    {
        flying_ = false;  // it is never told how that one went
        radio_gone(out, main, now);
        CHECK_EQ(main.flying(), 0);
        down_until_ = now + ms * 1000LL;
        try_at_ = now;
    }
    void pass(int ms)
    {
        for (const int64_t end = now + ms * 1000LL; now < end; now += 100) {
            if (down_until_) {
                if (now >= down_until_) {
                    down_until_ = 0;
                    radio_gone(out, main, now);  // it starts, and what waited would be late
                    CHECK_EQ(main.flying(), 0);
                } else {
                    if (now >= try_at_) {
                        try_at_ = now + 1000000;
                        radio_gone(out, main, now);  // it does not start
                        CHECK_EQ(main.flying(), 0);
                    }
                    if (now % 10000 == 0) {
                        for (auto &u : units) {
                            u->tick(now);
                        }
                    }
                    for (auto &u : units) {
                        u->out.clear();  // nothing is heard
                    }
                    continue;
                }
            }
            if (flying_ && now >= lands_) {
                flying_ = false;
                for (size_t i = 0; i < units.size(); i++) {
                    fake::Unit &u = *units[i];
                    if (item_.to_all || memcmp(item_.to, u.id, 6) == 0) {
                        if (u.hears) {
                            u.frame(item_.frame, item_.len, item_.to_all, now);
                        }
                        if (!item_.to_all && !muted_) {
                            main.sent(u.id, Conductor::number_of(item_.frame, item_.len), u.hears, now);
                        }
                    }
                }
            }
            if (!flying_ && out.take(item_)) {
                flying_ = true;
                bool hears = true;
                for (size_t i = 0; i < units.size(); i++) {
                    if (!item_.to_all && memcmp(item_.to, units[i]->id, 6) == 0) {
                        to[i]++;
                        hears = units[i]->hears;
                    }
                }
                lands_ = now + (slow_next ? slow_next : hears ? good_us : bad_us);
                slow_next = 0;
                muted_ = (mute_next || mute_all) && !item_.to_all;
                mute_next = mute_next && !muted_;
                if (item_.key_at) {
                    waited.push_back(static_cast<int>(now - item_.key_at));
                }
            }
            if (now % 10000 == 0) {
                main.tick(now);
                for (auto &u : units) {
                    u->tick(now);
                }
            }
            for (auto &u : units) {
                for (fake::Bytes &b : u->out) {
                    main.received(u->id, b.data(), b.size(), now);
                }
                u->out.clear();
            }
            for (auto &u : units) {
                const bool in_air = flying_ && !item_.to_all && memcmp(item_.to, u->id, 6) == 0;
                off_books += books_ && main.flying(u->id) != out.waiting_to(u->id) + in_air;
            }
        }
    }

private:
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    Outgoing out;
    Outgoing::Item item_;
    bool flying_ = false, muted_ = false;
    int64_t lands_ = 0, down_until_ = 0, try_at_ = 0;
    bool books_ = false;

public:
    Conductor main;
};

}  // namespace

// It is heard, and nothing that is sent to it arrives
TEST(one_bad_instrument_does_not_slow_down_the_others)
{
    OnAir a(3);
    CHECK_EQ(static_cast<int>(a.main.choose(1, a.now)), static_cast<int>(Conductor::Result::Ok));
    a.pass(100);
    int worst[2];
    for (const bool bad : {false, true}) {
        a.units[2]->hears = !bad;
        if (bad) {  // all that there is to send to it
            a.main.change(3, 16, 5, a.now);
            a.main.tune(3, Conductor::TuneAction::Toggle, a.now);
            a.main.always(3, false, a.now);
            a.pass(50);
        }
        a.waited.clear();
        a.to[2] = 0;
        for (int i = 0; i < 400; i++) {
            a.main.change(3, 16, i, a.now);  // a knob that is fixed to it
            a.key(i % 2 ? 0x80 : 0x90, 60);
            a.pass(13);
        }
        CHECK(!a.waited.empty());
        worst[bad] = a.waited.empty() ? 0 : *std::max_element(a.waited.begin(), a.waited.end());
        const int slow = static_cast<int>(std::count_if(a.waited.begin(), a.waited.end(), [](int us) { return us > 2000; }));
        printf("%s: %d keys, worst wait %d us, %d over 2 ms, %d messages to it in 5.2 s\n", bad ? "bad one" : "all good",
               static_cast<int>(a.waited.size()), worst[bad], slow, a.to[2]);
        if (bad) {
            CHECK(a.to[2] <= 24);
            CHECK(slow <= 24);
        }
    }
    CHECK(worst[0] <= 2000);
    CHECK(worst[1] <= a.bad_us + 1000);
    CHECK_EQ(a.off_books, 0);
}

// What a board on the bench has shown: one message of 12,752 took 56 ms to be confirmed
TEST(a_key_waits_for_the_one_message_in_the_air)
{
    OnAir a(2);
    a.main.choose(1, a.now);
    a.pass(1000);
    a.waited.clear();
    a.slow_next = 56000;
    a.main.change(2, 16, 5, a.now);  // the one in the air is for another instrument
    a.pass(1);
    for (int i = 0; i < 5; i++) {
        a.key(0x90, static_cast<uint8_t>(60 + i));
        a.pass(5);
    }
    a.pass(100);
    CHECK_EQ(static_cast<int>(a.waited.size()), 1);  // they go out together
    const int waited = a.waited.empty() ? -1 : a.waited[0];
    CHECK(waited >= 54000 && waited <= 56000);
    CHECK_EQ(a.units[0]->sounds(), 5);
    printf("a key behind a confirmation of 56 ms waits %d us\n", waited);
    CHECK_EQ(a.off_books, 0);
}

// The review of 18f39dc: while the radio could not start, the keys were taken out of the middle
// of what waited, and the oldest flight of that unit was then said to be lost. A setting that
// waited before them took that outcome, and the keys took the one of the setting later on.
TEST(what_waits_while_the_radio_cannot_start_ends_right)
{
    for (const int down : {200, 1500, 3500}) {
        for (const bool flying : {false, true}) {
            for (int n = 0; n < 20; n++) {
                const bool setting = n % 2;
                OnAir a(1);
                fake::Unit &u = *a.units[0];
                a.main.choose(1, a.now);
                a.pass(500);
                a.key(0x90, 60);
                a.key(0x90, 62);
                a.pass(50);
                a.now += n / 2 * 1100;  // against the ticks every 10 ms, where it matters
                CHECK_EQ(u.sounds(), 2);
                if (flying) {
                    a.slow_next = 30000;
                    a.main.change(1, 16, 5, a.now);
                    a.pass(1);
                }
                a.radio_stops(down);
                if (setting) {
                    a.main.change(1, 16, 700, a.now);  // a knob fixed to it, before the keys
                }
                a.key(0x80, 60);
                a.key(0x90, 64);
                a.pass(down + 2000);
                CHECK(!u.sounding[0][60]);
                CHECK(u.sounding[0][62]);
                // After a stop shorter than the 300 ms in which a unit lets go, its start is late
                // and left out. After a longer one it is given back like 62, as after any drop
                CHECK_EQ(u.sounding[0][64], down > 300);
                CHECK(u.again <= 1);
                if (setting) {
                    CHECK_EQ(u.value(16), 700);
                }
                a.key(0x80, 62);
                a.key(0x80, 64);
                a.pass(500);
                CHECK_EQ(u.sounds(), 0);
                static Conductor::View v;
                a.main.view(v, a.now);
                CHECK_EQ(static_cast<int>(v.unit[0].is), static_cast<int>(Conductor::Is::Here));
                CHECK_EQ(a.off_books, 0);
            }
        }
    }
}

// The review of b4c2997: when the radio takes longer than 250 ms to say how a message went, the
// Conductor counts all messages to that unit as lost, also those that still wait in Outgoing.
// They went out later all the same, and how each went was taken for a newer message.
TEST(a_late_word_from_the_radio_is_not_taken_for_another_message)
{
    for (const int slow : {300, 600}) {
        for (int n = 0; n < 10; n++) {
            OnAir a(1);
            fake::Unit &u = *a.units[0];
            a.main.choose(1, a.now);
            a.pass(500);
            a.key(0x90, 60);
            a.pass(20);
            a.now += n * 1100;  // against the ticks every 10 ms
            Conductor::Figures f[Conductor::kPlaces];
            a.main.figures(f, a.now);
            const uint32_t lost = f[0].lost;
            a.slow_next = slow * 1000;
            a.main.change(1, 16, 5, a.now);
            a.pass(1);
            a.main.change(1, 16, 600, a.now);  // these wait behind it
            a.key(0x90, 62);
            a.key(0x80, 60);
            a.pass(slow + 1500);
            CHECK(!u.sounding[0][60]);
            CHECK(u.sounding[0][62]);
            CHECK_EQ(u.value(16), 600);
            a.main.change(1, 16, 700, a.now);
            a.key(0x80, 62);
            a.pass(300);
            CHECK_EQ(u.sounds(), 0);
            CHECK_EQ(u.value(16), 700);
            CHECK(u.again <= 1);
            CHECK_EQ(a.off_books, 0);
            a.main.figures(f, a.now);
            CHECK(f[0].lost - lost <= static_cast<uint32_t>(slow / 100));  // 3 and 6 as built
        }
    }
}

// The review of 255e9bc: a word that never comes was taken as late. The next real word went to
// it, so that message timed out too and was taken as late, and so on while somebody played: one
// message in 250 ms to that instrument, and every one counted as lost
TEST(a_word_that_never_comes_costs_one_message)
{
    for (int n = 0; n < 10; n++) {
        OnAir a(1);
        fake::Unit &u = *a.units[0];
        a.main.choose(1, a.now);
        a.pass(500);
        a.now += n * 1100;  // against the ticks every 10 ms
        a.mute_next = true;
        a.key(0x90, 60);
        a.pass(20);
        Conductor::Figures f[Conductor::kPlaces];
        a.main.figures(f, a.now);
        const uint32_t lost = f[0].lost;
        for (int i = 0; i < 30; i++) {  // a key every 100 ms for 3 s
            a.key(0x90, static_cast<uint8_t>(62 + i % 2));
            a.pass(50);
            a.key(0x80, static_cast<uint8_t>(62 + i % 2));
            a.pass(50);
        }
        a.main.figures(f, a.now);
        CHECK(f[0].lost <= lost + 2);
        const size_t keys = a.waited.size();
        CHECK(keys >= 60);
        int worst = 0;
        for (size_t k = keys - 40; k < keys; k++) {  // the last 2 s
            worst = std::max(worst, a.waited[k]);
        }
        CHECK(worst < 5000);
        a.off_books = 0;  // the Conductor cannot know about a word that does not come, until then
        a.key(0x80, 60);
        a.pass(300);
        CHECK_EQ(u.sounds(), 0);
        CHECK_EQ(a.off_books, 0);
    }
}

// For a while no word comes at all, while somebody plays and turns a knob. Nothing grows without
// end, and once the words come again everything is as it should be within a moment
TEST(words_that_never_come_for_a_while)
{
    for (int n = 0; n < 10; n++) {
        OnAir a(1);
        fake::Unit &u = *a.units[0];
        a.main.choose(1, a.now);
        a.pass(500);
        a.now += n * 1100;
        a.mute_all = true;
        int most = 0;
        for (int i = 0; i < 20; i++) {
            a.key(0x90, static_cast<uint8_t>(60 + i % 2));
            a.main.change(1, 16, 100 + i, a.now);
            a.pass(50);
            a.key(0x80, static_cast<uint8_t>(60 + i % 2));
            a.pass(50);
            most = std::max(most, a.main.flying(u.id));
        }
        CHECK(most <= 8);
        a.mute_all = false;
        a.pass(300);
        a.waited.clear();
        a.off_books = 0;
        Conductor::Figures f[Conductor::kPlaces];
        a.main.figures(f, a.now);
        const uint32_t lost = f[0].lost;
        a.main.change(1, 16, 700, a.now);
        for (int i = 0; i < 10; i++) {
            a.key(0x90, 64);
            a.pass(30);
            a.key(0x80, 64);
            a.pass(30);
        }
        a.pass(300);
        a.main.figures(f, a.now);
        CHECK_EQ(f[0].lost, lost);
        CHECK_EQ(u.value(16), 700);
        CHECK_EQ(u.sounds(), 0);
        CHECK_EQ(static_cast<int>(a.waited.size()), 20);
        CHECK(!a.waited.empty() && *std::max_element(a.waited.begin(), a.waited.end()) < 5000);
        CHECK_EQ(a.off_books, 0);
    }
}

// A message given up while in the air, and then the radio stops: nothing is owed any more
TEST(a_radio_that_stops_after_a_late_word_owes_nothing)
{
    OnAir a(1);
    fake::Unit &u = *a.units[0];
    a.main.choose(1, a.now);
    a.pass(500);
    a.slow_next = 400000;
    a.main.change(1, 16, 5, a.now);
    a.pass(300);  // given up, and its word is still to come
    CHECK(a.main.flying(u.id) > a.waiting_to(u.id));
    a.radio_stops(500);
    a.pass(1500);
    CHECK_EQ(u.value(16), 5);
    CHECK_EQ(a.off_books, 0);
}

// The review of d9b4362: a unit that is sent to all the time, and the word on each message takes
// 100 ms. Words keep coming, so nothing is given up after the 250 ms of kFlightUs
TEST(a_busy_instrument_with_slow_words_loses_nothing)
{
    OnAir a(1);
    fake::Unit &u = *a.units[0];
    a.main.choose(1, a.now);
    a.pass(500);
    Conductor::Figures f[Conductor::kPlaces];
    a.main.figures(f, a.now);
    const uint32_t lost = f[0].lost;
    a.good_us = 100000;
    for (int i = 0; i < 40; i++) {  // a knob and a key every 25 ms for 1 s
        a.main.change(1, 16, 100 + i, a.now);
        a.key(i % 2 ? 0x80 : 0x90, 60);
        a.pass(25);
    }
    a.good_us = 900;
    a.pass(1500);
    a.main.figures(f, a.now);
    CHECK_EQ(f[0].lost, lost);
    CHECK_EQ(u.value(16), 139);
    CHECK_EQ(u.sounds(), 0);
    CHECK_EQ(a.off_books, 0);
}

// The review of d9b4362: a word with a number that is not on the books, as from a radio that has
// mixed something up, changes nothing. The real one still counts
TEST(a_stray_word_changes_nothing)
{
    for (const bool arrived : {false, true}) {
        OnAir a(1);
        fake::Unit &u = *a.units[0];
        a.main.choose(1, a.now);
        a.pass(500);
        a.slow_next = 30000;
        a.main.change(1, 16, 5, a.now);
        a.pass(1);
        a.main.change(1, 16, 600, a.now);  // waits behind it
        a.key(0x90, 60);
        Conductor::Figures f[Conductor::kPlaces];
        a.main.figures(f, a.now);
        const uint32_t lost = f[0].lost;
        const int flying = a.main.flying(u.id);
        CHECK(flying >= 2);
        for (const int off : {0x4000, 0x8000, 0xc000}) {
            a.main.sent(u.id, static_cast<uint16_t>(a.in_air() + off), arrived, a.now);
        }
        a.main.figures(f, a.now);
        CHECK_EQ(f[0].lost, lost);
        CHECK_EQ(a.main.flying(u.id), flying);
        a.pass(100);
        CHECK_EQ(u.value(16), 600);
        CHECK(u.sounding[0][60]);
        a.main.figures(f, a.now);
        CHECK_EQ(f[0].lost, lost);
        CHECK_EQ(a.off_books, 0);
    }
}

// The review of 255e9bc: the BYE to one that was removed was thrown away with what waited for
// it, and went out only when it spoke again
TEST(one_that_is_removed_hears_it_at_once)
{
    OnAir a(1);
    fake::Unit &u = *a.units[0];
    a.main.choose(1, a.now);
    a.pass(500);
    a.slow_next = 30000;
    a.main.change(1, 16, 5, a.now);
    a.pass(1);
    a.main.change(1, 16, 600, a.now);  // waits behind it
    CHECK_EQ(a.waiting_to(u.id), 1);
    CHECK(a.main.remove(1, a.now) == Conductor::Result::Ok);
    CHECK_EQ(a.waiting_to(u.id), 1);  // the BYE, and only that
    a.pass(40);
    CHECK_EQ(u.last_bye, band::BYE_REMOVED);
    CHECK_EQ(u.place, 0);
}

// The review of 255e9bc: what waits for one that goes away is not sent after it is gone
TEST(what_waits_for_one_that_goes_away_is_dropped)
{
    OnAir a(1);
    fake::Unit &u = *a.units[0];
    a.main.choose(1, a.now);
    a.pass(500);
    u.solo = true;  // it is switched off, and says nothing more
    u.hears = false;
    int most = 0;
    Conductor::View v;
    const auto here = [&] {
        a.main.view(v, a.now);
        return v.unit[0].is == Conductor::Is::Here;
    };
    for (int i = 0; i < 80 && here(); i++) {
        a.slow_next = 200000;  // and the radio takes its time to say so
        a.main.change(1, 16, 100 + i, a.now);
        a.pass(100);
        most = std::max(most, a.waiting_to(u.id));
    }
    CHECK(most >= 1);
    CHECK(!here());
    CHECK_EQ(a.waiting_to(u.id), 0);
}

// ESP-NOW itself ------------------------------------------------------------------------------

TEST(a_radio_that_does_not_send_is_started_again)
{
    RadioWatch w;
    int64_t now = 0;
    uint32_t tried = 0, told = 0, trouble = 0, full = 0;
    const auto run = [&](int seconds, int a, int b, int c, int d = 0) {
        int n = 0;
        for (int i = 0; i < seconds * 10; i++) {
            now += 100000;
            if (i % 10 == 9) {
                tried += static_cast<uint32_t>(a);
                told += static_cast<uint32_t>(b);
                trouble += static_cast<uint32_t>(c);
                full += static_cast<uint32_t>(d);
            }
            n += w.sick(now, tried, told, trouble, full);
        }
        return n;
    };
    CHECK_EQ(run(60, 12, 8, 0), 0);   // a band at rest
    CHECK_EQ(run(60, 4, 0, 0), 0);    // nobody in it, so only messages to all
    CHECK_EQ(run(60, 4, 0, 1), 0);    // one that did not go out
    CHECK_EQ(run(60, 40, 30, 5), 0);  // some do
    CHECK_EQ(run(60, 12, 2, 9), 0);
    CHECK_EQ(run(60, 12, 0, 2), 0);   // to all, and few did not go out
    CHECK_EQ(run(2, 4, 0, 4), 0);
    CHECK_EQ(run(60, 8, 4, 0), 0);
    CHECK_EQ(run(4, 4, 0, 4), 1);     // after 3 s
    CHECK_EQ(run(8, 4, 0, 4), 0);     // and not again so soon
    CHECK_EQ(run(50, 4, 0, 4), 5);
    CHECK_EQ(run(60, 8, 4, 0), 0);
    // It has no memory for them, which may pass
    CHECK_EQ(run(9, 8, 0, 8, 8), 0);
    CHECK_EQ(run(1, 8, 4, 0), 0);
    CHECK_EQ(run(9, 8, 0, 8, 7), 0);
    CHECK_EQ(run(2, 8, 0, 8, 8), 1);  // or does not
    CHECK_EQ(run(60, 8, 4, 0), 0);
    CHECK_EQ(run(4, 8, 0, 8, 2), 1);  // most of it has another reason
    CHECK_EQ(run(60, 8, 4, 0), 0);
}
