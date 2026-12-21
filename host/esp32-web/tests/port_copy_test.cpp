/*
 * port_copy_test.cpp
 * Description: PC tests for port_copy.h: what the keyboard on the USB port plays, for the main board
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdint.h>

#include <atomic>
#include <thread>

#include "port_copy.h"
#include "test.h"

namespace {

using Next = PortCopy::Next;

bool hear(PortCopy &p, uint8_t a, uint8_t b, uint8_t c, int64_t at = 0, bool learning = false)
{
    const uint8_t m[3] = {a, b, c};
    return p.heard(m, 3, at, learning);
}

}  // namespace

TEST(the_port_is_kept_until_the_main_board_asks)
{
    PortCopy p;
    uint8_t m[3] = {};
    int64_t at = 0;
    CHECK(hear(p, 0x90, 60, 100));
    CHECK(p.next(m, at) == Next::Nothing);
    // A copy, and it is played here as well
    p.use(band::PORT_COPY);
    CHECK(hear(p, 0x91, 61, 100, 5));
    CHECK(p.next(m, at) == Next::Message);
    CHECK(m[0] == 0x91 && m[1] == 61 && m[2] == 100 && at == 5);
    CHECK(p.next(m, at) == Next::Nothing);
    // Only sent: not played here, apart from the end of a note and while learning
    p.use(band::PORT_SEND);
    CHECK(!hear(p, 0x90, 62, 100));
    CHECK(hear(p, 0x80, 62, 0));
    CHECK(hear(p, 0x90, 62, 0));
    CHECK(!hear(p, 0xb0, 7, 90));
    CHECK(hear(p, 0xb0, 7, 90, 0, true));
    int n = 0;
    while (p.next(m, at) == Next::Message) {
        n++;
    }
    CHECK_EQ(n, 5);
    // Messages that are not for a channel stay here
    const uint8_t clock = 0xf8;
    CHECK(p.heard(&clock, 1, 0, false));
    CHECK(p.next(m, at) == Next::Nothing);
    // Two bytes, and data bytes that are too high
    const uint8_t program[2] = {0xc0, 0xff};
    CHECK(!p.heard(program, 2, 0, false));
    CHECK(p.next(m, at) == Next::Message);
    CHECK(m[0] == 0xc0 && m[1] == 0x7f && m[2] == 0);
}

TEST(the_port_drops_what_waits_from_before)
{
    PortCopy p;
    uint8_t m[3] = {};
    int64_t at = 0;
    p.use(band::PORT_SEND);
    hear(p, 0x90, 60, 100);
    p.use(band::PORT_COPY);
    CHECK(p.next(m, at) == Next::Nothing);
    hear(p, 0x90, 60, 100);
    p.use(band::PORT_KEEP);
    hear(p, 0x90, 61, 100);
    CHECK(p.next(m, at) == Next::Nothing);
}

TEST(a_full_port_lets_go)
{
    PortCopy p;
    uint8_t m[3] = {};
    int64_t at = 0;
    p.use(band::PORT_COPY);
    // As the review found it: a knob, a note, and its end finds no room
    for (int i = 0; i < PortCopy::kRoom - 1; i++) {
        hear(p, 0xb0, 1, static_cast<uint8_t>(i & 127), i);
    }
    hear(p, 0x90, 60, 100);
    hear(p, 0x80, 60, 0);
    // What waits goes too, as the note would start again after the let-go and hang
    CHECK(p.next(m, at) == Next::LetGo);
    CHECK(p.next(m, at) == Next::Nothing);
    // And it goes on
    hear(p, 0x90, 61, 100, 7);
    CHECK(p.next(m, at) == Next::Message);
    CHECK(m[1] == 61 && at == 7);
    // Another use starts afresh, without a let-go: BandUnit has let go of it all
    for (int i = 0; i <= PortCopy::kRoom; i++) {
        hear(p, 0x90, 60, 100);
    }
    p.use(band::PORT_SEND);
    CHECK(p.next(m, at) == Next::Nothing);
}

TEST(a_keyboard_that_goes_lets_go_in_its_place)
{
    PortCopy p;
    uint8_t m[3] = {};
    int64_t at = 0;
    p.let_go();  // kept here: nothing to tell
    CHECK(p.next(m, at) == Next::Nothing);
    p.use(band::PORT_SEND);
    hear(p, 0x90, 60, 100, 1);
    p.let_go();
    hear(p, 0x90, 61, 100, 2);
    CHECK(p.next(m, at) == Next::Message && m[1] == 60);
    CHECK(p.next(m, at) == Next::LetGo);
    CHECK(p.next(m, at) == Next::Message && m[1] == 61);
    CHECK(p.next(m, at) == Next::Nothing);
}

TEST(the_usb_task_hears_of_each_new_use_once)
{
    PortCopy p;
    CHECK(!p.changed());
    p.use(band::PORT_SEND);
    CHECK(p.changed());
    CHECK(!p.changed());
    p.use(band::PORT_SEND);
    CHECK(!p.changed());
    p.use(band::PORT_COPY);
    p.use(band::PORT_SEND);
    CHECK(!p.changed());  // back where it was before the USB task looked
    p.use(band::PORT_COPY);
    CHECK(p.changed());
    // It asks whether the page learns a knob only where that decides it
    int asked = 0;
    const uint8_t on[3] = {0x90, 60, 100}, off[3] = {0x80, 60, 0};
    CHECK(p.heard(on, 3, 0, [&] { return ++asked, false; }));
    p.use(band::PORT_SEND);
    CHECK(p.heard(off, 3, 0, [&] { return ++asked, false; }));
    CHECK_EQ(asked, 0);
    CHECK(!p.heard(on, 3, 0, [&] { return ++asked, false; }));
    CHECK(p.heard(on, 3, 0, [&] { return ++asked, true; }));
    CHECK_EQ(asked, 2);
}

TEST(the_port_works_between_two_tasks)
{
    PortCopy p;
    p.use(band::PORT_COPY);
    constexpr int kMessages = 200000;
    std::atomic<bool> done{false};
    std::thread usb([&] {
        for (int i = 0; i < kMessages; i++) {
            hear(p, 0x90, static_cast<uint8_t>(i & 127), 100, i);
            if (i % 50 == 0) {
                std::this_thread::yield();
            }
        }
        done = true;
    });
    int64_t last = -1;
    int got = 0, let_go = 0;
    uint8_t m[3] = {};
    int64_t at = 0;
    for (;;) {
        const bool finished = done;  // before the look: what came until then is in it
        const Next next = p.next(m, at);
        if (next == Next::Message) {
            CHECK(at > last && m[1] == (at & 127));  // in order, and whole
            last = at;
            got++;
        } else if (next == Next::LetGo) {
            let_go++;
        } else if (finished) {
            break;
        } else {
            std::this_thread::yield();
        }
    }
    usb.join();
    CHECK(got + let_go > 0 && got <= kMessages);
    CHECK(let_go > 0 || got == kMessages);
    CHECK(let_go > 0 || last == kMessages - 1);
}
