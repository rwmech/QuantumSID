/*
 * devices_test.cpp
 * Description: PC tests of several MIDI devices at the main board, with made-up ones: parts of a
 *              keyboard, layers, a transpose, ends that go where the starts went, and setups that
 *              do not fit
 * Status: complete
 * Required: devices.h, fake_band.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "devices.h"

#include <algorithm>
#include <initializer_list>
#include <vector>

#include "fake_band.h"

namespace {

devices::Target to(const fake::Unit &u, int transpose = 0)
{
    devices::Target t = {};
    memcpy(t.id, u.id, sizeof t.id);
    t.transpose = static_cast<int8_t>(transpose);
    return t;
}

devices::Target chosen()
{
    devices::Target t = {};
    t.chosen = 1;
    return t;
}

devices::Setup one(std::initializer_list<devices::Target> targets, uint8_t low = 0, uint8_t high = 127)
{
    devices::Setup s = {};
    s.parts = 1;
    s.part[0].low = low;
    s.part[0].high = high;
    for (const devices::Target &t : targets) {
        s.part[0].target[s.part[0].count++] = t;
    }
    return s;
}

int starts(const fake::Unit &u, uint8_t note)
{
    return static_cast<int>(std::count_if(u.heard.begin(), u.heard.end(),
                                          [&](const fake::Bytes &m) { return (m[0] & 0xf0) == 0x90 && m[1] == note && m[2]; }));
}

void plug(fake::Band &b, int d)
{
    const band::Keyboard pads = {true, 0x1234, static_cast<uint16_t>(0x9abc + d), "Example Pads"};
    b.main->device(d, pads, b.now);
}

bool came(const fake::Unit &u, fake::Bytes m) { return std::find(u.heard.begin(), u.heard.end(), m) != u.heard.end(); }

}  // namespace

TEST(a_setup_that_does_not_fit_is_refused)
{
    const devices::Setup good = one({chosen()});
    devices::Setup s = good;
    CHECK(devices::clean(s));
    s.part[0].target[2].transpose = 5;  // behind the last one, so nothing
    CHECK(devices::clean(s));
    CHECK_EQ(s.part[0].target[2].transpose, 0);

    std::vector<devices::Setup> bad;
    s = good;
    s.parts = 0;
    bad.push_back(s);
    s.parts = devices::kParts + 1;
    bad.push_back(s);
    s = good;
    s.part[0].low = 70;
    s.part[0].high = 60;
    bad.push_back(s);
    s = good;
    s.part[0].high = 128;
    bad.push_back(s);
    s = good;  // full, and then one more that is not there
    s.part[0].count = devices::kTargets;
    for (int t = 1; t < devices::kTargets; t++) {
        s.part[0].target[t] = {0, {0xa0, 0xb0, 0xc0, 0, 9, static_cast<uint8_t>(t)}, 0};
    }
    devices::Setup full = s;
    CHECK(devices::clean(full));
    s.part[0].count = devices::kTargets + 1;
    bad.push_back(s);
    s = good;
    s.part[0].target[0].transpose = devices::kMostTranspose + 1;
    bad.push_back(s);
    s.part[0].target[0].transpose = -devices::kMostTranspose - 1;
    bad.push_back(s);
    s = good;
    s.part[0].target[0].id[5] = 1;  // chosen, and an instrument too
    bad.push_back(s);
    s = good;
    s.part[0].target[0].chosen = 0;  // nobody
    bad.push_back(s);
    s = good;
    s.part[0].target[0].chosen = 2;
    bad.push_back(s);
    s = good;
    s.part[0].count = 2;
    s.part[0].target[1] = chosen();  // twice
    bad.push_back(s);
    s = good;  // two parts that overlap
    s.parts = 2;
    s.part[0].high = 60;
    s.part[1] = s.part[0];
    s.part[1].low = 60;
    s.part[1].high = 127;
    bad.push_back(s);
    s.part[1].low = 61;
    devices::Setup fine = s;
    CHECK(devices::clean(fine));
    s.part[0].low = 61;  // not sorted
    s.part[0].high = 127;
    s.part[1].low = 0;
    s.part[1].high = 60;
    bad.push_back(s);
    for (devices::Setup b : bad) {
        CHECK(!devices::clean(b));
        CHECK_EQ(memcmp(&b, &good, sizeof b), 0);
    }

    fake::Band band(1);
    band.gather();
    devices::Setup b = bad[0];
    CHECK(band.main->plays(0, b, band.now) == Conductor::Result::Refused);
    CHECK(band.main->plays(-1, good, band.now) == Conductor::Result::Refused);
    CHECK(band.main->plays(Conductor::kDevices, good, band.now) == Conductor::Result::Refused);
    const uint8_t msg[3] = {0x90, 60, 100};
    band.main->key(-1, msg, 3, band.now);
    band.main->key(Conductor::kDevices, msg, 3, band.now);
    band.main->let_go(Conductor::kDevices, band.now);
    band.pass(100);
    CHECK_EQ(band.units[0]->sounds(), 0);
}

TEST(a_split_keyboard_plays_two_instruments)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &low = *b.units[0], &high = *b.units[1];
    devices::Setup s = one({to(low, -12)}, 0, 59);
    s.parts = 2;
    s.part[1].low = 60;
    s.part[1].high = 127;
    s.part[1].count = 1;
    s.part[1].target[0] = to(high);
    CHECK(b.main->plays(0, s, b.now) == Conductor::Result::Ok);
    b.play(0x90, 48, 100);
    b.play(0x90, 72, 90);
    b.pass(100);
    CHECK(low.sounding[0][36]);
    CHECK(high.sounding[0][72]);
    CHECK_EQ(low.sounds(), 1);
    CHECK_EQ(high.sounds(), 1);
    b.play(0x80, 48, 0);
    b.play(0x90, 72, 0);
    b.pass(100);
    CHECK_EQ(low.sounds() + high.sounds(), 0);
    CHECK_EQ(b.view().device[0].plays.parts, 2);
}

TEST(a_layered_key_plays_both_and_ends_on_both)
{
    fake::Band b(3);
    b.gather();
    fake::Unit &flute = *b.units[0], &piano = *b.units[1];
    CHECK(b.main->plays(0, one({to(flute, 12), to(piano)}), b.now) == Conductor::Result::Ok);
    b.play(0x90, 60, 100);
    b.play(0xb0, 64, 127);
    b.pass(100);
    CHECK(flute.sounding[0][72]);
    CHECK(piano.sounding[0][60]);
    CHECK(came(flute, {0xb0, 64, 127}));
    CHECK(came(piano, {0xb0, 64, 127}));
    CHECK_EQ(b.units[2]->sounds(), 0);
    b.play(0x80, 60, 0);
    b.pass(100);
    CHECK_EQ(flute.sounds() + piano.sounds(), 0);
}

// The review of 255e9bc: a key pressed again while it sounds goes where it went first, also when
// the setup has changed in between. Else the first one never gets its end
TEST(a_key_pressed_again_after_a_change_ends_where_it_began)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &first = *b.units[0], &second = *b.units[1];
    CHECK(b.main->plays(0, one({to(first)}), b.now) == Conductor::Result::Ok);
    b.play(0x90, 60, 100);
    b.pass(50);
    CHECK(first.sounding[0][60]);
    CHECK(b.main->plays(0, one({to(second)}), b.now) == Conductor::Result::Ok);
    b.play(0x90, 60, 90);  // without letting go, as some pads do
    b.pass(50);
    b.play(0x80, 60, 0);
    b.pass(100);
    CHECK_EQ(first.sounds(), 0);
    CHECK_EQ(second.sounds(), 0);
}

// Pressure on one key goes where the key goes, moved as the key is
TEST(pressure_on_a_key_is_moved_with_the_key)
{
    fake::Band b(3);
    b.gather();
    fake::Unit &flute = *b.units[0], &piano = *b.units[1];
    CHECK(b.main->plays(0, one({to(flute, 12), to(piano)}), b.now) == Conductor::Result::Ok);
    b.play(0x90, 60, 100);
    b.play(0xa0, 60, 50);
    b.pass(100);
    CHECK(came(flute, {0xa0, 72, 50}));
    CHECK(came(piano, {0xa0, 60, 50}));
    CHECK(!came(flute, {0xa0, 60, 50}));
    CHECK(b.units[2]->heard.empty());
    b.play(0x80, 60, 0);
    b.pass(100);
}

// The one you play and the same one by name in one part: one note, and it is not cut when
// another one is chosen, since the fixed one still plays it
TEST(the_chosen_one_and_the_same_one_fixed_are_one_note)
{
    for (const bool chosen_first : {true, false}) {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        b.main->choose(first.place, b.now);
        const devices::Setup s = chosen_first ? one({chosen(), to(first)}) : one({to(first), chosen()});
        CHECK(b.main->plays(0, s, b.now) == Conductor::Result::Ok);
        b.play(0x90, 60, 100);
        b.pass(50);
        CHECK_EQ(starts(first, 60), 1);
        b.main->choose(second.place, b.now);
        b.pass(100);
        CHECK(first.sounding[0][60]);
        b.play(0x80, 60, 0);
        b.pass(100);
        CHECK_EQ(first.sounds() + second.sounds(), 0);
    }
}

// The same instrument twice, an octave apart, is a layer like any other
TEST(an_instrument_can_be_layered_with_itself)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    CHECK(b.main->plays(0, one({to(u), to(u, 12)}), b.now) == Conductor::Result::Ok);
    CHECK(b.main->plays(0, one({to(u), to(u)}), b.now) == Conductor::Result::Refused);  // that is the same twice
    CHECK(b.main->plays(0, one({to(u), to(u, 12)}), b.now) == Conductor::Result::Ok);
    b.play(0x90, 60, 100);
    b.pass(50);
    CHECK(u.sounding[0][60]);
    CHECK(u.sounding[0][72]);
    b.play(0x80, 60, 0);
    b.pass(100);
    CHECK_EQ(u.sounds(), 0);
}

// Unplugged before it was let go: what it held ends all the same, the bend too
TEST(a_device_told_unplugged_first_lets_go_too)
{
    for (const bool let_go_first : {false, true}) {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        b.main->choose(first.place, b.now);
        const band::Keyboard pads = {true, 0x1234, 0x9abc, "Example Pads"};
        b.main->device(1, pads, b.now);
        CHECK(b.main->plays(1, one({to(second)}), b.now) == Conductor::Result::Ok);
        b.play_on(1, 0x90, 36, 120);
        b.play_on(1, 0xe0, 0, 100);
        b.pass(50);
        CHECK(second.sounding[0][36]);
        const int gones = second.gones;
        if (let_go_first) {
            b.main->let_go(1, b.now);
        }
        b.main->device(1, band::Keyboard(), b.now);  // and else nobody lets go
        b.pass(100);
        CHECK_EQ(second.sounds(), 0);
        CHECK(second.gones > gones);
        CHECK(!second.keys.holding());
        b.play_on(1, 0x90, 38, 120);  // nothing is plugged in there now
        b.pass(50);
        CHECK_EQ(second.sounds() + first.sounds(), 0);
    }
}

TEST(a_second_device_plays_its_own_instrument)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &first = *b.units[0], &second = *b.units[1];
    b.main->choose(first.place, b.now);
    band::Keyboard pads = {true, 0x1234, 0x9abc, "Example Pads"};
    b.main->device(1, pads, b.now);
    CHECK(b.main->plays(1, one({to(second)}), b.now) == Conductor::Result::Ok);
    b.play_on(1, 0x99, 36, 120);
    b.play(0x90, 60, 100);
    b.pass(100);
    CHECK(second.sounding[9][36]);
    CHECK(!first.sounding[9][36]);
    CHECK(first.sounding[0][60]);
    CHECK(!second.sounding[0][60]);
    CHECK(b.view().device[1].plugged);
    CHECK_EQ(strcmp(b.view().device[1].name, "Example Pads"), 0);
    CHECK_EQ(first.keyboard.vendor, 0);  // the chosen one loads the knobs of the keyboard only
    b.play_on(1, 0x89, 36, 0);
    b.play(0x80, 60, 0);
    b.pass(100);
    CHECK_EQ(first.sounds() + second.sounds(), 0);
}

TEST(the_end_of_a_key_goes_where_its_start_went)
{
    for (const bool by_choosing : {false, true}) {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        b.main->choose(first.place, b.now);
        b.play(0x90, 60, 100);
        b.pass(100);
        CHECK(first.sounding[0][60]);
        if (by_choosing) {
            b.main->choose(second.place, b.now);  // the one that had the keyboard lets go
            b.pass(100);
            CHECK_EQ(first.sounds(), 0);
        } else {
            CHECK(b.main->plays(0, one({to(second)}), b.now) == Conductor::Result::Ok);
            b.pass(100);
            CHECK(first.sounding[0][60]);  // still held
        }
        second.heard.clear();
        b.play(0x80, 60, 0);
        b.pass(100);
        CHECK_EQ(first.sounds(), 0);
        CHECK_EQ(second.sounds(), 0);
        CHECK(second.heard.empty());
        b.play(0x90, 62, 100);  // the next one goes to the new one
        b.pass(100);
        CHECK(second.sounding[0][62]);
        CHECK(!first.sounding[0][62]);
    }
}

TEST(a_note_ends_when_the_last_device_lets_go_of_it)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    plug(b, 1);
    b.main->plays(1, one({chosen()}), b.now);
    b.play(0x90, 60, 100);
    b.play_on(1, 0x90, 60, 90);
    b.pass(100);
    b.play(0x80, 60, 0);
    b.pass(100);
    CHECK(u.sounding[0][60]);
    b.play_on(1, 0x80, 60, 0);
    b.pass(100);
    CHECK_EQ(u.sounds(), 0);
}

TEST(a_device_that_goes_leaves_the_keys_of_the_others)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    plug(b, 1);
    b.main->plays(1, one({chosen()}), b.now);
    b.play(0x90, 60, 100);
    b.play_on(1, 0x90, 64, 90);
    b.play_on(1, 0xb0, 64, 127);
    b.pass(100);
    CHECK_EQ(u.sounds(), 2);
    b.main->let_go(1, b.now);
    b.pass(100);
    CHECK(u.sounding[0][60]);
    CHECK(!u.sounding[0][64]);
    CHECK(came(u, {0xb0, 64, 0}));
    b.main->let_go(0, b.now);  // and the last one lets go of everything
    b.pass(100);
    CHECK_EQ(u.sounds(), 0);
}

TEST(knobs_of_a_second_device_go_only_where_it_is_the_first)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &first = *b.units[0], &second = *b.units[1];
    b.main->choose(first.place, b.now);
    const band::Keyboard pads = {true, 0x1234, 0x9abc, "Example Pads"};
    b.main->device(1, pads, b.now);
    b.main->plays(1, one({chosen()}), b.now);
    b.play_on(1, 0xb0, 74, 33);
    b.play_on(1, 0xe0, 0, 80);
    b.pass(100);
    CHECK(!came(first, {0xb0, 74, 33}));  // the keyboard is the first there, and its map counts
    CHECK(came(first, {0xe0, 0, 80}));    // a wheel is part of playing
    b.main->plays(1, one({to(second)}), b.now);
    b.play_on(1, 0xb0, 74, 34);
    b.pass(100);
    CHECK(came(second, {0xb0, 74, 34}));
    CHECK(!came(first, {0xb0, 74, 34}));
}

TEST(a_drop_gives_back_to_every_instrument_of_a_layer)
{
    for (const bool off : {false, true}) {  // out of reach, or switched off and on
    fake::Band b(2);
    b.gather();
    fake::Unit &flute = *b.units[0], &piano = *b.units[1];
    b.main->plays(0, one({to(flute, 12), to(piano)}), b.now);
    b.play(0x90, 60, 100);
    b.play(0xb0, 64, 127);
    b.pass(200);
    (off ? piano.on : piano.near) = false;
    b.pass(2000);
    if (off) {
        piano.start_again();
    }
    piano.heard.clear();
    piano.on = piano.near = true;
    b.pass(3500);
    CHECK(piano.sounding[0][60]);
    CHECK_EQ(piano.sounds(), 1);
    CHECK(flute.sounding[0][72]);
    CHECK_EQ(starts(piano, 60), 1);
    CHECK_EQ(starts(flute, 72), 1);
    CHECK(came(piano, {0xb0, 64, 127}));
    CHECK_EQ(piano.again + flute.again, 0);
    b.play(0x80, 60, 0);
    b.pass(300);
    CHECK_EQ(piano.sounds() + flute.sounds(), 0);
    }
}

TEST(choosing_another_leaves_what_another_device_plays_there)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &first = *b.units[0], &second = *b.units[1];
    b.main->choose(first.place, b.now);
    plug(b, 1);
    b.main->plays(1, one({to(first)}), b.now);
    b.play(0x90, 60, 100);
    b.play_on(1, 0x90, 64, 100);
    b.pass(100);
    CHECK_EQ(first.sounds(), 2);
    b.main->choose(second.place, b.now);
    b.pass(100);
    CHECK(!first.sounding[0][60]);
    CHECK(first.sounding[0][64]);
    b.play_on(1, 0x80, 64, 0);
    b.pass(100);
    CHECK_EQ(first.sounds(), 0);
}

TEST(a_transpose_out_of_midi_plays_nothing)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    b.main->plays(0, one({to(u, 48)}), b.now);
    b.play(0x90, 100, 100);
    b.play(0x90, 79, 100);
    b.pass(100);
    CHECK_EQ(u.sounds(), 1);
    CHECK(u.sounding[0][127]);
    b.play(0x80, 100, 0);
    b.play(0x80, 79, 0);
    b.pass(100);
    CHECK_EQ(u.sounds(), 0);
}

TEST(keys_of_one_that_is_removed_are_forgotten)
{
    fake::Band b(2);
    b.gather();
    fake::Unit &first = *b.units[0], &second = *b.units[1];
    b.main->choose(first.place, b.now);
    plug(b, 1);
    b.main->plays(1, one({to(second)}), b.now);
    b.play_on(1, 0x90, 60, 100);
    b.pass(100);
    CHECK(second.sounding[0][60]);
    const int place = second.place;
    CHECK(b.main->remove(place, b.now) == Conductor::Result::Ok);
    b.pass(3000);
    CHECK_EQ(second.sounds(), 0);
    // Nothing goes to the next one at that place, and the key ends nowhere
    b.play_on(1, 0x80, 60, 0);
    b.play_on(1, 0x90, 61, 100);
    b.pass(100);
    CHECK_EQ(first.sounds(), 0);
}

TEST(more_keys_than_anybody_holds_hang_nowhere)
{
    fake::Band b(1);
    b.gather();
    fake::Unit &u = *b.units[0];
    for (int i = 0; i < Hands::kNotes + 8; i++) {
        b.play(0x90, static_cast<uint8_t>(20 + i), 100);
        b.pass(5);
    }
    b.pass(100);
    CHECK(u.sounds() <= Hands::kNotes);
    for (int i = 0; i < Hands::kNotes + 8; i++) {
        b.play(0x80, static_cast<uint8_t>(20 + i), 0);
    }
    b.pass(300);
    CHECK_EQ(u.sounds(), 0);
}

// The review of 88a6300: a key held since before a change of the setup sounds on an instrument
// that the 120 or 123 no longer goes to. All notes off ends it there with a note off
TEST(all_notes_off_after_a_change_ends_where_the_key_began)
{
    for (const uint8_t cc : {120, 123}) {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        CHECK(b.main->plays(0, one({to(first)}), b.now) == Conductor::Result::Ok);
        b.play(0x90, 60, 100);
        b.pass(50);
        CHECK(first.sounding[0][60]);
        CHECK(b.main->plays(0, one({to(second)}), b.now) == Conductor::Result::Ok);
        b.play(0xb0, cc, 0);
        b.pass(100);
        b.play(0x80, 60, 0);  // ends nothing any more
        b.pass(100);
        if (!CHECK_EQ(first.sounds(), 0)) {
            printf("    cc %d: 60 hangs on the first\n", cc);
        }
        CHECK_EQ(second.sounds(), 0);
    }
}

// What was worked out from a view outside the lock goes only to the device the view had
TEST(a_device_is_known_by_what_it_is)
{
    fake::Band b(1);
    b.gather();
    plug(b, 1);
    Conductor::View v;
    b.main->view(v, b.now);
    CHECK(b.main->still(1, v.device[1]) && b.main->still(0, v.device[0]) && b.main->still(2, v.device[2]));
    const band::Keyboard other = {true, 0x1234, 0x0042, "Example Pads"};  // another product
    b.main->device(1, other, b.now);
    CHECK(!b.main->still(1, v.device[1]));
    plug(b, 1);
    CHECK(b.main->still(1, v.device[1]));
    Conductor::View::Device gone = v.device[1];  // seen when the place was empty
    gone.plugged = false;
    CHECK(!b.main->still(1, gone));
    band::Keyboard renamed = {true, 0x1234, static_cast<uint16_t>(0x9abc + 1), "Example Keys"};
    b.main->device(1, renamed, b.now);
    CHECK(!b.main->still(1, v.device[1]));
    b.main->device(1, band::Keyboard{}, b.now);  // unplugged
    CHECK(!b.main->still(1, v.device[1]));
    CHECK(!b.main->still(-1, v.device[0]) && !b.main->still(Conductor::kDevices, v.device[0]));
}

// All notes off from a device that plays elsewhere now leaves a note that another device still
// holds where the key began: no note off goes there for it
TEST(all_notes_off_after_a_change_leaves_the_note_another_device_holds)
{
    for (const uint8_t cc : {120, 123}) {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        plug(b, 1);
        CHECK(b.main->plays(0, one({to(first)}), b.now) == Conductor::Result::Ok);
        CHECK(b.main->plays(1, one({to(first)}), b.now) == Conductor::Result::Ok);
        b.play(0x90, 60, 100);
        b.play_on(1, 0x90, 60, 90);
        b.pass(50);
        CHECK(b.main->plays(0, one({to(second)}), b.now) == Conductor::Result::Ok);
        b.play(0xb0, cc, 0);
        b.pass(100);
        CHECK(first.sounding[0][60]);
        b.play_on(1, 0x80, 60, 0);
        b.pass(100);
        CHECK_EQ(first.sounds(), 0);
    }
}

namespace {

// The last value of a control that came to u: status without the channel, and d1 for a CC
int last_of(const fake::Unit &u, uint8_t kind, uint8_t d1 = 0)
{
    int value = -1;
    for (const fake::Bytes &m : u.heard) {
        if ((m[0] & 0xf0) != kind || (kind == 0xb0 && m[1] != d1)) {
            continue;
        }
        value = kind == 0xe0 ? (m[1] | m[2] << 7) : kind == 0xd0 ? m[1] : m[2];
    }
    return value;
}

}  // namespace

// A setup changes what a device plays while its pedal, wheels and pressure are held: they are put
// back where it no longer plays, also while a key of it still sounds there. Where another device
// plays only the pedal and the wheel go back, and the pedal not while that one holds its own
TEST(what_a_device_holds_goes_back_where_it_plays_no_more)
{
    {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        CHECK(b.main->plays(0, one({to(first)}), b.now) == Conductor::Result::Ok);
        b.play(0xb0, 64, 127);
        b.play(0xe0, 0, 100);
        b.play(0xb0, 1, 80);
        b.play(0xd0, 70, 0);
        b.play(0x90, 60, 100);
        b.pass(50);
        CHECK(b.main->plays(0, one({to(second)}), b.now) == Conductor::Result::Ok);
        b.pass(50);
        CHECK(first.sounding[0][60]);  // the key goes on where it went
        CHECK_EQ(last_of(first, 0xb0, 64), 0);
        CHECK_EQ(last_of(first, 0xe0), 0x2000);
        CHECK_EQ(last_of(first, 0xb0, 1), 0);
        CHECK_EQ(last_of(first, 0xd0), 0);
        b.play(0x80, 60, 0);
        b.play(0xb0, 64, 0);
        b.pass(200);
        CHECK_EQ(first.sounds(), 0);
        CHECK_EQ(last_of(second, 0xb0, 64), 0);
    }
    {
        fake::Band b(2);
        b.gather();
        fake::Unit &first = *b.units[0], &second = *b.units[1];
        plug(b, 1);
        CHECK(b.main->plays(0, one({to(first)}), b.now) == Conductor::Result::Ok);
        CHECK(b.main->plays(1, one({to(first)}), b.now) == Conductor::Result::Ok);
        b.play_on(1, 0xb0, 64, 127);
        b.play(0xb0, 64, 127);
        b.play(0xe0, 0, 100);
        b.play(0xb0, 1, 80);
        b.pass(50);
        CHECK(b.main->plays(0, one({to(second)}), b.now) == Conductor::Result::Ok);
        b.pass(50);
        CHECK_EQ(last_of(first, 0xb0, 64), 127);  // the pedal of the other stays down
        CHECK_EQ(last_of(first, 0xe0), 100 << 7);  // with another player there the bend stays
        CHECK_EQ(last_of(first, 0xb0, 1), 0);
    }
}
