/*
 * rooms_test.cpp
 * Description: PC test that the rooms the main board takes in the external memory at the start
 *              still fit, with a margin, by sizeof against what a board was seen to have
 * Status: complete
 * Required: looping.h, setups.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include <stdio.h>

#include "looping.h"
#include "setups.h"
#include "test.h"

namespace {

// Read from the boot log of cb68b07 on the main board: 1242 KB of the external memory free after
// the room of the loops was taken, which was 5,636,120 bytes then by sizeof. The setups came later.
// What else the board puts there, the code copied out of the flash included, is taken to be the
// same now. A larger image takes a little more, so the margin is not all room for rooms
constexpr size_t kLoopsThen = 5636120;
constexpr size_t kFreeThen = size_t{1242} * 1024;
constexpr size_t kKeepFree = size_t{192} * 1024;

}  // namespace

TEST(the_rooms_fit_in_the_external_memory) {
    // Each taken once with in_psram() at the start: loop_task.cpp and stage.cpp. If one does not
    // fit, in_psram() falls back to the internal memory, does not find it either and the board
    // starts again and again
    const size_t rooms = sizeof(Looping::Room) + sizeof(setups::Setups::Room);
    // Signed, so that rooms too big for the memory read as less than nothing and not as a huge figure
    const long long left = static_cast<long long>(kLoopsThen + kFreeThen) - static_cast<long long>(rooms);
    printf("  rooms %zu bytes: loops %zu (song %zu, store %zu), setups %zu; free about %lld KB\n", rooms,
           sizeof(Looping::Room), sizeof(song_json::Room), sizeof(band::LoopStore), sizeof(setups::Setups::Room),
           left / 1024);
    CHECK(rooms + kKeepFree <= kLoopsThen + kFreeThen);
}
