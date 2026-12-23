/*
 * knobs_test.cpp
 * Description: PC tests of the knobs that belong to the main board itself
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "knobs.h"

#include <string.h>

#include <vector>

#include "band_protocol.h"
#include "test.h"

namespace {

using knobs::Added;
using knobs::Knob;
using knobs::Knobs;
using knobs::Mode;
using knobs::Source;
using knobs::Target;

struct World : knobs::Out {
    std::vector<Target> pressed;
    Setting setting = {band::SETTING_VALUE, 100, 50};
    bool known = true;
    int sets = 0;
    int bpm = 120;
    void press(const Knob &k) override { pressed.push_back(k.target); }
    bool about(const uint8_t *, uint16_t, Setting &s) override
    {
        s = setting;
        return known;
    }
    void set(const uint8_t *, uint16_t, uint16_t value) override
    {
        setting.value = value;
        sets++;
    }
    int tempo() override { return bpm; }
    void set_tempo(int tempo) override { bpm = tempo; }
};

Knob make(Source s, int number, Target t, int unit = 0, int setting = 0)
{
    Knob k = {};
    k.source = s;
    k.number = static_cast<uint8_t>(number);
    k.channel = 1;
    k.target = t;
    k.unit[5] = static_cast<uint8_t>(unit);
    k.setting = static_cast<uint16_t>(setting);
    knobs::set_defaults(k);
    return k;
}

}  // namespace

// Or a unit would stay muted for good
TEST(a_pad_that_was_held_is_let_go_with_the_keyboard)
{
    for (const int flags : {0, int{knobs::kReversed}}) {
        Knobs k;
        World w;
        w.setting = {band::SETTING_SWITCH, 1, static_cast<uint16_t>(flags ? 1 : 0)};
        Knob hold = make(Source::Key, 36, Target::Setting, 1, 2);
        hold.mode = Mode::Hold;
        hold.flags = static_cast<uint8_t>(flags);
        k.add(hold, false);
        Knob toggle = make(Source::Key, 37, Target::Setting, 1, 2);
        toggle.mode = Mode::Toggle;
        const int rest = w.setting.value;
        k.feed(0x90, 36, 100, w);
        CHECK_EQ(w.setting.value, 1 - rest);
        k.released(w);
        CHECK_EQ(w.setting.value, rest);
        const int sets = w.sets;
        k.released(w);
        CHECK_EQ(w.sets, sets);
        k.add(toggle, false);
        k.feed(0x90, 37, 100, w);
        CHECK_EQ(w.setting.value, 1 - rest);
        k.released(w);
        CHECK_EQ(w.setting.value, 1 - rest);  // that one was meant to stay
    }
}

// Its knob is removed, becomes another kind or goes to another control while it is held
TEST(a_pad_that_loses_its_knob_lets_go)
{
    for (int way = 0; way < 4; way++) {
        Knobs k;
        World w;
        w.setting = {band::SETTING_SWITCH, 1, 0};
        Knob hold = make(Source::Key, 36, Target::Setting, 1, 2);
        hold.mode = Mode::Hold;
        k.add(make(Source::Key, 36, Target::Run), false);
        k.add(hold, false);
        k.feed(0x90, 36, 100, w);
        CHECK_EQ(w.setting.value, 1);
        if (way == 0) {
            CHECK(k.remove(1, w));
        } else if (way == 1) {
            k.only(0, w);
        } else if (way == 2) {
            hold.mode = Mode::Toggle;
            CHECK(k.replace(1, hold, w) == Added::Ok);
        } else {
            k.learn(make(Source::Controller, 0, Target::Setting, 1, 2));
            k.feed(0xb0, 20, 127, w);
            k.feed(0xb0, 20, 0, w);
        }
        CHECK_EQ(w.setting.value, 0);
        const int sets = w.sets;
        k.feed(0x80, 36, 0, w);
        CHECK_EQ(w.sets, sets);
    }
    // Another end while it is held is no reason
    Knobs k;
    World w;
    Knob hold = make(Source::Key, 36, Target::Setting, 1, 16);
    hold.mode = Mode::Hold;
    k.add(hold, false);
    k.feed(0x90, 36, 100, w);
    hold.low = knobs::kFull / 4;
    CHECK(k.replace(0, hold, w) == Added::Ok);
    CHECK_EQ(w.setting.value, 100);
    k.feed(0x80, 36, 0, w);
    CHECK_EQ(w.setting.value, 25);
}

TEST(what_is_not_in_the_list_passes)
{
    Knobs k;
    World w;
    CHECK(!k.feed(0xb0, 20, 5, w));
    k.add(make(Source::Controller, 20, Target::Tempo), false);
    CHECK(k.feed(0xb0, 20, 5, w));
    CHECK(!k.feed(0xb0, 21, 5, w));
    CHECK(!k.feed(0xb1, 20, 5, w));  // pads often have a channel of their own
    CHECK(!k.feed(0x90, 20, 5, w));
    CHECK(!k.feed(0xe0, 20, 5, w));
    CHECK(!k.feed(0xd0, 20, 5, w));
    CHECK(!k.feed(0xc0, 20, 5, w));
}

TEST(a_button_acts_when_it_goes_down)
{
    Knobs k;
    World w;
    k.add(make(Source::Controller, 20, Target::Run), false);
    k.add(make(Source::Key, 36, Target::Unit, 2), false);
    for (const int v : {10, 90, 127, 100, 20, 80, 0}) {
        k.feed(0xb0, 20, static_cast<uint8_t>(v), w);
    }
    CHECK_EQ(w.pressed.size(), 2);
    k.feed(0x90, 36, 1, w);
    CHECK(k.feed(0x80, 36, 0, w));
    if (CHECK_EQ(w.pressed.size(), 3)) {
        CHECK(w.pressed[2] == Target::Unit);
    }
}

TEST(a_knob_picks_the_value_up)
{
    Knobs k;
    World w;
    k.add(make(Source::Controller, 20, Target::Setting, 1, 16), false);
    k.feed(0xb0, 20, 0, w);
    CHECK_EQ(w.sets, 0);
    CHECK(k.waiting(0));
    k.feed(0xb0, 20, 50, w);
    CHECK_EQ(w.sets, 0);
    k.feed(0xb0, 20, 90, w);
    CHECK_EQ(w.setting.value, 71);
    CHECK(!k.waiting(0));
    k.feed(0xb0, 20, 127, w);
    CHECK_EQ(w.setting.value, 100);
    w.setting.value = 3;  // somebody else
    k.feed(0xb0, 20, 100, w);
    CHECK_EQ(w.setting.value, 3);
    CHECK(k.waiting(0));
}

TEST(ranges_backwards_and_jumps)
{
    Knobs k;
    World w;
    Knob one = make(Source::Controller, 20, Target::Setting, 1, 16);
    one.low = knobs::kFull / 4;
    one.high = knobs::kFull / 2;
    one.flags = knobs::kJump | knobs::kReversed;
    k.add(one, false);
    w.setting.value = 99;
    k.feed(0xb0, 20, 0, w);
    CHECK_EQ(w.setting.value, 50);
    k.feed(0xb0, 20, 127, w);
    CHECK_EQ(w.setting.value, 25);
}

TEST(a_pad_switches_back_and_forth)
{
    Knobs k;
    World w;
    w.setting = {band::SETTING_SWITCH, 1, 0};
    k.add(make(Source::Key, 36, Target::Setting, 1, 2), false);
    CHECK(k.at(0).mode == Mode::Toggle);
    k.feed(0x90, 36, 100, w);
    CHECK_EQ(w.setting.value, 1);
    k.feed(0x80, 36, 0, w);
    CHECK_EQ(w.setting.value, 1);
    k.feed(0x90, 36, 100, w);
    CHECK_EQ(w.setting.value, 0);
    Knob hold = k.at(0);
    hold.mode = Mode::Hold;
    k.feed(0x80, 36, 0, w);
    CHECK(k.replace(0, hold, w) == Added::Ok);
    k.feed(0x90, 36, 100, w);
    CHECK_EQ(w.setting.value, 1);
    k.feed(0x80, 36, 0, w);
    CHECK_EQ(w.setting.value, 0);
}

TEST(a_setting_can_be_a_press_or_a_wheel)
{
    Knobs k;
    World w;
    w.setting = {band::SETTING_PRESS, 1, 0};
    k.add(make(Source::Controller, 20, Target::Setting, 1, 18), false);
    k.feed(0xb0, 20, 127, w);
    k.feed(0xb0, 20, 127, w);
    k.feed(0xb0, 20, 0, w);
    CHECK_EQ(w.sets, 1);
    w.setting = {band::SETTING_LEVEL, 100, 0};
    k.feed(0xb0, 20, 64, w);  // nothing to pick up
    CHECK_EQ(w.setting.value, 50);
}

TEST(a_unit_that_is_away_is_left_alone)
{
    Knobs k;
    World w;
    w.known = false;
    k.add(make(Source::Controller, 20, Target::Setting, 1, 16), false);
    for (const int v : {0, 64, 127}) {
        CHECK(k.feed(0xb0, 20, static_cast<uint8_t>(v), w));
    }
    CHECK_EQ(w.sets, 0);
}

TEST(a_knob_for_the_tempo)
{
    Knobs k;
    World w;
    k.add(make(Source::Controller, 20, Target::Tempo), false);
    k.feed(0xb0, 20, 0, w);
    CHECK_EQ(w.bpm, 120);
    k.feed(0xb0, 20, 64, w);
    CHECK_EQ(w.bpm, 120);
    k.feed(0xb0, 20, 127, w);
    CHECK_EQ(w.bpm, 180);
    k.feed(0xb0, 20, 0, w);
    CHECK_EQ(w.bpm, 60);
}

TEST(learning_takes_the_next_thing)
{
    Knobs k;
    World w;
    k.learn(make(Source::Controller, 0, Target::Unit, 3));
    CHECK(k.feed(0x92, 40, 100, w));
    CHECK(k.learning());
    CHECK_EQ(k.learning_key(), 40);
    CHECK(k.feed(0x82, 40, 0, w));
    CHECK(!k.learning());
    CHECK_EQ(k.learned(), 1);
    if (!CHECK_EQ(k.count(), 1)) {
        return;
    }
    CHECK_EQ(k.at(0).channel, 3);
    CHECK_EQ(k.at(0).number, 40);
    CHECK(w.pressed.empty());
    k.feed(0x92, 40, 100, w);
    CHECK_EQ(w.pressed.size(), 1);
    // Another one for the same
    k.learn(make(Source::Controller, 0, Target::Unit, 3));
    CHECK(!k.feed(0x80, 41, 0, w));  // was down before
    CHECK(k.learning());
    k.feed(0xb0, 22, 127, w);
    CHECK_EQ(k.count(), 1);
    CHECK_EQ(k.at(0).number, 22);
    k.learn(make(Source::Controller, 0, Target::Setting, 1, 16));
    k.feed(0xb0, 23, 64, w);
    CHECK(k.at(1).mode == Mode::Knob);
    CHECK_EQ(k.at(1).high, knobs::kFull);
    w.setting.value = 50;
    k.learn(make(Source::Controller, 0, Target::Setting, 1, 16));
    k.feed(0xb0, 24, 63, w);
    CHECK_EQ(w.sets, 0);  // looking for a knob changes nothing
    k.feed(0xb0, 24, 65, w);
    CHECK_EQ(w.setting.value, 51);  // and it goes on from there
}

TEST(learning_leaves_all_notes_off_alone)
{
    World w;
    Knobs k;
    k.learn(make(Source::Controller, 0, Target::Tempo));
    for (int n = 120; n < 128; n++) {  // some keyboards send these on their own
        CHECK(!k.feed(0xb0, n, 0, w));
        CHECK(!k.feed(0xb0, n, 127, w));
    }
    CHECK(k.learning());
    k.feed(0xb0, 119, 20, w);
    CHECK(!k.learning());
}

TEST(one_knob_can_move_several_things)
{
    Knobs k;
    World w;
    for (int i = 0; i < knobs::kMaxPerSource; i++) {
        CHECK(k.add(make(Source::Controller, 20, Target::Setting, 1, 16 + i), true) == Added::Ok);
    }
    CHECK(k.add(make(Source::Controller, 20, Target::Setting, 1, 99), true) == Added::TooMany);
    k.only(3, w);
    CHECK_EQ(k.count(), 1);
    CHECK_EQ(k.at(0).setting, 19);
    CHECK(!k.remove(1, w));
    CHECK(!k.remove(-1, w));
    k.only(5, w);
    CHECK(k.remove(0, w));
    CHECK_EQ(k.count(), 0);
}

TEST(there_is_room_for_64)
{
    Knobs k;
    World w;
    for (int i = 0; i < knobs::kMaxKnobs; i++) {
        CHECK(k.add(make(Source::Controller, i, Target::Setting, 1, 16 + i), true) == Added::Ok);
    }
    CHECK(k.add(make(Source::Controller, 100, Target::Tempo), true) == Added::Full);
    CHECK(k.add(make(Source::Controller, 100, Target::Setting, 1, 16), true) == Added::Ok);  // takes its place
    CHECK_EQ(k.count(), knobs::kMaxKnobs);
    CHECK(k.replace(0, k.at(1), w) == Added::Useless);  // twice the same
}

TEST(stored_nonsense_is_put_right_or_left_out)
{
    test::Random r(7);
    Knobs k;
    World w;
    Knob list[knobs::kMaxKnobs];
    int kept = 0;
    for (int round = 0; round < 300; round++) {
        for (Knob &one : list) {
            uint8_t raw[sizeof one];
            for (uint8_t &b : raw) {
                b = r.below(2) ? r.byte() : static_cast<uint8_t>(r.below(4));
            }
            memcpy(&one, raw, sizeof one);
        }
        k.load(list, knobs::kMaxKnobs);
        kept += k.count();
        for (int i = 0; i < k.count(); i++) {
            const Knob &one = k.at(i);
            CHECK(one.target < Target::Count && one.number < 128);
            CHECK(one.target != Target::Tempo || (one.low >= knobs::kSlowest && one.high <= knobs::kFastest));
            CHECK(one.low >= 0 && one.low <= one.high);
            CHECK(memchr(one.name, 0, sizeof one.name) != nullptr);
            k.feed(static_cast<uint8_t>(0xb0 | r.below(16)), one.number, r.byte() & 127, w);
        }
    }
    CHECK(kept > 100);
    Knob none = make(Source::Controller, 1, Target::Unit, 0);
    CHECK(!knobs::clean(none));
    none.unit[0] = 1;
    CHECK(knobs::clean(none));
    none = make(Source::Bend, 0, Target::Tempo);
    CHECK(!knobs::clean(none));
}

TEST(names_of_targets)
{
    for (int i = 0; i < static_cast<int>(Target::Count); i++) {
        Target t;
        CHECK(knobs::from_name(knobs::name_of(static_cast<Target>(i)), t) && t == static_cast<Target>(i));
    }
    Target t;
    CHECK(!knobs::from_name("field", t));
}
