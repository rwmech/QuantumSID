/*
 * net_memory.cpp
 * Description: puts what the network has to send into the external memory, main board only
 * Status: complete, tested on a PC by tests/net_memory_test.cpp, not yet run on hardware
 * Required: ESP-IDF 5.4.0 with PSRAM, and -Wl,--wrap=mem_malloc in CMakeLists.txt. tools/check_wraps.py
 *           looks whether that worked
 *
 * lwIP copies what a socket sends and keeps the copy until the other side has it, up to 5,760 bytes
 * for each connection. A browser has six for the files of the page, so that took about 36 KB of the
 * internal memory, which the radio, USB and new tasks cannot do without. Only the processor reads
 * these copies: the Wi-Fi driver makes one of its own for each frame, in memory it can send from
 * (_malloc_internal, seen in esf_buf_alloc_dynamic() of ESP-IDF 5.4.0).
 *
 * ESP-IDF has CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP for this, but that one also gives the driver
 * send buffers that take internal memory for good.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>

#include "esp_heap_caps.h"
#include "lwip/opt.h"

// With these statistics lwIP puts the size in front of each block and mem_free() steps back over it.
// Blocks from here have none, so it would give back an address that nobody got
static_assert(MEM_LIBC_MALLOC && !(LWIP_STATS && MEM_STATS), "mem_free() has to be plain free()");

extern "C" void *__real_mem_malloc(size_t size);

// Every block of lwIP comes from here, and mem_free() takes both kinds back. Small ones, such as the
// connections themselves, stay where they were
extern "C" void *__wrap_mem_malloc(size_t size)
{
    constexpr size_t kData = 256;
    void *const p = size >= kData ? heap_caps_malloc(size, MALLOC_CAP_SPIRAM) : nullptr;
    return p ? p : __real_mem_malloc(size);
}
