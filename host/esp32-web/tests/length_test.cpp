/*
 * length_test.cpp
 * Description: PC tests for length.h: what a song's length is taken from, the files that keep it,
 *              and when the player goes on to the next tune
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo, common/qsid_crc.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "length.h"

#include <string.h>

#include <memory>

#include "qsid_crc.h"
#include "test.h"

namespace {

using How = Length::How;

std::unique_ptr<Record> record(int songs)
{
    std::unique_ptr<Record> r(new Record());
    r->size = 4321;
    r->crc = 0x89abcdef;
    r->songs = songs;
    return r;
}

Found found(uint8_t end, uint32_t ms = 0, uint32_t loop = 0)
{
    Found f;
    f.end = end;
    f.ms = ms;
    f.loop_ms = loop;
    return f;
}

// As if somebody had written it on purpose: the checksum at the end is right
std::string sealed(std::string f)
{
    const uint32_t crc = qsid::crc32(reinterpret_cast<const uint8_t *>(f.data()), f.size() - 4);
    for (int i = 0; i < 4; i++) {
        f[f.size() - 4 + i] = static_cast<char>(crc >> 8 * i);
    }
    return f;
}

bool empty(const Record &r)
{
    for (const Found &f : r.found) {
        if (f.end != Found::NotYet || f.ms || f.loop_ms) return false;
    }
    return r.spent_ms == 0;
}

Length known(uint32_t ms, uint32_t loop, How how = How::Known)
{
    Length l;
    l.how = how;
    l.ms = ms;
    l.loop_ms = loop;
    return l;
}

// When it ends, if the module is asked every 250 ms and nothing changes
uint32_t ends_at(SongEnd &e, const Length &l, uint32_t from = 0, uint32_t after = 180000)
{
    for (uint32_t ms = from; ms < 4000000; ms += 250) {
        if (e.reached(ms, l, true, after)) return ms;
    }
    return 0;
}

}  // namespace

TEST(what_was_typed_goes_first)
{
    const auto r = record(5);
    r->found[0] = found(Found::Loops, 277000, 270000);
    r->found[1] = found(Found::LoopsAbout, 60000, 60000);
    r->found[2] = found(Found::Stops, 9000);
    r->found[3] = found(Found::NotFound);
    CHECK(r->of(1) == known(277000, 270000));
    CHECK(r->of(2) == known(60000, 60000, How::About));
    CHECK(r->of(3) == known(9000, 0));
    CHECK(r->of(4) == known(0, 0, How::None));
    CHECK(r->of(5) == known(0, 0, How::Wait));
    CHECK(r->of(0).how == How::None);
    CHECK(r->of(6).how == How::None);
    r->typed[0] = 90;
    r->typed[3] = 30;
    r->typed[4] = 3600;
    CHECK(r->of(1) == known(90000, 270000, How::Typed));
    CHECK(r->of(4) == known(30000, 30000, How::Typed));
    CHECK(r->of(5) == known(3600000, 3600000, How::Typed));
    CHECK(r->worked_out(1) == known(277000, 270000));
}

TEST(the_first_song_is_worked_out_first)
{
    const auto r = record(3);
    CHECK_EQ(r->next(2), 2);
    r->found[1] = found(Found::NotFound);
    CHECK_EQ(r->next(2), 1);
    r->found[0] = found(Found::Failed);
    CHECK_EQ(r->next(2), 3);
    r->found[2] = found(Found::Loops, 5, 5);
    CHECK_EQ(r->next(2), 0);
    CHECK_EQ(r->next(99), 0);
}

TEST(a_tune_has_only_so_much_work)
{
    const auto r = record(256);
    r->found[0] = found(Found::Loops, 5000, 5000);
    r->spend(899999, 900000);
    CHECK_EQ(r->next(1), 2);
    r->spend(1, 900000);
    CHECK_EQ(r->next(1), 0);
    CHECK(r->of(1).how == How::Known);
    CHECK(r->of(2).how == How::None);  // not waiting for something that never comes
    CHECK(r->of(256).how == How::None);
    r->spend(UINT32_MAX, 900000);
    CHECK_EQ(r->spent_ms, UINT32_MAX);
}

TEST(lengths_come_back_from_a_file)
{
    for (const int songs : {1, 63, 256}) {
        const auto r = record(songs), b = record(songs);
        r->found[0] = found(Found::Loops, 277123, 270456);
        r->found[songs - 1] = found(Found::LoopsAbout, 3600000, 1);
        r->typed[songs - 1] = 3600;
        r->spent_ms = 123456;
        const std::string f = pack_found(*r), t = pack_typed(*r);
        CHECK(f.size() <= kMaxLengthFile && t.size() <= kMaxLengthFile);
        CHECK(unpack_found(f, *b));
        CHECK(unpack_typed(t, *b));
        for (int i = 1; i <= songs; i++) {
            if (!CHECK(b->of(i) == r->of(i) && b->worked_out(i) == r->worked_out(i))) return;
        }
        CHECK_EQ(b->spent_ms, 123456);
        CHECK(b->any_typed());
    }
}

TEST(lengths_of_another_file_are_not_taken)
{
    const auto r = record(3);
    r->found[1] = found(Found::Stops, 1000);
    r->typed[1] = 7;
    const std::string f = pack_found(*r), t = pack_typed(*r);
    const auto refused = [&](void (*change)(Record &)) {
        const auto b = record(3);
        change(*b);
        return !unpack_found(f, *b) && empty(*b) && !unpack_typed(t, *b) && !b->any_typed();
    };
    CHECK(refused([](Record &b) { b.size++; }));
    CHECK(refused([](Record &b) { b.crc++; }));
    CHECK(refused([](Record &b) { b.songs = 2; }));
    CHECK(refused([](Record &b) { b.songs = 0; }));
    CHECK(refused([](Record &b) { b.songs = 257; }));
    // A whole file of a tune without songs
    const auto none = record(3);
    none->songs = 0;
    CHECK(!unpack_found(pack_found(*none), *none));
    CHECK(!unpack_typed(pack_typed(*none), *none));
    const auto b = record(3);
    CHECK(!unpack_found(t, *b));
    CHECK(!unpack_typed(f, *b));
    CHECK(!unpack_found("", *b));
    CHECK(!unpack_typed("", *b));
}

TEST(a_better_scan_starts_over_and_keeps_what_was_typed)
{
    const auto r = record(2), b = record(2);
    r->found[0] = found(Found::Loops, 5000, 5000);
    r->typed[0] = 77;
    std::string f = pack_found(*r), t = pack_typed(*r);
    f[5] = static_cast<char>(kScanVersion + 1);
    CHECK(!unpack_found(sealed(f), *b));
    CHECK(empty(*b));
    CHECK(unpack_typed(t, *b));
    CHECK(b->of(1) == known(77000, 77000, How::Typed));
}

TEST(a_damaged_length_file_is_refused)
{
    const auto r = record(4), b = record(4);
    for (int i = 0; i < 4; i++) {
        r->found[i] = found(Found::Loops, 60000 + i, 50000);
        r->typed[i] = 60 + i;
    }
    const std::string f = pack_found(*r), t = pack_typed(*r);
    for (size_t i = 0; i < f.size(); i++) {
        std::string x = f;
        x[i] ^= 0x10;
        if (!CHECK(!unpack_found(x, *b) && empty(*b))) return;
        if (!CHECK(!unpack_found(f.substr(0, i), *b) && empty(*b))) return;
    }
    for (size_t i = 0; i < t.size(); i++) {
        std::string x = t;
        x[i] ^= 0x10;
        if (!CHECK(!unpack_typed(x, *b) && !b->any_typed())) return;
    }
    CHECK(!unpack_found(f + std::string(1, 0), *b));
}

TEST(a_length_file_with_nonsense_is_refused)
{
    const auto r = record(2), b = record(2);
    const auto refused = [&](const Found &f) {
        r->found[1] = f;
        return !unpack_found(pack_found(*r), *b) && empty(*b);
    };
    CHECK(refused(found(Found::kEnds)));
    CHECK(refused(found(255)));
    CHECK(refused(found(Found::Loops, 0, 5)));
    CHECK(refused(found(Found::Loops, 5, 0)));  // a loop of nothing: SongEnd divides by it
    CHECK(refused(found(Found::Loops, 3600001, 5)));
    CHECK(refused(found(Found::Loops, 5, 0xffffffff)));
    CHECK(refused(found(Found::Stops, 5, 5)));
    CHECK(refused(found(Found::NotFound, 5)));
    CHECK(refused(found(Found::NotYet, 0, 5)));
    r->typed[0] = 3601;
    CHECK(!unpack_typed(pack_typed(*r), *b));
    CHECK(!b->any_typed());
}

TEST(a_crash_leaves_a_mark)
{
    uint32_t id = 9;
    int song = 9;
    ScanMark m;
    memset(&m, 0xa5, sizeof m);  // power-on
    CHECK(!m.restart(false, id, song));
    CHECK_EQ(id, 0);
    memset(&m, 0xa5, sizeof m);  // the same, but the chip calls it a crash
    CHECK(!m.restart(true, id, song) && !m.too_many());
    m.magic = 0;  // written by something else
    m.set(7, 3);
    CHECK(!m.restart(true, id, song) && m.crashes == 0);
    m.set(7, 3);
    CHECK(m.restart(true, id, song));
    CHECK_EQ(id, 7);
    CHECK_EQ(song, 3);
    CHECK(!m.too_many());
    ScanMark again = m;
    CHECK(again.restart(true, id, song) && again.too_many());  // it was not stored yet
    CHECK(!again.restart(true, id, song) && again.too_many());  // and then it is let be
    m.set(0, 0);
    CHECK(!m.restart(true, id, song) && !m.too_many());  // a crash with nothing in work
    m.set(8, 1);
    ScanMark normal = m;
    CHECK(!normal.restart(false, id, song));
    CHECK_EQ(normal.crashes, 0);
    CHECK(m.restart(true, id, song) && m.too_many());
    for (size_t i = 0; i < sizeof m; i++) {  // any byte of it may be wrong
        ScanMark bad = m;
        bad.set(7, 3);
        reinterpret_cast<uint8_t *>(&bad)[i] ^= 1;
        CHECK(!bad.restart(true, id, song) && !bad.too_many());
    }
}

TEST(goes_on_at_the_length)
{
    SongEnd e;
    CHECK_EQ(ends_at(e, known(277000, 270000)), 277000);
    e.start();
    CHECK_EQ(ends_at(e, known(600000, 600000)), 600000);  // longer than the fixed time
    e.start();
    CHECK_EQ(ends_at(e, known(9000, 0)), 9000);
    e.start();
    CHECK_EQ(ends_at(e, known(90000, 270000, How::Typed)), 90000);
    e.start();
    CHECK_EQ(ends_at(e, known(200, 0)), 1000);  // sound effects do not race by
}

TEST(goes_on_after_the_fixed_time_without_a_length)
{
    SongEnd e;
    CHECK_EQ(ends_at(e, known(0, 0, How::None)), 180000);
    e.start();
    CHECK_EQ(ends_at(e, Length()), 180000);
    e.start();
    CHECK_EQ(ends_at(e, Length(), 0, 60000), 60000);
}

TEST(nothing_ends_a_tune_without_go_on)
{
    SongEnd e;
    for (uint32_t ms = 0; ms < 3000000; ms += 10000) {
        if (!CHECK(!e.reached(ms, known(50000, 50000), false, 60000))) return;
        if (!CHECK(!e.reached(ms, Length(), false, 60000))) return;
    }
    // Turned on later: the pass it is in may end first
    CHECK_EQ(ends_at(e, known(50000, 50000), 2990000), 3000000);
}

TEST(a_length_that_comes_late)
{
    SongEnd e;
    CHECK(!e.reached(30000, Length(), true, 180000));
    CHECK_EQ(ends_at(e, known(50000, 40000), 30250), 50000);  // in time
    e.start();
    CHECK(!e.reached(60000, Length(), true, 180000));
    CHECK_EQ(ends_at(e, known(50000, 40000), 60250), 90000);  // in the second pass
    e.start();
    CHECK(!e.reached(91000, Length(), true, 180000));
    CHECK_EQ(ends_at(e, known(50000, 40000), 91250), 130000);  // in the third
    e.start();
    CHECK(!e.reached(60000, Length(), true, 180000));
    CHECK_EQ(ends_at(e, known(50000, 0), 60250), 60250);  // it has been silent for 10 s
    e.start();
    CHECK(!e.reached(60000, known(277000, 270000), true, 180000));  // typed shorter meanwhile
    CHECK_EQ(ends_at(e, known(50000, 270000, How::Typed), 60250), 320000);
}
