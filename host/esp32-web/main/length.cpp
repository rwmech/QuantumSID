/*
 * length.cpp
 * Description: how long a song is, how that is kept in a file, and when the player goes on
 * Status: complete, tested on a PC by tests/length_test.cpp
 * Required: common/qsid_crc.h
 *
 * Both files are little endian:
 *   4 bytes  "QSLF" for what was worked out, "QSLT" for what was typed
 *   u8       1, the version of this layout
 *   u8       kScanVersion, 0 in the second file
 *   u16      number of songs of the tune
 *   u32 u32  size and CRC-32 of the tune file
 *   for each song: u8 end, u32 ms, u32 loop in ms. In the second file: u16 seconds
 *   u32      ms of work so far, only in the first file
 *   u32      CRC-32 of everything before it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "length.h"

#include <string.h>

#include <algorithm>

#include "qsid_crc.h"

namespace {

constexpr uint8_t kLayout = 1;
constexpr size_t kHead = 16;
constexpr size_t kFoundSize = 9;
constexpr size_t kTypedSize = 2;
constexpr uint32_t kLongest = 3600000;  // ms, the scan never looks further than that

static_assert(kHead + kMaxSongs * kFoundSize + 8 <= kMaxLengthFile, "the largest file must fit");

void put(std::string &to, uint32_t v, int bytes)
{
    for (int i = 0; i < bytes; i++) {
        to += static_cast<char>(v >> 8 * i & 0xff);
    }
}

uint32_t get(const std::string &from, size_t at, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) {
        v |= static_cast<uint32_t>(static_cast<uint8_t>(from[at + i])) << 8 * i;
    }
    return v;
}

std::string head(const char *magic, uint8_t version, const Record &r)
{
    std::string f(magic, 4);
    put(f, kLayout, 1);
    put(f, version, 1);
    put(f, r.songs, 2);
    put(f, r.size, 4);
    put(f, r.crc, 4);
    return f;
}

std::string sealed(std::string f)
{
    put(f, qsid::crc32(reinterpret_cast<const uint8_t *>(f.data()), f.size()), 4);
    return f;
}

bool intact(const std::string &f, const std::string &expected_head, int songs, size_t each, size_t more = 0)
{
    const size_t body = kHead + songs * each + more;
    return songs >= 1 && songs <= kMaxSongs && f.size() == body + 4 && f.compare(0, kHead, expected_head) == 0 &&
           get(f, body, 4) == qsid::crc32(reinterpret_cast<const uint8_t *>(f.data()), body);
}

constexpr uint32_t kMarkMagic = 0x4b524d51;
uint32_t check_of(const ScanMark &m)
{
    return qsid::crc32(reinterpret_cast<const uint8_t *>(&m), offsetof(ScanMark, check));
}

bool sensible(const Found &f)
{
    switch (f.end) {
    case Found::Loops:
    case Found::LoopsAbout:
        return f.ms > 0 && f.ms <= kLongest && f.loop_ms > 0 && f.loop_ms <= kLongest;
    case Found::Stops:
        return f.ms > 0 && f.ms <= kLongest && f.loop_ms == 0;
    default:
        return f.end < Found::kEnds && f.ms == 0 && f.loop_ms == 0;
    }
}

}  // namespace

const char *how_name(Length::How how)
{
    switch (how) {
    case Length::How::Known: return "known";
    case Length::How::About: return "about";
    case Length::How::None: return "none";
    case Length::How::Typed: return "typed";
    case Length::How::Wait: break;
    }
    return "wait";
}

const char *end_name(uint8_t end)
{
    static const char *const kNames[] = {"not yet", "loops", "loops about", "stops", "not found", "failed", "out of time", "crashed",
                                         "asked for"};
    static_assert(sizeof kNames / sizeof kNames[0] == Found::kEnds, "a name for each end");
    return end < Found::kEnds ? kNames[end] : "";
}

Length Record::worked_out(int song) const
{
    Length l;
    if (song < 1 || song > songs) {
        l.how = Length::How::None;
        return l;
    }
    const Found &f = found[song - 1];
    l.ms = f.ms;
    l.loop_ms = f.loop_ms;
    l.how = f.waits()                    ? Length::How::Wait
            : f.ms == 0                  ? Length::How::None
            : f.end == Found::LoopsAbout ? Length::How::About
                                         : Length::How::Known;
    return l;
}

Length Record::of(int song) const
{
    Length l = worked_out(song);
    if (song < 1 || song > songs || typed[song - 1] == 0) {
        return l;
    }
    const uint32_t ms = typed[song - 1] * 1000u;
    if (!l.there()) {
        l.loop_ms = ms;  // nothing better is known about it
    }
    l.ms = ms;
    l.how = Length::How::Typed;
    return l;
}

int Record::next(int first) const
{
    if (first >= 1 && first <= songs && found[first - 1].waits()) {
        return first;
    }
    for (int i = 0; i < songs; i++) {
        if (found[i].waits()) {
            return i + 1;
        }
    }
    return 0;
}

bool Record::any_typed() const
{
    return std::any_of(typed, typed + songs, [](uint16_t s) { return s != 0; });
}

void Record::spend(uint32_t ms, uint32_t most)
{
    spent_ms = ms > UINT32_MAX - spent_ms ? UINT32_MAX : spent_ms + ms;
    for (int i = 0; spent_ms >= most && i < songs; i++) {
        if (found[i].end == Found::NotYet) {
            found[i].end = Found::OutOfTime;
        }
    }
}

void ScanMark::set(uint32_t new_id, int new_song)
{
    id = new_id;
    song = static_cast<uint32_t>(new_song);
    check = check_of(*this);
}

bool ScanMark::restart(bool crash, uint32_t &old_id, int &old_song)
{
    if (!crash || magic != kMarkMagic || check != check_of(*this)) {
        *this = {kMarkMagic, 0, 0, 0, 0};
    }
    old_id = id;
    old_song = static_cast<int>(song);
    const bool hit = id != 0;
    crashes += hit;
    set(too_many() ? 0 : old_id, old_song);
    return hit;
}

std::string pack_found(const Record &r)
{
    std::string f = head("QSLF", kScanVersion, r);
    for (int i = 0; i < r.songs; i++) {
        put(f, r.found[i].end, 1);
        put(f, r.found[i].ms, 4);
        put(f, r.found[i].loop_ms, 4);
    }
    put(f, r.spent_ms, 4);
    return sealed(std::move(f));
}

std::string pack_typed(const Record &r)
{
    std::string f = head("QSLT", 0, r);
    for (int i = 0; i < r.songs; i++) {
        put(f, r.typed[i], 2);
    }
    return sealed(std::move(f));
}

bool unpack_found(const std::string &file, Record &r)
{
    std::fill(r.found, r.found + kMaxSongs, Found());
    bool good = intact(file, head("QSLF", kScanVersion, r), r.songs, kFoundSize, 4);
    r.spent_ms = good ? get(file, kHead + r.songs * kFoundSize, 4) : 0;
    for (int i = 0; good && i < r.songs; i++) {
        const size_t at = kHead + i * kFoundSize;
        Found f;
        f.end = static_cast<uint8_t>(file[at]);
        f.ms = get(file, at + 1, 4);
        f.loop_ms = get(file, at + 5, 4);
        good = sensible(f);
        r.found[i] = f;
    }
    if (!good) {
        std::fill(r.found, r.found + kMaxSongs, Found());
        r.spent_ms = 0;
    }
    return good;
}

bool unpack_typed(const std::string &file, Record &r)
{
    std::fill(r.typed, r.typed + kMaxSongs, 0);
    bool good = intact(file, head("QSLT", 0, r), r.songs, kTypedSize);
    for (int i = 0; good && i < r.songs; i++) {
        r.typed[i] = static_cast<uint16_t>(get(file, kHead + i * kTypedSize, 2));
        good = r.typed[i] <= kLongestTyped;
    }
    if (!good) {
        std::fill(r.typed, r.typed + kMaxSongs, 0);
    }
    return good;
}

bool SongEnd::reached(uint32_t ms, const Length &length, bool go_on, uint32_t after_ms)
{
    if (!go_on) {
        set_ = false;
        return false;
    }
    if (!length.there()) {
        set_ = false;
        return ms >= after_ms;
    }
    // Worked out anew whenever something changed. A tune that is past the end by then is not
    // cut off in the middle: the pass it is in may end first.
    if (!set_ || !(length == length_)) {
        set_ = true;
        length_ = length;
        end_ = length.ms;
        if (ms > end_) {
            const uint32_t loop = length.loop_ms;
            end_ = loop == 0 ? ms : end_ + (ms - end_ + loop - 1) / loop * loop;
        }
    }
    return ms >= std::max(end_, kShortest);
}
