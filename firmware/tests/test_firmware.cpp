// test_firmware.cpp
// PC tests for the parts of the firmware that need no board: the fault path, the
// overload guard and the names on the console.
// Status: complete
// Required libraries: firmware/src, common/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdio>
#include <cstring>
#include <functional>

#include "audio_out.h"
#include "board.h"
#include "fault.h"
#include "overload_guard.h"
#include "sound_names.h"
#include "status_led.h"

// ---- The board, as far as fault.cpp sees it ----

WatchdogRegisters fake_watchdog;

namespace {

int failures;
uint core;
int reds, kills, reboots;
std::function<void()> meanwhile;  // what the other core does while this one waits

struct Stopped {};  // thrown where the real code would never return

void expect(bool good, const char* what) {
    if (good) return;
    printf("FAILED: %s\n", what);
    ++failures;
}

void on_core(uint number, const std::function<void()>& work) {
    const uint before = core;
    core = number;
    try {
        work();
    } catch (const Stopped&) {
    }
    core = before;
}

}  // namespace

uint32_t save_and_disable_interrupts() { return 0; }
uint get_core_num() { return core; }
bool watchdog_caused_reboot() { return false; }
bool watchdog_enable_caused_reboot() { return false; }
void watchdog_reboot(uint32_t, uint32_t, uint32_t) { ++reboots; }
void tight_loop_contents() { throw Stopped{}; }
void busy_wait_ms(uint32_t) {
    if (!meanwhile) return;
    const std::function<void()> other = meanwhile;
    meanwhile = nullptr;
    other();
}
namespace audio_out { void kill() { ++kills; } }
namespace status_led { void show_fault() { ++reds; } }

namespace {

// ---- Fault path ----

// One of these per run of the program: the note is taken once, until a reset.
void crash_then_hang(uint first, uint second) {
    expect(!fault::stopping(), "nothing has stopped at first");
    meanwhile = [second] {
        expect(fault::stopping(), "the other core can see that this one has stopped");
        // What core 0 did before the fix: it took the silence for a hang.
        on_core(second, [] { fault::stop(fault::Cause::audio_hang, 0); });
    };
    on_core(first, [] { fault::stop(fault::Cause::crash, 0x20001234); });
    expect(meanwhile == nullptr, "the second core had its turn");
    expect(kills == 1, "the output is silenced once");
    expect(reboots == 1, "only the first core restarts the module");
    expect(reds > 1, "red is sent again, in case core 0 was sending a colour");

    fault::init();  // the next start
    const fault::Report& report = fault::last_reset();
    expect(report.cause == fault::Cause::crash, "the note still says crash");
    expect(report.core == first, "the note names the core that crashed");
    expect(report.address == 0x20001234, "the note has the address");
    expect(report.count == 1, "one bad start is counted");
}

// ---- Overload guard ----

constexpr uint32_t kBlock = 1451;

// Runs blocks that take `work` each, for `seconds` of work. Returns the time until
// the guard fires, in milliseconds, or 0.
uint32_t fires_after(OverloadGuard& guard, uint32_t work, double seconds) {
    double time = 0;
    while (time < seconds * 1e6) {
        time += work;
        if (guard.add(work)) return static_cast<uint32_t>(time / 1000);
    }
    return 0;
}

void overload() {
    OverloadGuard steady(kBlock, 4 * kBlock);
    expect(fires_after(steady, kBlock, 20) == 0, "exactly on time is not an overload");
    for (const uint32_t work : {kBlock + 15, 2 * kBlock, 5 * kBlock}) {
        OverloadGuard guard(kBlock, 4 * kBlock);
        const uint32_t ms = fires_after(guard, work, 20);
        expect(ms >= 1000 && ms < 1020, "slower than real time fires after a second");
        expect(fires_after(guard, work, 0.9) == 0, "and starts again from zero");
    }
    OverloadGuard spikes(kBlock, 4 * kBlock);
    bool fired = false;
    for (int i = 0; i < 20000; ++i) fired = fired || spikes.add(i % 20 == 0 ? 5 * kBlock : kBlock / 2);
    expect(!fired, "single slow blocks with time to catch up are not an overload");
    OverloadGuard pause(kBlock, 4 * kBlock);
    expect(fires_after(pause, 2 * kBlock, 0.9) == 0, "0.9 s is not enough");
    expect(fires_after(pause, kBlock / 10, 0.1) == 0, "a quick stretch");
    expect(fires_after(pause, 2 * kBlock, 0.9) == 0, "ends the count");
    OverloadGuard extreme(kBlock, 4 * kBlock);
    expect(extreme.add(0xffffffff), "one endless block fires and does not overflow");
}

// ---- Names ----

void names() {
    const struct { const char* text; int key; } kKeys[] = {
        {"c4", 60}, {"C4", 60}, {"a4", 69}, {"f#3", 54}, {"bb2", 46}, {"b2", 47}, {"c-1", 0}, {"g9", 127},
        {"60", 60}, {"0", 0}, {"127", 127}, {"", -1}, {"128", -1}, {"-1", -1}, {"g#9", -1}, {"cb-1", -1},
        {"h4", -1}, {"c", -1}, {"c10", -1}, {"c4x", -1}, {"c#", -1}, {"c--1", -1}, {"99999999999", -1}};
    for (const auto& test : kKeys) {
        uint8_t key = 200;
        const bool good = sound_names::parse_key(test.text, key);
        expect(good == (test.key >= 0) && (!good || key == test.key), test.text);
    }
    const struct { const char* text; int preset; } kPresets[] = {
        {"piano", 0}, {"Brass", 8}, {"brass s", 9}, {"BRASS SECTION", 9}, {"arp", 30}, {"24", 24},
        {"", -1}, {"200", -1}, {"-1", -1}, {"nothing", -1}, {"piano and more than any name can hold", -1}};
    for (const auto& test : kPresets) {
        uint8_t index = 200;
        const bool good = sound_names::find_preset(test.text, index);
        expect(good == (test.preset >= 0) && (!good || index == test.preset), test.text);
    }
}

}  // namespace

int main(int count, char** arguments) {
    const char* const which = count > 1 ? arguments[1] : "";
    if (strcmp(which, "core1_crash") == 0) {
        crash_then_hang(1, 0);
    } else if (strcmp(which, "core0_crash") == 0) {
        crash_then_hang(0, 1);
    } else if (strcmp(which, "overload") == 0) {
        overload();
    } else if (strcmp(which, "names") == 0) {
        names();
    } else {
        printf("no test of that name\n");
        return 2;
    }
    return failures == 0 ? 0 : 1;
}
