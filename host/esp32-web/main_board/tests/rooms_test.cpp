/*
 * rooms_test.cpp
 * Description: PC test that the rooms the main board takes in the external memory at the start
 *              still fit, with a margin, counted as the board counts them
 * Status: complete
 * Required: looping.h, setups.h, outgoing.h, rooms.h, tests/test.h from the top of the repo
 *
 * What is free outside on the board is its last figure, plus what the rooms took then, less what
 * they take now, less the pages that a larger image takes. Three things count:
 * - The rooms by sizeof. in_psram() gives back what the heap rounded up (main/util.h), so the
 *   loops, the setups and the rows of the band take their size. Before that they took it rounded as
 *   TLSF rounds, see heap_block(), and what make() of stage.cpp takes outside still does.
 *   The sizes are those of the PC, whose pointers are longer: 6,205,784 bytes for the loops are
 *   6,202,336 on the board. So a little more is free there than this says.
 * - The code and the constants: with CONFIG_SPIRAM_XIP_FROM_PSRAM ESP-IDF copies them into the
 *   external memory, in whole pages of 64 KB each, .text and .rodata apart. tools/psram_pages.py
 *   counts them in every image of the main board and stops the build when they are more than
 *   kImagePages, so that a larger image comes here first.
 * - Everything else the board puts there is taken to be as it was.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include <stdio.h>

#include "looping.h"
#include "outgoing.h"
#include "rooms.h"
#include "setups.h"
#include "test.h"

namespace {

// Read from the boot log of 1b0f39d on the main board, 2026-12-22: 332 KB of the external memory
// free after the loops took their room ("loops: ... KB left outside"). The rooms were these by
// sizeof then, each taken rounded up, and the image took 19 pages (14 of code, 5 of constants).
// The log of 5848235 read 460 KB, with a loops room of 6,131,560 bytes: rounded up that took
// 128 KB less, which is all of the difference
constexpr size_t kFreeThen = size_t{332} * 1024;
constexpr size_t kLoopsThen = 6205784;
constexpr size_t kSetupsThen = 132132;
constexpr size_t kMadeThen[] = {294912, 48848, 13128, 8196, 3276, 480};  // the rows, then as in kMade
constexpr int kImagePagesThen = 19;
// The pages of the image now, one more for the constants since the pages for screen readers
// (2026-12-23). tools/psram_pages.py reads this line
constexpr int kImagePages = 20;
constexpr size_t kPage = size_t{64} * 1024;
constexpr size_t kKeepFree = size_t{192} * 1024;

// What TLSF in ESP-IDF 5.4 takes for a block of this size in a heap larger than 256 KB:
// mapping_search() rounds it up to 1/32 of its power of two, and the block keeps that size
size_t heap_block(size_t size)
{
    size = (size + 3) & ~size_t{3};
    if (size < 128) {
        return size;
    }
    int top = 0;
    while ((size >> (top + 1)) != 0) {
        top++;
    }
    const size_t round = size_t{1} << (top - 5);
    return (size + round - 1) & ~(round - 1);
}

size_t trimmed(size_t size) { return (size + 3) & ~size_t{3}; }  // in_psram() now

// What stage.cpp takes with make(false), in the external memory as well
constexpr size_t kMade[] = {sizeof(stage::Copies), sizeof(Outgoing), sizeof(Conductor::View), sizeof(stage::Stored),
                            sizeof(setups::Setups)};

template <size_t kCount>
size_t heap_blocks(const size_t (&sizes)[kCount])
{
    size_t sum = 0;
    for (size_t size : sizes) {
        sum += heap_block(size);
    }
    return sum;
}

}  // namespace

TEST(the_heap_rounds_as_on_the_board) {
    CHECK_EQ(heap_block(6205784), 6291456);  // the loops at 1b0f39d
    CHECK_EQ(heap_block(6131560), 6160384);  // and at 5848235
    CHECK_EQ(heap_block(294912), 294912);    // Conductor::Rows, a whole step already
    CHECK_EQ(heap_block(100), 100);
    // The two figures of the board, 460 KB and 332 KB, are 128 KB apart, and so are these
    CHECK_EQ((heap_block(6205784) - heap_block(6131560)) / 1024, 128);
}

TEST(the_rooms_fit_in_the_external_memory) {
    // Each taken once, in loop_task.cpp and stage.cpp. If one of the two large ones does not fit,
    // in_psram() falls back to the internal memory, does not find it either and the board starts
    // again and again. make() stops the board at once
    const size_t loops = sizeof(Looping::Room), setups = sizeof(setups::Setups::Room), rows = sizeof(Conductor::Rows);
    const size_t then = heap_block(kLoopsThen) + heap_block(kSetupsThen) + heap_blocks(kMadeThen);
    const size_t now = trimmed(loops) + trimmed(setups) + trimmed(rows) + heap_blocks(kMade);
    // Signed, so that rooms too big for the memory read as less than nothing and not as a huge figure
    const long long left = static_cast<long long>(kFreeThen) + static_cast<long long>(then) - static_cast<long long>(now) -
                           static_cast<long long>(kImagePages - kImagePagesThen) * static_cast<long long>(kPage);
    printf("  rooms %zu bytes: loops %zu (song %zu, store %zu), setups %zu, rows %zu, copies %zu, outgoing %zu, view %zu, "
           "stored %zu, setups' keeper %zu; image %d pages; free about %lld KB\n",
           now, loops, sizeof(song_json::Room), sizeof(band::LoopStore), setups, rows, kMade[0], kMade[1], kMade[2],
           kMade[3], kMade[4], kImagePages, left / 1024);
    // With 19 pages the image could take 3 more, and a fourth is too many. This is the first of them
    CHECK(left >= static_cast<long long>(kKeepFree));
}
