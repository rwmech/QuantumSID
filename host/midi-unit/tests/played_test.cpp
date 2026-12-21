/*
 * played_test.cpp
 * Description: somebody plays on gear that gives everything back, or nothing, while the band plays
 *              it too. What reaches the band is what he played and no more, and all of it ends
 * Status: complete
 * Required: built and started by run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <deque>
#include <string>
#include <vector>

#include "played.h"

namespace {

int g_failed = 0;
void check(bool good, const char *what)
{
    if (good) return;
    g_failed++;
    if (g_failed < 40) printf("FAIL played: %s\n", what);
}

uint32_t g_seed = 1;
uint32_t random(uint32_t below)
{
    g_seed = g_seed * 1664525 + 1013904223;
    return (g_seed >> 8) % below;
}

using Bytes = std::vector<uint8_t>;

// What the band makes of it
struct Band {
    bool down[16][128] = {};
    uint8_t pedal = 0;
    int bend = 8192;
    int starts = 0, all = 0, rests = 0;
    std::vector<Bytes> got;
    int64_t last_at = 0;

    void take(Played &p)
    {
        Played::Message m;
        for (;;) {
            const Played::Next n = p.next(m);
            if (n == Played::Next::Nothing) return;
            if (n == Played::Next::LetGo) {
                memset(down, 0, sizeof down);
                pedal = 0;
                bend = 8192;
                rests++;
                continue;
            }
            const uint8_t *d = m.data;
            all++;
            last_at = m.at;
            got.push_back(Bytes(d, d + 3));
            const bool on = (d[0] & 0xf0) == 0x90 && d[2];
            if (on || (d[0] & 0xf0) == 0x80 || (d[0] & 0xf0) == 0x90) down[d[0] & 15][d[1]] = on;
            starts += on;
            if ((d[0] & 0xf0) == 0xb0 && d[1] == 64) pedal = d[2];
            if ((d[0] & 0xf0) == 0xe0) bend = d[1] | d[2] << 7;
        }
    }
    int sounding() const
    {
        int n = 0;
        for (const auto &c : down) {
            for (const bool d : c) n += d;
        }
        return n;
    }
    bool rests_now() const { return !sounding() && pedal < 64 && bend == 8192; }
};

struct Bench {
    Played played;
    Band band;
    int64_t now = 5000000;
    bool gives_back = false;
    int64_t delay = 5000;

    Bench() { played.pass_on(true); }
    void out(const Bytes &m)  // the band plays the gear
    {
        played.sent(m.data(), m.size(), static_cast<uint32_t>(now));
        if (gives_back) way_back_.push_back({now + delay, m});
    }
    bool in(const Bytes &m) { return played.came(m.data(), m.size(), now); }  // somebody plays it
    void pass(int64_t us)
    {
        const int64_t end = now + us;
        while (!way_back_.empty() && way_back_.front().at <= end) {
            now = std::max(now, way_back_.front().at);
            const Bytes m = way_back_.front().m;
            way_back_.pop_front();
            in(m);
        }
        now = end;
    }

private:
    struct Back {
        int64_t at;
        Bytes m;
    };
    std::deque<Back> way_back_;
};

void test_plain()
{
    Bench b;
    b.in({0x93, 60, 100});
    const int64_t at = b.now;
    b.band.take(b.played);
    check(b.band.down[3][60] && b.band.last_at == at, "what is played does not get through as it is");
    b.in({0xb3, 64, 127});
    b.in({0xe3, 1, 2});
    b.in({0xd3, 70});
    b.in({0xc3, 5});
    b.in({0xa3, 60, 9});
    b.in({0xfe});
    b.in({0x93, 60, 0});
    b.band.take(b.played);
    const std::vector<Bytes> want = {{0x93, 60, 100}, {0xb3, 64, 127}, {0xe3, 1, 2}, {0xd3, 70, 0}, {0xc3, 5, 0}, {0xa3, 60, 9}, {0x93, 60, 0}};
    check(b.band.got == want, "what is played does not get through as it is");
    for (const Bytes &m : {Bytes{0x90}, Bytes{}, Bytes{0x90, 200, 1}, Bytes{0x90, 1, 200}, Bytes{60, 60, 60}, Bytes{0xf0, 1, 2, 3}}) {
        check(!b.in(m), "nonsense is handed on");
    }
    b.band.take(b.played);
    check(b.band.got == want, "nonsense is handed on");
}

void test_asked_for()
{
    Bench b;
    b.in({0x90, 60, 100});
    b.band.take(b.played);
    b.played.pass_on(true);
    b.band.take(b.played);
    check(b.band.sounding() == 1, "asking again lets go");
    b.in({0x90, 61, 100});
    b.played.pass_on(false);
    b.in({0x90, 62, 100});
    b.band.take(b.played);
    check(b.band.sounding() == 0 && b.band.starts == 1, "what the band does not want goes on");
    check(b.band.rests == 0, "a let-go goes out while the band wants nothing");
    b.played.pass_on(true);
    b.in({0x80, 60, 0});
    b.in({0x90, 64, 100});
    b.band.take(b.played);
    check(b.band.down[0][64] && b.band.sounding() == 1 && b.band.rests == 1, "it does not begin again");
    b.played.gone();
    b.played.gone();
    b.band.take(b.played);
    check(b.band.rests_now() && b.band.rests == 2, "a key hangs in the band when the gear is unplugged");
}

void test_gives_back()
{
    for (const int64_t delay : {1000, 20000, 250000}) {
        Bench b;
        b.gives_back = true;
        b.delay = delay;
        for (int n = 0; n < 128; n++) b.out({0x80, uint8_t(n), 64});  // as after plugging in
        for (int i = 0; i < 500; i++) {
            const uint8_t key = 40 + random(40);
            b.out({0x92, key, uint8_t(1 + random(127))});
            if (!random(4)) b.out({0xb2, 64, uint8_t(random(128))});
            if (!random(4)) b.out({0xe2, uint8_t(random(128)), uint8_t(random(128))});
            if (!random(4)) b.out({0xd2, uint8_t(random(128))});
            if (!random(9)) b.out({0xc2, uint8_t(random(128))});
            b.pass(random(20000));
            b.out({0x82, key, 64});
            b.pass(random(5000));
        }
        b.pass(1000000);
        b.band.take(b.played);
        check(b.band.all == 0 && b.band.rests == 0, "what the band plays comes back as if somebody had played it");
        check(b.played.figures().echoes > 1000, "what came back is not counted");

        // And somebody plays along, also on a key that the band holds
        b.out({0x90, 60, 80});
        b.pass(300000);
        b.in({0x90, 60, 90});
        b.in({0x90, 61, 90});
        b.in({0xb0, 64, 127});
        b.band.take(b.played);
        check(b.band.sounding() == 2 && b.band.pedal == 127, "playing along does not reach the band");
        b.out({0xb0, 64, 127});
        b.out({0x80, 60, 64});
        b.out({0xb0, 64, 0});
        b.pass(300000);
        b.band.take(b.played);
        check(b.band.sounding() == 2 && b.band.pedal == 127, "the band lets go and ends what somebody holds");
        b.in({0x80, 60, 0});
        b.in({0x80, 61, 0});
        b.in({0xb0, 64, 0});
        b.band.take(b.played);
        check(b.band.rests_now(), "a key or pedal hangs in the band");
    }
}

// Somebody switches that off in the menu of the gear, while the band holds a key
void test_stops_giving_back()
{
    Bench b;
    b.gives_back = true;
    for (int n = 0; n < 20; n++) b.out({0x80, uint8_t(n), 64});
    b.out({0x90, 60, 80});
    b.pass(100000);
    b.gives_back = false;
    b.out({0x80, 60, 64});
    b.pass(1000000);
    b.in({0x90, 60, 33});
    b.in({0xb0, 64, 127});
    b.out({0x90, 60, 80});
    b.out({0x80, 60, 64});
    b.out({0xb0, 64, 0});
    b.in({0x80, 60, 0});
    b.in({0xb0, 64, 0});
    b.band.take(b.played);
    check(b.band.starts == 1, "a key is lost after the gear stopped giving back");
    check(b.band.rests_now(), "a key or pedal hangs in the band after the gear stopped giving back");
}

// Gear that gives nothing back. Somebody plays the same as the band at the same time
void test_together()
{
    Bench b;
    b.in({0x90, 60, 70});
    b.in({0xb0, 64, 127});
    b.in({0xe0, 0, 100});
    b.in({0xd0, 50});
    b.out({0x90, 60, 100});
    b.out({0xb0, 64, 127});
    b.pass(50000);
    b.out({0x80, 60, 64});
    b.out({0xb0, 64, 0});
    b.out({0xe0, 0, 64});
    b.out({0xd0, 0});
    b.in({0x80, 60, 0});
    b.in({0xb0, 64, 0});
    b.in({0xe0, 0, 64});
    check(b.in({0xd0, 0}), "a key or pedal hangs in the band");
    b.band.take(b.played);
    check(b.band.starts == 1 && b.band.rests_now(), "a key or pedal hangs in the band");

    // Even as loud as the band: then that one is lost, and nothing may hang after it
    b.out({0x90, 62, 100});
    b.in({0x90, 62, 100});
    b.pass(1000000);
    b.out({0x80, 62, 64});
    b.pass(1000000);
    b.in({0x80, 62, 0});
    b.in({0x90, 62, 30});
    b.band.take(b.played);
    check(b.band.sounding() == 1, "a key is lost long after one that was taken for ours");
    b.out({0x90, 62, 100});
    b.out({0x80, 62, 64});
    b.in({0x80, 62, 0});
    b.band.take(b.played);
    check(b.band.rests_now(), "a key or pedal hangs in the band");

    // The same a moment too late is no echo
    b.out({0x90, 64, 100});
    b.pass(Played::kBack + 1000);
    check(b.in({0x90, 64, 100}), "a key is lost long after the band played it");
    b.in({0x80, 64, 0});
    b.band.take(b.played);
    check(b.band.rests_now(), "a key or pedal hangs in the band");
}

// The radio takes nothing for a while
void test_full()
{
    Bench b;
    b.in({0x90, 60, 100});
    b.band.take(b.played);
    for (int i = 0; i < 1000; i++) b.in({0xb0, 1, uint8_t(1 + i % 100)});
    for (int n = 30; n < 40; n++) b.in({0x90, uint8_t(n), 100});
    b.in({0x80, 60, 0});
    for (int n = 30; n < 40; n++) b.in({0x80, uint8_t(n), 0});
    b.band.take(b.played);
    check(b.band.rests_now() && b.band.rests == 0, "a wheel takes the room of an end");
    check(b.played.figures().refused > 800 && b.played.figures().broken == 0, "what had no room is not counted");
    for (int n = 0; n < 100; n++) {
        b.in({0x90, uint8_t(n), 100});
        b.band.take(b.played);
    }
    for (int i = 0; i < 100; i++) b.in({0x91, 60, 100});
    for (int n = 0; n < 100; n++) b.in({0x80, uint8_t(n), 0});
    b.in({0x81, 60, 0});
    b.band.take(b.played);
    check(b.band.rests_now() && b.band.rests == 1 && b.played.figures().broken > 0, "a key hangs after a full queue");
}

// Both at random, on gear of either kind, over the moment when the time starts over
void test_random(int rounds)
{
    for (int round = 0; round < rounds; round++) {
        g_seed = round + 1;
        Bench b;
        b.now = (1LL << 32) - 3000000;
        b.gives_back = round % 2;
        b.delay = 500 + random(200000);
        bool ours[128] = {}, theirs[128] = {};
        bool pedal = false, our_pedal = false;
        int played = 0;
        for (int i = 0; i < 2000; i++) {
            const uint8_t key = 50 + random(12);
            switch (random(8)) {
            case 0: case 1: case 2:
                ours[key] = !ours[key];
                b.out({uint8_t(ours[key] ? 0x90 : 0x80), key, uint8_t(2 + 2 * random(60))});
                break;
            case 3: case 4: case 5:
                theirs[key] = !theirs[key];
                b.in({uint8_t(theirs[key] ? 0x90 : 0x80), key, uint8_t(1 + 2 * random(60))});  // never as loud
                played += theirs[key];
                break;
            case 6:
                pedal = !pedal;
                b.in({0xb0, 64, uint8_t(pedal ? 127 : 0)});
                break;
            default:
                our_pedal = !our_pedal;
                b.out({0xb0, 64, uint8_t(our_pedal ? 100 : 0)});
            }
            b.pass(random(30000));
            if (random(3)) b.band.take(b.played);
        }
        for (int n = 0; n < 128; n++) {
            if (ours[n]) b.out({0x80, uint8_t(n), 64});
            if (theirs[n]) b.in({0x80, uint8_t(n), 0});
        }
        b.in({0xb0, 64, 0});
        b.pass(1000000);
        b.band.take(b.played);
        check(b.band.rests_now(), "a key or pedal hangs in the band after a long evening");
        check(b.band.starts == played, "not every key that was played got through, or more than that");
    }
}

}  // namespace

int main(int count, char **)
{
    test_plain();
    test_asked_for();
    test_gives_back();
    test_stops_giving_back();
    test_together();
    test_full();
    test_random(count < 2 ? 2000 : 60);
    printf("what is played on the gear: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
