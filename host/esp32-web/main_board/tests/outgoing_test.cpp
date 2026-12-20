/*
 * outgoing_test.cpp
 * Description: PC tests of what waits for the radio: keys first, always room for them, and
 *              nothing overtakes anything on its way to one unit
 * Status: complete
 * Required: outgoing.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "outgoing.h"

#include <memory>

#include "test.h"

namespace {

struct Queue {
    std::unique_ptr<Outgoing> out{new Outgoing()};
    Outgoing::Item item;

    bool put(int unit, uint8_t type, uint16_t seq)  // unit 0: to all
    {
        uint8_t content[band::kMaxContent] = {}, frame[band::kMaxFrame];
        const size_t n = band::encode_frame(type, 1, seq, content, 4, frame);
        if (!unit) {
            out->send_all(frame, n);
            return true;
        }
        const uint8_t to[6] = {2, 0, 0, 0, 0, static_cast<uint8_t>(unit)};
        return out->send(to, frame, n);
    }
    int next()  // the number of the message, -1 for none
    {
        return out->take(item) ? item.frame[8] | item.frame[9] << 8 : -1;
    }
};

}  // namespace

TEST(keys_go_first)
{
    Queue q;
    q.put(1, band::MSG_PING, 1);
    q.put(0, band::MSG_HERE, 2);
    q.put(2, band::MSG_SETTING, 3);
    q.put(2, band::MSG_MIDI, 4);
    q.put(3, band::MSG_MIDI, 5);
    // To unit 2 the older one still goes first, or the unit would drop it
    for (const int wanted : {3, 4, 5, 1, 2, -1}) {
        CHECK_EQ(q.next(), wanted);
    }
}

TEST(keys_that_would_be_late_can_be_taken_out)
{
    Queue q;
    q.put(1, band::MSG_PING, 1);
    q.put(2, band::MSG_MIDI, 2);
    q.put(0, band::MSG_HERE, 3);
    q.put(2, band::MSG_SETTING, 4);
    q.put(3, band::MSG_MIDI, 5);
    for (const int wanted : {2, 5}) {
        CHECK(q.out->take_keys(q.item));
        CHECK_EQ(q.item.frame[8] | q.item.frame[9] << 8, wanted);
    }
    CHECK(!q.out->take_keys(q.item));
    CHECK_EQ(q.out->waiting(), 3);
    CHECK(q.put(2, band::MSG_MIDI, 6));  // their room is free again, and nothing else is overwritten
    CHECK(q.put(4, band::MSG_MIDI, 7));
    for (const int wanted : {4, 6, 7, 1, 3, -1}) {
        CHECK_EQ(q.next(), wanted);
    }
}

TEST(keys_always_find_room)
{
    Queue q;
    int n = 0;
    while (q.put(1 + n % 8, band::MSG_PING, static_cast<uint16_t>(n))) {
        n++;
        if (!CHECK(n < 1000)) {
            return;
        }
    }
    CHECK_EQ(n, Outgoing::kRoom - Outgoing::kForKeys);
    for (int i = 0; i < Conductor::kPlaces; i++) {
        CHECK(q.put(1 + i, band::MSG_MIDI, static_cast<uint16_t>(100 + i)));
    }
    q.put(0, band::MSG_HERE, 999);  // no room for that one
    CHECK_EQ(q.next(), 0);
    CHECK_EQ(q.out->waiting(), n + Conductor::kPlaces - 1);
    uint8_t frame[band::kMaxFrame] = {};
    const uint8_t to[6] = {};
    CHECK(!q.out->send(to, frame, 0));
    CHECK(!q.out->send(to, frame, band::kMaxFrame + 1));
}

TEST(the_room_is_used_again)
{
    Queue q;
    test::Random random{7};
    int at[9] = {}, put[9] = {}, in = 0;
    for (int n = 0; n < 20000; n++) {
        const int unit = 1 + static_cast<int>(random.below(8));
        if (random.below(2) && q.put(unit, random.below(4) ? band::MSG_PING : band::MSG_MIDI, static_cast<uint16_t>(put[unit]))) {
            put[unit] = (put[unit] + 1) & 0xffff;
            in++;
        } else if (const int seq = q.next(); seq >= 0) {
            in--;
            const int from = q.item.to[5];
            CHECK_EQ(seq, at[from]);  // in the order of that unit, none lost and none twice
            at[from] = (at[from] + 1) & 0xffff;
        }
        CHECK_EQ(q.out->waiting(), in);
    }
}
