/*
 * order.h
 * Description: puts a list into a stored order, moving each entry once
 * Status: complete, tested on a PC by tests/order_test.cpp
 * Required: none. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <utility>
#include <vector>

// For each place in the sorted list: which entry of the old list goes there. `ids` are the
// entries as they are now, `wanted` the stored order. An id that is stored twice counts the
// first time. Those that are not stored follow behind, the lowest id first.
inline std::vector<uint16_t> places(const std::vector<uint32_t> &ids, const std::vector<uint32_t> &wanted)
{
    using Pair = std::pair<uint32_t, uint32_t>;  // id, place
    std::vector<Pair> rank;
    rank.reserve(wanted.size());
    for (size_t i = 0; i < wanted.size(); i++) {
        rank.push_back({wanted[i], static_cast<uint32_t>(i)});
    }
    std::sort(rank.begin(), rank.end());
    std::vector<std::pair<uint64_t, uint16_t>> sorted;  // place, entry
    sorted.reserve(ids.size());
    for (size_t i = 0; i < ids.size(); i++) {
        const auto at = std::lower_bound(rank.begin(), rank.end(), Pair{ids[i], 0});
        const bool stored = at != rank.end() && at->first == ids[i];
        sorted.push_back({stored ? at->second : uint64_t(1) << 32 | ids[i], static_cast<uint16_t>(i)});
    }
    std::sort(sorted.begin(), sorted.end());
    std::vector<uint16_t> out;
    out.reserve(sorted.size());
    for (const auto &s : sorted) {
        out.push_back(s.second);
    }
    return out;
}

// Moves the entries of list there. Every entry is copied once, plus one for each ring of
// entries that change places.
template <typename T>
void put_in_order(T *list, std::vector<uint16_t> from)
{
    const size_t n = from.size();
    for (size_t start = 0; start < n; start++) {
        if (from[start] == start) {
            continue;
        }
        const T kept = list[start];
        size_t at = start;
        while (from[at] != start) {
            const size_t next = from[at];
            list[at] = list[next];
            from[at] = static_cast<uint16_t>(at);
            at = next;
        }
        list[at] = kept;
        from[at] = static_cast<uint16_t>(at);
    }
}
