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
    const uint8_t nobody[6] = {1, 2, 3, 4, 5, 6};
    CHECK(b.main->add(nobody, b.now) == Result::NoUnit);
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
    Conductor::More more;
    b.main->keep(kept, more);
    b.start(78);
    b.main->restore(kept, more);
    CHECK_EQ(b.main->chosen(), 3);
    CHECK(b.view().unit[2].place == 3 && !b.view().unit[2].here);
    b.pass(1500);
    CHECK(b.view().unit[0].here && b.view().unit[1].here && b.view().unit[2].here);
    CHECK_EQ(b.units[2]->place, third);
    kept.magic++;
    b.start(79);
    b.main->restore(kept, more);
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
    b.play(0x80, 60, 0);
    b.play(0x90, 62, 100);  // but this one is still held then
    b.units[0]->keyboards = 0;
    b.units[0]->on = true;  // and still believes that it is in the band
    b.pass(5000);
    CHECK(b.view().unit[0].here);
    CHECK(b.units[0]->keyboards > 0);
    CHECK_EQ(b.units[0]->sounds(), 1);
    CHECK(b.units[0]->sounding[0][62]);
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
    c->begin(5, 7, fake::kMain, "a", "b", 6);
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
    b.units[0]->on = false;
    // As many as fit are there first. They come slowly enough to be let in, and speak all the time
    for (int round = 0; round < 10; round++) {
        for (int i = 0; i <= Conductor::kMostFound; i++) {
            h.id[4] = static_cast<uint8_t>(1 + i % Conductor::kMostFound);  // the first one speaks last, too
            const size_t n = band::encode(h, content);
            const size_t size = band::encode_frame(band::MSG_HELLO, 0, 9, content, n, frame);
            b.main->received(h.id, frame, size, b.now + i);
        }
        b.pass(1000);
    }
    CHECK_EQ(b.view().found_count, Conductor::kMostFound);
    b.units[0]->on = true;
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
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(50);
    CHECK_EQ(b.units[0]->last_bye, band::BYE_REMOVED);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK(b.main->remove(1, b.now) == Result::NoUnit);
    CHECK(b.main->choose(1, b.now) == Result::NoUnit);
    CHECK(b.main->choose(0, b.now) == Result::NoUnit);
    CHECK(b.main->choose(99, b.now) == Result::NoUnit);
}

// Units that are in no band, and the way in ------------------------------------------------

namespace {

using Is = Conductor::Is;

// A unit that is switched on and in no band
fake::Unit &free_one(fake::Band &b, int i = 0)
{
    b.units[i]->solo = true;
    return *b.units[i];
}

// One press on the page, and it is in
bool added(fake::Band &b, int i = 0)
{
    CHECK(b.main->add(b.units[i]->id, b.now) == Result::Ok);
    b.pass(3500);
    return CHECK(b.units[i]->place > 0 && !b.units[i]->solo);
}

void restarts(fake::Band &b, uint32_t run)
{
    Conductor::Kept kept;
    Conductor::More more;
    b.main->keep(kept, more);
    b.start(run);
    b.main->restore(kept, more);
}

}  // namespace

TEST(a_free_unit_is_added_with_one_press)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    CHECK_EQ(b.view().found_count, 1);
    CHECK(b.view().found[0].free);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK_EQ(u.place, 0);
    CHECK(!b.main->anybody_here());
    const uint32_t changes = b.main->changes(), news = b.main->news();
    CHECK(b.main->add(u.id, b.now) == Result::Ok);
    CHECK(b.main->changes() != changes && b.main->news() != news);
    CHECK_EQ(b.view().found_count, 0);
    CHECK(b.view().unit[0].is == Is::Joining && !b.view().unit[0].here);
    CHECK(b.main->anybody_here());  // the radio has to stay where it is
    CHECK(b.main->add(u.id, b.now) == Result::Ok);  // a second press does no harm
    b.pass(1000);
    CHECK(b.view().unit[0].is == Is::Joining);
    b.pass(1500);
    CHECK(b.view().unit[0].is == Is::Here && b.view().unit[0].here);
    CHECK_EQ(u.place, 1);
    CHECK(u.always);
    CHECK_EQ(u.invites, 1);
    CHECK_EQ(b.main->chosen(), 1);
    b.play(0x90, 60, 100);
    b.pass(10);
    CHECK_EQ(u.sounds(), 1);
}

// Anybody can say that he is free, in any name
TEST(made_up_free_ones_do_not_hide_a_real_one)
{
    fake::Band b(1);
    free_one(b);
    b.pass(3500);
    CHECK_EQ(b.view().found_count, 1);
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    const uint32_t news = b.main->news();
    int hidden = 0;
    for (int i = 0; i < 3000; i++) {  // 100 a second
        band::Hello h = {};
        h.flags = i & 1 ? band::HELLO_FREE : 0;
        h.id[0] = 4;
        h.id[4] = static_cast<uint8_t>(i >> 8);
        h.id[5] = static_cast<uint8_t>(i);
        const size_t n = band::encode(h, content);
        const size_t size = band::encode_frame(band::MSG_HELLO, 0, 9, content, n, frame);
        b.main->received(h.id, frame, size, b.now);
        b.pass(10);
        const Conductor::View &v = b.view();
        hidden += std::none_of(v.found, v.found + v.found_count,
                               [&](const auto &f) { return memcmp(f.id, b.units[0]->id, 6) == 0; });
    }
    CHECK_EQ(hidden, 0);
    CHECK(b.main->news() - news < 200);  // each one goes to every page that is open
    added(b);
}

// One message in the name of a unit that is off must not throw it out for good
TEST(somebody_says_that_a_unit_that_is_off_is_free)
{
    for (const int how : {0, 1, 2}) {
        fake::Band b(1);
        fake::Unit &u = free_one(b);
        b.pass(3500);
        added(b);
        b.main->rename(1, "Bass");
        u.tune.phase = band::TUNE_PLAYING;  // it has something to tell all the time
        u.on = false;
        b.pass(how == 2 ? 1100 : 3000);
        band::Hello h = {};
        h.flags = band::HELLO_FREE;
        memcpy(h.id, u.id, sizeof h.id);
        uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
        const size_t size = band::encode_frame(band::MSG_HELLO, 0, 9, content, band::encode(h, content), frame);
        b.main->received(u.id, frame, size, b.now);
        b.pass(how == 2 ? 10 : 1000);
        CHECK_EQ(b.view().unit[0].place, 0);  // it may be true
        if (how == 1) {
            restarts(b, 78);
            b.pass(1000);
        }
        u.on = true;
        int alone = 0;  // it never hears that it was taken out, not even to be fetched again
        for (int i = 0; i < 500; i++) {
            b.pass(10);
            alone += u.solo;
        }
        CHECK(b.view().unit[0].here);
        CHECK_EQ(alone, 0);
        CHECK_EQ(u.place, 1);
        CHECK(strcmp(b.view().unit[0].called, "Bass") == 0);
        CHECK_EQ(b.view().found_count, 0);
    }
}

TEST(the_only_one_in_the_band_is_played)
{
    fake::Band b(3);
    b.gather();
    CHECK_EQ(b.main->chosen(), 1);
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(20);
    CHECK_EQ(b.main->chosen(), 0);  // two are left, and only somebody who plays knows which
    b.units[1]->keyboards = 0;
    CHECK(b.main->remove(3, b.now) == Result::Ok);
    b.pass(50);
    CHECK_EQ(b.main->chosen(), 2);
    CHECK_EQ(b.view().chosen, 2);
    CHECK_EQ(b.units[1]->keyboards, 1);
    b.play(0x90, 60, 100);
    b.pass(10);
    CHECK_EQ(b.units[1]->sounds(), 1);
}

TEST(a_free_unit_that_is_switched_off_is_no_longer_shown)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    u.on = false;
    b.pass(6000);
    CHECK_EQ(b.view().found_count, 1);  // two answers may get lost
    const uint32_t news = b.main->news();
    b.pass(5000);
    CHECK_EQ(b.view().found_count, 0);
    CHECK(b.main->news() != news);
}

TEST(free_units_are_called_now_and_then_and_at_once)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    u.calls = 0;
    b.pass(30000);
    CHECK_EQ(u.calls, 10);
    b.pass(1000);
    u.calls = 0;
    for (int i = 0; i < 20; i++) {  // somebody is impatient
        b.main->scan(b.now);
        b.pass(10);
    }
    CHECK_EQ(u.calls, 1);
    b.pass(1500);
    CHECK(u.calls >= 3 && u.calls <= 4);
}

TEST(an_invitation_that_gets_lost_is_sent_again)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    b.lost = 100;
    const uint32_t before = b.sent;
    CHECK(b.main->add(u.id, b.now) == Result::Ok);
    b.pass(1000);
    CHECK_EQ(b.sent - before, 3);  // soon
    b.pass(4000);
    CHECK_EQ(u.invites, 0);
    CHECK_EQ(b.sent - before, 5);  // and then not in the way of the keys
    b.lost = 0;
    b.pass(5000);
    CHECK_EQ(u.place, 1);
    b.pass(10000);
    CHECK_EQ(u.invites, 1);  // and no more once it has come
}

// One that fails keeps the radio busy for a while, and the key behind it waits
TEST(invitations_wait_for_the_keys)
{
    fake::Band b(2);
    fake::Unit &u = *b.units[1];
    u.solo = true;
    b.pass(3500);
    CHECK(b.main->add(b.units[0]->id, b.now) == Result::Ok);
    b.pass(500);
    u.on = false;  // just after it was seen
    b.play(0x90, 60, 100);
    b.pass(20);
    const int first = b.invites;
    CHECK(b.main->add(u.id, b.now) == Result::Ok);
    b.pass(12000);
    CHECK_EQ(b.invites - first, 1);  // somebody has just pressed for this one
    CHECK_EQ(b.units[0]->sounds(), 1);
    u.on = true;
    b.play(0x80, 60, 0);
    b.pass(3500);
    CHECK_EQ(u.place, 2);
}

TEST(a_tune_is_chosen_by_its_number)
{
    fake::Band b(2);
    b.units[1]->abilities = 0;
    b.gather();
    CHECK(b.main->play(1, 0xfffffff0, 3, b.now) == Result::Ok);
    b.pass(50);
    const fake::Unit &u = *b.units[0];
    CHECK_EQ(u.tune_order.action, band::TUNE_PLAY);
    CHECK_EQ(u.tune_order.id, 0xfffffff0u);
    CHECK_EQ(u.tune_order.song, 3);
    CHECK(b.main->play(1, 0, 1, b.now) == Result::Refused);  // that would be the one chosen last
    CHECK(b.main->play(1, 7, 256, b.now) == Result::Refused);
    CHECK(b.main->play(1, 7, -1, b.now) == Result::Refused);
    CHECK(b.main->play(2, 7, 0, b.now) == Result::Refused);
    CHECK(b.main->play(3, 7, 0, b.now) == Result::NoUnit);
    b.pass(50);
    CHECK_EQ(u.tune_order.id, 0xfffffff0u);
}

TEST(a_confirmation_that_gets_lost_does_no_harm)
{
    for (const bool deaf : {false, true}) {
        fake::Band b(1);
        fake::Unit &u = free_one(b);
        b.pass(3500);
        b.unsure = 100;
        b.deaf = deaf;
        CHECK(b.main->add(u.id, b.now) == Result::Ok);
        b.pass(2500);
        CHECK(u.invites > 1);
        b.unsure = 0;
        b.deaf = false;
        b.pass(1500);
        CHECK_EQ(u.place, 1);
        CHECK_EQ(b.view().unit[1].place, 0);
        const int invites = u.invites;
        b.pass(10000);
        CHECK_EQ(u.invites, invites);
        CHECK(b.view().unit[0].here);
        u.on = false;  // and what it was waiting for is over
        b.pass(6000);
        CHECK(b.view().unit[0].is == Conductor::Is::Away);
    }
}

TEST(a_unit_that_restarts_on_its_way_is_invited_again)
{
    for (const int when : {1000, 15000}) {
        fake::Band b(1);
        fake::Unit &u = free_one(b);
        b.pass(3500);
        u.travel = 20000000;
        CHECK(b.main->add(u.id, b.now) == Result::Ok);
        b.pass(when);
        CHECK_EQ(u.invites, 1);
        u.alone();  // and it has forgotten that somebody invited it
        u.travel = 2000000;
        b.pass(7000);
        CHECK_EQ(u.place, 1);
        CHECK(u.invites > 1);
    }
}

TEST(one_that_does_not_come_is_said_and_can_be_tried_again)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    u.accepts = false;
    CHECK(b.main->add(u.id, b.now) == Result::Ok);
    b.pass(29000);
    CHECK(b.view().unit[0].is == Is::Joining);
    const uint32_t news = b.main->news();
    b.pass(1500);
    CHECK(b.view().unit[0].is == Is::Late);
    CHECK(b.main->news() != news);
    CHECK(!b.main->anybody_here());
    CHECK_EQ(b.view().found_count, 0);  // not in two places at once
    const int invites = u.invites;
    u.accepts = true;
    b.pass(90000);
    CHECK_EQ(u.invites, invites);  // it never was in the band, so nobody calls it ours
    restarts(b, 78);
    b.pass(3500);
    CHECK(b.view().unit[0].is == Is::Late);
    CHECK_EQ(u.invites, invites);
    added(b);
    CHECK(b.view().unit[0].is == Is::Here);
}

// Whichever of the two is switched on first, see also both_test.cpp
TEST(one_of_ours_that_gave_up_waiting_comes_back_by_itself)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    added(b);
    u.home = u.place;
    restarts(b, 78);
    u.alone();
    b.pass(7000);
    CHECK_EQ(u.place, 1);
    CHECK(b.view().unit[0].is == Is::Here);
    // Now it cannot come. It is tried again, but not all the time
    u.alone();
    u.accepts = false;
    b.pass(40000);
    CHECK(b.view().unit[0].is == Is::Late);
    const int invites = u.invites;
    b.pass(30000);
    CHECK_EQ(u.invites, invites);
    u.accepts = true;
    b.pass(40000);
    CHECK(b.view().unit[0].is == Is::Here);
}

TEST(one_that_was_set_to_solo_by_hand_stays_so)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    added(b);
    b.main->rename(1, "Bass");
    u.say(band::MSG_BYE, band::Bye{band::BYE_LEAVING});
    b.pass(5);
    u.alone();
    u.home = 0;  // somebody chose that
    const int invites = u.invites;
    b.pass(20000);
    CHECK_EQ(u.invites, invites);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK_EQ(b.view().found_count, 1);
    CHECK(strcmp(b.view().found[0].called, "Bass") == 0);
    CHECK_EQ(b.view().known_count, 1);
    CHECK_EQ(b.view().chosen, 0);
    added(b);
    CHECK(strcmp(b.view().unit[0].called, "Bass") == 0);
    CHECK_EQ(b.view().chosen, 1);
}

TEST(one_that_another_band_has_taken_is_left_there)
{
    fake::Band b(2);
    free_one(b, 0);
    free_one(b, 1);
    b.pass(3500);
    added(b, 0);
    added(b, 1);
    fake::Unit &u = *b.units[0];
    const uint32_t changes = b.main->changes();
    u.say(band::MSG_BYE, band::Bye{band::BYE_ELSEWHERE});
    b.pass(5);
    u.on = false;  // it hears the other one now
    CHECK(b.view().unit[0].is == Is::Elsewhere);
    CHECK(b.main->changes() != changes);
    CHECK(b.main->add(u.id, b.now) == Result::Elsewhere);
    restarts(b, 78);
    b.pass(5000);
    CHECK(b.view().unit[0].is == Is::Elsewhere);
    const int invites = u.invites;
    // The other band has let it go
    u.on = true;
    u.alone();
    u.home = 1;
    b.pass(20000);
    CHECK_EQ(u.invites, invites);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK_EQ(b.view().found_count, 1);
    added(b, 0);
    CHECK_EQ(u.place, 1);
    // Gone again, and somebody clears its place. Nobody has to tell it anything
    u.say(band::MSG_BYE, band::Bye{band::BYE_ELSEWHERE});
    b.pass(5);
    u.last_bye = 0xff;
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(100);
    CHECK_EQ(u.last_bye, 0xff);
    CHECK_EQ(b.view().unit[0].place, 0);
}

TEST(one_that_is_not_always_connected_stays_until_a_restart)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    added(b);
    b.lost = 100;  // and the switch has to get there all the same
    CHECK(b.main->always(1, false, b.now) == Result::Ok);
    b.pass(100);
    b.lost = 0;
    b.pass(100);
    CHECK(!u.always);
    CHECK(!b.view().unit[0].always);
    b.main->rename(1, "Bass");
    // Out of reach for a while is no restart
    u.on = false;
    b.pass(60000);
    CHECK(b.view().unit[0].is == Is::Away);
    u.on = true;
    b.pass(5000);
    CHECK(b.view().unit[0].here);

    // The main board restarts, and the unit has not noticed yet
    restarts(b, 78);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK_EQ(b.view().found_count, 0);
    CHECK_EQ(b.view().known_count, 1);
    b.pass(5000);
    CHECK(u.solo);
    CHECK_EQ(b.view().found_count, 1);
    CHECK(b.view().found[0].free);
    added(b);
    CHECK_EQ(u.place, 1);
    CHECK(strcmp(b.view().unit[0].called, "Bass") == 0);
    CHECK(!u.always);

    // And the unit
    u.alone();
    const int invites = u.invites;
    b.pass(10000);
    CHECK_EQ(u.invites, invites);
    CHECK_EQ(b.view().unit[0].place, 0);
    CHECK_EQ(b.view().found_count, 1);
    added(b);
    CHECK(b.main->always(1, true, b.now) == Result::Ok);
    b.pass(100);
    CHECK(u.always);
    CHECK(b.main->always(2, true, b.now) == Result::NoUnit);
}

TEST(a_removed_unit_hears_of_it_whenever_it_comes)
{
    for (const bool restart : {false, true}) {
        fake::Band b(1);
        fake::Unit &u = free_one(b);
        b.pass(3500);
        added(b);
        u.on = false;
        CHECK(b.main->remove(1, b.now) == Result::Ok);
        b.pass(20000);
        if (restart) {
            restarts(b, 78);
        }
        u.on = true;
        b.pass(8000);
        CHECK_EQ(u.last_bye, band::BYE_REMOVED);
        CHECK(u.solo);
        CHECK_EQ(b.view().unit[0].place, 0);
        CHECK_EQ(b.view().found_count, 1);
        CHECK(b.view().found[0].free);
        Conductor::Kept kept;
        Conductor::More more;
        b.main->keep(kept, more);
        CHECK_EQ(more.removed[0][0], 0);  // done with
        added(b);
    }
}

TEST(a_unit_is_removed_while_it_plays)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    added(b);
    b.play(0x90, 60, 100);
    b.pass(50);
    CHECK_EQ(u.sounds(), 1);
    b.lost = 70;
    b.lose_type = band::MSG_BYE;  // and the first goodbyes for certain, so that it must be told again
    b.lose_next = 3;
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(3000);
    CHECK_EQ(u.sounds(), 0);
    CHECK(u.solo);
    b.play(0x80, 60, 0);
    b.lost = 0;
    b.pass(3500);
    CHECK_EQ(b.view().found_count, 1);
}

TEST(the_list_of_removed_units_is_short)
{
    fake::Band b(1);
    free_one(b).accepts = false;
    for (int i = 0; i < 3 * Conductor::kMostRemoved; i++) {
        b.units[0]->id[4] = static_cast<uint8_t>(i + 1);
        b.pass(1200);
        b.main->scan(b.now);
        b.pass(100);
        CHECK(b.main->add(b.units[0]->id, b.now) == Result::Ok);
        CHECK(b.main->remove(1, b.now) == Result::Ok);
    }
    Conductor::Kept kept;
    Conductor::More more;
    b.main->keep(kept, more);
    bool last = false;
    for (const auto &id : more.removed) {
        last |= id[4] == 3 * Conductor::kMostRemoved;
        CHECK(id[4] > 2 * Conductor::kMostRemoved);  // the newest ones
    }
    CHECK(last);
}

TEST(somebody_speaks_for_a_unit_that_plays)
{
    fake::Band b(1);
    fake::Unit &u = free_one(b);
    b.pass(3500);
    added(b);
    b.play(0x90, 60, 100);
    b.pass(20);
    band::Hello h = u.describe();
    h.flags = band::HELLO_FREE;
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    const size_t n = band::encode(h, content);
    for (int i = 0; i < 50; i++) {
        const size_t size = band::encode_frame(band::MSG_HELLO, 0, static_cast<uint16_t>(i), content, n, frame);
        b.main->received(u.id, frame, size, b.now);
        b.pass(20);
        CHECK(b.view().unit[0].here);
        CHECK_EQ(u.sounds(), 1);
    }
}

TEST(a_midi_bridge_is_called_by_its_gear)
{
    fake::Band b(2);
    for (int i = 0; i < 2; i++) {
        free_one(b, i).kind = band::UNIT_GEAR;
    }
    b.units[0]->name = "Example Piano";
    b.units[1]->name = "";
    b.pass(3500);
    added(b, 0);
    added(b, 1);
    CHECK(std::string(b.view().unit[0].called) == "Example Piano");
    CHECK(std::string(b.view().unit[1].called) == "MIDI bridge");
}

TEST(each_gets_a_name_by_its_kind)
{
    fake::Band b(4);
    const uint8_t kinds[] = {band::UNIT_SID, band::UNIT_SID, band::UNIT_SAMPLER, 99};
    for (int i = 0; i < 4; i++) {
        free_one(b, i).kind = kinds[i];
    }
    b.pass(3500);
    for (int i = 0; i < 4; i++) {
        added(b, i);
    }
    const auto called = [&](int place) { return std::string(b.view().unit[place - 1].called); };
    CHECK(called(1) == "SID" && called(2) == "SID 2" && called(3) == "Drums" && called(4) == "Instrument");
    CHECK(b.main->rename(2, "A name that is longer than there is room") == Result::Ok);
    CHECK_EQ(called(2).size(), band::kNameSize - 1);
    CHECK(b.main->rename(1, "Lead") == Result::Ok);
    CHECK(b.main->rename(2, "") == Result::Ok);
    CHECK(called(1) == "Lead" && called(2) == "SID");
    CHECK(b.main->rename(5, "x") == Result::NoUnit);
    CHECK(b.main->rename(0, "x") == Result::NoUnit);
    Conductor::Kept kept;
    Conductor::More more;
    b.main->keep(kept, more);
    b.start(78);
    b.main->restore(kept, more);
    CHECK(called(1) == "Lead" && called(3) == "Drums");
    // As it was stored before there were names
    more = {};
    b.start(79);
    b.main->restore(kept, more);
    CHECK(called(1) == "SID" && called(2) == "SID 2" && called(3) == "Drums");
    b.pass(1500);
    CHECK(b.view().unit[0].here);
}

TEST(one_that_is_not_in_the_band_gives_its_place_when_it_is_full)
{
    fake::Band b(9);
    for (int i = 0; i < 9; i++) {
        free_one(b, i);
    }
    b.pass(3500);
    for (int i = 0; i < 8; i++) {
        CHECK(b.main->add(b.units[i]->id, b.now) == Result::Ok);
    }
    b.pass(3500);
    CHECK(b.view().full);
    CHECK(b.main->add(b.units[8]->id, b.now) == Result::Full);
    b.main->always(3, false, b.now);
    b.main->always(6, false, b.now);
    b.pass(100);
    b.units[2]->alone();
    b.units[5]->alone();
    b.pass(7000);
    b.units[5]->on = false;
    b.pass(11000);
    CHECK(!b.view().full);
    CHECK_EQ(b.view().known_count, 2);
    added(b, 8);
    CHECK_EQ(b.units[8]->place, 6);  // better that of one that is off
    CHECK_EQ(b.view().known_count, 1);
    CHECK(b.main->add(b.units[2]->id, b.now) == Result::Ok);
    CHECK(b.view().full);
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

// PORT is only for units that say they know it
TEST(a_unit_without_a_port_is_not_told_about_it)
{
    fake::Band b(2);
    b.gather();
    b.main->choose(b.units[0]->place, b.now);
    b.play(0x90, 60, 100);
    b.pass(500);
    b.play(0x80, 60, 0);
    b.pass(500);
    CHECK_EQ(b.ports, 0);
}

// The review of c233895: PORT goes once, and again only after a WELCOME, not with every pump
TEST(port_is_told_once)
{
    fake::Band b(1);
    b.units[0]->abilities |= band::CAN_PORT;
    b.gather();
    b.pass(500);
    const int first = b.ports;
    CHECK(first >= 1);
    for (int i = 0; i < 20; i++) {
        b.play(0x90, 60, 100);
        b.pass(50);
        b.play(0x80, 60, 0);
        b.pass(50);
    }
    b.pass(2000);
    CHECK_EQ(b.ports, first);
}

namespace {

band::Midi pad(uint8_t note, bool down)
{
    band::Midi m = {};
    m.count = 1;
    m.event[0].msg[0] = down ? 0x99 : 0x89;
    m.event[0].msg[1] = note;
    m.event[0].msg[2] = down ? 100 : 0;
    if (down) {
        m.keys[note >> 3] = static_cast<uint8_t>(1 << (note & 7));
    }
    return m;
}

}  // namespace

// The skin of the band, setting 7: after each WELCOME and on every change, to units with
// CAN_SKIN only, again until CHANGED says it, and to one that never answers 8 times at most
TEST(the_skin_of_the_band_goes_to_every_unit_that_takes_it)
{
    fake::Band b(3);
    fake::Unit &sid = *b.units[0], &mute = *b.units[1], &old = *b.units[2];
    sid.abilities |= band::CAN_SKIN;
    mute.abilities |= band::CAN_SKIN;
    mute.answers_skin = false;
    b.main->skin(4, b.now);
    CHECK_EQ(b.main->skin(), 4);
    b.gather();
    b.pass(5000);
    CHECK_EQ(sid.skin, 4);
    CHECK_EQ(sid.skins, 1);  // it answered, so once is enough
    CHECK_EQ(mute.skin, 4);
    CHECK_EQ(mute.skins, 8);
    CHECK_EQ(old.skins, 0);  // fake::Unit checks CAN_SKIN as well
    b.pass(5000);
    CHECK_EQ(mute.skins, 8);  // and then no more

    b.main->skin(9, b.now);
    b.pass(100);
    CHECK_EQ(sid.skin, 9);
    CHECK_EQ(sid.skins, 2);
    b.main->skin(9, b.now);  // the same changes nothing
    b.main->skin(band::kMostSkin + 1, b.now);  // and one out of range is none
    CHECK_EQ(b.main->skin(), 0);
    b.pass(100);
    CHECK_EQ(sid.skin, 0);
    b.main->skin(-3, b.now);
    CHECK_EQ(b.main->skin(), 0);
    b.pass(3000);
    CHECK_EQ(mute.skins, 8 + 1 + 8);  // 9 had one try before 0 came
    CHECK_EQ(old.skins, 0);

    // A SETTING that gets lost is sent again
    b.lose_type = band::MSG_SETTING;
    b.lose_next = 2;
    const int skins = sid.skins;
    b.main->skin(5, b.now);
    b.pass(1500);
    CHECK_EQ(sid.skin, 5);
    CHECK_EQ(sid.skins, skins + 1);
    // And so is one whose CHANGED gets lost, over a bad radio
    b.lost = 40;
    b.main->skin(11, b.now);
    b.pass(3000);
    b.lost = 0;
    b.pass(1000);
    CHECK_EQ(sid.skin, 11);

    // After a restart it is told again, with its WELCOME
    sid.skin = 0xffff;
    sid.start_again();
    b.pass(3000);
    CHECK(sid.place != 0);
    CHECK_EQ(sid.skin, 11);
}

// The radio here refuses the frame, so it never gets into the air: SETTING of the skin and PORT
// still wait between two tries, and the skin stops after 8, as for a unit that does not answer
TEST(what_the_radio_refuses_is_not_tried_at_every_turn)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_SKIN | band::CAN_PORT;
    b.gather();
    b.pass(1000);
    CHECK_EQ(sid.port, band::PORT_COPY);
    const int had = sid.skins;  // 0, after its WELCOME
    b.refuse_type = band::MSG_SETTING;
    b.main->skin(4, b.now);
    b.pass(1000);
    CHECK(b.refused >= 3 && b.refused <= 5);  // every 0.3 s
    b.pass(5000);
    CHECK_EQ(b.refused, 8);
    b.refuse_type = 0;
    b.pass(1000);
    CHECK_EQ(sid.skins, had);  // until the next change or WELCOME
    b.main->skin(5, b.now);
    b.pass(500);
    CHECK_EQ(sid.skin, 5);

    b.refuse_type = band::MSG_PORT;
    b.refused = 0;
    sid.start_again();  // its next WELCOME wants PORT again
    b.pass(3000);
    CHECK(sid.place != 0);
    b.refused = 0;
    b.pass(1000);
    CHECK(b.refused >= 20 && b.refused <= 1000 / 30 + 1);  // every 30 ms
    b.refuse_type = 0;
    b.pass(500);
    CHECK_EQ(sid.port, band::PORT_COPY);
}

// SETTING 7 is on its way with another skin when a late CHANGED of the band's skin ends the
// tries. The answer to that other one starts them again, so the instrument ends on the band's
TEST(a_late_answer_does_not_leave_an_instrument_on_another_skin)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_SKIN;
    b.main->skin(4, b.now);
    b.gather();
    b.pass(1000);
    CHECK_EQ(sid.skin, 4);
    b.deaf = true;  // nothing is confirmed, so SETTING 5 stays in the air for a while
    b.main->skin(5, b.now);
    b.main->skin(4, b.now);  // and back at once
    band::Values late = {};
    late.count = 1;
    late.at[0] = {band::SET_SKIN, 4};
    sid.say(band::MSG_CHANGED, late);  // an old answer, which comes first
    b.pass(600);
    b.deaf = false;
    b.pass(2000);
    CHECK_EQ(sid.skin, 4);
}

// A unit that always says another skin, as one would that clamps a skin it does not know to 0,
// gets 2 rounds of tries and then nothing until the next WELCOME or change
TEST(a_unit_that_always_answers_another_skin_is_not_asked_forever)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_SKIN;
    sid.skin_answer = 0;
    b.main->skin(40, b.now);
    b.gather();
    b.pass(60000);
    CHECK_EQ(sid.skins, 16);  // 2 rounds of 8
    b.pass(60000);
    CHECK_EQ(sid.skins, 16);  // 2 rounds of 8
    b.main->skin(41, b.now);  // a change of skin is a new start, with as many tries again
    b.pass(60000);
    CHECK_EQ(sid.skins, 32);
    sid.skin_answer = -1;
    b.main->skin(40, b.now);
    b.pass(1000);
    CHECK_EQ(sid.skin, 40);
}

// The switch of the instrument goes off while its pads play another unit. What it sent before
// the CHANGED and what is still on the way after it change nothing any more
TEST(what_a_port_sends_after_its_switch_went_off_is_dropped)
{
    fake::Band b(2);
    fake::Unit &sid = *b.units[0], &other = *b.units[1];
    sid.abilities |= band::CAN_PORT;
    sid.settings.push_back({band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, 1, "Band uses the keyboard here"});
    other.settings.push_back({band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, 0, "Band uses the keyboard here"});
    b.gather();
    b.pass(1000);
    CHECK_EQ(sid.port, band::PORT_COPY);
    CHECK_EQ(other.port, 0xff);  // without CAN_PORT it gets no PORT, whatever it lists
    band::Keyboard pads = {true, 0x0abc, 0x0def, {}};
    strcpy(pads.name, "Example Pads");
    sid.say(band::MSG_KEYBOARD, pads);
    b.pass(50);
    Conductor::View &v = *new Conductor::View;
    std::unique_ptr<Conductor::View> keep(&v);
    b.main->view(v, b.now);
    CHECK(v.device[1].plugged && v.device[1].home == 1);
    devices::Setup to_other = devices::start();
    to_other.part[0].target[0].chosen = 0;
    memcpy(to_other.part[0].target[0].id, other.id, 6);
    CHECK(b.main->plays(1, to_other, b.now) == Conductor::Result::Ok);
    b.pass(100);
    CHECK_EQ(sid.port, band::PORT_SEND);
    sid.say(band::MSG_MIDI, pad(36, true));
    b.pass(50);
    CHECK(other.sounding[9][36]);

    sid.change(band::SET_SHARES_PORT, 0);
    sid.say(band::MSG_MIDI, pad(38, true));
    sid.say(band::MSG_KEYBOARD, pads);
    b.pass(50);
    CHECK_EQ(other.sounds(), 0);
    b.main->view(v, b.now);
    CHECK(!v.device[1].plugged);
    CHECK_EQ(sid.port, band::PORT_KEEP);
    CHECK(v.unit[0].fixed[band::SET_SHARES_PORT].known && v.unit[0].fixed[band::SET_SHARES_PORT].value == 0);
    CHECK(!v.unit[1].fixed[band::SET_SHARES_PORT].known);  // no switch on its card
    b.pass(1000);
    CHECK_EQ(other.sounds(), 0);
    CHECK_EQ(other.port, 0xff);
}

// Off on the page: PORT 0 goes in the same call, not at the next tick (the review of lane/switch)
TEST(port_0_goes_at_once_when_the_switch_is_set_off_on_the_page)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_PORT;
    sid.settings.push_back({band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, 1, "Band uses the keyboard here"});
    b.gather();
    b.pass(1000);
    CHECK_EQ(sid.port, band::PORT_COPY);
    const int ports = b.ports;
    CHECK(b.main->change(1, band::SET_SHARES_PORT, 0, b.now) == Conductor::Result::Ok);
    CHECK_EQ(b.ports, ports + 1);
    b.pass(50);
    CHECK_EQ(sid.port, band::PORT_KEEP);
}

// Off on the page while the radio to it is full, so PORT 0 has to wait: what still comes from its
// port does not plug its pads in again meanwhile
TEST(the_port_stays_shut_while_port_0_waits)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_PORT;
    sid.settings.push_back({band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, 1, "Band uses the keyboard here"});
    b.gather();
    b.pass(1000);
    band::Keyboard pads = {true, 0x0abc, 0x0def, {}};
    strcpy(pads.name, "Example Pads");
    sid.say(band::MSG_KEYBOARD, pads);
    b.pass(50);
    std::unique_ptr<Conductor::View> v(new Conductor::View);
    b.main->view(*v, b.now);
    CHECK(v->device[1].plugged);
    b.deaf = true;  // nothing is confirmed, so its flights stay up: four of other types
    b.main->choose(1, b.now);
    b.play(0x90, 60, 100);
    b.main->change(1, 16, 500, b.now);
    b.main->tune(1, Conductor::TuneAction::Toggle, b.now);
    b.main->keyboard(band::Keyboard{true, 1, 2, {}}, b.now);
    b.pass(2);
    CHECK(b.main->flying(sid.id) >= 4);
    const int ports = b.ports;
    CHECK(b.main->change(1, band::SET_SHARES_PORT, 0, b.now) == Conductor::Result::Ok);
    CHECK_EQ(b.ports, ports);  // it waits
    sid.say(band::MSG_KEYBOARD, pads);
    b.pass(5);
    b.main->view(*v, b.now);
    CHECK(!v->device[1].plugged);
    b.deaf = false;
    b.pass(1000);
    CHECK_EQ(sid.port, band::PORT_KEEP);
    b.main->view(*v, b.now);
    CHECK(!v->device[1].plugged);
}

// It comes back with its switch off, and says something before its list is in: that does not open
// its port for a moment
TEST(the_switch_holds_while_its_list_is_read_again)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_PORT;
    sid.settings.push_back({band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, 0, "Band uses the keyboard here"});
    b.gather();
    b.pass(1000);
    CHECK_EQ(sid.port, band::PORT_KEEP);
    const int opened = sid.opened;
    b.lose_type = band::MSG_SETTINGS;  // the first question for its list gets lost, so it comes later
    b.lose_next = 1;
    sid.start_again();
    for (int i = 0; i < 4000 && !sid.place; i++) {
        b.pass(1);
    }
    CHECK(sid.place != 0);
    sid.change(16, 5);  // somebody turns its filter
    b.pass(1000);
    CHECK_EQ(sid.opened, opened);
    CHECK_EQ(sid.port, band::PORT_KEEP);
}

// Off from the start: PORT 0, and nothing of the port counts. Without settings on the next start
// it can have no switch, so it counts as on again
TEST(a_switch_that_is_off_keeps_the_port_from_the_start)
{
    fake::Band b(1);
    fake::Unit &sid = *b.units[0];
    sid.abilities |= band::CAN_PORT;
    sid.settings.push_back({band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, 0, "Band uses the keyboard here"});
    b.gather();
    b.pass(1000);
    CHECK_EQ(sid.port, band::PORT_KEEP);
    band::Keyboard pads = {true, 0x0abc, 0x0def, {}};
    strcpy(pads.name, "Example Pads");
    sid.say(band::MSG_KEYBOARD, pads);
    b.pass(50);
    std::unique_ptr<Conductor::View> v(new Conductor::View);
    b.main->view(*v, b.now);
    CHECK(!v->device[1].plugged);
    sid.change(band::SET_SHARES_PORT, 1);
    b.pass(100);
    CHECK_EQ(sid.port, band::PORT_COPY);
    sid.say(band::MSG_KEYBOARD, pads);
    b.pass(50);
    b.main->view(*v, b.now);
    CHECK(v->device[1].plugged);

    sid.change(band::SET_SHARES_PORT, 0);
    b.pass(100);
    CHECK_EQ(sid.port, band::PORT_KEEP);
    sid.abilities = static_cast<uint16_t>(sid.abilities & ~band::CAN_SETTINGS);
    sid.start_again();
    b.pass(3000);
    CHECK(sid.place != 0);
    CHECK_EQ(sid.port, band::PORT_COPY);
}

TEST(an_unplugged_keyboard_holds_nothing)
{
    fake::Band b(1);
    b.gather();
    b.play(0x90, 60, 100);
    b.play(0xe0, 0, 100);  // and a bend, which holds as a key does
    b.pass(10);
    const int gones = b.units[0]->gones;
    b.main->let_go(b.now);
    b.main->keyboard(band::Keyboard(), b.now);
    b.pass(10);
    CHECK_EQ(b.units[0]->sounds(), 0);
    CHECK(!b.units[0]->keyboard.plugged);
    CHECK(b.units[0]->gones > gones);  // everything to rest, the bend too
    CHECK(!b.units[0]->keys.holding());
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

// A row that nobody can use, with its highest below its lowest, a span that is too wide or a kind
// from a later version, on the first page and on later ones. The main board has the rest of the
// list, does not ask for ever, and all the other rows work as if that one was not there
TEST(a_row_with_a_wrong_span_does_not_cost_the_rest_of_the_list)
{
    fake::Band b(1);
    fake::Unit &u = *b.units[0];
    for (int i = 0; i < 40; i++) {
        u.settings.push_back({static_cast<uint16_t>(100 + i), band::SETTING_VALUE, 0, 99, static_cast<uint16_t>(i), "More"});
    }
    const auto bad = [&](size_t at, uint8_t kind, int low, int high) {
        u.settings[at].kind = kind;
        u.settings[at].low = low;
        u.settings[at].high = high;
    };
    bad(2, band::SETTING_VALUE, 5, -5);
    bad(20, band::SETTING_VALUE, -20000, 20000);
    bad(21, band::SETTING_LEVEL + 1, 0, 9);
    bad(45, band::SETTING_VALUE, 1, 0);  // the last one
    b.gather();
    b.pass(2000);
    int count = 0;
    uint32_t list = 0;
    const Conductor::Row *const r = b.main->settings(1, count, list);
    if (!CHECK(r != nullptr) || !CHECK_EQ(count, 42)) {
        return;
    }
    for (int i = 0, k = 0; i < 46; i++) {
        if (i != 2 && i != 20 && i != 21 && i != 45) {
            CHECK_EQ(r[k].number, u.settings[i].number);
            CHECK_EQ(r[k++].value, u.settings[i].value);
        }
    }
    CHECK_EQ(b.main->bad_frames(), 0);
    const uint32_t sent = b.sent;
    b.pass(1000);
    CHECK(b.sent - sent < 10);  // PING, and no question for the list
    CHECK(b.main->change(1, u.settings[20].number, 1, b.now) == Conductor::Result::Refused);
    CHECK(b.main->change(1, 138, 77, b.now) == Conductor::Result::Ok);  // behind all but one of them
    u.change(130, 55);
    b.pass(1000);
    CHECK_EQ(u.value(138), 77);
    for (int i = 0; i < count; i++) {
        CHECK(r[i].number != 138 || r[i].value == 77);
        CHECK(r[i].number != 130 || r[i].value == 55);
    }
    // Nothing but such rows is no list, and no question for ever either
    for (fake::Setting &s : u.settings) {
        s.high = s.low - 1;
    }
    u.start_again();
    b.pass(2000);
    CHECK(b.view().unit[0].here);
    CHECK(b.main->settings(1, count, list) == nullptr);
    const uint32_t before = b.sent;
    b.pass(1000);
    CHECK(b.sent - before < 10);
}

// 2 below the lowest is 65534 on the radio. The other values of that message count all the same
TEST(a_value_above_all_there_are_does_not_cost_the_others)
{
    fake::Band b(1);
    b.gather();
    b.pass(1000);
    band::Values v = {};
    v.count = 3;
    v.at[0].number = 16, v.at[0].value = 1234;
    v.at[1].number = 17, v.at[1].value = 65534;
    v.at[2].number = 1, v.at[2].value = 20;
    b.units[0]->say(band::MSG_CHANGED, v);
    b.pass(100);
    CHECK_EQ(b.main->bad_frames(), 0);
    int count = 0;
    uint32_t list = 0;
    const Conductor::Row *const r = b.main->settings(1, count, list);
    if (CHECK(r != nullptr) && CHECK_EQ(count, 6)) {
        CHECK_EQ(r[0].value, 20);
        CHECK_EQ(r[3].value, 1234);
        CHECK_EQ(r[4].value, 72);  // the highest, as in a list
    }
}

// While the second page does not come nothing is saved from that instrument and nothing is set on
// it, also when it had a whole list before it was switched off and on
TEST(half_a_list_is_not_saved_from_and_gets_no_sounds)
{
    fake::Band b(1);
    fake::Unit &u = *b.units[0];
    for (int i = 0; i < 40; i++) {
        u.settings.push_back({static_cast<uint16_t>(4096 + i), band::SETTING_VALUE, 0, 99, 7, "More"});
    }
    const auto only_one_page = [&] {
        b.lose_type = band::MSG_SETTINGS;
        b.lose_skip = 1;
        b.lose_next = 1000000;
    };
    uint8_t kind = 0;
    static band::SetValue kept[Conductor::kMostRows];
    int sent = 0, count = 0;
    uint32_t era = 0, list = 0;
    const band::SetValue one = {4096, 0, 50};  // on the first page, so it is known already
    const auto half = [&] {
        CHECK(b.view().unit[0].here);
        CHECK_EQ(b.view().unit[0].list, 0);
        CHECK(b.main->settings(1, count, list) == nullptr);
        CHECK_EQ(b.main->song_values(1, u.id, kind, kept, Conductor::kMostRows), -1);
        CHECK(b.main->take_values(1, u.id, band::UNIT_SID, &one, 1, b.now, sent, era) == Conductor::Result::Gone);
        CHECK_EQ(sent, 0);
        CHECK(b.main->has_values(1, u.id, &one, 1));
        b.pass(500);
        CHECK_EQ(u.value(4096), 7);
        CHECK(b.main->change(1, 1, 99, b.now) == Conductor::Result::Ok);  // so the first page is there
    };
    only_one_page();
    b.gather();
    b.pass(1000);
    half();
    b.lose_next = 0;
    b.pass(6000);
    CHECK(b.main->song_values(1, u.id, kind, kept, Conductor::kMostRows) >= 40);
    only_one_page();
    u.start_again();
    b.pass(1500);
    half();
    b.lose_next = 0;
    b.pass(6000);
    CHECK(b.main->take_values(1, u.id, band::UNIT_SID, &one, 1, b.now, sent, era) == Conductor::Result::Ok);
    b.pass(500);
    CHECK_EQ(u.value(4096), 50);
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
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    CHECK(b.main->remove(2, b.now) == Result::Ok);
    b.pass(3500);
    CHECK(b.main->add(b.units[1]->id, b.now) == Result::Ok);
    b.pass(3500);
    CHECK_EQ(b.units[1]->place, 1);
    turn();
    CHECK_EQ(b.units[1]->value(16), 900);
    CHECK_EQ(b.units[1]->orders.size(), size_t{0});
    CHECK(b.main->add(b.units[0]->id, b.now) == Result::Ok);
    b.pass(3500);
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
    CHECK_EQ(b.main->figures(f, b.now), 1);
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
        b.pass(1500);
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
