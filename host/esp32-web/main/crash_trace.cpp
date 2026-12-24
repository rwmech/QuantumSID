/*
 * crash_trace.cpp
 * Description: stores where both cores were in a crash, in memory that a restart leaves alone
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4.0, an ESP32-S3 or an ESP32, and -Wl,--wrap=esp_panic_handler in CMakeLists.txt
 *
 * The linker puts store() in front of ESP-IDF's panic handler. By then ESP-IDF has switched the cache
 * on again if it was off, has stopped the other core, and has set a watchdog that restarts the board
 * after 1 s (components/esp_system/port/panic_handler.c). Whatever goes wrong here ends in that
 * restart. A second crash in here comes back to the same place: what there is gets its checksum, and
 * ESP-IDF goes on. After any later one ESP-IDF is on its own.
 *
 * In here: no memory is allocated, nothing is logged or locked, and nothing is read from flash or
 * PSRAM, so a stack in PSRAM gives the place of the crash only. All code is in internal memory. What
 * it calls has to be there as well, or in ROM: esp_timer_get_time() and two functions of FreeRTOS.
 * Every pointer is checked for internal memory before it is followed. Only addresses in code and the
 * name of a task are kept, because the page that shows them is open to everybody.
 *
 * A crash can come before app_main() too, in the start of ESP-IDF or in a constructor. There is no
 * version, no time and no task then. esp_timer_get_time() goes through a pointer that is null until
 * esp_timer is set up, so it is not called before start().
 *
 * If the panic handler does not run at all there is no record, and the reasons of the reset tell
 * what restarted the board, see the README of tools/crash.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "crash_trace.h"

#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "esp_private/panic_internal.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "xtensa_context.h"

#ifdef QSID_FAULT_TEST
extern "C" void fault_test_image();  // of fault_test.cpp
#endif

namespace {

RTC_NOINIT_ATTR CrashRecord g_record;
bool g_found = false;
bool g_started = false;  // so esp_timer has long been set up
char g_build[16] = {};  // here and not in flash
enum class Stage : uint8_t { Waiting, Storing, Done };
volatile Stage g_stage = Stage::Waiting;
#ifdef QSID_FAULT_TEST
volatile crash_trace::Fault g_test = crash_trace::Fault::None;
#endif

struct Memory {
    QSID_PANIC_INLINE bool code(uint32_t address) const { return esp_ptr_executable(reinterpret_cast<const void *>(address)); }
    QSID_PANIC_INLINE bool stack(uint32_t sp) const { return esp_stack_ptr_in_dram(sp); }
    QSID_PANIC_INLINE uint32_t word(uint32_t address) const { return *reinterpret_cast<const volatile uint32_t *>(address); }
};

// All of size bytes in internal memory
QSID_PANIC_INLINE bool readable(const void *p, size_t size)
{
    const uint32_t at = reinterpret_cast<uint32_t>(p);
    return at % 4 == 0 && esp_ptr_in_dram(p) && esp_ptr_in_dram(reinterpret_cast<const void *>(at + size - 1));
}

QSID_PANIC_INLINE void store(const panic_info_t *info)
{
    g_record.clear();
    const int core = info->core == 1 ? 1 : 0;
    const XtExcFrame *frames[CrashRecord::kCores] = {};
    for (int i = 0; i < CrashRecord::kCores; i++) {
        const void *frame = i == core ? info->frame : g_exc_frames[i];
        if (readable(frame, sizeof(XtExcFrame))) {
            frames[i] = static_cast<const XtExcFrame *>(frame);
        }
    }
    g_record.core = core;
    g_record.flags = (info->pseudo_excause ? CrashRecord::kPseudo : 0) | (g_panic_abort ? CrashRecord::kAbort : 0);
    g_record.cause = frames[core] ? frames[core]->exccause : 0;
    crash_text(g_record.elf, app_elf_sha256_str);
    crash_text(g_record.build, g_build);
    // For a stack in PSRAM: ESP-IDF has read the place from there already
    const uint32_t place = reinterpret_cast<uint32_t>(info->addr);
    g_record.cores[core].pc = Memory().code(place) ? place : 0;
    g_record.seal();  // enough to go by if the rest fails

    if (g_started) {
        g_record.uptime_us = esp_timer_get_time();
    }
    for (int i = 0; i < CrashRecord::kCores; i++) {
        // The first word of a task is its stack pointer, which is one more sign that it is a task
        const TaskHandle_t task = xTaskGetCurrentTaskHandleForCore(i);
        if (readable(task, 128) && readable(*reinterpret_cast<void *const *>(task), 4)) {
            crash_text(g_record.cores[i].task, pcTaskGetName(task));
        }
    }
#ifdef QSID_FAULT_TEST
    if (g_test == crash_trace::Fault::Inside) {
        *reinterpret_cast<volatile uint32_t *>(4) = 0;
    }
#endif
    for (int i = 0; i < CrashRecord::kCores; i++) {
        if (frames[i]) {
            crash_walk(g_record.cores[i], frames[i]->pc, frames[i]->a1, frames[i]->a0, Memory());
        }
    }
    g_record.seal();
}

}  // namespace

extern "C" void __attribute__((weak)) IRAM_ATTR qsid_before_panic() {}

extern "C" void __real_esp_panic_handler(panic_info_t *info);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(panic_info_t *info)
{
    qsid_before_panic();
    if (g_stage == Stage::Waiting) {
        g_stage = Stage::Storing;
        store(info);
        g_stage = Stage::Done;
#ifdef QSID_FAULT_TEST
        while (g_test == crash_trace::Fault::Stuck) {
        }
#endif
    } else if (g_stage == Stage::Storing) {
        g_stage = Stage::Done;
        g_record.flags |= CrashRecord::kCut;
        g_record.seal();
    }
    __real_esp_panic_handler(info);
}

namespace crash_trace {

void start(const char *build)
{
    crash_text(g_build, build);
    g_started = true;
    g_found = g_record.take();
#ifdef QSID_FAULT_TEST
    fault_test_image();
#endif
}

const CrashRecord *found() { return g_found ? &g_record : nullptr; }

#ifdef QSID_FAULT_TEST
void test(Fault f) { g_test = f; }
#endif

}  // namespace crash_trace
