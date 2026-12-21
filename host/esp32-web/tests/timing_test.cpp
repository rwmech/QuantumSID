/*
 * timing_test.cpp
 * Description: PC tests for timing.h: the queue in front of the wire, slow requests, answers in
 *              pieces, and when the home network is tried again
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "timing.h"

#include <string>

#include "test.h"

TEST(wire_counts_everything_that_waits)
{
    Wire w(10);
    int64_t done = 0;
    CHECK(w.take(1000, 10, 0, done));
    CHECK_EQ(done, 1100);
    CHECK_EQ(w.waiting(1000), 10);
    CHECK_EQ(w.waiting(1045), 6);  // the byte being sent counts as waiting
    CHECK_EQ(w.waiting(1100), 0);
    CHECK(!w.take(1000, 10, 9, done));
    CHECK(w.take(1000, 10, 10, done));
    CHECK_EQ(done, 1200);
    CHECK(w.take(5000, 10, 0, done));  // an idle wire does not save up time
    CHECK_EQ(done, 5100);
}

TEST(wire_stays_bounded_in_a_flood)
{
    // A page sends notes far faster than 1 Mbit/s can carry them, a key comes in between
    Wire w(10);
    int64_t done = 0;
    int sent = 0;
    for (int i = 0; i < 1365; i++) {
        sent += w.take(i, 10, 64, done);
        if (!CHECK(w.waiting(i) <= 74)) return;
    }
    CHECK(sent >= 13 && sent <= 21);  // what the wire carries in that time
    CHECK(w.take(1365, 10, 600, done));
    CHECK(done - 1365 <= 840);  // the key waits for less than a millisecond
}

TEST(the_volume_gets_through_wherever_a_panic_does)
{
    for (size_t before = 0; before < 1000; before++) {
        Wire w(10);
        int64_t done = 0;
        w.take(0, before, 0, done);
        if (!w.take(0, 8, Wire::kKeyUp, done)) {
            continue;
        }
        for (int part = 0; part < 3; part++) {
            if (!CHECK(w.take(0, 10, Wire::kMust, done))) return;
        }
        // Nothing but that ever goes beyond the limit for the end of a note
        CHECK(!w.take(0, 10, Wire::kKey, done) || before <= Wire::kKey - 38);
    }
}

TEST(one_byte_now_and_then_is_not_enough)
{
    // The read itself waits up to 5 seconds, so the byte comes just in time every time
    Patience p;
    int64_t now = 1000000;
    p.expect(now, 1000);
    const int64_t start = now;
    int reads = 0;
    while (p.wait(now) && reads < 100) {
        now += 4900000;
        p.arrived(now);
        reads++;
    }
    CHECK(reads < 6);
    CHECK(now - start < 21000000);
}

TEST(a_header_that_drips_ends_too)
{
    Patience p;
    int64_t now = 1;
    int reads = 0;
    while (p.wait(now) && reads < 100) {
        now += 4900000;
        p.arrived(now);
        reads++;
    }
    CHECK(reads < 6);
}

TEST(normal_requests_have_the_time_they_need)
{
    Patience p;
    int64_t now = 1;
    p.expect(now, 2000000);  // an update at 25 KB a second
    for (int i = 0; i < 80; i++) {
        if (!CHECK(p.wait(now))) return;
        now += 1000000;
        p.arrived(now);
    }
    p.done();
    CHECK(p.wait(now + 1));  // the next request on the same connection
    now += 60000000;
    CHECK(p.wait(now));  // and one after a minute of silence, also without done()
    now += 60000000;
    CHECK(p.wait(now));
}

TEST(a_firmware_is_kept_once_it_has_proven_itself)
{
    Proof p;
    CHECK(!p.given(30000000, true));
    CHECK(!p.given(31000000, false));
    CHECK(p.given(40000000, true));
    CHECK(!p.given(41000000, true));
}

TEST(a_new_firmware_gets_no_mark_from_the_old_one)
{
    Proof p;
    CHECK(!p.given(29900000, true));
    p.replaced();
    CHECK(!p.given(30100000, true));
}

namespace {

constexpr int64_t kSecond = 1000000;
constexpr PageUse kNoPage = {0, false, 0};

// The second of the first try after one that ended at second 100, asked five times a second.
// 0 if there is none within an hour.
template <typename Use>
int first_try(int devices, Use use)
{
    HomeSearch s;
    s.failed(100 * kSecond);
    for (int64_t t = 100 * kSecond; t < 3700 * kSecond; t += kSecond / 5) {
        if (s.due(t) && s.go(t, devices, use(t), false)) {
            return static_cast<int>(t / kSecond);
        }
    }
    return 0;
}

}  // namespace

TEST(home_is_tried_every_minute_while_nobody_is_there)
{
    CHECK_EQ(first_try(0, [](int64_t) { return kNoPage; }), 160);
}

TEST(a_device_without_a_page_does_not_keep_the_board_away)
{
    CHECK_EQ(first_try(1, [](int64_t) { return kNoPage; }), 400);
    // and again five minutes after that one failed too
    HomeSearch s;
    s.failed(100 * kSecond);
    CHECK(s.go(400 * kSecond, 4, kNoPage, false));
    s.failed(420 * kSecond);
    CHECK(!s.go(700 * kSecond, 4, kNoPage, false));
    CHECK(s.go(760 * kSecond, 4, kNoPage, false));
}

TEST(nobody_who_uses_the_page_is_interrupted)
{
    CHECK_EQ(first_try(1, [](int64_t) { return PageUse{1, false, 0}; }), 0);
    // A page without a live connection asks every 4 seconds
    CHECK_EQ(first_try(1, [](int64_t t) { return PageUse{0, false, t - 4 * kSecond}; }), 0);
    // Closed at second 390: that is less than a minute before 400, so the next look counts
    CHECK_EQ(first_try(1, [](int64_t) { return PageUse{0, false, 390 * kSecond}; }), 460);
}

TEST(no_try_for_home_while_units_need_the_radio)
{
    const int64_t time = 20000;
    CHECK_EQ(try_home_until(1000, 5000, time, false, false), 5000);      // still trying
    CHECK_EQ(try_home_until(90000, 5000, time, false, false), 110000);   // it worked and has gone
    CHECK_EQ(try_home_until(1000, 5000, time, false, true), 1000);       // units are here: none at all
    CHECK_EQ(try_home_until(90000, 5000, time, false, true), 90000);
    CHECK_EQ(try_home_until(1000, 5000, time, true, true), 5000);        // somebody has just chosen it
    CHECK_EQ(try_home_until(90000, 5000, time, true, false), 5000);
}

TEST(home_waits_for_an_upload_an_update_and_a_scan)
{
    for (const int devices : {0, 1}) {
        HomeSearch s;
        s.failed(0);
        const int64_t t = 400 * kSecond;
        CHECK(!s.go(t, devices, {0, true, 0}, false));
        CHECK(!s.go(t, devices, kNoPage, true));
        CHECK(s.go(t, devices, kNoPage, false));  // and goes on right after
        CHECK(!s.go(t, devices, kNoPage, false));
    }
}

TEST(an_answer_goes_in_pieces_and_not_for_ever)
{
    static char page[10000];
    for (size_t i = 0; i < sizeof page; i++) {
        page[i] = static_cast<char>(i * 7);
    }
    int64_t now = 1000;
    std::string got;
    int sends = 0;
    const auto clock = [&] { return now; };
    const auto reader = [&](int64_t each) {
        return [&, each](const char *p, size_t n) {
            sends++;
            CHECK(n <= kAnswerPiece);
            got.append(p, n);
            now += each;  // how long the client takes for it
            return true;
        };
    };
    CHECK(send_in_pieces(page, sizeof page, reader(1000), clock));
    CHECK(got == std::string(page, sizeof page) && sends == 3);
    // A client that takes 2.9 s for each piece: given up after 20 s, not after the whole page
    static char big[200000];
    got.clear();
    sends = 0;
    CHECK(!send_in_pieces(big, sizeof big, reader(2900000), clock));
    CHECK_EQ(sends, 7);  // those begun within the 20 s
    // A piece that fails ends it
    sends = 0;
    CHECK(!send_in_pieces(page, sizeof page, [&](const char *, size_t) { return ++sends < 2; }, clock));
    CHECK_EQ(sends, 2);
    // Nothing to send is sent
    CHECK(send_in_pieces(page, 0, [](const char *, size_t) { return false; }, clock));
}

// The web server's loop over send() (httpd_send_all in ESP-IDF 5.4.0) and lwIP under it, as
// timed_send() in web.cpp drives them, against a client that reads one byte every 2.9 s
TEST(a_slow_reader_holds_the_server_for_the_limit_only)
{
    static char page[200000];
    int64_t now = 1000;
    int64_t next_read = now + 2900000;
    AnswerTime time;
    CHECK_EQ(time.wait(now), AnswerTime::kSendWait);  // no answer under way
    // One send(): it waits at most as long as wait() says, and lwIP sees that only at its poll,
    // once a second from the start of the send, or when a byte is read
    const auto send = [&](size_t len) -> int {
        const int64_t wait = time.wait(now);
        if (wait <= 0) {
            return -1;  // timed_send() sends nothing
        }
        CHECK(wait % 1000 == 0 && wait >= 1000 && wait <= AnswerTime::kSendWait);
        const int64_t start = now, until = start + wait;
        int bytes = 0;
        while (static_cast<size_t>(bytes) < len && next_read < until) {
            now = next_read;
            next_read += 2900000;
            bytes++;
        }
        if (static_cast<size_t>(bytes) < len) {
            now = std::max(now, start + (wait + 999999) / 1000000 * 1000000);  // the poll after the time
        }
        return bytes > 0 ? bytes : -1;
    };
    const auto send_all = [&](const char *, size_t len) {  // httpd_send_all
        while (len > 0) {
            const int n = send(len);
            if (n < 0) {
                return false;
            }
            len -= static_cast<size_t>(n);
        }
        return true;
    };
    const int64_t from = now;
    time.begin(kAnswerUs);
    CHECK(!send_in_pieces(page, sizeof page, send_all, [&] { return now; }));
    CHECK(now - from <= kAnswerUs + 1000000);
    CHECK(now - from >= kAnswerUs - 3000000);  // and it had its time
    // The next answer has its own time, from its first send on
    now += 60000000;
    time.begin(kAnswerUs);
    CHECK_EQ(time.wait(now), AnswerTime::kSendWait);
    CHECK_EQ(time.wait(now + kAnswerUs - 1500), 2000);  // whole milliseconds, rounded up
    CHECK_EQ(time.wait(now + kAnswerUs), 0);
    time.begin(0);
    CHECK_EQ(time.wait(now + kAnswerUs), AnswerTime::kSendWait);
}
