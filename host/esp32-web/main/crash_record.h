/*
 * crash_record.h
 * Description: what a crash leaves behind for the next start, how it is filled and when it counts.
 *              Without the hardware, so that the PC can test it. crash_trace.cpp does the rest
 * Status: complete, tested on a PC by tests/crash_test.cpp, not yet run on the boards
 * Required: none. No ESP-IDF
 *
 * All that runs in the panic handler is always_inline: it has to end up in the one function that is
 * in internal memory, see crash_trace.cpp. So no strings, no tables and no calls in there.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define QSID_PANIC_INLINE inline __attribute__((always_inline))

struct CrashRecord {
    // The last byte is the number of the layout. Raise it with every change of a field, and tell
    // tools/crash/crash.py, or a firmware reads what another one has left wrongly
    static constexpr uint32_t kMagic = 0x51544301;
    static constexpr uint32_t kTaken = 0x51544300;  // read at this start, so gone with the next
    static constexpr int kCores = 2;
    static constexpr int kCalls = 8;
    enum Flag : uint8_t {
        kPseudo = 1,  // cause is one of ESP-IDF's own, such as 5 for the interrupt watchdog, not the CPU's
        kAbort = 2,   // the firmware gave up itself: abort(), assert(), a stack that ran over
        kCut = 4,     // there was a second crash while this was written
    };
    struct Core {
        uint32_t pc;             // where it was, 0 if that is not in code
        uint32_t calls[kCalls];  // from where that was called, and so on. 0 is the end
        char task[16];
    };

    uint32_t magic;
    uint32_t cause;
    uint64_t uptime_us;  // 0 before app_main()
    uint8_t core;  // the one that crashed
    uint8_t flags;
    uint8_t spare[2];
    char elf[12];    // first characters of the SHA-256 of the ELF file
    char build[16];  // the commit, empty before app_main()
    Core cores[kCores];
    uint32_t check;
    uint32_t end;  // always 0, fills the last 8 bytes

    QSID_PANIC_INLINE void clear()
    {
        for (size_t i = 0; i < kWords; i++) {
            words()[i] = 0;
        }
    }

    // Counts from here on
    QSID_PANIC_INLINE void seal()
    {
        magic = kMagic;
        check = sum();
    }

    // Whether there is one. Only once: whoever starts after this one finds nothing. Memory that
    // was without power holds noise, and an older firmware may have left something else here
    bool take()
    {
        const bool good = magic == kMagic && check == sum() && core < kCores && cores[0].task[15] == 0 &&
                          cores[1].task[15] == 0 && elf[11] == 0 && build[15] == 0;
        magic = good ? kTaken : 0;
        return good;
    }

private:
    typedef uint32_t __attribute__((may_alias)) Word;
    static constexpr size_t kWords = 40;  // held by the assert below
    QSID_PANIC_INLINE volatile Word *words() { return reinterpret_cast<volatile Word *>(this); }

    // FNV-1a by words. A change of any one word changes it for sure. The shift is there because
    // without it the highest bits of two words could fall and make up for each other
    QSID_PANIC_INLINE uint32_t sum()
    {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < offsetof(CrashRecord, check) / 4; i++) {
            h = (h ^ words()[i]) * 16777619u;
            h ^= h >> 15;
        }
        return h;
    }
    friend struct CrashRecordSize;
};
struct CrashRecordSize {
    static_assert(sizeof(CrashRecord) == CrashRecord::kWords * 4, "set kWords, and raise the number in kMagic");
};

// Up to the first character that is not plain text, so whatever a broken pointer leads to ends early
template <size_t N>
QSID_PANIC_INLINE void crash_text(char (&to)[N], const char *from)
{
    size_t n = 0;
    for (; n < N - 1 && from[n] >= ' ' && from[n] <= '~'; n++) {
        to[n] = from[n];
    }
    to[n] = 0;
}

// The way back from pc, with the stack pointer and the return address (a0) of that moment. On the
// Xtensa a function finds both of its caller below its own stack pointer, as in ESP-IDF's
// esp_backtrace_get_next_frame(). Memory says what may be read:
//   bool code(uint32_t address)  there can be code
//   bool stack(uint32_t sp)      a stack in internal memory, with the 16 bytes below it
//   uint32_t word(uint32_t address)
template <class Memory>
QSID_PANIC_INLINE void crash_walk(CrashRecord::Core &to, uint32_t pc, uint32_t sp, uint32_t back, const Memory &memory)
{
    to.pc = memory.code(pc) ? pc : 0;
    for (int i = 0; i < CrashRecord::kCalls; i++) {
        // The two highest bits say how far the registers moved, and are never both 0 for a call. The
        // address is that of the next instruction, and 3 less is within the call itself
        const uint32_t from = ((back & 0x3fffffff) | 0x40000000) - 3;
        if (back >> 30 == 0 || !memory.code(from)) {
            return;
        }
        to.calls[i] = from;
        if (!memory.stack(sp)) {
            return;
        }
        back = memory.word(sp - 16);
        sp = memory.word(sp - 12);
    }
}
