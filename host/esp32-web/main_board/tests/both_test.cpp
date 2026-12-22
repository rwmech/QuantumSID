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
    CHECK(b.unit.life.removed());
}

// As if the keyboard were plugged into the unit: every kind of message, on every channel, and the
// name and numbers of the keyboard, by which the unit finds the knobs it has for it
TEST(the_whole_keyboard_goes_through_to_a_real_unit)
{
    Both b(true);
    band::Keyboard k = {true, 0x1234, 0x5678, {}};
    strcpy(k.name, "Example Keys 49");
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
    CHECK(strcmp(b.unit.keyboard_is.name, "Example Keys 49") == 0);
    CHECK(!b.other.keyboard_is.plugged);  // it has nothing to look up before it is chosen
    b.main->choose(2, b.now);
    b.pass(20);
    CHECK(strcmp(b.other.keyboard_is.name, "Example Keys 49") == 0);
}

// One that says so in its HELLO, and one that answers with an empty list
// PORT ---------------------------------------------------------------------------------------

namespace {

devices::Setup all_to(const uint8_t id[6])
{
    devices::Setup s = devices::start();
    s.part[0].target[0].chosen = 0;
    memcpy(s.part[0].target[0].id, id, 6);
    return s;
}

// Has the main board heard of the pads on the port of the first unit
bool pads_are_in(Both &b)
{
    b.main->view(b.view, b.now);
    const auto &d = b.view.device[1];
    return d.plugged && d.home == 1 && strcmp(d.name, "Example Pads") == 0;
}

bool heard(const Unit &u, uint8_t note)
{
    return std::any_of(u.all.begin(), u.all.end(), [&](const Bytes &m) { return m[1] == note && (m[0] & 0xf0) == 0x90; });
}

}  // namespace

// Pads on the port of the SID: they play the SID as before, and the main board knows them
TEST(what_is_plugged_into_a_unit_is_a_device_of_the_band)
{
    Both b(true);
    b.unit.abilities |= band::CAN_PORT;
    b.unit.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(b.unit.on_port.name, "Example Pads");
    if (!b.join()) {
        return;
    }
    b.pass(500);
    CHECK_EQ(b.unit.port_use, band::PORT_COPY);
    CHECK(pads_are_in(b));
    CHECK(b.other.port_use == band::PORT_KEEP && b.other.ports == 0);  // it cannot
    b.main->view(b.view, b.now);
    const devices::Target &first = b.view.device[1].plays.part[0].target[0];
    CHECK(!first.chosen && memcmp(first.id, b.unit.id, 6) == 0);  // its own unit by name, not the one you play
    b.unit.all.clear();
    b.unit.press(b.now, 0x99, 36, 100);
    b.pass(50);
    CHECK(b.unit.own[9][36]);
    CHECK(!heard(b.unit, 36));  // never back to where it came from
    CHECK(!heard(b.other, 36));
    b.unit.press(b.now, 0x89, 36, 0);
    b.pass(50);

    // To the other one: then it sends them and does not play them
    CHECK(b.main->plays(1, all_to(b.other.id), b.now) == Result::Ok);
    b.pass(200);
    CHECK_EQ(b.unit.port_use, band::PORT_SEND);
    b.unit.press(b.now, 0x99, 38, 90);
    b.pass(50);
    CHECK(!b.unit.own[9][38]);
    CHECK(b.other.down[9][38]);
    CHECK(!heard(b.unit, 38));
    b.unit.press(b.now, 0x89, 38, 0);
    b.pass(50);
    CHECK_EQ(b.other.sounds(), 0);

    // A held pad ends on the other one when the pads are unplugged
    b.unit.press(b.now, 0x99, 40, 90);
    b.pass(50);
    CHECK(b.other.down[9][40]);
    b.unit.on_port = {};
    b.pass(400);
    CHECK_EQ(b.other.sounds(), 0);
    b.main->view(b.view, b.now);
    CHECK(!b.view.device[1].plugged);
}

// With "the one you play": when that is the unit itself, it plays them itself, and nothing comes back
TEST(keys_from_a_unit_never_come_back_to_it)
{
    Both b(true);
    b.unit.abilities |= band::CAN_PORT;
    b.unit.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(b.unit.on_port.name, "Example Pads");
    if (!b.join()) {
        return;
    }
    b.pass(500);
    CHECK(b.main->plays(1, devices::start(), b.now) == Result::Ok);
    CHECK(b.main->choose(1, b.now) == Result::Ok);
    b.pass(200);
    CHECK_EQ(b.unit.port_use, band::PORT_COPY);
    b.unit.all.clear();
    b.unit.press(b.now, 0x90, 60, 100);
    b.unit.press(b.now, 0xb0, 64, 127);  // and the pedal
    b.pass(50);
    CHECK(b.unit.own[0][60]);
    CHECK(!heard(b.unit, 60));
    CHECK(!heard(b.other, 60));
    CHECK(std::none_of(b.unit.all.begin(), b.unit.all.end(), [](const Bytes &m) { return m[0] == 0xb0 && m[1] == 64; }));
    b.unit.press(b.now, 0x80, 60, 0);
    b.unit.press(b.now, 0xb0, 64, 0);
    b.pass(50);

    CHECK(b.main->choose(2, b.now) == Result::Ok);
    b.pass(200);
    CHECK_EQ(b.unit.port_use, band::PORT_SEND);
    b.unit.press(b.now, 0x90, 62, 100);
    b.pass(50);
    CHECK(b.other.down[0][62]);
    CHECK(!b.unit.own[0][62]);
    CHECK(!heard(b.unit, 62));
    b.unit.press(b.now, 0x80, 62, 0);
    b.pass(50);
    CHECK_EQ(b.other.sounds(), 0);
    CHECK_EQ(b.unit.sounds(), 0);
}

// It leaves the band with a pad held on the other one: that ends, and the device is gone
TEST(the_device_of_a_unit_that_leaves_lets_go)
{
    Both b(true);
    b.unit.abilities |= band::CAN_PORT;
    b.unit.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(b.unit.on_port.name, "Example Pads");
    if (!b.join()) {
        return;
    }
    b.pass(500);
    CHECK(b.main->plays(1, all_to(b.other.id), b.now) == Result::Ok);
    b.pass(200);
    b.unit.press(b.now, 0x99, 36, 100);
    b.pass(50);
    CHECK(b.other.down[9][36]);
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(100);  // at once, not after the 300 ms of silence
    CHECK_EQ(b.other.sounds(), 0);
    b.main->view(b.view, b.now);
    CHECK(!b.view.device[1].plugged);
    b.pass(300);
    CHECK_EQ(b.unit.port_use, band::PORT_KEEP);  // it keeps them to itself again
}

namespace {

void pads_on(Unit &u, const char *name = "Example Pads")
{
    u.abilities |= band::CAN_PORT;
    u.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(u.on_port.name, name);
}

int plugged(Both &b)  // devices besides the keyboard of the main board
{
    b.main->view(b.view, b.now);
    int n = 0;
    for (int d = 1; d < Conductor::kDevices; d++) {
        n += b.view.device[d].plugged;
    }
    return n;
}

}  // namespace

// The review of c233895: one that comes back without CAN_PORT, as with older firmware, has no port
// any more. Its device goes, and the place for it is free for another one
TEST(a_unit_that_comes_back_without_a_port_gives_up_its_device)
{
    Both b(true);
    pads_on(b.unit);
    if (!b.join()) {
        return;
    }
    b.pass(500);
    CHECK(pads_are_in(b));
    b.unit.abilities = static_cast<uint16_t>(b.unit.abilities & ~band::CAN_PORT);
    b.unit_starts(b.unit);
    b.pass(3000);
    CHECK(b.unit.in(b.now));
    CHECK_EQ(plugged(b), 0);
    pads_on(b.other, "Example Keys");
    b.unit_starts(b.other);
    b.pass(3000);
    CHECK_EQ(plugged(b), 1);
    CHECK(b.view.device[1].plugged && b.view.device[1].home == 2);
}

// The review of c233895: a pad held on the other one ends within the 300 ms in which a unit lets go,
// when its unit starts again, or when nothing comes from it for a while
TEST(a_pad_held_on_another_ends_when_its_unit_goes_quiet)
{
    for (const bool restarts : {true, false}) {
        Both b(true);
        pads_on(b.unit);
        if (!b.join()) {
            return;
        }
        b.pass(500);
        CHECK(b.main->plays(1, all_to(b.other.id), b.now) == Result::Ok);
        b.pass(200);
        CHECK_EQ(b.unit.port_use, band::PORT_SEND);
        b.unit.press(b.now, 0x99, 36, 100);
        b.pass(50);
        CHECK(b.other.down[9][36]);
        if (restarts) {
            b.unit_starts(b.unit);
        } else {
            b.unit.mute = true;
        }
        const int ms = b.until(1000, [&] { return b.other.sounds() == 0; });
        CHECK(ms >= 0 && ms <= static_cast<int>(band::kKeysGoneMs) + 100);
        b.unit.mute = false;
        b.pass(3000);
        CHECK(b.unit.in(b.now));
        b.unit.press(b.now, 0x89, 36, 0);
        b.pass(50);
        CHECK_EQ(b.other.sounds(), 0);
    }
}

// The review of c233895: with every place for a device taken, a unit with a port keeps it to
// itself, and sends nothing that the main board would drop. Once there is room it is taken in
TEST(a_port_without_room_stays_with_its_unit)
{
    Both b(true);
    for (int d = 1; d < Conductor::kDevices; d++) {
        band::Keyboard k = {true, static_cast<uint16_t>(0x100 + d), 1, {}};
        snprintf(k.name, sizeof k.name, "Example Hub %d", d);
        b.main->device(d, k, b.now);
    }
    pads_on(b.unit);
    if (!b.join()) {
        return;
    }
    b.pass(500);
    CHECK_EQ(b.unit.port_use, band::PORT_KEEP);
    const int midi = b.unit.from_type[band::MSG_MIDI];
    b.unit.press(b.now, 0x99, 36, 100);
    b.pass(50);
    CHECK(b.unit.own[9][36]);
    b.unit.press(b.now, 0x89, 36, 0);
    b.pass(500);
    CHECK_EQ(b.unit.from_type[band::MSG_MIDI], midi);
    b.main->device(3, band::Keyboard{}, b.now);  // unplugged
    b.pass(500);
    CHECK_EQ(b.unit.port_use, band::PORT_COPY);
    b.main->view(b.view, b.now);
    CHECK(b.view.device[3].plugged && b.view.device[3].home == 1);
}

// What a copy costs the radio: the messages from a unit while somebody plays fast on its own
// keyboard, and what comes with each HELLO, which a unit in the band sends only when it starts or
// comes back. The numbers are printed
TEST(what_a_copy_costs_the_radio)
{
    int midi[2] = {}, idle[2] = {}, hello[2] = {}, welcome[2] = {}, port[2] = {}, keyboard[2] = {}, pedal = 0, lossy = 0;
    for (const bool copy : {false, true}) {
        Both b(true);
        if (copy) {
            pads_on(b.unit);
        }
        if (!b.join()) {
            return;
        }
        b.pass(1000);
        CHECK_EQ(b.unit.port_use, copy ? band::PORT_COPY : band::PORT_KEEP);
        const int m = b.unit.from_type[band::MSG_MIDI];
        for (int i = 0; i < 80; i++) {  // 16 keys a second for 5 s, each held for half its time
            b.unit.press(b.now, 0x90, static_cast<uint8_t>(60 + i % 12), 100);
            b.pass(31);
            b.unit.press(b.now, 0x80, static_cast<uint8_t>(60 + i % 12), 0);
            b.pass(31);
        }
        midi[copy] = b.unit.from_type[band::MSG_MIDI] - m;
        if (copy) {  // the same with the pedal down all the time
            b.unit.press(b.now, 0xb0, 64, 127);
            const int before = b.unit.from_type[band::MSG_MIDI];
            for (int i = 0; i < 80; i++) {
                b.unit.press(b.now, 0x90, static_cast<uint8_t>(60 + i % 12), 100);
                b.pass(31);
                b.unit.press(b.now, 0x80, static_cast<uint8_t>(60 + i % 12), 0);
                b.pass(31);
            }
            pedal = b.unit.from_type[band::MSG_MIDI] - before;
            b.lost = 20;  // and over a radio that loses a fifth
            const int then = b.unit.from_type[band::MSG_MIDI];
            for (int i = 0; i < 80; i++) {
                b.unit.press(b.now, 0x90, static_cast<uint8_t>(60 + i % 12), 100);
                b.pass(31);
                b.unit.press(b.now, 0x80, static_cast<uint8_t>(60 + i % 12), 0);
                b.pass(31);
            }
            lossy = b.unit.from_type[band::MSG_MIDI] - then;
            b.lost = 0;
            b.unit.press(b.now, 0xb0, 64, 0);
        }
        b.pass(1000);
        const int quiet = b.unit.from_type[band::MSG_HELLO] + b.unit.to_type[band::MSG_PORT] + b.unit.from_type[band::MSG_KEYBOARD];
        b.pass(60000);
        idle[copy] = b.unit.from_type[band::MSG_HELLO] + b.unit.to_type[band::MSG_PORT] + b.unit.from_type[band::MSG_KEYBOARD] - quiet;
        const int h = b.unit.from_type[band::MSG_HELLO], w = b.unit.to_type[band::MSG_WELCOME];
        const int p = b.unit.to_type[band::MSG_PORT], k = b.unit.from_type[band::MSG_KEYBOARD];
        b.unit_starts(b.unit);
        b.pass(5000);
        CHECK(b.unit.in(b.now));
        hello[copy] = b.unit.from_type[band::MSG_HELLO] - h;
        welcome[copy] = b.unit.to_type[band::MSG_WELCOME] - w;
        port[copy] = b.unit.to_type[band::MSG_PORT] - p;
        keyboard[copy] = b.unit.from_type[band::MSG_KEYBOARD] - k;
        CHECK_EQ(b.unit.sounds(), 0);
    }
    printf("own keyboard, 16 keys a second: %.1f MIDI a second from the unit on keep, %.1f on copy\n", midi[0] / 4.96, midi[1] / 4.96);
    printf("the same on copy with the pedal held down: %.1f MIDI a second, %.1f when a fifth is lost\n", pedal / 4.96, lossy / 4.96);
    printf("60 s without playing: %d HELLO, PORT and KEYBOARD on keep, %d on copy\n", idle[0], idle[1]);
    printf("a restart: keep %d HELLO, %d WELCOME, %d PORT, %d KEYBOARD; copy %d, %d, %d, %d\n", hello[0], welcome[0], port[0],
           keyboard[0], hello[1], welcome[1], port[1], keyboard[1]);
    CHECK_EQ(midi[0], 0);
    CHECK(midi[1] <= 2 * 80 + 5 * 20);  // each key and its end, and what is held again every 50 ms
    CHECK(pedal <= 2 * 80 + 5 * 20);
    CHECK_EQ(idle[0] + idle[1], 0);
    CHECK_EQ(port[0], 0);
    CHECK_EQ(keyboard[0], 0);
    CHECK(port[1] >= 1 && port[1] <= welcome[1]);
    CHECK(keyboard[1] >= 1 && keyboard[1] <= port[1] + 1);
}

// The switch of the instrument -----------------------------------------------------------------

namespace {

// Pads on its port that play the other unit, one of them held with the pedal down
void pads_play_the_other(Both &b)
{
    pads_on(b.unit);
    b.unit.settings = b.unit.has_switch = true;
    b.unit.abilities |= band::CAN_SETTINGS;
    if (!b.join()) {
        return;
    }
    b.pass(1000);
    CHECK(pads_are_in(b));
    CHECK(b.main->plays(1, all_to(b.other.id), b.now) == Result::Ok);
    b.pass(200);
    CHECK_EQ(b.unit.port_use, band::PORT_SEND);
    b.unit.press(b.now, 0xb9, 64, 127);
    b.unit.press(b.now, 0x99, 36, 100);
    b.pass(50);
    CHECK(b.other.down[9][36]);
    CHECK_EQ(b.other.controller[9][64], 127);
}

int switch_of(Both &b)  // as the page has it, -1 for none
{
    b.main->view(b.view, b.now);
    const auto &s = b.view.unit[0].fixed[band::SET_SHARES_PORT];
    return s.known ? s.value : -1;
}

}  // namespace

// Off on the card: the instrument keeps its keyboard, and what it held elsewhere ends at once
TEST(the_switch_on_the_card_keeps_the_keyboard_on_its_instrument)
{
    Both b(true);
    pads_play_the_other(b);
    CHECK_EQ(switch_of(b), 1);
    const int sent = b.unit.to_type[band::MSG_SETTING], ports = b.unit.to_type[band::MSG_PORT];
    CHECK(b.main->change(1, band::SET_SHARES_PORT, 0, b.now) == Result::Ok);
    CHECK(!pads_are_in(b));  // at once, before the instrument has even heard of it
    b.pass(30);  // and not after 300 ms without MIDI
    CHECK_EQ(b.other.sounds(), 0);
    CHECK_EQ(b.other.controller[9][64], 0);  // the pedal is up again
    b.main->view(b.view, b.now);
    CHECK(!b.view.device[1].plugged);
    CHECK_EQ(b.unit.port_use, band::PORT_KEEP);
    CHECK_EQ(b.unit.value[3], 0);
    CHECK_EQ(switch_of(b), 0);
    CHECK_EQ(b.unit.to_type[band::MSG_SETTING], sent + 1);
    b.unit.press(b.now, 0x89, 36, 0);
    b.unit.press(b.now, 0x99, 38, 90);
    b.pass(100);
    CHECK(b.unit.own[9][38]);  // it plays them itself, as without a band
    CHECK(!b.other.down[9][38]);
    CHECK(!pads_are_in(b));
    CHECK_EQ(b.unit.to_type[band::MSG_PORT], ports + 2);  // 0, and again after the CHANGED
    b.unit.press(b.now, 0x89, 38, 0);

    // A restart of either side does not send it: the instrument keeps it
    b.unit_starts(b.unit);
    b.pass(3000);
    b.main_restarts(78);
    b.pass(3000);
    CHECK(b.unit.in(b.now));
    CHECK_EQ(b.unit.to_type[band::MSG_SETTING], sent + 1);
    CHECK_EQ(b.unit.value[3], 0);
    CHECK_EQ(switch_of(b), 0);
    CHECK_EQ(b.unit.port_use, band::PORT_KEEP);
    CHECK(!pads_are_in(b));

    // On again: the band has it, and what it plays is as it was set up
    CHECK(b.main->change(1, band::SET_SHARES_PORT, 1, b.now) == Result::Ok);
    b.pass(500);
    CHECK_EQ(b.unit.value[3], 1);
    CHECK(pads_are_in(b));
    CHECK(b.unit.port_use != band::PORT_KEEP);
}

// Off on the instrument's own page: the main board lets go as soon as the CHANGED comes
TEST(the_switch_on_the_instrument_lets_go_at_once)
{
    Both b(true);
    pads_play_the_other(b);
    const int ports = b.unit.to_type[band::MSG_PORT];
    b.unit.value[3] = 0;  // somebody switches it off on its page
    const int ms = b.until(250, [&] { return b.other.sounds() == 0; });
    CHECK(ms >= 0 && ms < 100);
    CHECK_EQ(b.other.controller[9][64], 0);
    b.pass(100);
    CHECK_EQ(switch_of(b), 0);
    CHECK(!pads_are_in(b));
    CHECK(b.unit.to_type[band::MSG_PORT] > ports);  // PORT 0 again after the CHANGED
    b.unit.press(b.now, 0x89, 36, 0);
    b.unit.press(b.now, 0x99, 40, 90);
    b.pass(100);
    CHECK(b.unit.own[9][40]);
    CHECK(!b.other.down[9][40]);
    b.unit.press(b.now, 0x89, 40, 0);
    b.unit.value[3] = 1;  // and on again there
    b.pass(500);
    CHECK_EQ(switch_of(b), 1);
    CHECK(pads_are_in(b));
    CHECK(b.unit.port_use != band::PORT_KEEP);
}

// Switched off on the card and on again on the instrument while the first is still on its way:
// the last one counts, also on the main board
TEST(the_last_move_of_the_switch_counts)
{
    Both b(true);
    pads_play_the_other(b);
    CHECK(b.main->change(1, band::SET_SHARES_PORT, 0, b.now) == Result::Ok);
    b.pass(30);
    CHECK_EQ(b.other.sounds(), 0);
    b.unit.press(b.now, 0x89, 36, 0);
    b.pass(70);           // the instrument has told it is off
    b.unit.value[3] = 1;  // within the 300 ms in which the main board holds its own
    b.pass(1000);
    CHECK_EQ(switch_of(b), 1);
    CHECK(pads_are_in(b));
    CHECK(b.unit.port_use != band::PORT_KEEP);
}

// Switched off on the card, and on again on the instrument before it looked at its values once
// more: the instrument answers the SETTING anyway, so the main board does not keep 0 while the
// instrument has 1 (the review of lane/switch)
TEST(a_switch_that_is_back_before_the_next_look_is_told)
{
    Both b(true);
    pads_play_the_other(b);
    CHECK(b.main->change(1, band::SET_SHARES_PORT, 0, b.now) == Result::Ok);
    for (int ms = 0; ms < 200 && b.unit.value[3] != 0; ms++) {
        b.pass(1);
    }
    CHECK_EQ(b.unit.value[3], 0);
    b.unit.value[3] = 1;  // within the same 40 ms, so 1 is what it told last
    b.pass(1000);
    CHECK_EQ(switch_of(b), 1);
    CHECK(pads_are_in(b));
    CHECK(b.unit.port_use != band::PORT_KEEP);
}

// A unit with a port that does not list the switch counts as on, and its card shows none
TEST(a_port_without_a_switch_counts_as_on)
{
    Both b(true);
    pads_on(b.unit);
    b.unit.settings = true;
    b.unit.abilities |= band::CAN_SETTINGS;
    if (!b.join()) {
        return;
    }
    b.pass(1000);
    CHECK_EQ(switch_of(b), -1);
    CHECK(pads_are_in(b));
    CHECK_EQ(b.unit.port_use, band::PORT_COPY);
}

// It starts again by itself and keeps its port to itself, until the main board tells it again
TEST(a_unit_that_restarts_is_asked_for_its_port_again)
{
    Both b(true);
    b.unit.abilities |= band::CAN_PORT;
    b.unit.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(b.unit.on_port.name, "Example Pads");
    if (!b.join()) {
        return;
    }
    b.pass(500);
    CHECK(b.main->plays(1, all_to(b.other.id), b.now) == Result::Ok);
    b.pass(200);
    CHECK_EQ(b.unit.port_use, band::PORT_SEND);
    b.unit_starts(b.unit);
    CHECK_EQ(b.unit.port_use, band::PORT_SEND);  // the test unit does not forget it by itself
    b.unit.port_use = band::PORT_KEEP;            // a real one does
    b.pass(3000);
    CHECK(b.unit.in(b.now));
    CHECK_EQ(b.unit.port_use, band::PORT_SEND);
    CHECK(pads_are_in(b));
    b.unit.press(b.now, 0x99, 36, 100);
    b.pass(50);
    CHECK(b.other.down[9][36]);
}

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
        CHECK(b.unit.in(b.now));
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
            CHECK(b.unit.in(b.now));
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
                CHECK(b.unit.in(b.now));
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

// The SID's full list of 254 settings, with several values changed from 0 while the unit is out of
// reach for 9 s, or off for 9 s: the main board has the whole list again afterwards, with the
// values as they are now. Over a radio that loses some
TEST(a_real_unit_with_the_full_list_has_it_again_after_9_s_away)
{
    for (const bool off : {false, true}) {
        Both b;
        b.unit.sid_list = true;
        b.unit.abilities |= band::CAN_SETTINGS;
        if (!b.join()) {
            return;
        }
        int count = 0;
        uint32_t list = 0;
        CHECK(b.until(3000, [&] { return b.main->settings(1, count, list) && count == Unit::kSidRows; }) >= 0);
        const uint32_t before = list;
        b.lost = 10;
        const auto away = [&](bool yes) {
            if (off) {
                b.unit.on = !yes;
            } else {
                b.unit.deaf = b.unit.mute = yes;
            }
        };
        away(true);
        // A sound, transpose, volume, the chip and fields of all three sounds, each in its range
        std::map<uint16_t, uint16_t> &v = b.unit.sid_value;
        v[1] = 140, v[16] = 2, v[18] = 48, v[22] = 40, v[0x1000] = 100, v[0x1003] = 201, v[0x1100 + 70] = 7, v[0x1240] = 63;
        b.pass(9000);
        CHECK(!b.here());
        away(false);
        if (off) {
            b.unit_starts(b.unit);
        }
        const auto all_there = [&] {
            const Conductor::Row *rows = b.main->settings(1, count, list);
            if (!rows || count != Unit::kSidRows || list == before) {
                return false;
            }
            for (int i = 0; i < count; i++) {
                if (rows[i].kind != band::SETTING_PRESS && rows[i].value != b.unit.sid(rows[i].number)) {
                    return false;
                }
            }
            return true;
        };
        const int ms = b.until(20000, all_there);
        printf("  %s for 9 s: the whole list again %d ms later\n", off ? "off" : "out of reach", ms);
        CHECK(ms >= 0 && b.here());
    }
}

// An instrument of a maker with a bug: some of its values are above the span of their row, on the
// first page of its list and on a later one. The main board takes the whole list all the same, with
// the highest value for those, and so for what it says in CHANGED later. The rest of the instrument
// can be used as ever
TEST(a_real_unit_with_values_above_their_span_has_its_list)
{
    Both b;
    b.lost = 10;
    b.unit.sid_list = b.unit.loose = true;
    b.unit.abilities |= band::CAN_SETTINGS;
    std::map<uint16_t, uint16_t> &v = b.unit.sid_value;
    v[1] = 300, v[18] = 99, v[0x1000] = 200, v[0x1003] = 17, v[0x1200 + 70] = 1000;  // 255, 72 and 127 steps
    if (!b.join()) {
        return;
    }
    int count = 0;
    uint32_t list = 0;
    const auto now_is = [&](uint16_t number) {
        const Conductor::Row *rows = b.main->settings(1, count, list);
        for (int i = 0; rows && i < count; i++) {
            if (rows[i].number == number) {
                return static_cast<int>(rows[i].value);
            }
        }
        return -1;
    };
    const int ms = b.until(5000, [&] { return b.main->settings(1, count, list) && count == Unit::kSidRows; });
    printf("  values above their span: the whole list after %d ms\n", ms);
    CHECK(ms >= 0);
    CHECK_EQ(now_is(1), 255);
    CHECK_EQ(now_is(18), 72);
    CHECK_EQ(now_is(0x1000), 127);
    CHECK_EQ(now_is(0x1003), 17);
    CHECK_EQ(now_is(0x1200 + 70), 127);
    v[0x1003] = 40;
    v[0x1000] = 500;
    CHECK(b.until(3000, [&] { return now_is(0x1003) == 40; }) >= 0);
    CHECK_EQ(now_is(0x1000), 127);
    CHECK(b.here());
}

// The skin of the band with the real code of both sides, over a radio that loses some: it gets to
// an instrument that keeps it, follows every change, and an older one without CAN_SKIN gets no
// SETTING of it. Removed, the instrument has none again
TEST(a_real_unit_takes_the_skin_of_the_band)
{
    Both b(true);
    b.unit.abilities |= band::CAN_SKIN;
    b.unit.takes_skin = true;
    b.main->skin(4, b.now);
    if (!b.join()) {
        return;
    }
    b.pass(1000);
    CHECK_EQ(b.unit.skin_is, 4);
    CHECK_EQ(b.other.skins, 0);
    b.lost = 30;
    for (int skin = 1; skin <= 13; skin++) {
        b.main->skin(skin, b.now);
        b.pass(400);
    }
    b.lost = 0;
    b.pass(3000);
    CHECK_EQ(b.unit.skin_is, 13);
    CHECK_EQ(b.other.skins, 0);
    CHECK_EQ(b.other.to_type[band::MSG_SETTING], 0);
    const int sent = b.unit.to_type[band::MSG_SETTING];
    b.pass(3000);
    CHECK_EQ(b.unit.to_type[band::MSG_SETTING], sent);  // it has said so, and nothing goes again
    CHECK(b.main->remove(1, b.now) == Result::Ok);
    b.pass(1000);
    CHECK_EQ(b.unit.skin_is, 0);
}
