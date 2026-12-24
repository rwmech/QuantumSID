/*
 * crash_test.cpp
 * Description: PC tests for what a crash leaves (crash_record.h) and for the time limit of the
 *              temperature sensor (chip_sensor.h)
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <map>
#include <vector>

#include "chip_sensor.h"
#include "crash_record.h"
#include "test.h"

namespace {

// A record as the panic handler leaves it
CrashRecord crashed()
{
    CrashRecord r;
    memset(&r, 0xa5, sizeof r);
    r.clear();
    r.cause = 5;
    r.uptime_us = 43860000000ull;
    r.core = 1;
    r.flags = CrashRecord::kPseudo;
    crash_text(r.elf, "1a2b3c4d5");
    crash_text(r.build, "0d994dc");
    crash_text(r.cores[1].task, "esp_timer");
    r.cores[1].pc = 0x42050fd8;
    r.seal();
    return r;
}

// Stacks in internal memory from 0x3fc90000 to 0x3fc91000, code from 0x42000000 to 0x42100000.
// Reading anywhere else is what would crash the panic handler
struct FakeMemory {
    std::map<uint32_t, uint32_t> words;
    mutable int wild = 0;
    bool code(uint32_t a) const { return a >= 0x42000000 && a < 0x42100000; }
    bool stack(uint32_t sp) const { return sp >= 0x3fc90010 && sp <= 0x3fc91000 - 16 && sp % 16 == 0; }
    uint32_t word(uint32_t a) const
    {
        wild += a < 0x3fc90000 || a >= 0x3fc91000 || a % 4 != 0;
        const auto at = words.find(a);
        return at == words.end() ? 0 : at->second;
    }
    // What a function with this stack pointer finds below it: its caller's return address and stack
    void frame(uint32_t sp, uint32_t back, uint32_t caller) { words[sp - 16] = back, words[sp - 12] = caller; }
};

int calls(const CrashRecord::Core &c)
{
    int n = 0;
    while (n < CrashRecord::kCalls && c.calls[n]) n++;
    return n;
}

// The sensor, warm at first, that can stop to answer
struct FakeChip {
    int degrees = 45;
    int off = 0;  // by so much it is wrong until the range fits, as the real one is at the end of a range
    bool answers = true;
    int asked = 0, range = 2, uses = 0;
    int fail_at = -1;  // only this one
    bool measure(int with, int &to)
    {
        CHECK_EQ(with, range);  // the range of the sum is the one the sensor has
        if (asked++ == fail_at || !answers) return false;
        to = degrees + (uses ? 0 : off);
        return true;
    }
    void use(int r) { range = r, uses++; }
    int low(int r) { return (const int[]){50, 20, -10, -30, -40}[r]; }
    int high(int r) { return (const int[]){125, 100, 80, 50, 20}[r]; }
};

}  // namespace

TEST(a_crash_is_told_once)
{
    CrashRecord r = crashed();
    CHECK(r.take());
    CHECK_EQ(r.core, 1);
    CHECK_EQ(r.cores[1].pc, 0x42050fd8u);
    CHECK(strcmp(r.cores[1].task, "esp_timer") == 0);
    CHECK(strcmp(r.build, "0d994dc") == 0);
    CHECK(!r.take());  // the start after the next finds it still in the memory
}

TEST(a_crash_record_with_any_word_wrong_does_not_count)
{
    for (size_t at = 0; at < offsetof(CrashRecord, end); at++) {
        for (int bit = 0; bit < 8; bit++) {
            CrashRecord r = crashed();
            reinterpret_cast<uint8_t *>(&r)[at] ^= 1 << bit;
            CHECK(!r.take());
        }
    }
}

TEST(a_crash_record_that_was_not_finished_does_not_count)
{
    // Another crash was in there, and the new one got as far as this many words
    const CrashRecord before = crashed();
    CrashRecord after = crashed();
    after.uptime_us = 7000000;
    after.cores[0].pc = 0x42012345;
    after.cores[1].calls[7] = 0x42012345;
    after.seal();
    for (size_t words = 3; words < offsetof(CrashRecord, check) / 4; words++) {
        CrashRecord r = before;
        memcpy(&r, &after, words * 4);
        CHECK(!r.take());
    }
    CrashRecord r = crashed();
    r.clear();  // comes first, so that nothing of the one before can count
    CHECK_EQ(r.magic, 0u);
    CHECK_EQ(r.check, 0u);
    CHECK(!r.take());
}

TEST(a_crash_record_of_another_layout_does_not_count)
{
    CrashRecord r = crashed();
    r.magic = CrashRecord::kMagic - 1;  // with a checksum that fits, as its own firmware left it
    uint32_t h = 2166136261u;
    uint32_t words[sizeof r / 4];
    memcpy(words, &r, sizeof r);
    for (size_t i = 0; i < offsetof(CrashRecord, check) / 4; i++) h = (h ^ words[i]) * 16777619u, h ^= h >> 15;
    r.check = h;
    CHECK(!r.take());
}

TEST(noise_after_a_power_up_is_no_crash)
{
    uint32_t seed = 1;
    const auto random = [&seed] {
        seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
        return seed;
    };
    for (int n = 0; n < 200000; n++) {
        uint32_t words[sizeof(CrashRecord) / 4];
        for (uint32_t &w : words) w = random();
        // Every other one was without power for a moment only: a real one in which a few bits fell
        if (n % 2) {
            const CrashRecord real = crashed();
            memcpy(words, &real, sizeof words);
            words[random() % (offsetof(CrashRecord, check) / 4)] ^= 1u << random() % 32;
            for (int more = random() % 8; more > 0; more--) words[random() % (sizeof words / 4)] ^= 1u << random() % 32;
            if (memcmp(words, &real, offsetof(CrashRecord, end)) == 0) continue;  // one fell and came back
        }
        CrashRecord r;
        memcpy(&r, words, sizeof r);
        CHECK(!r.take());
    }
    for (int fill : {0, 0xff}) {
        CrashRecord r;
        memset(&r, fill, sizeof r);
        CHECK(!r.take());
    }
}

TEST(a_crash_record_that_would_be_read_past_its_end_does_not_count)
{
    CrashRecord r = crashed();
    r.core = 2;
    r.seal();
    CHECK(!r.take());
    r = crashed();
    memset(r.cores[0].task, 'x', sizeof r.cores[0].task);
    r.seal();
    CHECK(!r.take());
    r = crashed();
    memset(r.cores[1].task, 'x', sizeof r.cores[1].task);
    r.seal();
    CHECK(!r.take());
    r = crashed();
    memset(r.elf, 'x', sizeof r.elf);
    r.seal();
    CHECK(!r.take());
    r = crashed();
    memset(r.build, 'x', sizeof r.build);
    r.seal();
    CHECK(!r.take());
}

TEST(a_name_in_a_crash_is_plain_text_and_ends)
{
    char to[8];
    crash_text(to, "a task with a long name");
    CHECK(strcmp(to, "a task ") == 0);
    crash_text(to, "ab\x01""cd");
    CHECK(strcmp(to, "ab") == 0);
    crash_text(to, "ab\x7f""cd");
    CHECK(strcmp(to, "ab") == 0);
    crash_text(to, "\xff\xff");
    CHECK(strcmp(to, "") == 0);
}

TEST(the_way_back_from_a_crash)
{
    FakeMemory m;
    // Called with call8, so the return addresses have 10 on top
    m.frame(0x3fc90100, 0x82000200, 0x3fc90140);
    m.frame(0x3fc90140, 0x82000300, 0x3fc90180);
    m.frame(0x3fc90180, 0, 0);
    CrashRecord::Core c = {};
    crash_walk(c, 0x42050fd8, 0x3fc90100, 0x82000100, m);
    CHECK_EQ(c.pc, 0x42050fd8u);
    CHECK_EQ(calls(c), 3);
    CHECK_EQ(c.calls[0], 0x420000fdu);
    CHECK_EQ(c.calls[1], 0x420001fdu);
    CHECK_EQ(c.calls[2], 0x420002fdu);
    CHECK_EQ(m.wild, 0);
}

TEST(the_way_back_stops_at_a_broken_stack)
{
    // Whatever the stack pointer is, nothing outside the stacks is read
    for (uint32_t sp : {0u, 4u, 0x3fc90000u, 0x3fc90104u, 0x3fc91000u, 0x3c000000u, 0xfffffff0u}) {
        FakeMemory m;
        CrashRecord::Core c = {};
        crash_walk(c, 0x42000010, sp, 0x82000100, m);
        CHECK_EQ(calls(c), 1);  // what was in a register
        CHECK_EQ(m.wild, 0);
        m.frame(0x3fc90100, 0x82000200, sp);  // and one that is broken further up
        c = {};
        crash_walk(c, 0x42000010, 0x3fc90100, 0x82000100, m);
        CHECK_EQ(calls(c), 2);
        CHECK_EQ(m.wild, 0);
    }
    // A stack that leads back to itself ends as well
    FakeMemory m;
    m.frame(0x3fc90100, 0x82000200, 0x3fc90100);
    CrashRecord::Core c = {};
    crash_walk(c, 0x42000010, 0x3fc90100, 0x82000100, m);
    CHECK_EQ(calls(c), static_cast<int>(CrashRecord::kCalls));
}

TEST(only_addresses_in_code_are_kept)
{
    // Four letters of a text, a pointer to data, and a small number
    for (uint32_t other : {0x64726f77u, 0x3fc90100u, 0x00000007u}) {
        FakeMemory m;
        m.frame(0x3fc90100, other, 0x3fc90140);
        CrashRecord::Core c = {};
        crash_walk(c, other, 0x3fc90100, 0x82000100, m);
        CHECK_EQ(c.pc, 0u);
        CHECK_EQ(calls(c), 1);
    }
    FakeMemory m;
    CrashRecord::Core c = {};
    crash_walk(c, 0x42000010, 0x3fc90100, 0x02000100, m);  // looks like code, but nothing calls like that
    CHECK_EQ(calls(c), 0);
}

TEST(the_wait_for_the_sensor_has_an_end)
{
    // The clock of the CPU, just before it comes round. A wait without an end stops here as failed
    uint32_t now = 0xffffff00u;
    int looks = 0;
    const auto clock = [&] { return now += 10; };
    const auto never = [&] {
        if (++looks > 100000) {
            throw 1;
        }
        return false;
    };
    uint32_t took = 0;
    bool ended = true, answered = true;
    try {
        answered = wait_for(never, clock, 240000, took);
    } catch (int) {
        ended = false;
    }
    CHECK(ended);
    CHECK(!answered);
    CHECK(took >= 240000 && took < 240020);

    looks = 0;
    CHECK(wait_for([&] { return ++looks == 5; }, clock, 240000, took));
    CHECK_EQ(took, 50u);
}

TEST(a_sensor_that_does_not_answer_is_left_alone_for_a_while)
{
    FakeChip chip;
    SensorReader<FakeChip> r;
    bool changed = false;
    CHECK_EQ(r.read(chip, &changed), 45);
    CHECK(changed);  // the first time picks the range, as in ESP-IDF
    CHECK_EQ(chip.asked, 2);
    chip.degrees = 46;
    CHECK_EQ(r.read(chip, &changed), 46);
    CHECK(!changed);
    CHECK_EQ(r.missed(), 0u);
    CHECK(!r.stale());

    chip.answers = false;
    chip.asked = 0;
    for (int n = 0; n < 610; n++) {  // ten minutes of the Wi-Fi asking
        CHECK_EQ(r.read(chip, nullptr), 46);
        CHECK(r.stale());
    }
    CHECK_EQ(chip.asked, 10);  // so 10 waits of 1 ms and not 610
    CHECK_EQ(r.missed(), 10u);

    chip.answers = true;
    chip.degrees = 50;
    int until = 0;
    while (r.read(chip, nullptr) != 50 && until < 1000) until++;
    CHECK(until <= SensorReader<FakeChip>::kRest);
    CHECK(!r.stale());
}

TEST(a_sensor_that_never_answered_gives_something_plain)
{
    FakeChip chip;
    chip.answers = false;
    SensorReader<FakeChip> r;
    CHECK_EQ(r.read(chip, nullptr), static_cast<int>(SensorReader<FakeChip>::kNeverRead));
    CHECK_EQ(chip.uses, 0);
}

TEST(the_sensor_changes_its_range_as_in_esp_idf)
{
    const struct { int degrees, range; } kWhat[] = {{99, 1}, {100, 0}, {79, 2}, {80, 1}, {-9, 2}, {-10, 3}, {-29, 3}, {-30, 4}};
    for (const auto &w : kWhat) {
        FakeChip chip;
        chip.degrees = w.degrees;
        SensorReader<FakeChip> r;
        CHECK_EQ(r.read(chip, nullptr), w.degrees);
        CHECK_EQ(chip.range, w.range);
    }
    {
        FakeChip chip;  // what is measured in the new range counts
        chip.off = 3;
        SensorReader<FakeChip> r;
        CHECK_EQ(r.read(chip, nullptr), 45);
        CHECK_EQ(chip.asked, 2);
    }
    FakeChip chip;
    SensorReader<FakeChip> r;
    r.read(chip, nullptr);
    chip.degrees = 81;
    chip.fail_at = 3;  // the one after the change: what was measured before it counts, and the new range stays
    bool changed = false;
    CHECK_EQ(r.read(chip, &changed), 81);
    CHECK(changed);
    CHECK_EQ(chip.range, 1);
    CHECK_EQ(r.missed(), 1u);
    chip.range = 3;
    r.range_is(3);  // by the driver
    r.range_is(9);  // which is none
    for (int n = 0; n <= SensorReader<FakeChip>::kRest; n++) r.read(chip, nullptr);
    CHECK_EQ(chip.asked, 5);
}
