/*
 * mapping_test.cpp
 * Description: PC tests for mapping.cpp: what knobs, pads, wheels and aftertouch do
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo, common/
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "mapping.h"

#include <string.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "test.h"

using namespace mapping;

namespace {

struct Log : Out {
    struct Msg {
        int status, d1, d2;
    };
    std::vector<Msg> sent;
    std::vector<Target> pressed;
    int value[4] = {128, 0, 0, 0};  // volume, chip, curve, transpose
    int sets = 0;
    int raised[4] = {};  // Field of part 0 to 2, Volume
    int laters = 0;

    static int index(Target t) { return static_cast<int>(t) - static_cast<int>(Target::Volume); }
    void module(uint8_t s, uint8_t a, uint8_t b) override { sent.push_back({s, a, b}); }
    int get(Target t) override { return value[index(t)]; }
    void set(Target t, int v) override
    {
        value[index(t)] = v;
        sets++;
    }
    void lifted(Target t, int part, int total) override { raised[t == Target::Volume ? 3 : part] = total; }
    void press(const Map &m) override { pressed.push_back(m.target); }
    void later() override { laters++; }

    bool last(int s, int a, int b) const
    {
        return !sent.empty() && sent.back().status == s && sent.back().d1 == a && sent.back().d2 == b;
    }
};

Map make(Source s, int number, Target t, Mode mode = Mode::Knob, const char *field = "", int part = 0)
{
    Map m = {};
    m.source = s;
    m.number = number;
    m.target = t;
    m.mode = mode;
    m.part = part;
    strncpy(m.name, field, kNameLen - 1);
    set_defaults(m);
    return m;
}

Map knob(int number, Target t, const char *field = "", int part = 0)
{
    return make(Source::Controller, number, t, Mode::Knob, field, part);
}

struct Rig {
    Mapper m;
    Log out;
    Rig()
    {
        Map maps[kMaxMaps];
        m.load(maps, standard(maps), out);
        out.sent.clear();
    }
    bool send(int s, int a, int b, bool heard = true) { return m.feed(s, a, b, heard, out); }
};

}  // namespace

TEST(standard_profile)
{
    Rig r;
    CHECK_EQ(r.m.count(), 7);
    r.send(0xb0, 1, 127);
    CHECK(r.out.last(0xb0, 1, 127));
    r.send(0xb0, 1, 0);
    CHECK(r.out.last(0xb0, 1, 0));
    r.send(0xd3, 64, 0);
    CHECK(r.out.last(0xb3, 1, 64));
    for (int v : {0, 1, 63, 64, 100, 127}) {  // the module gets exactly what the keyboard sent
        for (int n : {7, 64, 71, 74}) {
            r.send(0xb5, n, v);
            CHECK(r.out.last(0xb5, n, v));
        }
        r.send(0xe2, v, 127 - v);
        CHECK(r.out.last(0xe2, v, 127 - v));
    }
    r.out.sent.clear();
    CHECK(!r.send(0xb0, 20, 5));
    CHECK(!r.send(0xb0, 74, 5, false));  // another channel than the one listened to
    CHECK(r.out.sent.empty());
}

TEST(listens_only_to_what_it_uses)
{
    Rig r;
    CHECK(!r.m.listens(0x90, 60));
    CHECK(r.m.listens(0xb0, 74));
    CHECK(!r.m.listens(0xb0, 75));
    CHECK(r.m.listens(0xd0, 0));
    r.m.add(make(Source::Key, 36, Target::Panic), false, r.out);
    CHECK(r.m.listens(0x99, 36));
    CHECK(r.m.listens(0x89, 36));
    CHECK(!r.m.listens(0x99, 37));
    r.m.learn(knob(0, Target::Volume));
    CHECK(r.m.listens(0x90, 60));
    r.m.stop_learning();
    CHECK(!r.m.listens(0x90, 60));
}

TEST(wheel_and_touch_add_up_and_come_back)
{
    Rig r;
    r.send(0xb0, 1, 40);
    r.send(0xd0, 30, 0);
    CHECK(r.out.last(0xb0, 1, 70));
    r.send(0xd0, 127, 0);
    CHECK(r.out.last(0xb0, 1, 127));  // not more than there is
    r.send(0xb0, 1, 0);
    r.send(0xd0, 0, 0);
    CHECK(r.out.last(0xb0, 1, 0));
}

TEST(per_key_touch_counts_the_hardest)
{
    Rig r;
    r.send(0xa0, 60, 50);
    CHECK(r.out.last(0xb0, 1, 50));
    r.send(0xa0, 64, 80);
    CHECK(r.out.last(0xb0, 1, 80));
    const size_t n = r.out.sent.size();
    r.send(0xa0, 60, 70);  // still not the hardest
    CHECK_EQ(r.out.sent.size(), n);
    r.send(0xa0, 64, 10);
    CHECK(r.out.last(0xb0, 1, 70));
    r.m.key_up(0, 60, false, true, r.out);
    CHECK(r.out.last(0xb0, 1, 10));
    r.m.key_up(0, 64, true, true, r.out);  // the last 0 never came
    CHECK(r.out.last(0xb0, 1, 0));
}

TEST(additions_never_reach_the_sound)
{
    Rig r;
    Map m = make(Source::Pressure, 0, Target::Field, Mode::Knob, "cutoff");
    m.high = 500;
    CHECK(r.m.add(m, false, r.out) == Added::Ok);
    qsid::Instrument own, copy;
    qsid::default_instrument(own);
    own.cutoff = 1000;
    copy = own;
    r.send(0xd0, 127, 0);
    CHECK_EQ(r.out.raised[0], 500);
    CHECK_EQ(r.out.laters, 0);  // nothing to store
    r.m.lift(0, true, copy);
    CHECK_EQ(copy.cutoff, 1500);
    copy = own;
    copy.cutoff = 1900;
    r.m.lift(0, false, copy);
    CHECK_EQ(copy.cutoff, 2047);
    r.send(0xd0, 0, 0);
    copy = own;
    r.m.lift(0, true, copy);
    CHECK_EQ(memcmp(&copy, &own, sizeof own), 0);
    // Volume the same way
    m = make(Source::Controller, 1, Target::Volume);
    CHECK_EQ(m.high, 128);
    r.m.add(m, false, r.out);
    r.send(0xb0, 1, 127);
    CHECK_EQ(r.out.raised[3], 128);
    r.send(0xb0, 1, 0);
    CHECK_EQ(r.out.raised[3], 0);
    CHECK_EQ(r.out.sets, 0);
}

TEST(soft_takeover)
{
    Rig r;
    r.m.add(knob(20, Target::Volume), false, r.out);
    r.out.value[0] = 128;
    r.send(0xb0, 20, 10);
    r.send(0xb0, 20, 30);
    CHECK_EQ(r.out.sets, 0);
    CHECK_EQ(r.m.waiting(), 1u << 7);
    r.send(0xb0, 20, 90);  // passes it
    CHECK_EQ(r.out.value[0], 181);
    CHECK_EQ(r.m.waiting(), 0);
    r.send(0xb0, 20, 20);  // and has it from here on
    CHECK_EQ(r.out.value[0], 40);
    r.out.value[0] = 200;  // the page moves it
    r.send(0xb0, 20, 21);
    CHECK_EQ(r.out.value[0], 200);
    CHECK_EQ(r.m.waiting(), 1u << 7);
    Map m = r.m.at(7);
    m.flags |= kJump;
    CHECK(r.m.replace(7, m, r.out) == Added::Ok);
    r.send(0xb0, 20, 22);
    CHECK_EQ(r.out.value[0], 44);
}

TEST(takeover_outside_the_range)
{
    // The sound has 2000 but the knob only goes to 1000: its top end takes over
    Map m = knob(20, Target::Field, "cutoff");
    m.low = 500;
    m.high = 1000;
    Pickup p;
    int v = 0;
    CHECK(!decide(m, p, 64 * 129, 0, 2000, v));
    CHECK(decide(m, p, kFull, 0, 2000, v));
    CHECK_EQ(v, 1000);
}

TEST(ranges)
{
    Map m = knob(20, Target::Volume);
    CHECK_EQ(scale(m, 0), 0);
    CHECK_EQ(scale(m, kFull), 255);
    m.low = 50;
    m.high = 100;
    CHECK_EQ(scale(m, 0), 50);
    CHECK_EQ(scale(m, kFull), 100);
    m.flags = kReversed;
    CHECK_EQ(scale(m, 0), 100);
    CHECK_EQ(scale(m, kFull), 50);
    m = knob(20, Target::Transpose);
    CHECK_EQ(scale(m, 0), -36);
    CHECK_EQ(scale(m, kFull), 36);
    m = make(Source::Bend, 0, Target::Field, Mode::Knob, "cutoff");
    m.high = 1000;
    CHECK_EQ(amount(m, kCentre), 0);
    CHECK_EQ(amount(m, kFull), 1000);
    CHECK_EQ(amount(m, 0), -1000);
    m.flags = kReversed;
    CHECK_EQ(amount(m, kFull), -1000);
}

TEST(buttons)
{
    Rig r;
    r.m.add(make(Source::Key, 36, Target::Chip, Mode::Toggle), false, r.out);
    r.m.add(make(Source::Controller, 21, Target::Volume, Mode::Hold), false, r.out);
    r.m.add(make(Source::Controller, 22, Target::NextTune), false, r.out);
    CHECK(r.send(0x99, 36, 1));  // soft is still a press
    CHECK(r.send(0x89, 36, 0));
    CHECK_EQ(r.out.value[1], 2);
    CHECK_EQ(r.out.sets, 1);
    r.send(0x99, 36, 100);
    r.send(0x99, 36, 0);
    CHECK_EQ(r.out.value[1], 0);
    r.send(0xb0, 21, 127);
    CHECK_EQ(r.out.value[0], 255);
    r.send(0xb0, 21, 0);
    CHECK_EQ(r.out.value[0], 0);
    for (int v : {10, 70, 90, 127, 30, 0, 127}) {  // a knob used as a button presses once each time up
        r.send(0xb0, 22, v);
    }
    CHECK_EQ(r.out.pressed.size(), 2);
}

namespace {

// Four held buttons: on the output volume, on a part, and on a setting of the sound of a part,
// then one backwards on the chip
void hold_four(Rig &r)
{
    Map chip = make(Source::Controller, 24, Target::Chip, Mode::Hold);
    chip.flags = kReversed;
    r.m.add(make(Source::Controller, 21, Target::Volume, Mode::Hold), false, r.out);
    r.m.add(make(Source::Key, 40, Target::Part, Mode::Hold, "", 1), false, r.out);
    r.m.add(make(Source::Controller, 23, Target::Field, Mode::Hold, "cutoff"), false, r.out);
    r.m.add(chip, false, r.out);
    r.out.value[1] = 2;
    r.send(0xb0, 21, 127);
    r.send(0x90, 40, 100);
    r.send(0xb0, 23, 127);
    r.send(0xb0, 24, 127);
    Job jobs[4];
    CHECK_EQ(r.m.take(jobs, 4), 2);
    CHECK(jobs[0].pos == kFull && jobs[1].pos == kFull);
    CHECK_EQ(r.out.value[0], 255);
    CHECK_EQ(r.out.value[1], 0);
}

void send_ups(Rig &r)
{
    r.send(0xb0, 21, 0);
    r.send(0x80, 40, 0);
    r.send(0xb0, 23, 0);
    r.send(0xb0, 24, 0);
}

// The sound task hears of the part and of the setting, once each
bool two_are_told(Rig &r)
{
    Job jobs[8];
    const int n = r.m.take(jobs, 8);
    const auto told = [&](Target t) {
        return std::count_if(jobs, jobs + n, [t](const Job &j) { return j.map.target == t && j.pos == 0; }) == 1;
    };
    return n == 2 && told(Target::Part) && told(Target::Field) && r.m.take(jobs, 8) == 0;
}

bool all_let_go(Rig &r) { return r.out.value[0] == 0 && r.out.value[1] == 2 && two_are_told(r); }

int find(const Rig &r, Target t)
{
    int i = 0;
    while (r.m.at(i).target != t) {
        i++;
    }
    return i;
}

}  // namespace

TEST(a_held_button_never_stays_as_pressed)
{
    Rig gone, stalled, stopped;
    hold_four(gone);
    gone.m.unplugged(gone.out);  // nobody will ever let go of them
    CHECK(all_let_go(gone));

    hold_four(stalled);
    stalled.m.rest(stalled.out);
    CHECK(all_let_go(stalled));
    stalled.out.value[0] = 90;  // on the page
    send_ups(stalled);          // it was let go already
    CHECK_EQ(stalled.out.value[0], 90);
    Job jobs[4];
    CHECK_EQ(stalled.m.take(jobs, 4), 0);
    stalled.send(0xb0, 21, 127);  // and works again
    CHECK_EQ(stalled.out.value[0], 255);

    hold_four(stopped);
    stopped.m.silenced(0, stopped.out);  // Stop all sound, and they are still down
    CHECK_EQ(stopped.out.value[0], 255);
    CHECK_EQ(stopped.m.take(jobs, 4), 0);
    send_ups(stopped);
    CHECK(all_let_go(stopped));
}

TEST(a_held_button_on_the_keyboard_volume_can_be_let_go)
{
    for (const int way : {0, 1, 2, 3}) {
        for (const bool backwards : {false, true}) {
            Rig r;
            Map m = make(Source::Controller, 21, Target::KeyVolume, Mode::Hold);
            m.low = 40;
            m.flags = backwards ? kReversed : 0;
            const int up = backwards ? 127 : 40, down = backwards ? 40 : 127;
            r.m.add(m, false, r.out);
            r.send(0xb0, 21, 127);
            CHECK(r.out.last(0xb0, 7, down));
            switch (way) {
            case 0: r.m.rest(r.out); break;
            case 1: r.m.silenced(0, r.out); break;
            case 2: CHECK(r.m.add(m, false, r.out) == Added::Ok); break;
            default: CHECK(r.m.replace(r.m.count() - 1, m, r.out) == Added::Ok); break;
            }
            r.m.rest(r.out, 1);  // the channel it was pressed on, so it is still heard
            r.out.sent.clear();
            r.m.say(Target::KeyVolume, 0, r.out);
            CHECK(r.out.last(0xb0, 7, down));  // nobody has let go yet
            r.send(0xb0, 21, 0);
            CHECK(r.out.last(0xb0, 7, up));
        }
    }
    // Unplugged it is normal again, and what comes later is a new press
    Rig gone;
    Map m = make(Source::Controller, 21, Target::KeyVolume, Mode::Hold);
    m.low = 40;
    m.flags = kReversed;
    gone.m.add(m, false, gone.out);
    gone.send(0xb0, 21, 127);
    gone.m.unplugged(gone.out);
    CHECK_EQ(gone.m.wants(Target::KeyVolume, 0), 127);
    gone.send(0xb0, 21, 127);
    CHECK_EQ(gone.m.wants(Target::KeyVolume, 0), 40);
}

TEST(a_held_button_is_let_go_when_its_map_goes)
{
    static const Target kFour[] = {Target::Volume, Target::Part, Target::Field, Target::Chip};
    Rig removed, changed, other, only, learned, loaded, profile;
    hold_four(removed);
    for (const Target t : kFour) {
        CHECK(removed.m.remove(find(removed, t), removed.out));
    }
    CHECK(all_let_go(removed));

    // Changed into another kind of button, or added again as one
    hold_four(changed);
    for (const Target t : kFour) {
        Map m = changed.m.at(find(changed, t));
        m.mode = Mode::Toggle;
        CHECK((t == Target::Part ? changed.m.add(m, false, changed.out) : changed.m.replace(find(changed, t), m, changed.out)) == Added::Ok);
    }
    CHECK(all_let_go(changed));

    // Another range is no reason to let go, the player does that
    hold_four(other);
    for (const Target t : kFour) {
        const Map m = other.m.at(find(other, t));
        CHECK((t == Target::Part ? other.m.add(m, false, other.out) : other.m.replace(find(other, t), m, other.out)) == Added::Ok);
    }
    CHECK_EQ(other.out.value[0], 255);
    send_ups(other);
    CHECK(all_let_go(other));

    only.m.add(make(Source::Controller, 21, Target::Volume, Mode::Hold), false, only.out);
    only.m.add(make(Source::Controller, 21, Target::NextSong), false, only.out);
    only.send(0xb0, 21, 127);
    only.m.only(find(only, Target::NextSong), only.out);
    CHECK_EQ(only.out.value[0], 0);

    hold_four(learned);
    learned.m.learn(knob(0, Target::Volume));
    learned.send(0xb0, 50, 0);
    CHECK(!learned.m.learning());
    CHECK_EQ(learned.out.value[0], 0);

    Map maps[kMaxMaps];
    const int n = standard(maps);
    hold_four(loaded);
    loaded.m.load(maps, n, loaded.out);
    CHECK(all_let_go(loaded));

    // Another profile brings the sounds and parts, so these are not touched
    hold_four(profile);
    profile.m.load(maps, n, profile.out, false);
    CHECK_EQ(profile.out.value[0], 0);
    CHECK_EQ(profile.out.value[1], 2);
    Job jobs[4];
    CHECK_EQ(profile.m.take(jobs, 4), 0);

    // Nor what was let go just before
    hold_four(removed);
    removed.m.remove(find(removed, Target::Part), removed.out);
    removed.m.load(maps, n, removed.out, false);
    CHECK_EQ(removed.m.take(jobs, 4), 0);

    // And the transpose is set already, also if it is the same as the button has set
    for (const int same : {0, 1}) {
        Rig shifted;
        shifted.m.add(make(Source::Controller, 21, Target::Transpose, Mode::Hold), false, shifted.out);
        shifted.send(0xb0, 21, 127);
        const int set = same ? shifted.out.value[3] : 5;
        shifted.out.value[3] = set;
        shifted.m.load(maps, n, shifted.out);
        CHECK_EQ(shifted.out.value[3], set);
    }
}

TEST(a_held_button_puts_back_only_what_it_has_set)
{
    const auto shift = [](int number, int low, int high) {
        Map m = make(Source::Controller, number, Target::Transpose, Mode::Hold);
        m.low = low;
        m.high = high;
        return m;
    };
    // Two buttons for the same thing: without the one it is what the other has set
    for (const bool last : {false, true}) {
        Rig two;
        two.m.add(shift(21, -12, 12), false, two.out);
        two.m.add(shift(22, -5, 5), false, two.out);
        two.send(0xb0, last ? 22 : 21, 127);
        two.send(0xb0, last ? 21 : 22, 127);
        CHECK_EQ(two.out.value[3], last ? 12 : 5);
        two.m.remove(two.m.count() - 1, two.out);
        CHECK_EQ(two.out.value[3], 12);
        two.m.unplugged(two.out);
        CHECK_EQ(two.out.value[3], -12);
    }
    // Both at once
    Rig both;
    both.m.add(shift(21, -12, 12), false, both.out);
    both.m.add(shift(22, -5, 5), false, both.out);
    both.send(0xb0, 21, 127);
    both.send(0xb0, 22, 127);
    both.m.unplugged(both.out);
    CHECK_EQ(both.out.value[3], -5);

    // None of them counts then, whichever is looked at first
    for (const int quiet : {21, 22}) {
        for (const bool load : {false, true}) {
            Rig gone;
            for (const int number : {21, 22}) {
                Map m = make(Source::Controller, number, Target::Volume, Mode::Hold);
                m.high = number == quiet ? 100 : 255;
                gone.m.add(m, false, gone.out);
            }
            gone.send(0xb0, 43 - quiet, 127);
            gone.send(0xb0, quiet, 127);
            CHECK_EQ(gone.out.value[0], 100);
            if (load) {
                gone.m.load(nullptr, 0, gone.out);
            } else {
                gone.m.unplugged(gone.out);
            }
            CHECK_EQ(gone.out.value[0], 0);
        }
    }

    // What it has set counts, and not the range it was given since
    Rig edited;
    edited.m.add(shift(21, -12, 12), false, edited.out);
    edited.send(0xb0, 21, 127);
    CHECK(edited.m.replace(edited.m.count() - 1, shift(21, -7, 7), edited.out) == Added::Ok);
    CHECK_EQ(edited.out.value[3], 12);
    edited.m.unplugged(edited.out);
    CHECK_EQ(edited.out.value[3], -7);

    // For the sound task, which knows what is set
    Rig field;
    Map m = make(Source::Controller, 23, Target::Field, Mode::Hold, "cutoff");
    m.low = 100;
    m.high = 900;
    field.m.add(m, false, field.out);
    field.send(0xb0, 23, 127);
    Job jobs[2];
    int value = 0;
    CHECK_EQ(field.m.take(jobs, 2), 1);
    field.m.unplugged(field.out);
    CHECK_EQ(field.m.take(jobs, 2), 1);
    CHECK(decide(jobs[0], 900, value));
    CHECK_EQ(value, 100);
    CHECK(!decide(jobs[0], 500, value));
    field.send(0xb0, 23, 127);
    field.m.unplugged(field.out);  // both before the sound task has heard of the press
    CHECK_EQ(field.m.take(jobs, 2), 1);
    CHECK(decide(jobs[0], 500, value));
    CHECK_EQ(value, 100);
    field.send(0xb0, 23, 127);
    int held = 0;
    field.m.each_held([&](Job job) {  // for a profile, and only if it is still as pressed
        held++;
        CHECK(!decide(job, 500, value));
        CHECK(decide(job, 900, value));
    });
    CHECK_EQ(held, 1);
    field.send(0xb0, 23, 0);  // the player's own counts whatever is set
    CHECK_EQ(field.m.take(jobs, 2), 1);
    CHECK(decide(jobs[0], 500, value));
    CHECK_EQ(value, 100);
}

TEST(a_button_nobody_let_go_makes_nothing_louder)
{
    // Down is quiet, and a part off
    const auto hold = [](Rig &r) {
        Map volume = make(Source::Controller, 21, Target::Volume, Mode::Hold);
        Map part = make(Source::Controller, 22, Target::Part, Mode::Hold);
        volume.flags = part.flags = kReversed;
        r.m.add(volume, false, r.out);
        r.m.add(part, false, r.out);
        r.send(0xb0, 21, 127);
        r.send(0xb0, 22, 127);
        Job jobs[4];
        CHECK_EQ(r.m.take(jobs, 4), 1);
        CHECK_EQ(r.out.value[0], 0);
    };
    Job jobs[4];
    Rig gone, stalled, stopped, removed, loaded, moved;
    hold(gone);
    gone.m.unplugged(gone.out);
    CHECK_EQ(gone.out.value[0], 0);
    CHECK_EQ(gone.m.take(jobs, 4), 0);
    gone.send(0xb0, 21, 127);  // plugged in again, and pressed and let go
    gone.send(0xb0, 21, 0);
    CHECK_EQ(gone.out.value[0], 255);

    for (Rig *r : {&stalled, &stopped}) {
        hold(*r);
        r == &stalled ? r->m.rest(r->out) : r->m.silenced(0, r->out);
        CHECK_EQ(r->out.value[0], 0);
        CHECK_EQ(r->m.take(jobs, 4), 0);
        r->send(0xb0, 21, 0);  // now the player lets go
        r->send(0xb0, 22, 0);
        CHECK_EQ(r->out.value[0], 255);
        CHECK_EQ(r->m.take(jobs, 4), 1);
        CHECK_EQ(jobs[0].pos, 0);
    }

    hold(removed);
    removed.m.remove(find(removed, Target::Volume), removed.out);
    removed.m.remove(find(removed, Target::Part), removed.out);
    CHECK_EQ(removed.out.value[0], 0);
    CHECK_EQ(removed.m.take(jobs, 4), 0);

    Map maps[kMaxMaps];
    const int n = standard(maps);
    hold(loaded);
    loaded.m.load(maps, n, loaded.out);
    CHECK_EQ(loaded.out.value[0], 0);
    CHECK_EQ(loaded.m.take(jobs, 4), 0);

    // Not backwards, but somebody made it quieter on the page meanwhile
    Map m = make(Source::Controller, 21, Target::Volume, Mode::Hold);
    m.low = 100;
    moved.m.add(m, false, moved.out);
    moved.send(0xb0, 21, 127);
    moved.out.value[0] = 20;
    moved.m.unplugged(moved.out);
    CHECK_EQ(moved.out.value[0], 20);
}

TEST(one_source_many_targets)
{
    Rig r;
    const char *fields[] = {"cutoff", "resonance", "osc1_attack", "osc1_decay", "osc1_sustain",
                            "osc1_release", "vibrato_depth", "vibrato_rate", "glide"};
    for (int i = 0; i < 9; i++) {
        if (!CHECK(qsid::find_field(qsid::instrument_fields(), fields[i]) != nullptr)) {
            printf("  no field %s\n", fields[i]);
        }
        const Added a = r.m.add(knob(20, Target::Field, fields[i]), true, r.out);
        CHECK(a == (i < kMaxPerSource ? Added::Ok : Added::TooMany));
    }
    r.send(0xb0, 20, 64);
    Job jobs[kMaxMaps];
    CHECK_EQ(r.m.take(jobs, kMaxMaps), 8);
    CHECK_EQ(r.m.take(jobs, kMaxMaps), 0);
}

TEST(newest_position_wins_for_the_sound_task)
{
    Rig r;
    r.m.add(knob(20, Target::Field, "cutoff"), false, r.out);
    for (int v = 0; v < 128; v++) {
        r.send(0xb0, 20, v);
    }
    Job job;
    CHECK_EQ(r.m.take(&job, 1), 1);
    int v = 0;
    job.pickup.turn(0, 0, true);
    CHECK(decide(job.map, job.pickup, job.pos, job.presses, 0, v));
    CHECK_EQ(v, 2047);
    r.m.settle(job);
    r.m.remove(7, r.out);
    r.m.settle(job);  // gone meanwhile, must not matter
}

TEST(full_is_said)
{
    Rig r;
    int n = 0;
    while (r.m.count() < kMaxMaps) {
        CHECK(r.m.add(make(Source::Key, n++, Target::Panic), false, r.out) == Added::Ok);
    }
    CHECK(r.m.add(make(Source::Key, 127, Target::Panic), false, r.out) == Added::Full);
    r.m.learn(knob(0, Target::Chip));
    const uint32_t before = r.m.learned();
    r.send(0xb0, 99, 64);
    CHECK(!r.m.learning());
    CHECK_EQ(r.m.learned(), before + 1);
    CHECK(r.m.learned_result() == Added::Full);
    CHECK_EQ(r.m.count(), kMaxMaps);
}

TEST(learn_a_knob)
{
    Rig r;
    r.m.learn(knob(0, Target::Field, "cutoff"));
    CHECK(r.send(0xb4, 74, 50));  // it was brightness before
    CHECK(!r.m.learning());
    CHECK(r.m.learned_result() == Added::Ok);
    CHECK_EQ(r.m.count(), 7);
    const Map &m = r.m.at(r.m.learned_index());
    CHECK_EQ(m.number, 74);
    CHECK_EQ(m.channel, 5);
    CHECK(m.mode == Mode::Knob && m.target == Target::Field);
    CHECK_EQ(m.high, 2047);
    // Another knob for the same setting takes it over
    r.m.learn(knob(0, Target::Field, "cutoff"));
    r.send(0xb4, 75, 50);
    CHECK_EQ(r.m.count(), 7);
    CHECK_EQ(r.m.at(6).number, 75);
    // The wheel adds, so it goes next to the knob
    r.m.learn(knob(0, Target::Field, "cutoff"));
    r.send(0xb4, 1, 50);
    CHECK_EQ(r.m.count(), 7);
    CHECK(adds(r.m.at(6)));
    CHECK_EQ(r.m.at(5).number, 75);
}

TEST(learn_a_button_and_a_pad)
{
    Rig r;
    r.m.learn(knob(0, Target::Volume));
    r.send(0xb0, 30, 127);
    CHECK(r.m.at(r.m.learned_index()).mode == Mode::Toggle);
    CHECK_EQ(r.out.sets, 0);
    r.send(0xb0, 30, 0);
    r.send(0xb0, 30, 127);
    CHECK_EQ(r.out.sets, 1);

    r.m.learn(make(Source::Key, 0, Target::PlayPause));
    CHECK(r.send(0x99, 40, 90));
    CHECK(r.m.learning());  // may still press harder
    CHECK_EQ(r.m.learning_key(), 40);
    CHECK(r.send(0x89, 40, 0));
    CHECK(!r.m.learning());
    CHECK(r.m.at(r.m.learned_index()).source == Source::Key);
    CHECK_EQ(r.out.pressed.size(), 0);
    r.send(0x99, 40, 90);
    CHECK_EQ(r.out.pressed.size(), 1);
}

TEST(learning_leaves_all_notes_off_alone)
{
    Rig r;
    r.m.learn(knob(0, Target::Volume));
    for (int n = 120; n < 128; n++) {  // some keyboards send these on their own
        CHECK(!r.send(0xb0, n, 0));
        CHECK(!r.send(0xb0, n, 127));
    }
    CHECK(r.m.learning());
    r.send(0xb0, 119, 20);
    CHECK(!r.m.learning());
    CHECK_EQ(r.m.at(r.m.learned_index()).number, 119);
}

TEST(learn_aftertouch_and_bend)
{
    Rig r;
    r.m.learn(knob(0, Target::Field, "cutoff"));
    r.send(0x90, 60, 90);
    r.send(0xd0, 10, 0);  // just playing
    CHECK(r.m.learning());
    r.send(0xd0, 60, 0);
    CHECK(!r.m.learning());
    CHECK(r.m.at(r.m.learned_index()).source == Source::Pressure);
    CHECK(!r.send(0x80, 60, 0));  // nothing made this key a button
    r.m.learn(knob(0, Target::Chip));  // has no rest to go back to
    r.send(0xd0, 90, 0);
    r.send(0xe0, 0, 127);
    CHECK(r.m.learning());
    r.m.learn(knob(0, Target::Field, "cutoff"));
    r.send(0xe0, 0, 66);  // a loose wheel
    CHECK(r.m.learning());
    r.send(0xe0, 0, 100);
    CHECK(r.m.at(r.m.learned_index()).source == Source::Bend);
}

TEST(learning_does_not_swallow_a_pedal_release)
{
    Rig r;
    r.send(0xb0, 64, 127);
    r.m.learn(knob(0, Target::Volume));
    r.send(0xb0, 64, 0);
    CHECK(r.out.last(0xb0, 64, 0));
    CHECK(r.m.learning());
    r.send(0xb0, 64, 127);
    CHECK(!r.m.learning());
}

TEST(unplugging_puts_everything_back)
{
    Rig r;
    r.send(0xe2, 0, 127);
    r.send(0xb0, 1, 100);
    r.send(0xd0, 20, 0);
    r.send(0xb3, 64, 127);
    r.send(0xb0, 74, 100);
    r.out.sent.clear();
    r.m.rest(r.out);
    int state[16][130];
    memset(state, -1, sizeof state);
    for (const auto &m : r.out.sent) {
        if ((m.status & 0xf0) == 0xe0) {
            state[m.status & 15][129] = m.d1 | m.d2 << 7;
        } else {
            state[m.status & 15][m.d1] = m.d2;
        }
    }
    CHECK_EQ(state[2][129], kCentre);
    CHECK_EQ(state[0][1], 0);
    CHECK_EQ(state[3][64], 0);
    CHECK_EQ(state[0][74], 64);
    r.out.sent.clear();
    r.m.rest(r.out);
    CHECK(r.out.sent.empty());  // nothing left to do
}

TEST(removing_a_map_puts_it_back)
{
    Rig r;
    r.send(0xb0, 1, 100);
    r.send(0xd0, 20, 0);
    r.m.remove(0, r.out);  // the wheel
    CHECK(r.out.last(0xb0, 1, 20));
    Map maps[kMaxMaps];
    r.m.load(maps, 0, r.out);
    CHECK(r.out.last(0xb0, 1, 0));
    CHECK_EQ(r.m.count(), 0);
    Rig pedal;
    pedal.send(0xb0, 64, 127);
    pedal.m.remove(3, pedal.out);
    CHECK(pedal.out.last(0xb0, 64, 0));
}

TEST(own_channel_ignores_the_filter)
{
    Rig r;
    Map pad = make(Source::Key, 36, Target::Panic);
    pad.channel = 10;
    r.m.add(pad, false, r.out);
    CHECK(r.send(0x99, 36, 100, false));
    CHECK(!r.send(0x90, 36, 100, true));
    CHECK_EQ(r.out.pressed.size(), 1);
}

TEST(a_pad_on_its_own_channel_reaches_the_parts)
{
    Rig r;
    Map pad = make(Source::Key, 36, Target::Sustain, Mode::Hold);
    pad.channel = 10;
    Map touch = make(Source::Pressure, 0, Target::Vibrato);
    touch.channel = 10;
    r.m.add(pad, false, r.out);
    r.m.add(touch, false, r.out);
    r.m.parts(1 << 0 | 1 << 1 | 1 << 4, 1 << 0 | 1 << 1 | 1 << 4, 0, r.out);
    r.out.sent.clear();
    const auto sent_is = [&](std::vector<int> channels, int controller, int v) {
        bool same = r.out.sent.size() == channels.size();
        for (size_t i = 0; same && i < channels.size(); i++) {
            const Log::Msg &m = r.out.sent[i];
            same = m.status == (0xb0 | channels[i]) && m.d1 == controller && m.d2 == v;
        }
        r.out.sent.clear();
        return same;
    };
    r.send(0x99, 36, 100);
    CHECK(sent_is({0, 1, 4}, 64, 127));
    r.send(0xb1, 64, 127);
    CHECK(sent_is({1}, 64, 127));
    r.send(0xb1, 64, 0);  // the pad still holds it
    CHECK(sent_is({1}, 64, 127));
    r.send(0x89, 36, 0);
    CHECK(sent_is({0, 1, 4}, 64, 0));
    // Together with the wheel of one part
    r.send(0xb0, 1, 20);
    CHECK(sent_is({0}, 1, 20));
    r.send(0xd9, 50, 0);
    CHECK_EQ(r.out.sent.size(), 3);
    CHECK(r.out.sent[0].d2 == 70 && r.out.sent[1].d2 == 50 && r.out.sent[2].d2 == 50);
    r.out.sent.clear();
    // A part that plays on channel 10 takes the pad for itself, and the others lose it
    r.m.parts(1 << 0 | 1 << 9, 1 << 0 | 1 << 9, 1 << 0, r.out);
    CHECK(r.out.sent[0].status == 0xb0 && r.out.sent[0].d2 == 20);
    r.out.sent.clear();
    r.send(0xd9, 0, 0);
    CHECK(sent_is({9}, 1, 0));
    // What was made for any channel stays where it comes from
    r.m.parts(1 << 0, 1 << 0, 0, r.out);
    r.out.sent.clear();
    r.send(0xb5, 64, 127);
    CHECK(sent_is({5}, 64, 127));
}

// What the module has, told only what was sent, against what parts() sends to a part that comes on
struct Module {
    std::map<int, int> has;  // by channel and controller. There is one volume for all parts
    static int place(const Log::Msg &m)
    {
        const bool bend = (m.status & 0xf0) == 0xe0;
        return bend ? (m.status & 15) << 8 | 128 : m.d1 == 7 ? 7 : (m.status & 15) << 8 | m.d1;
    }
    void hear(Log &log)
    {
        for (const Log::Msg &m : log.sent) {
            if ((m.status & 15) < 3) {
                has[place(m)] = m.d1 << 7 | m.d2;
            }
        }
        log.sent.clear();
    }
    bool up_to_date(Mapper &m)
    {
        Log log;
        m.parts(7, 7, 7, log);
        for (const Log::Msg &msg : log.sent) {
            if (has[place(msg)] != (msg.d1 << 7 | msg.d2)) {
                printf("    %02x %d %d was never sent\n", msg.status, msg.d1, msg.d2);
                return false;
            }
        }
        return true;
    }
};

TEST(a_change_of_the_list_reaches_the_parts)
{
    // A wheel on a channel no part plays on, bent before anything was made for that channel
    Rig r;
    Module module;
    r.m.parts(7, 7, 7, r.out);
    r.send(0xe9, 0, 32);
    module.hear(r.out);
    CHECK_EQ(module.has[128], 64);
    Map own = make(Source::Controller, 30, Target::Bend);
    own.channel = 10;
    CHECK(r.m.add(own, false, r.out) == Added::Ok);
    CHECK(r.out.last(0xe2, 0, 32));
    module.hear(r.out);
    CHECK(module.up_to_date(r.m));
    r.m.remove(7, r.out);
    CHECK(r.out.last(0xe2, 0, 64));
    module.hear(r.out);
    CHECK(module.up_to_date(r.m));
    Map other = own;
    other.channel = 11;
    CHECK(r.m.add(other, false, r.out) == Added::Ok);
    CHECK(r.m.replace(7, own, r.out) == Added::Ok);
    CHECK(r.out.last(0xe2, 0, 32));
    CHECK(r.m.replace(7, other, r.out) == Added::Ok);
    CHECK(r.out.last(0xe2, 0, 64));
    module.hear(r.out);
    CHECK(module.up_to_date(r.m));

    // The volume of the part that moved last counts, so adding never makes it louder
    r.send(0xb0, 7, 20);
    own.target = other.target = Target::KeyVolume;
    set_defaults(own);
    CHECK(r.m.add(own, false, r.out) == Added::Ok);
    module.hear(r.out);
    CHECK_EQ(module.has[7] & 127, 20);

    test::Random rnd(3);
    for (int i = 0; i < 20000; i++) {
        const uint8_t status[] = {0xb0, 0xb0, 0xd0, 0xe0, 0x90};
        const uint8_t number[] = {1, 7, 30, 64, 71, 74};
        const uint8_t channel = rnd.below(2) ? rnd.below(3) : 9 + rnd.below(2);
        const uint8_t s = status[rnd.below(5)];
        const int slot = static_cast<int>(rnd.below(12));
        Map m = make(static_cast<Source>(rnd.below(4)), number[rnd.below(6)],
                     static_cast<Target>(static_cast<int>(Target::Vibrato) + rnd.below(6)),
                     static_cast<Mode>(rnd.below(3)));
        m.channel = rnd.below(3) ? 10 + rnd.below(2) : 0;
        switch (rnd.below(8)) {
        case 0: r.m.add(m, false, r.out); break;
        case 1: r.m.replace(slot, m, r.out); break;
        case 2: r.m.remove(slot, r.out); break;
        case 3: r.m.learn(m); break;
        default: r.m.feed(s | channel, s == 0xb0 ? number[rnd.below(6)] : rnd.below(128), rnd.below(128), true, r.out); break;
        }
        module.hear(r.out);
        if (!module.up_to_date(r.m)) {
            printf("    after step %d\n", i);
            CHECK(false);
            return;
        }
    }
    CHECK(true);
}

TEST(a_changed_map_keeps_its_place)
{
    Rig r;
    CHECK(r.m.replace(2, knob(20, Target::Chip), r.out) == Added::Ok);
    CHECK_EQ(r.m.count(), 7);
    CHECK(r.m.at(1).source == Source::Pressure);
    CHECK_EQ(r.m.at(2).number, 20);
    CHECK_EQ(r.m.at(3).number, 64);
    CHECK_EQ(r.m.at(6).number, 71);
}

TEST(the_volume_stays_when_its_map_goes)
{
    Map pad = make(Source::Controller, 30, Target::KeyVolume);
    pad.channel = 10;
    Map other = pad;
    other.target = Target::Vibrato;
    set_defaults(other);
    Map maps[kMaxMaps];
    const int n = standard(maps);
    const auto volume = [](Rig &r, Module &module) {
        module.hear(r.out);
        CHECK(module.up_to_date(r.m));
        return module.has[7] & 127;
    };
    const auto start = [&](Rig &r, Module &module) {
        r.m.parts(7, 7, 7, r.out);
        module.hear(r.out);
    };
    // Removed, replaced, another profile: each with a slider at 20, and with none
    for (int way = 0; way < 3; way++) {
        for (const bool slider : {true, false}) {
            Rig r;
            Module module;
            start(r, module);
            if (slider) {
                r.send(0xb0, 7, 20);
            }
            CHECK(r.m.add(pad, false, r.out) == Added::Ok);
            r.send(0xb9, 30, 50);
            CHECK_EQ(volume(r, module), 50);
            if (way == 0) {
                r.m.remove(7, r.out);
            } else if (way == 1) {
                CHECK(r.m.replace(7, other, r.out) == Added::Ok);
            } else {
                r.m.load(maps, n, r.out);
            }
            CHECK(r.out.sent.empty() || r.out.sent[0].d1 != 7 || r.out.sent[0].d2 <= 50);
            CHECK_EQ(volume(r, module), slider ? 20 : 50);
        }
    }
    // The knob had turned it below the slider
    Rig r;
    Module module;
    start(r, module);
    r.m.add(pad, false, r.out);
    r.send(0xb0, 7, 100);
    r.send(0xb9, 30, 5);
    r.m.remove(7, r.out);
    CHECK_EQ(volume(r, module), 100);
    // The slider that moved last counts, not a lower one on the part that hears the knob last
    r.send(0xb2, 7, 10);
    r.send(0xb0, 7, 60);
    r.m.add(pad, false, r.out);
    r.send(0xb9, 30, 120);
    r.m.remove(7, r.out);
    CHECK_EQ(volume(r, module), 60);
    // The map of the slider itself goes. Whatever is learned next has its whole way, also after
    // unplugging, which leaves the volume alone
    r.send(0xb2, 7, 20);
    r.m.remove(4, r.out);
    CHECK_EQ(volume(r, module), 20);
    r.m.add(pad, false, r.out);
    CHECK_EQ(volume(r, module), 20);
    r.send(0xb9, 30, 90);
    CHECK_EQ(volume(r, module), 90);
    r.m.remove(6, r.out);
    CHECK_EQ(volume(r, module), 90);
    r.m.rest(r.out);
    CHECK_EQ(volume(r, module), 90);
    r.m.add(pad, false, r.out);
    r.send(0xb9, 30, 100);
    CHECK_EQ(volume(r, module), 100);

    // While the knob keeps its map, nothing else that goes moves the volume
    for (const int gone : {0, 4}) {  // the wheel, and the slider itself
        Rig both;
        Module hears;
        start(both, hears);
        both.m.add(pad, false, both.out);
        both.send(0xb0, 7, 20);
        both.send(0xb9, 30, 50);
        both.m.remove(gone, both.out);
        CHECK_EQ(volume(both, hears), 50);
    }
    Rig full;
    Module at_full;
    start(full, at_full);
    full.m.add(pad, false, full.out);
    full.m.add(other, false, full.out);
    full.send(0xb0, 7, 20);
    full.send(0xb9, 30, 127);
    full.m.remove(8, full.out);  // something else on the channel of the knob
    CHECK_EQ(volume(full, at_full), 127);

    // Pressure that makes it quieter, on one sound for all channels
    Rig one;
    Map touch = make(Source::Pressure, 0, Target::KeyVolume);
    touch.flags = kReversed;
    one.m.add(touch, false, one.out);
    one.send(0xd0, 100, 0);
    const int before = one.out.sent.back().d2;
    CHECK(before < 127);
    one.m.remove(7, one.out);
    CHECK_EQ(one.out.sent.back().d2, before);
    one.out.sent.clear();
    one.m.parts(0, 0, 1, one.out);
    CHECK_EQ(one.out.sent[3].d2, before);
    // Pulled out while it was pressed: quiet, but the next time it is pressed all is well
    one.m.add(touch, false, one.out);
    one.send(0xd0, 127, 0);
    one.m.rest(one.out);
    one.out.sent.clear();
    one.send(0xd0, 10, 0);
    CHECK_EQ(one.out.sent.back().d2, 117);
    one.send(0xd0, 0, 0);
    CHECK_EQ(one.out.sent.back().d2, 127);

    // A button that muted it still brings it back after that
    Rig mute;
    Map button = make(Source::Key, 36, Target::KeyVolume, Mode::Toggle);
    mute.m.add(button, false, mute.out);
    mute.send(0x90, 36, 100);
    CHECK_EQ(mute.out.sent.back().d2, 0);
    mute.m.rest(mute.out);
    mute.send(0x90, 36, 100);
    CHECK_EQ(mute.out.sent.back().d2, 127);
}

TEST(less_taken_off_the_output_volume_is_not_more_added)
{
    Rig r;
    Map down = make(Source::Bend, 0, Target::Volume);
    down.flags = kReversed;
    r.m.add(make(Source::Pressure, 0, Target::Volume), false, r.out);
    r.m.add(down, false, r.out);
    r.send(0xd0, 127, 0);
    const int most = r.out.raised[3];
    CHECK(most > 0);
    r.send(0xe0, 127, 127);
    CHECK(r.out.raised[3] < most);
    r.m.remove(r.m.count() - 1, r.out);  // the wheel
    CHECK(r.out.raised[3] < most);
    r.send(0xd0, 126, 0);
    CHECK(r.out.raised[3] > most / 2);  // the player presses on
}

TEST(a_part_gets_everything_again)
{
    Rig r;
    r.send(0xb2, 1, 90);
    r.send(0xb2, 7, 40);
    r.send(0xe2, 0, 127);
    r.send(0xe2, 0, 64);
    r.out.sent.clear();
    r.m.parts(0, 0, 1, r.out);  // every part hears every channel, so the newest one counts
    const int want[][3] = {{0xb2, 1, 90}, {0xe2, 0, 64}, {0xb0, 64, 0}, {0xb2, 7, 40}, {0xb0, 74, 64}, {0xb0, 71, 64}};
    if (CHECK_EQ(r.out.sent.size(), 6)) {
        for (int i = 0; i < 6; i++) {
            const Log::Msg &m = r.out.sent[i];
            CHECK(m.status == want[i][0] && m.d1 == want[i][1] && m.d2 == want[i][2]);
        }
    }
    r.out.sent.clear();
    r.m.parts(7, 7, 2, r.out);  // its own channel is at rest, but there is one volume for all
    r.send(0xb2, 7, 30);
    r.out.sent.clear();
    r.m.parts(7, 7, 2, r.out);
    CHECK(r.out.sent[0].status == 0xb1 && r.out.sent[0].d2 == 0);
    CHECK(r.out.sent[3].status == 0xb1 && r.out.sent[3].d1 == 7 && r.out.sent[3].d2 == 30);
}

TEST(clean_refuses_nonsense)
{
    Map good = knob(20, Target::Field, "cutoff");
    Map m = good;
    CHECK(clean(m));
    CHECK_EQ(memcmp(&m, &good, sizeof m), 0);
    m.part = 3;
    CHECK(!clean(m));
    m = good;
    m.number = 128;
    CHECK(!clean(m));
    m = good;
    m.channel = 17;
    CHECK(!clean(m));
    m = good;
    strcpy(m.name, "name");  // text is no number
    CHECK(!clean(m));
    m = good;
    strcpy(m.name, "no_such_field");
    CHECK(!clean(m));
    m = good;
    m.low = -5;
    m.high = 9999;
    CHECK(clean(m));
    CHECK_EQ(m.low, 0);
    CHECK_EQ(m.high, 2047);
    m = make(Source::Pressure, 0, Target::Chip);
    CHECK(!clean(m));
    test::Random rnd(1);
    for (int i = 0; i < 300000; i++) {
        uint8_t raw[sizeof(Map)];
        for (uint8_t &b : raw) {
            b = rnd.byte();
        }
        raw[0] &= 3;
        raw[1] &= 127;
        raw[2] &= 15;
        raw[3] %= static_cast<int>(Target::Count);
        raw[4] &= 1;
        raw[5] %= 3;
        memcpy(&m, raw, sizeof m);
        if (m.target == Target::Field) {
            strcpy(m.name, i & 1 ? "cutoff" : "osc2_semitones");
        }
        if (!clean(m)) {
            continue;
        }
        Range r;
        if (range_of(m, r) && !adds(m)) {
            for (int pos : {0, 1, 5000, kFull}) {
                const int v = scale(m, pos);
                if (v < r.low || v > r.high) {
                    CHECK(false);
                    return;
                }
            }
        }
        Map again = m;
        if (!clean(again) || memcmp(&again, &m, sizeof m) != 0) {
            CHECK(false);
            return;
        }
    }
    CHECK(true);
}

TEST(survives_any_stream)
{
    Rig r;
    test::Random rnd(7);
    for (int i = 0; i < 400000; i++) {
        const uint8_t s = 0x80 | (rnd.byte() & 0x7f), a = rnd.byte(), b = rnd.byte();
        r.m.feed(s, a, b, rnd.below(2), r.out);
        if (rnd.below(50) == 0) {
            Map m = make(static_cast<Source>(rnd.below(4)), rnd.below(128), static_cast<Target>(rnd.below(23)),
                         static_cast<Mode>(rnd.below(3)), rnd.below(2) ? "cutoff" : "resonance", rnd.below(3));
            switch (rnd.below(5)) {
            case 0:
                r.m.learn(m);
                break;
            case 1: {
                const int i = static_cast<int>(rnd.below(70)) - 2;
                const bool there = i >= 0 && i < r.m.count();
                if (r.m.remove(i, r.out) != there) {
                    CHECK(false);
                    return;
                }
                break;
            }
            case 2:
                r.m.replace(rnd.below(70) - 2, m, r.out);
                break;
            case 3:
                switch (rnd.below(4)) {
                case 0: r.m.unplugged(r.out); break;
                case 1: r.m.silenced(rnd.below(17), r.out); break;
                case 2: r.m.pay(r.out); break;
                default: r.m.rest(r.out); break;
                }
                break;
            default:
                r.m.add(m, rnd.below(2), r.out);
                break;
            }
        }
        Job jobs[4];
        r.m.take(jobs, 4);
        if (r.m.count() > kMaxMaps) {
            CHECK(false);
            return;
        }
        for (const auto &m : r.out.sent) {
            if (m.status < 0xb0 || m.d1 > 127 || m.d2 > 127 || m.d1 < 0 || m.d2 < 0) {
                CHECK(false);
                return;
            }
        }
        r.out.sent.clear();
    }
    CHECK(r.m.count() > 0);
}
