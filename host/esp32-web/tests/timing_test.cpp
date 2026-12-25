/*
 * timing_test.cpp
 * Description: PC tests for timing.h: the queue in front of the wire, slow requests, answers in
 *              pieces and at a pace, and when the home network is tried again
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "timing.h"

#include <stdint.h>

#include <algorithm>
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

namespace {
struct Place {
    int fd = -1;
    int id = 0;
    int64_t since = 0;
    Stall stall;
};
constexpr int64_t kSecond = 1000000;
bool nothing(int) { return false; }  // no connection takes anything
}  // namespace

TEST(a_new_page_takes_the_place_of_one_that_is_gone)
{
    Place p[3];
    CHECK(place_for_page(p, 0, nothing) == &p[0]);
    p[0].fd = 10;
    CHECK(place_for_page(p, 0, nothing) == &p[1]);
    p[1].fd = 11;
    p[2].fd = 12;
    CHECK(place_for_page(p, 0, nothing) == nullptr);  // all three are in use

    // Two tablets go to sleep, one after the other. Somebody loads the page again and again
    int64_t now = 100 * kSecond;
    p[1].stall.refused(now);
    p[2].stall.refused(now - kSecond / 2);
    CHECK(place_for_page(p, now, nothing) == nullptr);  // a moment without Wi-Fi costs nobody the page
    now += Stall::kYields - 1;
    CHECK(place_for_page(p, now, nothing) == &p[2]);
    now += kSecond;
    CHECK(place_for_page(p, now, nothing) == &p[2]);  // both could go, this one is away for longer
    p[2].stall.took();
    CHECK(place_for_page(p, now, nothing) == &p[1]);
    p[0].fd = -1;
    CHECK(place_for_page(p, now, nothing) == &p[0]);  // nobody has to go while there is a free one
    p[1].stall.took();
    p[0].fd = 10;
    CHECK(place_for_page(p, now, nothing) == nullptr);
    p[2].stall.refused(now);  // and the other way round, the first in the row is away for longer
    p[0].stall.refused(now - kSecond);
    CHECK(place_for_page(p, now + Stall::kYields, nothing) == &p[0]);
}

TEST(a_page_that_takes_again_keeps_its_place)
{
    // It took nothing for a moment. Then the server was busy for 3 s and sent nothing to anybody
    Place p[3];
    int64_t now = 100 * kSecond;
    for (int i = 0; i < 3; i++) {
        p[i].fd = 10 + i;
    }
    p[1].stall.refused(now);
    now += 3 * kSecond;
    int asked = 0;
    CHECK(place_for_page(p, now, [&](int fd) { asked = fd; return true; }) == nullptr);
    CHECK_EQ(asked, 11);
    CHECK_EQ(p[1].stall.lasts(now), 0);  // and it counts afresh

    // Two of them, and the one that is away for longer is back. So the other one goes
    p[1].stall.refused(now);
    p[2].stall.refused(now + 1);
    now += 3 * kSecond;
    CHECK(place_for_page(p, now, [](int fd) { return fd == 11; }) == &p[2]);
}

TEST(the_older_connection_of_a_page_goes)
{
    Place p[4];
    p[0].fd = 10;
    p[0].since = 1;
    p[1].fd = 11;
    p[1].since = 5;
    p[2].fd = 12;
    p[2].since = 9;
    CHECK(old_connection(p, 10, 700) == nullptr);  // a page that nobody knows yet
    CHECK(old_connection(p, 11, 800) == nullptr);
    CHECK_EQ(p[0].id, 700);
    CHECK(old_connection(p, 12, 700) == &p[0]);  // it is back on another connection
    CHECK_EQ(p[2].id, 700);
    CHECK(old_connection(p, 11, 800) == nullptr);  // its own number once more

    // The first words of the old connection come in after those of the new one
    p[0].id = 0;
    CHECK(old_connection(p, 10, 700) == &p[0]);

    // One that was closed meanwhile takes nobody's place away, and a free place is nobody's connection
    p[0] = Place();
    p[0].id = 700;
    CHECK(old_connection(p, 10, 800) == nullptr);
    CHECK(old_connection(p, -1, 800) == nullptr);
    CHECK(old_connection(p, 12, 700) == nullptr);
}

TEST(a_page_that_takes_nothing_is_closed_after_10_s)
{
    Stall s;
    CHECK(!s.refused(5 * kSecond));
    CHECK(!s.refused(15 * kSecond));
    CHECK_EQ(s.lasts(15 * kSecond), 10 * kSecond);
    CHECK(s.refused(15 * kSecond + 1));
    s.took();
    CHECK_EQ(s.lasts(20 * kSecond), 0);
    CHECK(!s.refused(20 * kSecond));  // counted afresh
    CHECK(!s.refused(29 * kSecond));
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
    // A client that takes 2.9 s for each piece of 4096 bytes, 1.4 KB/s: each piece buys 1.02 s,
    // so it falls behind by 1.88 s a piece and is given up after 11, not after the whole page
    static char big[200000];
    got.clear();
    sends = 0;
    CHECK(!send_in_pieces(big, sizeof big, reader(2900000), clock));
    CHECK_EQ(sends, 11);
    // A piece that fails ends it
    sends = 0;
    CHECK(!send_in_pieces(page, sizeof page, [&](const char *, size_t) { return ++sends < 2; }, clock));
    CHECK_EQ(sends, 2);
    // Nothing to send is sent
    CHECK(send_in_pieces(page, 0, [](const char *, size_t) { return false; }, clock));
}

namespace {

// A client of the web server, as timed_send() in web.cpp, the server's loop over send()
// (httpd_send_all in ESP-IDF 5.4.0) and lwIP under them see it. It reads `chunk` bytes every
// `gap`, and from `slow_at` on `slow_chunk` bytes every `slow_gap`, 0 for nothing more at all.
// One send() waits at most as long as wait() says, and lwIP sees that only at its poll, once a
// second from the start of the send, or when bytes are read.
struct Client {
    AnswerTime &time;
    int64_t &now;
    int64_t gap;
    size_t chunk;
    int64_t slow_at = INT64_MAX;
    int64_t slow_gap = 0;
    size_t slow_chunk = 0;
    int64_t next_read = 0;
    size_t spare = 0;  // room that the last read made, not filled yet
    size_t got = 0;

    int send(size_t len)  // timed_send()
    {
        const int64_t wait = time.wait(now);
        if (wait <= 0) {
            return -1;  // it sends nothing
        }
        CHECK(wait % 1000 == 0 && wait >= 1000 && wait <= AnswerTime::kSendWait);
        const int64_t start = now, until = start + wait;
        size_t bytes = 0;
        while (bytes < len) {
            if (spare == 0) {  // a read makes room
                const bool slow = next_read >= slow_at;
                if (next_read >= until || (slow && slow_gap == 0)) {
                    break;  // not in time, or it reads no more
                }
                now = std::max(now, next_read);
                next_read += slow ? slow_gap : gap;
                spare = slow ? slow_chunk : chunk;
            }
            const size_t n = std::min(spare, len - bytes);
            bytes += n;
            spare -= n;
        }
        if (bytes < len) {
            now = std::max(now, start + (wait + 999999) / 1000000 * 1000000);  // the poll after the time
        }
        if (bytes > 0) {
            time.sent(now, static_cast<int>(bytes));
        }
        got += bytes;
        return bytes > 0 ? static_cast<int>(bytes) : -1;
    }
    bool send_all(size_t len)  // httpd_send_all
    {
        while (len > 0) {
            const int n = send(len);
            if (n < 0) {
                return false;
            }
            len -= static_cast<size_t>(n);
        }
        return true;
    }
    // An answer of `size` bytes, sent as the files of the page are, from now on
    bool answer(size_t size)
    {
        static char data[500000];
        CHECK(size <= sizeof data);
        next_read = now;
        spare = 0;
        got = 0;
        time.begin(kAnswerUs);
        return send_in_pieces(data, size, [&](const char *, size_t n) { return send_all(n); }, [&] { return now; });
    }
};

int64_t bought(size_t bytes) { return static_cast<int64_t>(bytes) * 1000000 / Pace::kBytesPerSecond; }

}  // namespace

// A client that reads one byte every 2.9 s
TEST(a_slow_reader_holds_the_server_for_the_limit_only)
{
    int64_t now = 1000;
    AnswerTime time;
    CHECK_EQ(time.wait(now), AnswerTime::kSendWait);  // no answer under way
    Client c = {time, now, 2900000, 1};
    const int64_t from = now;
    c.next_read = now + 2900000;
    time.begin(kAnswerUs);
    static char page[200000];
    CHECK(!send_in_pieces(page, sizeof page, [&](const char *, size_t n) { return c.send_all(n); }, [&] { return now; }));
    CHECK(c.got > 0 && c.got < 10);
    CHECK(now - from <= kAnswerUs + 1000000 + bought(c.got));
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

// The review of d14251f: with 20 s for the whole answer, a phone below about 20 KB/s did not get
// the list of 2000 tunes, about 400 KB
TEST(a_slow_but_steady_reader_gets_a_long_answer)
{
    int64_t now = 1000;
    AnswerTime time;
    Client steady = {time, now, 100000, 500};  // 5 KB/s
    const int64_t from = now;
    CHECK(steady.answer(400000));
    CHECK_EQ(steady.got, 400000);
    CHECK(now - from >= 79000000 && now - from <= 81000000);
    // Just above the floor as well, for an answer of the files of the page
    Client floor = {time, now, 100000, Pace::kBytesPerSecond / 10 + 10};
    CHECK(floor.answer(150000));
    // Below it the reader falls behind, and is given up once it is `ahead` behind: 3 KB/s loses
    // 0.25 s each second, so after about 80 s
    Client below = {time, now, 100000, 300};
    const int64_t at = now;
    CHECK(!below.answer(400000));
    CHECK(below.got > 200000 && below.got < 260000);
    CHECK(now - at <= 4 * kAnswerUs + 2000000);
    // The answer bought nothing for the next one
    now += 1000;
    time.begin(kAnswerUs);
    CHECK_EQ(time.wait(now), AnswerTime::kSendWait);
    CHECK_EQ(time.wait(now + kAnswerUs), 0);
}

TEST(a_reader_that_stops_after_a_fast_start_is_given_up_soon)
{
    int64_t now = 1000;
    AnswerTime time;
    // 1 MB/s for 300 KB, then nothing at all: the send() under way ends after its time with what
    // it got out, the next one gets nothing, each kSendWait at most and lwIP's poll after it
    Client stops = {time, now, 1000, 1000};
    stops.slow_at = now + 300000;
    CHECK(!stops.answer(400000));
    CHECK(stops.got >= 299000 && stops.got <= 301000);
    CHECK(now - stops.slow_at <= 2 * (AnswerTime::kSendWait + 1000000));
    // The same, then a byte every 2.9 s: the fast start buys no more than `ahead`
    Client drips = {time, now, 1000, 1000};
    drips.slow_at = now + 300000;
    drips.slow_gap = 2900000;
    drips.slow_chunk = 1;
    CHECK(!drips.answer(400000));
    CHECK(now - drips.slow_at <= kAnswerUs + 1000000 + bought(10));
    CHECK(now - drips.slow_at >= kAnswerUs - AnswerTime::kSendWait);
}

// The review of d14251f: errands of the main board send from tasks of their own, and took the
// deadline of whatever answer the server task was making
TEST(each_task_has_a_clock_of_its_own)
{
    int server = 0, errand = 0, other = 0, more = 0;
    AnswerClocks<3> clocks;
    AnswerTime *const a = clocks.of(&server);
    AnswerTime *const b = clocks.of(&errand);
    CHECK(a && b && a != b);
    CHECK(clocks.of(&server) == a && clocks.of(&errand) == b);
    a->begin(kAnswerUs);
    CHECK_EQ(a->wait(1000), AnswerTime::kSendWait);
    CHECK_EQ(b->wait(1000 + kAnswerUs), AnswerTime::kSendWait);  // none of its own under way
    b->begin(2000000);
    CHECK_EQ(a->wait(1000 + kAnswerUs - 1500), 2000);
    CHECK_EQ(b->wait(1000 + kAnswerUs), 2000000);
    CHECK(clocks.of(&other) && clocks.of(&other) != a && clocks.of(&other) != b);
    CHECK(!clocks.of(&more));  // all places taken: sends then wait as the server says
    CHECK(clocks.of(&server) == a);
}
