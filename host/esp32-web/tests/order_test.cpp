/*
 * order_test.cpp
 * Description: PC tests for order.h: the playlist order, and what it costs
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "order.h"

#include "test.h"

namespace {

unsigned copies = 0;

struct Entry {
    uint32_t id = 0;
    Entry() = default;
    explicit Entry(uint32_t i) : id(i) {}
    Entry(const Entry &o) : id(o.id) { copies++; }
    Entry &operator=(const Entry &o)
    {
        id = o.id;
        copies++;
        return *this;
    }
};

std::vector<uint32_t> sorted(const std::vector<uint32_t> &ids, const std::vector<uint32_t> &wanted)
{
    std::vector<Entry> list;
    for (uint32_t id : ids) {
        list.emplace_back(id);
    }
    copies = 0;
    put_in_order(list.data(), places(ids, wanted));
    std::vector<uint32_t> out;
    for (const Entry &e : list) {
        out.push_back(e.id);
    }
    return out;
}

}  // namespace

TEST(stored_order_is_used)
{
    const std::vector<uint32_t> ids = {1, 2, 3, 4, 5};
    CHECK(sorted(ids, {3, 1, 5, 2, 4}) == (std::vector<uint32_t>{3, 1, 5, 2, 4}));
    CHECK(sorted(ids, {}) == ids);
    CHECK_EQ(copies, 0);
    CHECK(sorted({}, {1, 2}).empty());
}

TEST(order_with_gaps_and_repeats)
{
    const std::vector<uint32_t> ids = {1, 2, 3, 4, 5};
    // 9 was deleted, 4 is there twice, 1 and 3 were added later
    CHECK(sorted({3, 5, 1, 4, 2}, {5, 9, 4, 2, 4}) == (std::vector<uint32_t>{5, 4, 2, 1, 3}));
    CHECK(sorted(ids, {5, 9, 4, 2, 4}) == (std::vector<uint32_t>{5, 4, 2, 1, 3}));
}

TEST(order_of_2000_tunes_is_cheap)
{
    std::vector<uint32_t> ids, wanted;
    test::Random r(7);
    for (uint32_t i = 1; i <= 2000; i++) {
        ids.push_back(i);
        wanted.push_back(i);
    }
    for (size_t i = wanted.size() - 1; i > 0; i--) {
        std::swap(wanted[i], wanted[r.below(i + 1)]);
    }
    CHECK(sorted(ids, wanted) == wanted);
    CHECK(copies <= 4000);  // it was 3 million
    std::reverse(wanted.begin(), wanted.end());
    CHECK(sorted(ids, wanted) == wanted);
    CHECK(copies <= 4000);
}
