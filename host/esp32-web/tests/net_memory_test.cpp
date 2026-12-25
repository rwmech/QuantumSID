/*
 * net_memory_test.cpp
 * Description: PC tests for net_memory.cpp: which memory a block of lwIP comes from
 * Status: complete
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdlib.h>

#include "esp_heap_caps.h"
#include "test.h"

extern "C" void *__wrap_mem_malloc(size_t size);

namespace {
int g_internal = 0;  // blocks that lwIP's own function was asked for
}

extern "C" void *__real_mem_malloc(size_t size)
{
    g_internal++;
    return malloc(size);
}

// True if a block of this size comes from the external memory
static bool outside(size_t size)
{
    const int internal = g_internal, external = fake_blocks;
    void *const p = __wrap_mem_malloc(size);
    CHECK(p != nullptr);
    const bool out = fake_blocks == external + 1;
    CHECK_EQ(g_internal - internal, out ? 0 : 1);
    free(p);
    fake_blocks = external;
    return out;
}

TEST(what_a_connection_sends_waits_in_the_external_memory)
{
    CHECK(outside(1440 + 54 + 16));  // a full segment with its headers
    CHECK(outside(1216 + 54 + 16));  // the last one of a piece of 4096
    CHECK(outside(256));
    CHECK(!outside(255));
    CHECK(!outside(200));  // a connection
    CHECK(!outside(20));   // a segment's own record
}

TEST(without_external_memory_the_network_goes_on)
{
    fake_no_memory = true;
    const int before = g_internal;
    void *const p = __wrap_mem_malloc(1500);
    fake_no_memory = false;
    CHECK(p != nullptr);
    CHECK_EQ(g_internal - before, 1);
    free(p);
}
