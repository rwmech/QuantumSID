/*
 * radio_test.cpp
 * Description: PC tests for band_radio.cpp and band_outbox.h, with a made-up ESP-NOW
 * Status: complete
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include "band_outbox.h"
#include "band_radio.h"
#include "../main_board/radio_watch.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "test.h"

using band_radio::kEverybody;
using band_radio::Outbox;
using band_radio::Peers;

namespace {

constexpr uint8_t kA[6] = {2, 0, 0, 0, 0, 1};
constexpr uint8_t kB[6] = {2, 0, 0, 0, 0, 2};

std::string text(const uint8_t a[6]) { return std::string(reinterpret_cast<const char *>(a), 6); }

void comes_in(const uint8_t from[6], const uint8_t to[6], const uint8_t *data, int len)
{
    uint8_t src[6], des[6];
    memcpy(src, from, 6);
    memcpy(des, to, 6);
    wifi_pkt_rx_ctrl_t ctrl = {-40};
    const esp_now_recv_info_t info = {src, des, &ctrl};
    fake_now.receive(&info, data, len);
}

// A frame of the band that brings len bytes
std::string frame(size_t len, uint8_t first = 7)
{
    uint8_t content[band::kMaxContent] = {first}, out[band::kMaxFrame];
    return std::string(reinterpret_cast<char *>(out), band::encode_frame(9, 1, 1, content, len, out));
}
void comes_in(const uint8_t from[6], const uint8_t to[6], const std::string &f)
{
    comes_in(from, to, reinterpret_cast<const uint8_t *>(f.data()), static_cast<int>(f.size()));
}

}  // namespace

TEST(radio_sends_one_at_a_time_and_in_order)
{
    static Outbox box;
    box.clear();
    CHECK(box.take(0) == nullptr);
    const uint8_t one[2] = {1, 1}, two[3] = {2, 2, 2};
    CHECK(box.add(kA, one, 2) && box.add(kB, two, 3) && box.add(kEverybody, one, 1));
    CHECK_EQ(box.waiting(), 3);
    const Outbox::Item *i = box.take(0);
    CHECK(i && memcmp(i->to, kA, 6) == 0 && i->len == 2 && i->frame[1] == 1 && !i->to_all());
    CHECK(box.take(0) == nullptr);  // that one is still in the air
    CHECK_EQ(box.waiting(), 2);
    box.done();
    i = box.take(0);
    CHECK(i && memcmp(i->to, kB, 6) == 0 && i->len == 3 && i->frame[2] == 2);
    box.done();
    i = box.take(0);
    CHECK(i && i->to_all() && i->len == 1);
    box.done();
    box.done();  // nothing is in the air
    CHECK(box.take(0) == nullptr && box.waiting() == 0);
}

TEST(radio_refuses_what_does_not_fit)
{
    static Outbox box;
    box.clear();
    static const uint8_t big[band::kMaxFrame + 1] = {};
    CHECK(!box.add(kA, big, sizeof big));
    CHECK(!box.add(kA, big, 0));
    for (uint8_t n = 0; n < 3; n++) {  // so that the rounds start in the middle
        box.add(kA, &n, 1);
        box.take(0);
        box.done();
    }
    for (int round = 0; round < 3; round++) {
        for (uint8_t n = 0; n < Outbox::kRoom; n++) {
            CHECK(box.add(kA, &n, 1));
        }
        const uint8_t more = 99;
        CHECK(!box.add(kA, &more, 1));
        for (int n = 0; n < Outbox::kRoom; n++) {
            const Outbox::Item *i = box.take(0);
            CHECK(i && i->frame[0] == n);
            box.done();
        }
    }
}

TEST(radio_goes_on_when_nobody_says_how_it_went)
{
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    box.add(kA, &x, 1);
    box.add(kB, &x, 1);
    CHECK(!box.overdue(0) && !box.about(1, kA));
    box.take(1000);
    box.took();
    CHECK(box.about(1, kA) && !box.about(1, kB));
    CHECK(!box.overdue(1000 + Outbox::kOverdueUs - 1));
    CHECK(box.overdue(1000 + Outbox::kOverdueUs));
    box.done();
    box.take(200000);
    box.took();
    // The word about the first one comes after all, and is not about this one
    CHECK(box.flying() && !box.about(1, kA) && box.about(2, kB));
    CHECK(!box.overdue(200000));
}

TEST(radio_leaves_out_a_late_word_to_the_same_peer)
{
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    const auto goes = [&](const uint8_t to[6]) {
        CHECK(box.add(to, &x, 1) && box.take(0));
        box.took();
    };
    goes(kA);
    box.done();  // given up
    goes(kA);
    CHECK(!box.about(1, kA));  // the word about the first one
    CHECK(box.about(2, kA));
    box.done();
    // Many given up while the radio said nothing, then all the words come
    for (int i = 0; i < 10; i++) {
        goes(i % 2 ? kA : kB);
        box.done();
    }
    goes(kA);  // 13
    for (uint32_t n = 3; n < 13; n++) {
        CHECK(!box.about(n, n % 2 ? kB : kA));
    }
    CHECK(box.about(13, kA));
    box.done();
    // One from so long ago that nobody knows whom it was for
    for (uint32_t i = 0; i < Outbox::kRemembered; i++) {
        goes(kA);
        box.done();
    }
    goes(kA);  // 46
    CHECK(!box.about(13, kA) && !box.about(14, kA) && box.about(46, kA));
    box.done();
    // The radio skips a word: the next one from another peer shows it
    goes(kA);  // 47, never told
    box.done();
    goes(kB);  // 48, its word comes as the 47th
    CHECK(box.about(47, kB));
    box.done();
    goes(kA);  // 49
    CHECK(box.about(48, kA));
    box.done();
    // Words about nothing at all count too
    goes(kB);  // 50
    CHECK(box.about(49, kB));
    box.done();
    goes(kA);  // 51, while the radio has said 20 more words about nothing
    CHECK(box.about(70, kA));
    box.done();
    goes(kA);
    CHECK(!box.about(70, kA) && box.about(71, kA));
    // A new start counts from 1 again
    box.clear();
    goes(kB);
    CHECK(box.about(1, kB));
}

// The radio skips the words about `run` frames in a row, from frame `skip` on. A word that lands
// a frame must be the one about it, and only so many frames may go unheard. Returns how many
// did. wrong: afterwards a word did not land its own frame, or a late one landed another
static int skipped(const uint8_t *const *to, int kinds, int frames, int skip, bool &wrong, int run = 1)
{
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    uint32_t word = 0;
    int unheard = 0;
    wrong = false;
    for (int f = 1; f <= frames; f++) {
        const uint8_t *peer = to[(f - 1) % kinds];
        box.add(peer, &x, 1);
        box.take(0);
        box.took();
        if (f < skip || f >= skip + run) {
            word++;  // about frame f, though the radio's count is behind after the skips
            if (!box.about(word, peer)) {
                unheard++;
            }
        } else {
            unheard++;
        }
        box.done();  // landed, or given up after 100 ms
    }
    // Afterwards every word lands its own frame again
    for (int f = 0; f < 3; f++) {
        const uint8_t *peer = to[f % kinds];
        box.add(peer, &x, 1);
        box.take(0);
        box.took();
        wrong = wrong || !box.about(++word, peer);
        box.done();
    }
    // And the count is exact, not merely put right by the next word: a frame to the first peer
    // is given up, and its late word must not land the next one to that peer
    box.add(to[0], &x, 1);
    box.take(0);
    box.took();
    box.done();
    const uint32_t late = ++word;
    box.add(to[0], &x, 1);
    box.take(0);
    box.took();
    wrong = wrong || box.about(late, to[0]) || !box.about(++word, to[0]);
    box.done();
    return unheard;
}

TEST(radio_heals_a_skipped_word_on_one_peer)
{
    // A unit sends to its main board only (the case of the review of 3f130a5)
    const uint8_t *const unit[] = {kA};
    bool wrong;
    CHECK_EQ(skipped(unit, 1, 200, 5, wrong), 2);  // the skipped one, and the one after it
    CHECK(!wrong);
    for (int skip = 1; skip < 12; skip++) {
        CHECK_EQ(skipped(unit, 1, 40, skip, wrong), 2);
        CHECK(!wrong);
    }
    // A main board between messages to all, to one unit and to two
    const uint8_t *const one[] = {kA, kEverybody};
    const uint8_t *const two[] = {kA, kA, kEverybody, kB, kEverybody, kB, kA};
    for (int skip = 1; skip < 16; skip++) {
        CHECK(skipped(one, 2, 60, skip, wrong) <= 2 && !wrong);
        CHECK(skipped(two, 7, 60, skip, wrong) <= 2 && !wrong);
    }
    // The correction is one frame, not more: right after it a late word must not land the frame
    // after its own. A count put too far would be healed by the next word, so only this sees it
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    const auto goes = [&] {
        CHECK(box.add(kA, &x, 1) && box.take(0));
        box.took();
    };
    for (uint32_t f = 1; f <= 4; f++) {
        goes();
        CHECK(box.about(f, kA));
        box.done();
    }
    goes();  // 5: its word is skipped, so the radio counts it as 5 from here on
    box.done();
    goes();  // 6
    CHECK(!box.about(5, kA));  // it looks late
    box.done();                // taken for the skip
    goes();                    // 7
    box.done();                // given up
    goes();                    // 8
    CHECK(!box.about(6, kA));  // about 7, late
    CHECK(box.about(7, kA));
    box.done();
}

TEST(radio_heals_a_run_of_skipped_words)
{
    // The case of the review of 9435dc9: two in a row on a unit, which then stayed two behind
    const uint8_t *const unit[] = {kA};
    bool wrong;
    CHECK_EQ(skipped(unit, 1, 58, 5, wrong, 2), 4);  // the two, and two more to be sure
    CHECK(!wrong);
    for (int run = 1; run <= 8; run++) {
        for (int skip = 1; skip < 12; skip++) {
            CHECK_EQ(skipped(unit, 1, 60, skip, wrong, run), run + (run == 1 ? 1 : 2));
            CHECK(!wrong);
        }
    }
    // A main board, with two units and messages to all in between
    const uint8_t *const one[] = {kA, kEverybody};
    const uint8_t *const two[] = {kA, kA, kEverybody, kB, kEverybody, kB, kA};
    const uint8_t *const both[] = {kA, kB};
    for (int run = 1; run <= 8; run++) {
        for (int skip = 1; skip < 16; skip++) {
            CHECK(skipped(one, 2, 60, skip, wrong, run) <= run + 2 && !wrong);
            CHECK(skipped(two, 7, 60, skip, wrong, run) <= run + 2 && !wrong);
            CHECK(skipped(both, 2, 60, skip, wrong, run) <= run + 2 && !wrong);
        }
    }
    // Runs so long that nobody knows any more whom the first word after them was for (the review
    // of d14251f: from 32 on every word was given up, for ever)
    for (const int run : {31, 32, 33, 40, 100}) {
        CHECK_EQ(skipped(unit, 1, 200, 5, wrong, run), run + 2);
        CHECK(!wrong);
        CHECK(skipped(both, 2, 200, 5, wrong, run) <= run + 2 && !wrong);
        CHECK(skipped(two, 7, 200, 5, wrong, run) <= run + 2 && !wrong);
    }
    // Two runs, one soon after the other
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    uint32_t word = 0;
    int unheard = 0;
    for (int f = 1; f <= 40; f++) {
        box.add(kA, &x, 1);
        box.take(0);
        box.took();
        const bool skips = (f >= 5 && f < 8) || (f >= 11 && f < 13);
        unheard += skips || !box.about(++word, kA);  // the radio counts only what it says
        box.done();
    }
    CHECK_EQ(unheard, (3 + 2) + (2 + 2));
}

TEST(radio_puts_right_a_wrong_guess_about_a_skip)
{
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    const auto goes = [&] {
        CHECK(box.add(kA, &x, 1) && box.take(0));
        box.took();
    };
    // The radio really is that slow with two frames in a row, and skips nothing
    goes();
    box.done();                // 1, given up
    goes();                    // 2
    CHECK(!box.about(1, kA));  // late
    box.done();                // 2, given up: taken for a skip
    goes();                    // 3
    CHECK(box.about(2, kA));   // so this one lands the frame after its own
    box.done();
    CHECK(!box.about(3, kA));  // after it, while nothing is in the air
    goes();                    // 4: its word looks like one about the frame after it
    CHECK(box.about(4, kA));
    box.done();
    goes();
    CHECK(!box.about(4, kA) && box.about(5, kA));
    box.done();
    // Three frames in a row that slow: a word two late is no sign of a skip
    goes();
    box.done();  // 6, given up
    goes();
    box.done();  // 7, given up
    goes();      // 8
    CHECK(!box.about(6, kA));
    box.done();  // given up
    goes();      // 9
    CHECK(!box.about(7, kA) && !box.about(8, kA) && box.about(9, kA));
    box.done();
    // Nor is a word one late after one two late
    goes();
    box.done();  // 10
    goes();
    box.done();  // 11
    goes();      // 12
    CHECK(!box.about(10, kA) && !box.about(11, kA));
    box.done();  // given up
    goes();      // 13
    CHECK(!box.about(12, kA) && box.about(13, kA));
    box.done();
    // Nor is a late word from another peer (the review of 9435dc9)
    box.clear();
    const auto to = [&](const uint8_t peer[6]) {
        CHECK(box.add(peer, &x, 1) && box.take(0));
        box.took();
    };
    to(kB);
    box.done();                // 1, given up
    to(kA);                    // 2
    CHECK(!box.about(1, kB));  // late, and not from the peer in the air
    box.done();                // 2, given up as well
    to(kA);                    // 3
    CHECK(!box.about(2, kA) && box.about(3, kA));
    box.done();
    // Nor one late word from the peer in the air with a late one from another peer beside it
    box.clear();
    to(kB);
    box.done();                // 1, given up
    to(kA);
    box.done();                // 2, given up
    to(kA);                    // 3
    CHECK(!box.about(2, kA));  // late, and from the peer in the air
    CHECK(!box.about(1, kB));  // and this one as well: the radio is slow, it skipped nothing
    box.done();                // 3, given up
    to(kA);                    // 4
    CHECK(!box.about(3, kA) && box.about(4, kA));
    // Nor two words in a row from another peer, so late that nobody knows whom they were for
    box.clear();
    to(kB);
    box.done();  // 1, given up
    to(kB);
    box.done();  // 2, given up
    for (uint32_t f = 3; f <= 42; f++) {
        to(kA);
        CHECK(box.about(f, kA));
        box.done();
    }
    to(kA);                    // 43
    CHECK(!box.about(1, kB));  // 42 late
    box.done();                // given up
    to(kA);                    // 44
    CHECK(!box.about(2, kB));  // 42 late as well
    box.done();                // given up
    to(kA);
    box.done();  // 45, given up
    to(kA);      // 46
    CHECK(!box.about(43, kA) && !box.about(44, kA) && !box.about(45, kA) && box.about(46, kA));
}

// A frame that goes as after a run of skips is only a suspect, and one that lands in between
// clears it: two such frames with frames that land between them are no run (the review of d14251f)
TEST(radio_forgets_a_suspect_once_a_frame_lands)
{
    static Outbox box;
    box.clear();
    const uint8_t x = 1;
    const auto goes = [&] {
        CHECK(box.add(kA, &x, 1) && box.take(0));
        box.took();
    };
    // The radio is slow at times and skips nothing
    goes();
    box.done();                // 1, given up
    goes();
    box.done();                // 2, given up
    goes();                    // 3
    CHECK(!box.about(1, kA));  // two late, the only word: a suspect
    box.done();                // given up
    goes();                    // 4
    CHECK(!box.about(2, kA) && !box.about(3, kA));
    CHECK(box.about(4, kA));   // lands, and the suspect is gone
    box.done();
    goes();
    box.done();                // 5, given up
    goes();
    box.done();                // 6, given up
    goes();                    // 7
    CHECK(!box.about(5, kA));  // two late again: a suspect, not the second of a run
    box.done();                // given up
    goes();                    // 8
    CHECK(!box.about(6, kA) && !box.about(7, kA) && box.about(8, kA));
    box.done();
}

TEST(radio_tells_once_for_each_in_order_when_a_word_comes_late)
{
    using namespace band_radio;
    stop();
    CHECK(start(Role::Unit));
    for (int i = 0; i < 5; i++) {  // words from before a new start are not counted
        fake_now.told(kA, ESP_NOW_SEND_SUCCESS);
    }
    stop();
    CHECK(start(Role::Unit));
    Event e;
    const uint8_t x[3] = {1, 2, 3};
    const uint32_t silent = figures().silent;
    CHECK(send(kA, x, 3) && send(kA, x, 2) && send(kA, x, 1) && send(kB, x, 3));
    CHECK(!next(e, 1));
    CHECK_EQ(fake_now.sent.size(), 1);
    // The radio is slow with the first one, so that is given up
    const int64_t from = esp_timer_get_time();
    while (!next(e, 10) && CHECK(esp_timer_get_time() - from < 1000000)) {
    }
    CHECK(e.kind == Event::Sent && !e.arrived && memcmp(e.peer, kA, 6) == 0);
    CHECK_EQ(figures().silent - silent, 1);
    fake_now.told(kA, ESP_NOW_SEND_SUCCESS);  // the word about the first one, late
    CHECK(!next(e, 10));                      // and not about the second one
    CHECK_EQ(fake_now.sent.size(), 2);        // which is still the one in the air
    fake_now.told(kA, ESP_NOW_SEND_FAIL);
    CHECK(next(e, 10) && e.kind == Event::Sent && !e.arrived && memcmp(e.peer, kA, 6) == 0);
    CHECK(!next(e, 1));
    CHECK(fake_now.sent.size() == 3 && fake_now.sent[2].data.size() == 1);
    fake_now.told(kA, ESP_NOW_SEND_SUCCESS);
    CHECK(next(e, 10) && e.kind == Event::Sent && e.arrived && memcmp(e.peer, kA, 6) == 0);
    CHECK(!next(e, 1));
    CHECK_EQ(fake_now.sent.size(), 4);
    fake_now.told(kB, ESP_NOW_SEND_SUCCESS);
    CHECK(next(e, 10) && e.kind == Event::Sent && e.arrived && memcmp(e.peer, kB, 6) == 0);
    CHECK(!next(e, 10));
    CHECK_EQ(figures().silent - silent, 1);
    // A word without a peer still counts
    CHECK(send(kA, x, 3) && send(kA, x, 2));
    CHECK(!next(e, 1));
    fake_now.told(nullptr, ESP_NOW_SEND_SUCCESS);
    const int64_t again = esp_timer_get_time();
    while (!next(e, 10) && CHECK(esp_timer_get_time() - again < 1000000)) {
    }
    CHECK(e.kind == Event::Sent && !e.arrived);  // given up
    CHECK(!next(e, 1));
    fake_now.told(kA, ESP_NOW_SEND_SUCCESS);
    CHECK(next(e, 10) && e.kind == Event::Sent && e.arrived && memcmp(e.peer, kA, 6) == 0);
    stop();
}

TEST(radio_makes_room_for_a_new_peer)
{
    Peers peers;
    uint8_t who[6] = {2, 0, 0, 0, 0, 0}, gone[6] = {};
    bool full = true;
    for (int i = 0; i < Peers::kRoom; i++) {
        who[5] = static_cast<uint8_t>(i);
        CHECK(!peers.use(who, gone, full) && !full);
    }
    who[5] = 0;
    CHECK(peers.use(who, gone, full) && !full);  // just spoken to, so 1 is the oldest
    who[5] = 100;
    CHECK(!peers.use(who, gone, full) && full);
    CHECK_EQ(gone[5], 1);
    who[5] = 0;
    CHECK(peers.use(who, gone, full));
    who[5] = 1;
    CHECK(!peers.use(who, gone, full) && full);
    CHECK_EQ(gone[5], 2);
    peers.forget(who);
    CHECK(!peers.use(who, gone, full) && !full);
}

TEST(radio_tells_how_each_message_went)
{
    using namespace band_radio;
    stop();
    Event e;
    const uint8_t x[3] = {1, 2, 3};
    CHECK(!send(kA, x, 3));  // not started
    CHECK(start(Role::Unit) && start(Role::Unit));
    CHECK(send(kA, x, 3) && send(kEverybody, x, 1) == true && send(kB, x, 2));
    CHECK(!next(e, 10));
    CHECK(fake_now.sent.size() == 1 && fake_now.sent[0].to == text(kA) && fake_now.sent[0].data.size() == 3);
    fake_now.told(kA, ESP_NOW_SEND_SUCCESS);
    CHECK(next(e, 10) && e.kind == Event::Sent && e.arrived && memcmp(e.peer, kA, 6) == 0);
    CHECK(!next(e, 10));
    CHECK_EQ(fake_now.sent.size(), 2);
    fake_now.told(kEverybody, ESP_NOW_SEND_SUCCESS);
    CHECK(!next(e, 10));  // not told, nobody confirms what goes to all
    CHECK_EQ(fake_now.sent.size(), 3);
    fake_now.told(kB, ESP_NOW_SEND_FAIL);
    CHECK(next(e, 10) && !e.arrived && memcmp(e.peer, kB, 6) == 0);
    // The radio says nothing at all
    CHECK(send(kA, x, 3) && send(kB, x, 3));
    const uint32_t silent = figures().silent;  // counted since the board started
    const int64_t from = esp_timer_get_time();
    CHECK(next(e, 1000) == false || (e.kind == Event::Sent && !e.arrived));
    while (esp_timer_get_time() - from < 300000) {
        next(e, 10);
    }
    CHECK_EQ(figures().silent - silent, 2);
    // It does not take it
    fake_now.refuses = true;
    CHECK(send(kA, x, 3));
    CHECK(next(e, 10) && e.kind == Event::Sent && !e.arrived && memcmp(e.peer, kA, 6) == 0);
    fake_now.refuses = false;
    // More partners than it has room for
    for (uint8_t i = 0; i < 40; i++) {
        const uint8_t who[6] = {2, 9, 9, 9, 9, i};
        CHECK(send(who, x, 1));
        next(e, 1);
        fake_now.told(who, ESP_NOW_SEND_SUCCESS);
        CHECK(next(e, 10) && e.arrived);
    }
    CHECK(fake_now.peers.size() <= 20);
    stop();
}

TEST(radio_takes_what_comes_in)
{
    using namespace band_radio;
    stop();
    CHECK(start(Role::Main));
    fake_tsf[WIFI_IF_AP] = 1234;
    fake_tsf[WIFI_IF_STA] = 99;
    CHECK_EQ(clock(), 1234);
    Event e;
    const uint32_t before = figures().received;
    comes_in(kA, kB, frame(0));
    comes_in(kA, kEverybody, frame(band::kMaxContent));
    comes_in(kA, kB, frame(band::kMaxContent) + "x");
    CHECK_EQ(figures().received - before, 2);
    CHECK(next(e, 10) && e.kind == Event::Frame && !e.to_all && e.len == 12 && e.data[3] == 9 && e.rssi == -40);
    CHECK(memcmp(e.peer, kA, 6) == 0);
    CHECK(next(e, 10) && e.to_all && e.len == 250);
    CHECK(!next(e, 10));
    const uint32_t dropped = figures().dropped;
    for (int i = 0; i < 100; i++) {
        comes_in(kA, kB, frame(3));
    }
    CHECK(figures().dropped - dropped >= 50);  // counted, and nobody waited
    stop();
    CHECK_EQ(clock(), 0);
}

TEST(radio_leaves_what_others_say)
{
    using namespace band_radio;
    stop();
    CHECK(start(Role::Unit));
    Event e;
    const Figures before = figures();
    std::string q = frame(3), b = q;
    q[0] = 'q';
    b[1] = 'b';
    for (const std::string &other : {std::string(), std::string("Q"), std::string("QB"), std::string(200, 'x'),
                                     frame(0).substr(0, 11), q, b}) {
        for (int i = 0; i < 30; i++) {
            comes_in(kA, kEverybody, other);
        }
    }
    CHECK(!next(e, 0));
    CHECK(figures().received == before.received && figures().dropped == before.dropped);
    comes_in(kA, kB, frame(3));  // and they have not taken the room of this one
    CHECK(next(e, 0) && e.kind == Event::Frame);
    stop();
}

TEST(radio_hears_how_it_went_in_a_flood)
{
    using namespace band_radio;
    stop();
    CHECK(start(Role::Unit));
    Event e;
    const uint8_t x[3] = {1, 2, 3};
    const uint32_t silent = figures().silent;
    CHECK(send(kA, x, 3));
    CHECK(!next(e, 1));
    for (int i = 0; i < 100; i++) {
        comes_in(kB, kA, frame(3));
    }
    fake_now.told(kA, ESP_NOW_SEND_SUCCESS);
    int frames = 0;
    while (next(e, 0) && e.kind == Event::Frame) {
        frames++;
    }
    CHECK(e.kind == Event::Sent && e.arrived && frames >= 16);
    CHECK_EQ(figures().silent, silent);
    stop();
}

// What main_board/stage.cpp gives to RadioWatch, with a unit in the band that is asked four times a second
TEST(radio_that_is_dead_is_noticed_with_units_in_the_band)
{
    using namespace band_radio;
    const uint8_t x[3] = {1, 2, 3};
    enum { Silent, Refuses, Away, Full };
    for (int how : {Silent, Refuses, Away, Full}) {
        stop();
        CHECK(start(Role::Main));
        fake_now.refuses = how == Refuses;
        fake_now.full = how == Full;  // a busy Wi-Fi, which is no reason for these 9 s
        RadioWatch watch;
        Event e;
        int sick = 0;
        size_t heard = 0;
        const int64_t from = esp_timer_get_time();
        for (int64_t asked = 0; esp_timer_get_time() - from < 9000000;) {
            if (esp_timer_get_time() - asked >= 250000) {
                asked = esp_timer_get_time();
                CHECK(send(kA, x, 3) && send_all(x, 3));
            }
            next(e, 10);
            for (; how == Away && heard < fake_now.sent.size(); heard++) {
                const bool all = fake_now.sent[heard].to == text(kEverybody);
                fake_now.told(all ? kEverybody : kA, all ? ESP_NOW_SEND_SUCCESS : ESP_NOW_SEND_FAIL);
            }
            const Figures f = figures();
            sick += watch.sick(esp_timer_get_time(), f.sent + f.to_all, f.confirmed + f.failed, f.refused + f.silent, f.full);
        }
        CHECK_EQ(sick, how == Away || how == Full ? 0 : 1);  // a unit that is away is no reason
    }
    stop();
}

// Each word comes after its message was given up as overdue. The radio works, so it is left alone
TEST(radio_that_only_answers_late_is_not_started_again)
{
    using namespace band_radio;
    const uint8_t x[3] = {1, 2, 3};
    for (int units : {1, 8}) {
        for (int late_ms : {90, 101, 110, 150, 250}) {
            for (bool there : {true, false}) {
                stop();
                CHECK(start(Role::Main));
                RadioWatch watch;
                Event e;
                int sick = 0;
                size_t heard = 0;
                std::vector<int64_t> at;  // when the word on each comes
                const int64_t from = esp_timer_get_time();
                for (int64_t asked = 0; esp_timer_get_time() - from < 30000000;) {
                    if (esp_timer_get_time() - asked >= 250000) {
                        asked = esp_timer_get_time();
                        for (int u = 1; u <= units; u++) {
                            const uint8_t to[6] = {2, 0, 0, 0, 0, static_cast<uint8_t>(u)};
                            send(to, x, 3);  // there is no room for all while the words are that late
                        }
                        send_all(x, 3);
                    }
                    next(e, 10);
                    while (at.size() < fake_now.sent.size()) {
                        at.push_back(esp_timer_get_time() + late_ms * 1000);
                    }
                    for (; heard < at.size() && at[heard] <= esp_timer_get_time(); heard++) {
                        const std::string to = fake_now.sent[heard].to;
                        fake_now.told(reinterpret_cast<const uint8_t *>(to.data()),
                                      there || to == text(kEverybody) ? ESP_NOW_SEND_SUCCESS : ESP_NOW_SEND_FAIL);
                    }
                    const Figures f = figures();
                    sick += watch.sick(esp_timer_get_time(), f.sent + f.to_all, f.confirmed + f.failed, f.refused + f.silent, f.full);
                }
                CHECK_EQ(sick, 0);
            }
        }
    }
    stop();
}

TEST(radio_wakes_its_owner)
{
    using namespace band_radio;
    stop();
    Event e;
    wake();  // not on: nothing happens
    CHECK(start(Role::Main));
    const auto waits = [&] {  // how long next() took for nothing
        const int64_t from = esp_timer_get_time();
        CHECK(!next(e, 10));
        return esp_timer_get_time() - from;
    };
    CHECK(waits() >= 10000);
    wake();  // just before it waits
    CHECK_EQ(waits(), 0);
    CHECK(waits() >= 10000);
    for (int i = 0; i < 100; i++) {  // many are one, and what comes in keeps its room
        wake();
    }
    const uint32_t dropped = figures().dropped;
    for (int i = 0; i < 18; i++) {
        comes_in(kA, kB, frame(3));
    }
    CHECK_EQ(figures().dropped, dropped);
    CHECK_EQ(waits(), 0);
    for (int i = 0; i < 18; i++) {
        CHECK(next(e, 10) && e.kind == Event::Frame);
    }
    CHECK(waits() >= 10000);
    // Full: that one is left out, and the next one counts again
    for (int i = 0; i < 100; i++) {
        comes_in(kA, kB, frame(3));
        fake_now.told(kA, ESP_NOW_SEND_SUCCESS);
    }
    wake();
    while (next(e, 0)) {
        CHECK(e.kind == Event::Frame);
    }
    CHECK(waits() >= 10000);
    wake();
    CHECK_EQ(waits(), 0);
    // Not lost over a new start
    wake();
    stop();
    CHECK(start(Role::Main));
    CHECK(waits() >= 10000);
    wake();
    CHECK_EQ(waits(), 0);
    stop();
}
