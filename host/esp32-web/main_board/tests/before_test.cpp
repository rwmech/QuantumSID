/*
 * before_test.cpp
 * Description: the main board against firmware that is on boards already: an older SID unit in its
 *              band, and the change to this firmware and back
 * Status: complete for what the SID unit of e5c5b7e and the main board of 7fece48 do
 * Required: before.h, conductor.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "before.h"

#include <string.h>

#include <deque>

#include "conductor.h"
#include "test.h"

namespace {

using before::Bytes;
using Result = Conductor::Result;

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0};
constexpr uint8_t kSid[6] = {0xa0, 0xb0, 0xc0, 0, 0, 1};

struct Stage : Conductor::Radio {
    int64_t now = 1000000;
    Conductor::Rows *const rows = new Conductor::Rows();
    std::unique_ptr<Conductor::Rows> rows_{rows};
    std::unique_ptr<Conductor> main;
    std::unique_ptr<before::Sid> sid{before::sid(kSid, kMain, "QuantumBand-1A2B", now)};
    bool on = true;  // the unit
    int sent_to_it = 0;
    Conductor::View v;

    // With a band from older firmware, which has two units in it. The other one is off
    Stage()
    {
        const Bytes b = before::kept(kSid);
        Conductor::Kept kept;
        if (CHECK_EQ(b.size(), sizeof kept)) {
            memcpy(&kept, b.data(), sizeof kept);
        }
        start(7, kept, {});
    }
    void start(uint32_t run, const Conductor::Kept &kept, const Conductor::More &more)
    {
        main.reset(new Conductor(*this, *rows));
        main->begin(0x1234567, run, kMain, "QuantumBand-1A2B", "QuantumBand-1A2B", 6);
        main->restore(kept, more);
        air_.clear();
    }
    void main_restarts(uint32_t run)
    {
        Conductor::Kept kept;
        Conductor::More more;
        main->keep(kept, more);
        start(run, kept, more);
    }
    const Conductor::View &view()
    {
        main->view(v, now);
        return v;
    }
    void play(uint8_t status, uint8_t d1, uint8_t d2)
    {
        const uint8_t msg[3] = {status, d1, d2};
        main->key(msg, sizeof msg, now);
    }
    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        const bool his = on && memcmp(to, kSid, 6) == 0;
        sent_to_it += his;
        if (his) {
            air_.push_back({now + 800, kOne, false, {}, Bytes(frame, frame + len)});
        }
        Air e = {now + 900, kMainSent, his, {}, Bytes(frame, frame + len)};
        memcpy(e.who, to, 6);
        air_.push_back(e);
        return true;
    }
    void send_all(const uint8_t *frame, size_t len) override
    {
        if (on) {
            air_.push_back({now + 800, kAll, true, {}, Bytes(frame, frame + len)});
        }
    }
    void pass(int ms)
    {
        for (const int64_t end = now + ms * 1000LL; now < end; now += 500) {
            while (!air_.empty() && air_.front().at <= now) {
                const Air e = air_.front();
                air_.pop_front();
                switch (e.what) {
                case kOne:
                case kAll: sid->received(e.what == kAll, e.frame, now); break;
                case kMainSent: main->sent(e.who, Conductor::number_of(e.frame.data(), e.frame.size()), e.arrived, now); break;
                case kToMain: main->received(kSid, e.frame.data(), e.frame.size(), now); break;
                case kSidSent: sid->sent(true); break;
                }
            }
            if (now % 10000 == 0) {
                main->tick(now);
                if (on) {
                    sid->tick(now);
                }
            }
            for (const Bytes &f : sid->out) {
                air_.push_back({now + 800, kToMain, true, {}, f});
                air_.push_back({now + 900, kSidSent, true, {}, {}});
            }
            sid->out.clear();
        }
    }

private:
    enum What { kOne, kAll, kMainSent, kToMain, kSidSent };
    struct Air {
        int64_t at;
        What what;
        bool arrived;
        uint8_t who[6];
        Bytes frame;
    };
    std::deque<Air> air_;
};

// The older unit is shown as one that wants to join, and is in the band with one press
void wants_to_join(Stage &s)
{
    const Conductor::View &v = s.view();
    CHECK_EQ(v.unit[0].place, 0);
    if (!CHECK_EQ(v.found_count, 1)) {
        return;
    }
    CHECK(!v.found[0].free);
    CHECK(memcmp(v.found[0].id, kSid, 6) == 0);
    CHECK(!s.sid->in(s.now));
    CHECK(s.main->add(kSid, s.now) == Result::Ok);
    s.pass(1500);
    CHECK(s.sid->in(s.now));
    CHECK_EQ(s.sid->place(), 1);
    CHECK_EQ(s.view().found_count, 0);
    CHECK(s.v.unit[0].here);
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    s.play(0x90, 60, 100);
    s.pass(20);
    CHECK_EQ(s.sid->sounds(), 1);
    s.play(0x80, 60, 0);
    s.pass(20);
    CHECK_EQ(s.sid->sounds(), 0);
}

}  // namespace

TEST(an_update_keeps_the_band_and_an_older_unit_plays_on)
{
    Stage s;
    CHECK_EQ(s.main->clock().tempo(), 9300);
    CHECK_EQ(s.view().chosen, 2);
    CHECK_EQ(s.v.unit[1].place, 2);
    CHECK(strcmp(s.v.unit[0].called, "SID") == 0 && strcmp(s.v.unit[1].called, "SID 2") == 0);
    CHECK(s.v.unit[0].always);
    s.pass(1500);
    CHECK(s.view().unit[0].here);
    CHECK(s.sid->in(s.now));
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    s.play(0x90, 60, 100);
    s.pass(10000);
    CHECK_EQ(s.sid->sounds(), 1);
    s.main_restarts(8);
    s.pass(2500);
    CHECK(s.view().unit[0].here);
    s.sid->restart(s.now);
    s.pass(2500);
    CHECK(s.view().unit[0].here);
}

TEST(going_back_to_older_firmware_keeps_the_band)
{
    Stage s;
    s.pass(1500);
    s.main->rename(1, "Bass");
    Conductor::Kept kept;
    Conductor::More more;
    s.main->keep(kept, more);
    const auto bytes = [&] {
        const uint8_t *const p = reinterpret_cast<const uint8_t *>(&kept);
        return Bytes(p, p + sizeof kept);
    };
    int chosen = 0;
    std::string first;
    CHECK_EQ(before::reads(bytes(), chosen, first), 2);
    CHECK_EQ(chosen, 2);
    CHECK(first == "QuantumSID-0001");
    // One that is not in the band is none for the older firmware either
    CHECK(s.main->always(1, false, s.now) == Result::Ok);
    s.main_restarts(8);
    s.main->keep(kept, more);
    CHECK_EQ(before::reads(bytes(), chosen, first), 1);
    // Added there, and then this firmware again: it is in the band and still has its name
    Stage t;
    t.on = false;
    t.main->rename(1, "Bass");
    band::Hello h = {};
    h.flags = band::HELLO_FREE;
    memcpy(h.id, kSid, sizeof h.id);
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    t.main->received(kSid, frame, band::encode_frame(band::MSG_HELLO, 0, 9, content, band::encode(h, content), frame), t.now);
    t.main->keep(kept, more);
    CHECK_EQ(kept.unit[0].used, 0);
    kept.unit[0].used = 1;
    t.start(9, kept, more);
    CHECK_EQ(t.view().unit[0].place, 1);
    CHECK(strcmp(t.v.unit[0].called, "Bass") == 0);
    // And after the two have changed their places there, what is stored apart is about the wrong ones
    std::swap(kept.unit[0], kept.unit[1]);
    s.start(10, kept, more);
    CHECK_EQ(s.view().unit[0].place, 1);
    CHECK_EQ(s.v.unit[1].place, 2);
    CHECK(strcmp(s.v.unit[0].called, "Bass") != 0);
}

TEST(knobs_of_older_firmware_are_taken_over)
{
    const Bytes b = before::mapped();
    knobs::KnobBefore old[4];
    knobs::Knob now[4];
    if (!CHECK_EQ(b.size(), sizeof old)) {
        return;
    }
    memcpy(old, b.data(), sizeof old);
    uint8_t id[Conductor::kPlaces][6] = {};
    memcpy(id[0], kSid, 6);
    memcpy(id[1], kSid, 6);
    id[1][5] = 2;
    if (!CHECK_EQ(knobs::from_before(old, 4, id, Conductor::kPlaces, now), 3)) {  // nobody is at place 5
        return;
    }
    CHECK(now[0].source == mapping::Source::Controller && now[0].number == 74 && now[0].channel == 1);
    CHECK(now[0].target == knobs::Target::Setting && now[0].setting == 4105 && now[0].flags == mapping::kReversed);
    CHECK(memcmp(now[0].unit, id[1], 6) == 0 && strcmp(now[0].name, "Filter cutoff") == 0);
    CHECK(now[0].low == 100 && now[0].high == mapping::kFull);
    CHECK(now[1].target == knobs::Target::Tempo && now[1].number == 75 && now[1].low == 60 && now[1].high == 180);
    CHECK(now[2].target == knobs::Target::Tune && now[2].source == mapping::Source::Key && now[2].channel == 10);
    CHECK(memcmp(now[2].unit, id[0], 6) == 0);
    // What is no knob at all
    memset(old, 0xff, sizeof old);
    CHECK_EQ(knobs::from_before(old, 4, id, Conductor::kPlaces, now), 0);
}

TEST(an_older_unit_that_was_removed_can_come_back)
{
    for (const int how : {0, 1, 2}) {
        Stage s;
        s.pass(1500);
        CHECK(s.main->choose(1, s.now) == Result::Ok);
        s.play(0x90, 60, 100);
        s.pass(20);
        s.on = how != 1;  // or it is off at that moment
        CHECK(s.main->remove(1, s.now) == Result::Ok);
        s.pass(100);
        CHECK(s.sid->sounds() == 0 || how == 1);
        CHECK(!s.sid->in(s.now) || how == 1);
        s.pass(5000);
        if (how == 1) {
            s.on = true;
            s.sid->restart(s.now);
            s.pass(4000);
        } else if (how == 2) {
            s.main_restarts(8);
            s.pass(4000);
        }
        const int before = s.sent_to_it;
        s.pass(10000);
        CHECK(s.sent_to_it - before <= 12);  // one answer for each time it asks
        wants_to_join(s);
    }
}

TEST(an_older_unit_that_is_not_always_connected_can_come_back)
{
    for (const bool sid_too : {false, true}) {
        Stage s;
        s.pass(1500);
        s.main->rename(1, "Bass");
        CHECK(s.main->always(1, false, s.now) == Result::Ok);
        s.pass(500);
        CHECK(s.view().unit[0].here);
        s.main_restarts(8);
        s.pass(4000);
        if (sid_too) {
            s.sid->restart(s.now);
            s.pass(4000);
        }
        CHECK(!s.sid->removed());  // it waits, and says so
        CHECK(strcmp(s.view().found[0].called, "Bass") == 0);
        wants_to_join(s);
        CHECK(strcmp(s.view().unit[0].called, "Bass") == 0);
        CHECK(!s.v.unit[0].always);
        // And one that has gone is not shown for ever
        s.main_restarts(9);
        s.pass(2000);
        CHECK_EQ(s.view().found_count, 1);
        s.on = false;
        const uint32_t news = s.main->news();
        s.pass(6000);
        CHECK_EQ(s.view().found_count, 0);
        CHECK(s.main->news() != news);
    }
}
