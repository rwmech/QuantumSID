/*
 * timing.h
 * Description: small clocks: how much is still waiting for the serial wire, how long a request
 *              may take to arrive, and an answer to be read, when an update is kept, and when the
 *              home network is tried again
 * Status: complete, tested on a PC by tests/timing_test.cpp
 * Required: none. No ESP-IDF, so that the PC can test it. Times are in microseconds
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <atomic>

// What waits in front of the wire, counted from what was sent and how fast it leaves.
// uart_get_tx_buffer_free_size() of ESP-IDF 5.4 takes off only the piece being sent now, so
// it says there is room when there is none.
class Wire {
public:
    // How many bytes may be in front of a message
    static constexpr size_t kCanWait = 64;
    static constexpr size_t kKey = 600;    // 6 ms. A note of 10 bytes takes 40 in the driver's buffer
    static constexpr size_t kKeyUp = 800;  // a lost note is better than one that stays. PANIC too
    static constexpr size_t kMust = kKeyUp + 40;  // a PANIC, and then the volume for three parts

    explicit constexpr Wire(int64_t byte_us) : byte_us_(byte_us) {}

    size_t waiting(int64_t now) const
    {
        return free_at_ > now ? static_cast<size_t>((free_at_ - now + byte_us_ - 1) / byte_us_) : 0;
    }

    // Takes a place for n bytes if at most `ahead` bytes are in front of them. done is the
    // time the last bit leaves.
    bool take(int64_t now, size_t n, size_t ahead, int64_t &done)
    {
        if (waiting(now) > ahead) {
            return false;
        }
        free_at_ = std::max(free_at_, now) + static_cast<int64_t>(n) * byte_us_;
        done = free_at_;
        return true;
    }

private:
    int64_t byte_us_;
    int64_t free_at_ = 0;
};

// A new firmware is kept once it has run this long and can be reached. One that nobody can
// reach any more could not be replaced from the page either.
class Proof {
public:
    static constexpr int64_t kNeeds = 30000000;

    // True once, when this firmware may be marked as good
    bool given(int64_t now, bool reachable)
    {
        if (done_ || !reachable || now <= kNeeds) {
            return false;
        }
        done_ = true;
        return true;
    }
    // Another one starts next. From here on the mark would go to that one, untried.
    void replaced() { done_ = true; }

private:
    bool done_ = false;
};

// How long one request may take to arrive. A sender that drips one byte now and then would
// otherwise hold the only server task for as long as it likes.
class Patience {
public:
    static constexpr int64_t kStart = 15000000;
    static constexpr int64_t kPause = 3000000;       // a longer gap between reads is a new request
    static constexpr int64_t kBytesPerSecond = 20000;  // slower than any usable Wi-Fi

    // Before each read. False once the time is up.
    bool wait(int64_t now)
    {
        if (until_ == 0 || now - last_ > kPause) {
            until_ = now + kStart;
        }
        last_ = now;
        return now < until_;
    }
    void arrived(int64_t now) { last_ = now; }  // after each read
    void expect(int64_t now, size_t bytes)
    {
        until_ = now + kStart + static_cast<int64_t>(bytes) * 1000000 / kBytesPerSecond;
        last_ = now;
    }
    void done() { until_ = 0; }  // the request is in, the next one starts afresh

private:
    int64_t until_ = 0;
    int64_t last_ = 0;
};

// A live page that takes nothing any more, such as one on a tablet that sleeps or went out of range:
// nobody has closed its connection, so only that tells. A page that was closed or loaded again says
// so and is gone at once.
class Stall {
public:
    static constexpr int64_t kGone = 10000000;   // then its connection is closed
    static constexpr int64_t kYields = 2000000;  // from here on a new page may have its place

    void took() { since_ = 0; }
    // It did not take a frame. True once that has gone on for too long
    bool refused(int64_t now)
    {
        since_ = since_ ? since_ : now;
        return now - since_ > kGone;
    }
    int64_t lasts(int64_t now) const { return since_ ? now - since_ : 0; }

private:
    int64_t since_ = 0;
};

// The place for a new page: a free one (fd below 0), or else that of the page that has taken nothing
// for the longest. nullptr if all of them are in use. takes(fd) says whether that connection takes
// something now: a page that took nothing once may be fine again, with nothing sent to it since
template <typename Page, size_t N, typename Takes>
Page *place_for_page(Page (&pages)[N], int64_t now, Takes takes)
{
    for (;;) {
        Page *best = nullptr;
        int64_t longest = Stall::kYields;
        for (Page &p : pages) {
            if (p.fd < 0) {
                return &p;
            }
            if (p.stall.lasts(now) >= longest) {
                longest = p.stall.lasts(now);
                best = &p;
            }
        }
        if (!best || !takes(best->fd)) {
            return best;
        }
        best->stall.took();  // so it is no longer one of them, and the next one is looked at
    }
}

// The page on connection fd has said its number. If it has another connection, it lost that one and
// is back: this is the one to close, or nullptr. The older of the two goes, also when it is the one
// that speaks, because what it sent can arrive after the first words of the new one
template <typename Page, size_t N>
Page *old_connection(Page (&pages)[N], int fd, int id)
{
    Page *self = nullptr;
    Page *other = nullptr;
    for (Page &p : pages) {
        if (p.fd >= 0 && p.fd == fd) {
            self = &p;
        } else if (p.fd >= 0 && p.id == id) {
            other = &p;
        }
    }
    if (!self) {
        return nullptr;  // it has lost its place already
    }
    self->id = id;
    return !other ? nullptr : other->since < self->since ? other : self;
}

// How much the page is in use
struct PageUse {
    int live;        // pages with a live connection
    bool answering;  // a request is being answered, such as an upload or an update
    int64_t last;    // when the last one was done
};

// The home network has gone, or did not answer: until when to go on trying. Each try goes
// through all the channels. So with units here that need the radio there is none, except for
// a network that somebody has just chosen.
inline int64_t try_home_until(int64_t now, int64_t deadline, int64_t time, bool chosen, bool units_here)
{
    if (chosen) {
        return deadline;
    }
    if (units_here) {
        return now;
    }
    return now < deadline ? deadline : now + time;  // one that worked gets the same time to come back
}

// When to look for a home network that was away, while the board's own network is on. A try
// moves the radio to other channels for a while, so nobody who uses the page gets one. But a
// device can rejoin an open network by itself, and must not keep the board away for ever.
class HomeSearch {
public:
    static constexpr int64_t kEvery = 60000000;    // with nobody on the board's network
    static constexpr int64_t kShared = 300000000;  // with devices on it, but no page open
    static constexpr int64_t kQuiet = 60000000;    // this long without a request is no page

    void failed(int64_t now)  // a try ended, the time starts here
    {
        tried_ = now;
        next_ = now + kEvery;
    }
    bool due(int64_t now) const { return now >= next_; }
    // Once it is due: true if a try may start now. busy is a scan or anything else that
    // needs the radio.
    bool go(int64_t now, int devices, const PageUse &page, bool busy)
    {
        if (!due(now) || busy || page.answering) {
            return false;
        }
        next_ = now + kEvery;
        return devices == 0 || (page.live == 0 && now - page.last >= kQuiet && now - tried_ >= kShared);
    }

private:
    int64_t tried_ = 0;
    int64_t next_ = 0;
};

// A deadline that moves on with each piece of an answer that goes out, so that a reader that is
// slow but steady gets all of it, and one that stalls or drips does not hold the only task of the
// server. Each byte that went out buys 1/kBytesPerSecond of time, but the deadline is never more
// than `ahead` after now. So a reader has to keep up kBytesPerSecond on average, and may fall
// behind that by `ahead` at most.
//
// Worst cases for an answer of S bytes: a reader that keeps to just the floor takes
// S / kBytesPerSecond + ahead. One that drips, such as a byte every 2.9 s, is given up after
// about `ahead`, also after a fast start. With kAnswerUs as ahead: the list of 2000 tunes, about
// 400 KB, at most 100 s + 20 s, and 21 s for a reader that drips. One that stops reading is given
// up after 8 s, see AnswerTime.
class Pace {
public:
    static constexpr int64_t kBytesPerSecond = 4000;  // a fifth of what Patience asks of a request

    void begin(int64_t now, int64_t ahead)
    {
        ahead_ = ahead;
        until_ = now + ahead;
    }
    int64_t left(int64_t now) const { return until_ - now; }
    void went(int64_t now, size_t bytes)
    {
        const int64_t bought = static_cast<int64_t>(std::min<size_t>(bytes, 1 << 20)) * 1000000 / kBytesPerSecond;
        until_ = std::min(until_ + bought, now + ahead_);
    }

private:
    int64_t ahead_ = 0;
    int64_t until_ = 0;
};

// How long one send() of a socket may wait, so that a whole answer keeps to its Pace. The web
// server sends everything through a loop of its own (httpd_send_all in ESP-IDF 5.4.0), which goes
// on as long as each send() gets a byte out, and each send() may wait as long as SO_SNDTIMEO
// says. So with the server's 3 s for each, a client that reads a byte every 2.9 s would hold the
// only task of the server for 3 s a byte. timed_send() in web.cpp asks wait() before each send(),
// sets SO_SNDTIMEO to it, and tells sent() what went out.
//
// A send() returns after kSendWait at most, with what it got out, and one that got nothing fails
// the answer. So a reader that stops is given up within 2 kSendWait of its last byte, the send()
// under way and the next one, plus the second below for each: 8 s.
//
// The true worst case: lwIP looks at the time of a send() that waits only when the other side
// confirms data or at its poll, every 1 s (NETCONN_TCP_POLL_INTERVAL of 2 times the TCP timer of
// 500 ms, read in the lwIP of ESP-IDF 5.4.0, not measured). So one send() can take up to 1 s
// more than it was given, and an answer its Pace plus 1 s. Then the next send() fails at once.
class AnswerTime {
public:
    static constexpr int64_t kSendWait = 3000000;  // conf.send_wait_timeout of the server

    // An answer starts, with `ahead` for its Pace. Its time counts from its first send(), so that
    // the time a request took to arrive, such as an upload, is not taken from its answer. An
    // ahead of 0: sends wait as the server says, kSendWait each
    void begin(int64_t ahead)
    {
        ahead_ = ahead;
        started_ = false;
    }
    // Before each send(): how long it may wait, in microseconds. Whole milliseconds and at least
    // 1, because lwIP counts in those and takes 0 for no limit at all. 0: the time is up, send
    // nothing.
    int64_t wait(int64_t now)
    {
        if (ahead_ <= 0) {
            return kSendWait;
        }
        if (!started_) {
            started_ = true;
            pace_.begin(now, ahead_);
        }
        const int64_t left = pace_.left(now);
        return left > 0 ? std::min(kSendWait, (left + 999) / 1000 * 1000) : 0;
    }
    // After a send() that got `bytes` out. Without an answer under way it changes nothing that
    // counts: wait() does not look, and begins the Pace afresh for the next answer
    void sent(int64_t now, int bytes)
    {
        if (bytes > 0) {
            pace_.went(now, static_cast<size_t>(bytes));
        }
    }

private:
    int64_t ahead_ = 0;
    bool started_ = false;
    Pace pace_;
};

// One AnswerTime for each task that sends. The server task answers, and the errands of the main
// board send what an instrument answers from tasks of their own (main_board/errand.cpp), so one
// clock for all would give an errand the deadline of another answer. A task takes a place the
// first time it asks and keeps it, since these tasks never end. Only the task of a place uses its
// clock, so that needs no lock. nullptr once all places are taken: sends then wait kSendWait each.
template <size_t N>
class AnswerClocks {
public:
    AnswerTime *of(const void *task)
    {
        for (size_t i = 0; i < N; i++) {
            const void *who = task_[i].load();
            if (who == nullptr && task_[i].compare_exchange_strong(who, task)) {
                return &time_[i];
            }
            if (who == task) {
                return &time_[i];
            }
        }
        return nullptr;
    }

private:
    std::atomic<const void *> task_[N] = {};
    AnswerTime time_[N];
};

// An answer in pieces that keeps to a Pace. send(data, n) is true if the piece went out, now() is
// the time. False if a piece failed or time ran out: then the connection has to be closed. The
// Pace is checked between pieces only, and one piece may take long, see AnswerTime: that is what
// holds the time within a piece, with the same rule, here it only ends sooner.
constexpr size_t kAnswerPiece = 4096;
constexpr int64_t kAnswerUs = 20000000;  // ahead, for the Pace of an answer

template <typename Send, typename Now>
bool send_in_pieces(const char *data, size_t size, Send send, Now now, size_t piece = kAnswerPiece,
                    int64_t ahead = kAnswerUs)
{
    Pace pace;
    pace.begin(now(), ahead);
    for (size_t at = 0; at < size; at += piece) {
        const size_t n = std::min(piece, size - at);
        if (pace.left(now()) < 0 || !send(data + at, n)) {
            return false;
        }
        pace.went(now(), n);
    }
    return true;
}
