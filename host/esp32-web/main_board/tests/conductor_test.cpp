/*
 * conductor_test.cpp
 * Description: PC tests of the main board's side of the band, with made-up units and a bad radio
 * Status: complete
 * Required: fake_band.h, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "fake_band.h"

using Result = Conductor::Result;

namespace {

knobs::Knob knob(uint8_t number, const fake::Unit &unit, uint16_t setting, uint8_t flags = 0)
{
    knobs::Knob k = {};
    k.source = knobs::Source::Controller;
    k.number = number;
    k.target = knobs::Target::Setting;
    memcpy(k.unit, unit.id, sizeof k.unit);
    k.setting = setting;
    k.flags = flags;
    k.high = knobs::kFull;
    return k;
}

}  // namespace

TEST(a_new_unit_waits_until_somebody_adds_it)
{
    fake::Band b(1);
    b.pass(1500);
    CHECK_EQ(b.view().found_count, 1);
    CHECK_EQ(b.units[0]->place, 0);
    CHECK(strcmp(b.view().found[0].name, "Unit 1") == 0);
    CHECK_EQ(b.main->chosen(), 0);
    const uint32_t changes = b.main->changes();
    CHECK(b.main->add(b.units[0]->id, b.now) == Result::Ok);
    b.pass(100);
    CHECK_EQ(b.units[0]->place, 1);
    CHECK_EQ(b.view().found_count, 0);
    CHECK(b.view().unit[0].here);
    CHECK_EQ(b.main->chosen(), 1);
    CHECK(b.main->changes() != changes);
    CHECK(b.main->add(b.units[0]->id, b.now) == Result::NoUnit);
}

TEST(one_that_is_quiet_is_no_longer_found)
{
    fake::Band b(1);
    b.pass(1500);
    CHECK_EQ(b.view().found_count, 1);
    b.units[0]->on = false;
    b.pass(6000);
    CHECK_EQ(b.view().found_count, 0);
}

TEST(a_band_has_eight_places)
{
    fake::Band b(9);
    for (int i = 0; i < 9; i++) {  // more than are shown at once
        b.pass(1200);
        const Conductor::View &v = b.view();
        CHECK(v.found_count <= Conductor::kMostFound);
        if (!CHECK(v.found_count > 0)) {
            return;
        }
        CHECK(b.main->add(v.found[0].id, b.now) == (i < 8 ? Result::Ok : Result::Full));
    }
    b.pass(500);
    CHECK(b.view().full);
    int all = 0;
    for (auto &u : b.units) {
        all |= 1 << u->place;
    }
    CHECK_EQ(all, 0x1ff);
}

TEST(units_are_known_again_after_a_restart)
{
    fake::Band b(3);
    b.gather();
    b.main->choose(3, b.now);
    const int third = b.units[2]->place;
    Conductor::Kept kept;
    b.main->keep(kept);
    b.start(78);
    b.main->restore(kept);
    CHECK_EQ(b.main->chosen(), 3);
    CHECK(b.view().unit[2].place == 3 && !b.view().unit[2].here);
    b.pass(1500);
    CHECK(b.view().unit[0].here && b.view().unit[1].here && b.view().unit[2].here);
    CHECK_EQ(b.units[2]->place, third);
    kept.magic++;
    b.start(79);
    b.main->restore(kept);
    CHECK_EQ(b.view().unit[0].place, 0);
}

TEST(a_unit_that_restarts_is_back_at_once)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->start_again();
    b.units[0]->settings[0].value = 33;
    b.units[0]->keyboards = 0;
    b.pass(400);
    CHECK_EQ(b.units[0]->place, 1);
    CHECK_EQ(b.view().unit[0].fixed[1].value, 33);
    CHECK(b.units[0]->keyboards > 0);
}

TEST(away_and_back)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->on = false;
    b.pass(4000);
    CHECK(b.view().unit[0].here);
    b.pass(1500);
    CHECK(!b.view().unit[0].here);
    b.play(0x90, 60, 100);  // goes nowhere, and must not come out later
    b.units[0]->keyboards = 0;
    b.units[0]->on = true;  // and still believes that it is in the band
    b.pass(5000);
    CHECK(b.view().unit[0].here);
    CHECK(b.units[0]->keyboards > 0);
    CHECK_EQ(b.units[0]->sounds(), 0);
}

TEST(one_that_says_bye_is_away_at_once)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->say(band::MSG_BYE, band::Bye{band::BYE_LEAVING});
    b.pass(1);
    b.units[0]->on = false;
    b.pass(400);
    CHECK(!b.view().unit[0].here);
    CHECK_EQ(b.view().unit[0].place, 1);
    b.units[0]->on = true;
    b.units[0]->asks_again = true;
    b.pass(1100);
    CHECK(b.view().unit[0].here);
}

TEST(one_that_counts_as_away_is_told_when_it_speaks)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->minds = false;
    b.units[0]->on = false;
    b.pass(7000);
    CHECK(!b.view().unit[0].here);
    b.units[0]->on = true;
    b.pass(3000);
    CHECK(!b.view().unit[0].here);
    b.units[0]->change(16, 5);
    b.pass(1200);
    CHECK_EQ(b.units[0]->last_bye, band::BYE_UNKNOWN);
    CHECK(b.view().unit[0].here);
    CHECK_EQ(b.units[0]->place, 1);
}

TEST(a_forged_goodbye_does_not_last)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->minds = false;
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    const size_t n = band::encode(band::Bye{band::BYE_LEAVING}, content);
    const size_t size = band::encode_frame(band::MSG_BYE, 0x1234567, 30000, content, n, frame);
    b.main->received(b.units[0]->id, frame, size, b.now);
    CHECK(!b.view().unit[0].here);
    b.units[0]->change(16, 5);
    b.pass(1200);
    CHECK(b.view().unit[0].here);
    b.play(0x90, 60, 100);
    b.pass(10);
    CHECK_EQ(b.units[0]->sounds(), 1);
}

namespace {

struct Counting : Conductor::Radio {
    int one = 0;
    bool send(const uint8_t *, const uint8_t *, size_t) override { return ++one; }
    void send_all(const uint8_t *, size_t) override {}
};

}  // namespace

TEST(strangers_get_few_answers)
{
    Counting radio;
    auto rows = std::make_unique<Conductor::Rows>();
    auto c = std::make_unique<Conductor>(radio, *rows);
    c->begin(5, 7, "a", "b", 6);
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    for (int second = 1; second <= 10; second++) {
        radio.one = 0;
        for (int i = 0; i < 1000; i++) {  // each from another address
            band::Hello h = {};
            h.id[4] = static_cast<uint8_t>(i >> 8);
            h.id[5] = static_cast<uint8_t>(i);
            const bool asks = i & 1;
            const size_t n = asks ? band::encode(h, content) : band::encode(band::TuneState(), content);
            const size_t size = band::encode_frame(asks ? band::MSG_HELLO : band::MSG_TUNE_STATE, 5, 9, content, n, frame);
            c->received(h.id, frame, size, second * 1000000LL + i * 1000);
        }
        CHECK(radio.one >= 4 && radio.one <= (second == 1 ? 10 : 6));
    }
}

TEST(strangers_do_not_hide_a_real_unit)
{
    fake::Band b(1);
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    band::Hello h = {};
    for (int i = 0; i <= Conductor::kMostFound; i++) {  // as many as fit, they are there first, and one speaks again
        h.id[4] = static_cast<uint8_t>(1 + i % Conductor::kMostFound);
        const size_t n = band::encode(h, content);
        const size_t size = band::encode_frame(band::MSG_HELLO, 0, 9, content, n, frame);
        b.main->received(h.id, frame, size, b.now + i);
    }
    b.pass(1200);
    CHECK(b.main->add(b.units[0]->id, b.now) == Result::Ok);
    CHECK(b.main->add(h.id, b.now) == Result::Ok);
}

TEST(playing_means_that_something_sounds)
{
    fake::Band b(1);
    b.gather();
    b.pass(1000);
    CHECK(!b.main->playing(b.now));
    b.play(0x90, 60, 100);
    CHECK(b.main->playing(b.now));
    b.play(0x80, 60, 0);
    b.pass(3000);
    CHECK(b.main->playing(b.now));
    b.pass(3500);
    CHECK(!b.main->playing(b.now));
    b.units[0]->tune.phase = band::TUNE_PLAYING;
    b.pass(1100);
    CHECK(b.main->playing(b.now));
    b.units[0]->on = false;
    b.pass(6000);
    CHECK(!b.main->playing(b.now));
}

TEST(a_stranger_with_our_number_is_told_so)
{
    fake::Band b(1);
    b.gather();
    b.start(78);  // the same number, but it has forgotten its units
    b.units[0]->run = 78;
    b.units[0]->say(band::MSG_TUNE_STATE, band::TuneState());
    b.pass(10);
    CHECK_EQ(b.units[0]->last_bye, band::BYE_UNKNOWN);
}

TEST(forgetting_a_unit_tells_it)
{
    fake::Band b(2);
    b.gather();
    CHECK(b.main->forget(1, b.now) == Result::Ok);
    b.pass(50);
    CHECK_EQ(b.units[0]->last_bye, band::BYE_REMOVED);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK_EQ(b.main->chosen(), 0);
    CHECK(b.main->forget(1, b.now) == Result::NoUnit);
    CHECK(b.main->choose(1, b.now) == Result::NoUnit);
    CHECK(b.main->choose(0, b.now) == Result::NoUnit);
    CHECK(b.main->choose(99, b.now) == Result::NoUnit);
}

TEST(a_band_next_door_is_left_alone)
{
    fake::Band b(1);
    b.gather();
    const uint32_t bad = b.main->bad_frames();
    b.units[0]->band ^= 1;
    b.units[0]->say(band::MSG_BYE, band::Bye{band::BYE_LEAVING});
    b.units[0]->asks_again = true;  // and it says HELLO to that one
    b.pass(1200);
    CHECK_EQ(b.units[0]->last_bye, 0xff);
    CHECK(b.view().unit[0].here);
    CHECK_EQ(b.main->bad_frames(), bad);
}

// Keys --------------------------------------------------------------------------------

TEST(a_key_goes_out_at_once)
{
    fake::Band b(1);
    b.gather();
    b.main->take_notes();
    const uint32_t before = b.sent;
    b.play(0x90, 60, 100);
    CHECK(b.sent > before);  // not with the next tick
    CHECK_EQ(b.main->take_notes(), 1);
    b.pass(2);
    CHECK_EQ(b.units[0]->sounds(), 1);
    b.play(0x80, 60, 0);
    b.pass(3);
    CHECK_EQ(b.units[0]->sounds(), 0);
    b.pass(600);
    CHECK_EQ(b.main->take_notes(), 0);  // one light for one note
}

TEST(choosing_another_lets_go_of_everything)
{
    fake::Band b(2);
    b.gather();
    b.main->choose(1, b.now);
    b.pass(20);
    b.play(0x90, 60, 100);
    b.play(0x90, 64, 100);
    b.play(0xb0, 64, 127);
    b.pass(20);
    CHECK_EQ(b.units[0]->sounds(), 2);
    CHECK(b.main->keys_held());
    b.units[0]->gones = 0;
    b.units[1]->heard.clear();
    b.units[1]->keyboards = 0;
    b.main->choose(2, b.now);
    b.pass(5);
    CHECK_EQ(b.units[0]->sounds(), 0);
    CHECK_EQ(b.units[0]->gones, 1);
    CHECK_EQ(b.units[1]->keyboards, 1);
    b.play(0x80, 60, 0);  // was pressed for the other one
    b.play(0x90, 67, 100);
    b.pass(20);
    CHECK_EQ(b.units[1]->heard.size(), 1);
    CHECK_EQ(b.units[1]->sounds(), 1);
    CHECK_EQ(b.units[0]->sounds(), 0);
}

TEST(keys_go_nowhere_without_a_unit)
{
    fake::Band b(1);
    b.play(0x90, 60, 100);
    b.play(0xf8, 0, 0);
    b.main->key(nullptr, 0, b.now);
    b.main->let_go(b.now);
    b.main->step(1, b.now);
    b.main->panic(b.now);
    CHECK_EQ(b.main->chosen(), 0);
    CHECK_EQ(b.main->take_notes(), 0);
}

TEST(next_skips_those_who_are_away)
{
    fake::Band b(3);
    b.gather();
    b.units[1]->on = false;
    b.pass(6000);
    b.main->choose(1, b.now);
    b.main->step(1, b.now);
    CHECK_EQ(b.main->chosen(), 3);
    b.main->step(1, b.now);
    CHECK_EQ(b.main->chosen(), 1);
    b.main->step(-1, b.now);
    CHECK_EQ(b.main->chosen(), 3);
    b.main->step(-1, b.now);
    CHECK_EQ(b.main->chosen(), 1);
}

TEST(a_key_that_became_a_knob_still_ends)
{
    fake::Band b(2);
    b.gather();
    b.main->choose(1, b.now);
    b.play(0x90, 60, 100);
    b.pass(10);
    knobs::Knob k = {};
    k.source = knobs::Source::Key;
    k.number = 60;
    k.target = knobs::Target::Tap;
    CHECK(b.main->knobs().add(k, true) == knobs::Added::Ok);
    b.play(0x80, 60, 0);
    b.pass(10);
    CHECK_EQ(b.units[0]->sounds(), 0);
}

TEST(an_unplugged_keyboard_holds_nothing)
{
    fake::Band b(1);
    b.gather();
    b.play(0x90, 60, 100);
    b.pass(10);
    b.main->let_go(b.now);
    b.main->keyboard(band::Keyboard(), b.now);
    b.pass(10);
    CHECK_EQ(b.units[0]->sounds(), 0);
    CHECK(!b.units[0]->keyboard.plugged);
}

TEST(everything_off_reaches_everybody)
{
    fake::Band b(2);
    b.gather();
    b.units[1]->sounding[3][50] = true;  // played by its own keyboard
    b.units[1]->tune.phase = band::TUNE_PLAYING;
    b.play(0x90, 60, 100);
    b.pass(1100);
    b.units[1]->sounding[3][50] = true;
    b.units[1]->heard.clear();
    b.main->panic(b.now);
    b.pass(20);
    CHECK_EQ(b.units[0]->sounds() + b.units[1]->sounds(), 0);
    CHECK_EQ(b.units[1]->heard.size(), 16);  // a sound off on each channel, for what it plays itself
    CHECK_EQ(b.units[1]->tune.phase, band::TUNE_NONE);
}

// Settings ------------------------------------------------------------------------------

TEST(the_list_of_settings_comes_in_pages)
{
    fake::Band b(1);
    for (int i = 0; i < 100; i++) {
        b.units[0]->settings.push_back(
            {static_cast<uint16_t>(100 + i), band::SETTING_VALUE, -5, 100 + i, 7, "Row " + std::to_string(i)});
    }
    b.lost = 25;
    b.twice = 10;
    b.pass(3000);
    b.main->add(b.units[0]->id, b.now);
    b.pass(12000);
    int count = 0;
    uint32_t list = 0;
    const Conductor::Row *r = b.main->settings(1, count, list);
    CHECK(list != 0);
    if (!CHECK_EQ(count, 106) || !CHECK(r != nullptr)) {
        return;
    }
    for (int i = 0; i < 100; i++) {
        CHECK_EQ(r[6 + i].number, 100 + i);
    }
    CHECK_EQ(r[105].low, -5);
    CHECK_EQ(r[105].steps, 204);
    CHECK_EQ(r[105].value, 7);
    CHECK(strcmp(r[105].name, "Row 99") == 0);
    const auto &u = b.view().unit[0];
    CHECK(u.fixed[1].known && u.fixed[2].known && u.fixed[3].known && !u.fixed[4].known);
    CHECK(b.main->settings(2, count, list) == nullptr);
    CHECK(b.main->settings(0, count, list) == nullptr);
}

TEST(a_page_that_comes_late_is_not_taken_twice)
{
    fake::Band b(1);
    for (int i = 0; i < 60; i++) {
        b.units[0]->settings.push_back({static_cast<uint16_t>(100 + i), band::SETTING_VALUE, 0, 9, 0, "More"});
    }
    b.delay = 350000;  // every page has been asked for again by the time it comes
    b.pass(3000);
    b.main->add(b.units[0]->id, b.now);
    b.pass(12000);
    int count = 0;
    uint32_t list = 0;
    const Conductor::Row *const r = b.main->settings(1, count, list);
    if (CHECK(r != nullptr) && CHECK_EQ(count, 66)) {
        for (int i = 0; i < 60; i++) {
            CHECK_EQ(r[6 + i].number, 100 + i);
        }
    }
}

TEST(a_list_that_never_ends_is_cut_off)
{
    fake::Band b(2);
    for (int i = 0; i < 600; i++) {
        b.units[0]->settings.push_back({static_cast<uint16_t>(100 + i), band::SETTING_VALUE, 0, 9, 0, "More"});
    }
    b.gather();
    b.pass(5000);
    int count = 0;
    uint32_t list = 0;
    CHECK(b.main->settings(1, count, list) != nullptr);
    CHECK_EQ(count, Conductor::kMostRows);
    // The last one that fits works, the next one is not there
    const uint16_t last = 100 + Conductor::kMostRows - 6 - 1;
    CHECK(b.main->change(1, last, 4, b.now) == Result::Ok);
    CHECK(b.main->change(1, last + 1, 4, b.now) == Result::Refused);
    b.pass(20);
    CHECK_EQ(b.units[0]->value(last), 4);
    // Nothing went into the place of the unit beside it
    const Conductor::Row *rows = b.main->settings(2, count, list);
    if (CHECK(rows != nullptr)) {
        CHECK_EQ(count, 6);
        CHECK(std::string(rows[0].name) == "Volume" && std::string(rows[3].name) == "Cutoff");
    }
    CHECK(b.main->change(2, 16, 4, b.now) == Result::Ok);
    b.pass(20);
    CHECK_EQ(b.units[1]->value(16), 4);
}

TEST(the_list_of_the_sid_unit_fits)
{
    fake::Band b(1);
    for (int i = 0; i < 255; i++) {
        b.units[0]->settings.push_back({static_cast<uint16_t>(100 + i), band::SETTING_VALUE, 0, 99, 0, "More"});
    }
    b.gather();
    b.pass(3000);
    int count = 0;
    uint32_t list = 0;
    CHECK(b.main->settings(1, count, list) != nullptr);
    CHECK_EQ(count, 261);
    // More at once than one message holds
    for (int i = 0; i < 255; i++) {
        CHECK(b.main->change(1, static_cast<uint16_t>(100 + i), 1 + i % 99, b.now) == Result::Ok);
    }
    b.pass(200);
    for (int i = 0; i < 255; i++) {
        CHECK_EQ(b.units[0]->value(static_cast<uint16_t>(100 + i)), 1 + i % 99);
    }
}

TEST(the_page_sets_a_value)
{
    fake::Band b(1);
    b.gather();
    CHECK(b.main->change(1, 1, 90, b.now) == Result::Ok);
    b.pass(5);
    CHECK_EQ(b.units[0]->value(1), 90);
    CHECK_EQ(b.view().unit[0].fixed[1].value, 90);
    CHECK(b.main->change(1, 1, 256, b.now) == Result::Refused);
    CHECK(b.main->change(1, 1, -1, b.now) == Result::Refused);
    CHECK(b.main->change(1, 999, 0, b.now) == Result::Refused);
    CHECK(b.main->change(2, 1, 0, b.now) == Result::NoUnit);
    b.units[0]->on = false;
    b.pass(6000);
    CHECK(b.main->change(1, 1, 0, b.now) == Result::Gone);
}

TEST(a_lost_value_is_sent_again)
{
    fake::Band b(1);
    b.gather();
    b.lost = 100;
    b.main->change(1, 1, 90, b.now);
    b.pass(100);
    CHECK_EQ(b.units[0]->value(1), 180);
    b.lost = 0;
    b.pass(100);
    CHECK_EQ(b.units[0]->value(1), 90);
}

TEST(a_lost_controller_is_sent_again)
{
    fake::Band b(1);
    b.gather();
    b.units[0]->heard.clear();
    b.lost = 100;
    b.play(0xb0, 21, 5);
    b.pass(50);
    b.lost = 0;
    b.pass(400);
    CHECK_EQ(b.units[0]->heard.size(), 1);
}

TEST(a_press_counts_once_and_never_late)
{
    fake::Band b(1);
    b.gather();
    b.main->change(1, 18, 1, b.now);
    b.main->change(1, 18, 1, b.now);
    b.main->change(1, 18, 1, b.now);
    b.pass(100);
    CHECK_EQ(b.units[0]->presses, 3);
    b.lost = 100;
    b.main->change(1, 18, 1, b.now);
    b.pass(400);
    b.lost = 0;
    b.pass(400);
    CHECK_EQ(b.units[0]->presses, 3);
}

TEST(what_the_unit_changes_is_shown)
{
    fake::Band b(1);
    b.gather();
    b.pass(4000);
    CHECK_EQ(b.view().unit[0].changed, 0);
    b.units[0]->change(16, 1234);
    b.pass(10);
    const auto &u = b.view().unit[0];
    CHECK_EQ(u.changed, 1);
    CHECK_EQ(u.change[0].number, 16);
    CHECK_EQ(u.change[0].value, 1234);
}

TEST(a_whole_other_sound_makes_the_page_ask_again)
{
    fake::Band b(1);
    for (int i = 0; i < 200; i++) {
        b.units[0]->settings.push_back({static_cast<uint16_t>(100 + i), band::SETTING_VALUE, 0, 9, 0, "More"});
    }
    b.gather();
    b.pass(2000);
    const uint32_t list = b.view().unit[0].list;
    for (int i = 0; i < 200; i += 50) {
        band::Values v = {};
        for (; v.count < 50; v.count++) {
            v.at[v.count].number = static_cast<uint16_t>(100 + i + v.count);
            v.at[v.count].value = 5;
        }
        b.units[0]->say(band::MSG_CHANGED, v);
    }
    b.pass(20);
    CHECK(b.view().unit[0].list != list);
    int count = 0;
    uint32_t now;
    const Conductor::Row *const r = b.main->settings(1, count, now);
    if (CHECK(r != nullptr) && CHECK_EQ(count, 206)) {
        CHECK_EQ(r[count - 1].value, 5);
    }
}

TEST(a_knob_is_not_dropped_by_the_answers_to_itself)
{
    fake::Band b(1);
    b.delay = 30000;  // the answers are far behind
    b.gather();
    b.pass(1000);
    b.units[0]->heard.clear();
    CHECK(b.main->knobs().add(knob(20, *b.units[0], 16), true) == knobs::Added::Ok);
    for (int v = 0; v <= 127; v++) {  // through 900, and then on
        b.play(0xb0, 20, static_cast<uint8_t>(v));
        b.pass(7);
    }
    CHECK_EQ(b.view().unit[0].change[0].value, 2047);
    b.pass(500);
    CHECK_EQ(b.units[0]->value(16), 2047);
    CHECK(b.units[0]->heard.empty());  // it is used up
}

TEST(a_knob_for_one_unit_works_while_another_plays)
{
    fake::Band b(2);
    b.gather();
    b.main->choose(2, b.now);
    b.main->knobs().add(knob(20, *b.units[0], 16, knobs::kJump), true);
    b.play(0xb0, 20, 127);
    b.play(0xb0, 21, 5);
    b.pass(10);
    CHECK_EQ(b.units[0]->value(16), 2047);
    CHECK_EQ(b.units[1]->value(16), 900);
    CHECK_EQ(b.units[1]->heard.size(), 1);
}

// Its place goes to another one, and it comes back at a place of its own
TEST(a_knob_belongs_to_its_unit_and_not_to_the_place)
{
    fake::Band b(2);
    b.gather();
    b.main->knobs().add(knob(20, *b.units[0], 16, knobs::kJump), true);
    const std::pair<uint8_t, knobs::Target> pads[] = {{21, knobs::Target::Unit}, {22, knobs::Target::Tune}, {23, knobs::Target::TuneStop}};
    for (const auto &pad : pads) {
        knobs::Knob k = knob(pad.first, *b.units[0], 0);
        k.target = pad.second;
        CHECK(b.main->knobs().add(k, true) == knobs::Added::Ok);
    }
    const auto turn = [&] {
        for (const uint8_t n : {20, 21, 22, 23}) {
            b.play(0xb0, n, 127);
            b.pass(20);
            b.play(0xb0, n, 0);
            b.pass(20);
        }
    };
    CHECK(b.main->forget(1, b.now) == Result::Ok);
    CHECK(b.main->forget(2, b.now) == Result::Ok);
    b.units[1]->asks_again = true;
    b.pass(1500);
    CHECK(b.main->add(b.units[1]->id, b.now) == Result::Ok);
    b.pass(500);
    CHECK_EQ(b.units[1]->place, 1);
    turn();
    CHECK_EQ(b.units[1]->value(16), 900);
    CHECK_EQ(b.units[1]->orders.size(), size_t{0});
    b.units[0]->asks_again = true;
    b.pass(1500);
    CHECK(b.main->add(b.units[0]->id, b.now) == Result::Ok);
    b.pass(500);
    CHECK_EQ(b.units[0]->place, 2);
    CHECK_EQ(b.main->chosen(), 1);
    b.play(0xb0, 20, 127);
    b.pass(20);
    CHECK_EQ(b.units[0]->value(16), 2047);
    turn();
    CHECK_EQ(b.main->chosen(), 2);
    const std::vector<uint8_t> want = {band::TUNE_PLAY, band::TUNE_STOP};
    CHECK(b.units[0]->orders == want);
    CHECK_EQ(b.units[1]->value(16), 900);
}

// Tunes and the clock --------------------------------------------------------------------

TEST(a_tune_starts_pauses_and_stops)
{
    fake::Band b(1);
    b.gather();
    using Do = Conductor::TuneAction;
    for (const Do d : {Do::Toggle, Do::Toggle, Do::Toggle, Do::Stop}) {
        CHECK(b.main->tune(1, d, b.now) == Result::Ok);
        b.pass(20);
    }
    const std::vector<uint8_t> want = {band::TUNE_PLAY, band::TUNE_PAUSE, band::TUNE_RESUME, band::TUNE_STOP};
    CHECK(b.units[0]->orders == want);
    CHECK(b.view().unit[0].knows_tune);
    b.units[0]->abilities = 0;
    b.units[0]->asks_again = true;
    b.pass(1100);
    CHECK(b.main->tune(1, Do::Toggle, b.now) == Result::Refused);
}

TEST(an_order_for_a_tune_is_sent_until_it_arrives)
{
    fake::Band b(1);
    b.gather();
    b.lost = 100;
    b.main->tune(1, Conductor::TuneAction::Toggle, b.now);
    b.pass(300);
    b.lost = 0;
    b.pass(100);
    CHECK_EQ(b.units[0]->orders.size(), 1);
    b.lost = 100;
    b.main->tune(1, Conductor::TuneAction::Stop, b.now);
    b.pass(2500);
    b.lost = 0;
    b.pass(500);
    CHECK_EQ(b.units[0]->orders.size(), 1);  // not that late
}

TEST(all_units_hear_the_same_beat)
{
    fake::Band b(3);
    b.gather();
    b.lost = 25;
    b.main->clock().run(b.now);
    int64_t worst = 0;
    for (int i = 0; i < 400; i++) {
        if (i % 40 == 20) {
            b.main->clock().set_tempo(6000 + static_cast<int>(b.random.below(18000)), b.now);
        }
        b.pass(50);
        if (i % 40 > 36 || (i % 40 > 8 && i % 40 < 20)) {  // the news has had a while
            int64_t start;
            const uint32_t beat = b.main->clock().beat(b.now, start);
            for (auto &u : b.units) {
                const int64_t theirs = static_cast<int64_t>(u->bars.clock_at(int64_t{beat} * band::kTicks)) - b.shared;
                worst = std::max<int64_t>(worst, theirs > start ? theirs - start : start - theirs);
                CHECK(u->bars.running());
            }
        }
    }
    CHECK(worst < 1000);
    b.main->clock().stop();
    b.pass(500);
    for (auto &u : b.units) {
        CHECK(!u->bars.running());
    }
}

TEST(who_plays_is_shown_for_a_moment)
{
    fake::Band b(1);
    b.gather();
    b.pass(500);
    b.main->take_notes();
    b.units[0]->notes += 2;
    b.units[0]->played = band::PLAYED_KEYBOARD;
    b.pass(400);
    CHECK_EQ(b.view().unit[0].played, band::PLAYED_KEYBOARD);
    CHECK_EQ(b.main->take_notes(), 1);
    b.pass(1500);
    CHECK_EQ(b.view().unit[0].played, 0);
    Conductor::Figures f[Conductor::kPlaces];
    CHECK_EQ(b.main->figures(f), 1);
    CHECK(f[0].delay_us > 500 && f[0].delay_us < 2500);
    CHECK_EQ(f[0].lost, 0);
}

// A bad radio and bad people ----------------------------------------------------------------

TEST(nothing_hangs_after_playing_over_a_bad_radio)
{
    fake::Band b(3);
    b.gather();
    b.lost = 20;
    b.unsure = 10;
    b.twice = 10;
    b.jitter = 5000;
    for (int round = 0; round < 20; round++) {
        bool down[128] = {};
        for (int i = 0; i < 400; i++) {
            const uint8_t note = static_cast<uint8_t>(40 + b.random.below(30));
            if (b.random.below(3)) {
                down[note] = !down[note];
                b.play(down[note] ? 0x90 : 0x80, note, down[note] ? 100 : 0);
            } else if (b.random.below(20) == 0) {
                b.main->choose(1 + static_cast<int>(b.random.below(3)), b.now);
            } else if (b.random.below(4) == 0) {
                b.play(0xb0, 64, b.random.below(2) ? 127 : 0);
            } else {
                b.main->change(1 + static_cast<int>(b.random.below(3)), 1, static_cast<int>(b.random.below(256)), b.now);
            }
            b.pass(static_cast<int>(b.random.below(25)));
        }
        for (int n = 0; n < 128; n++) {
            if (down[n]) {
                b.play(0x80, static_cast<uint8_t>(n), 0);
            }
        }
        b.play(0xb0, 64, 0);
        b.pass(700);
        const Conductor::View &v = b.view();
        for (int i = 0; i < 3; i++) {
            CHECK_EQ(b.units[i]->sounds(), 0);
            CHECK_EQ(b.units[i]->value(1), v.unit[i].fixed[1].value);
        }
    }
}

TEST(a_radio_that_never_confirms_does_not_block)
{
    fake::Band b(1);
    b.gather();
    b.deaf = true;
    b.pass(1000);
    b.units[0]->heard.clear();
    for (int i = 0; i < 10; i++) {
        b.play(0x90, 60, 100);
        b.pass(400);
        b.play(0x80, 60, 0);
        b.pass(400);
    }
    CHECK(b.units[0]->heard.size() > 10);
    CHECK_EQ(b.units[0]->sounds(), 0);
}

TEST(a_unit_may_not_speak_for_another)
{
    fake::Band b(2);
    b.gather();
    const uint32_t bad = b.main->bad_frames();
    band::Hello h = {};
    memcpy(h.id, b.units[0]->id, 6);
    h.kind = band::UNIT_SYNTH;
    strcpy(h.name, "Thief");
    b.units[1]->say(band::MSG_HELLO, h);
    b.pass(10);
    CHECK_EQ(b.main->bad_frames(), bad + 1);
    CHECK(strcmp(b.view().unit[0].name, "Unit 1") == 0);
    CHECK(strcmp(b.view().unit[1].name, "Unit 2") == 0);
}

TEST(half_a_message_counts_as_bad)
{
    fake::Band b(1);
    b.gather();
    uint8_t frame[band::kMaxFrame];
    const uint8_t content[] = {5, 1};  // five values, and then nothing
    uint32_t bad = b.main->bad_frames();
    uint16_t seq = 40000;
    for (const uint8_t type : {band::MSG_CHANGED, band::MSG_SETTINGS, band::MSG_PING, band::MSG_TUNE_STATE}) {
        const size_t n = band::encode_frame(type, 0x1234567, seq++, content, sizeof content, frame);
        b.main->received(b.units[0]->id, frame, n, b.now);
        CHECK_EQ(b.main->bad_frames(), ++bad);
    }
}

TEST(nonsense_from_the_radio_does_no_harm)
{
    fake::Band b(2);
    b.gather();
    test::Random r(99);
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame + 10];
    // No BYE among them: after one the rest would not be looked at
    static const uint8_t kTypes[] = {0x01, 0x02, 0x05, 0x10, 0x11, 0x21, 0x22, 0x23, 0x30, 0x31, 0x32, 0x40, 0xff};
    for (int i = 0; i < 60000; i++) {
        size_t size = r.below(sizeof frame);
        if (i % 4) {  // a good frame around it, so that the content gets looked at
            const size_t n = r.below(band::kMaxContent + 1);
            for (size_t k = 0; k < n; k++) {
                content[k] = i % 3 ? r.byte() : static_cast<uint8_t>(r.below(3));
            }
            size = band::encode_frame(kTypes[r.below(sizeof kTypes)], r.below(8) ? 0x1234567 : 0, static_cast<uint16_t>(i),
                                      content, n, frame);
        } else {
            for (size_t k = 0; k < size; k++) {
                frame[k] = r.byte();
            }
        }
        b.main->received(b.units[r.below(2)]->id, frame, size, b.now);
        if (i % 50 == 0) {
            b.pass(1);
            for (const auto &u : b.view().unit) {
                CHECK(u.changed <= Conductor::kMostChanged);
                CHECK(memchr(u.name, 0, sizeof u.name) != nullptr);
                CHECK(memchr(u.tune.name, 0, sizeof u.tune.name) != nullptr);
            }
        }
    }
    CHECK(b.main->bad_frames() > 8000);
}
