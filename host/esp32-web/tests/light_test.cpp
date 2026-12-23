/*
 * light_test.cpp
 * Description: PC tests for light_mix.h: the brightness, red only for errors, colours of the voices
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "light_mix.h"

#include "test.h"

using namespace light;

namespace {

int top(const Colour &c) { return std::max({c.red, c.green, c.blue}); }

Now at_full()
{
    Now n;
    n.percent = 100;
    return n;
}

}  // namespace

TEST(the_light_keeps_to_its_brightness)
{
    CHECK_EQ(most(0), 0);
    CHECK_EQ(most(1), 1);
    CHECK_EQ(most(kStartPercent), 15);  // dim is how it starts
    CHECK_EQ(Now().percent, kStartPercent);
    CHECK_EQ(most(100), 255);
    CHECK_EQ(most(-5), 0);
    CHECK_EQ(most(1000), 255);
    test::Random random(5);
    int seen[101] = {};
    for (int i = 0; i < 200000; i++) {
        Now n;
        n.percent = static_cast<int>(random.below(101));
        n.error = random.below(10) == 0;
        n.looking = random.below(3) == 0;
        for (uint8_t &level : n.level) {
            level = random.below(2) ? 255 : random.byte();
        }
        n.levels_ago = random.below(600);
        n.flash_ago = random.below(150);
        n.beat_ago = random.below(80);
        n.bar = random.below(2);
        n.clock = random.next();
        const int is = top(mix(n));
        CHECK(is <= most(n.percent));
        seen[n.percent] = std::max(seen[n.percent], is);
    }
    for (int p = 0; p <= 100; p++) {
        CHECK_EQ(seen[p], most(p));
        Now idle;
        idle.percent = p;
        CHECK((top(mix(idle)) > 0) == (p > 0));  // it shows that it is on, down to 1 percent
    }
}

TEST(the_light_speaks_like_the_one_of_the_module)
{
    Now n = at_full();
    const Colour idle = {0, 0, 32};
    CHECK(mix(n) == idle);
    n.levels_ago = 0;
    CHECK(mix(n) == idle);  // all silent is idle too
    n.level[0] = 255;
    CHECK(mix(n) == (Colour{0, 255, 10}));
    n.level[0] = 0;
    n.level[1] = 255;
    CHECK(mix(n) == (Colour{0, 0, 255}));
    n.level[1] = 0;
    n.level[2] = 255;
    CHECK(mix(n) == (Colour{255, 127, 10}));  // amber, and not red
    n.levels_ago = kLevelsMs;
    CHECK(mix(n) == idle);  // old news
    n.error = true;
    n.levels_ago = 0;
    CHECK(mix(n) == (Colour{255, 0, 0}));
}

// The clock has 32 bits. Half a round after the last note or error it must not come back
TEST(the_light_does_not_come_back_after_weeks)
{
    for (const uint32_t start : {1u, 12345u, UINT32_MAX - 50}) {
        std::atomic<uint32_t> note{start}, error{start + 3000};
        CHECK_EQ(ago(start, note), 0);
        CHECK_EQ(ago(start - 1, note), 0);  // it came between the look at the clock and at the note
        CHECK_EQ(ago(start + 100, note), 100);
        CHECK(lasts(start, error));
        CHECK(lasts(start + 2999, error));
        CHECK(!lasts(start + 3000, error));
        for (uint32_t at = 3020; at < UINT32_MAX - 40000000; at += 40000000) {
            if (!CHECK_EQ(ago(start + at, note), kNever) || !CHECK(!lasts(start + at, error))) return;
        }
        note = start;
        CHECK_EQ(ago(start + 1, note), 1);  // and the next one shows
    }
}

TEST(a_note_and_a_beat_flash_and_go)
{
    Now n = at_full();
    n.flash_ago = 0;
    CHECK(mix(n) == (Colour{127, 127, 159}));
    n.flash_ago = kFlashMs / 2;
    CHECK(mix(n) == (Colour{63, 63, 95}));
    n.flash_ago = kFlashMs;
    CHECK(mix(n) == (Colour{0, 0, 32}));
    n.beat_ago = 0;
    const Colour beat = mix(n);
    n.bar = true;
    CHECK(mix(n).green > beat.green && beat.green > 0);
    n = at_full();
    n.looking = true;
    CHECK(mix(n) == (Colour{0, 0, 0}));
    n.clock = kPulseMs / 2;
    CHECK(mix(n) == (Colour{0, 0, 85}));
}
