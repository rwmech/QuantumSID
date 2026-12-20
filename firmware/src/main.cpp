// main.cpp
// QuantumSID firmware start-up and core 0's loop: USB console, UART link, LED
// and watchdog. Core 1 does the audio, see audio_core.cpp.
// Status: complete, first run on hardware 2026-12-19
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_core.h"
#include "board_config.h"
#include "board_info.h"
#include "console.h"
#include "engine.h"
#include "fault.h"
#include "hardware/clocks.h"
#include "hardware/timer.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"
#include "host_link.h"
#include "pico/time.h"
#include "status_led.h"
#include "temperature.h"

namespace {

constexpr uint32_t kWatchdogMs = 1500;
constexpr uint32_t kAudioHangUs = 1'000'000;
constexpr uint32_t kEngineStartUs = 10'000'000;  // the engine builds its tables first
constexpr uint32_t kHealthyUs = 10'000'000;
constexpr uint32_t kIdleUs = 500;
constexpr uint32_t kTuneErrorMs = 2000;

void set_clock() {
    if (board::kSysClockHz > 150'000'000) {
        vreg_set_voltage(VREG_VOLTAGE_1_30);  // what SIDKick-pico uses for 300 MHz
        busy_wait_ms(10);
    }
    set_sys_clock_hz(board::kSysClockHz, true);
}

// Resets if core 1 has stopped. Its heartbeat moves with every block of audio,
// and stays at 0 while the engine starts.
void watch_audio_core() {
    static uint32_t last_beat;
    static uint32_t last_change_us;
    const uint32_t now = time_us_32();
    const uint32_t beat = audio_core::heartbeat();
    if (beat != last_beat) {
        last_beat = beat;
        last_change_us = now;
    } else if (now - last_change_us > (beat == 0 ? kEngineStartUs : kAudioHangUs)) {
        fault::stop(fault::Cause::audio_hang, 0);
    }
}

// Hands the audio core's next message to whoever asked for it.
bool route_reply() {
    const audio_core::Message* message = audio_core::reply();
    if (message == nullptr) return false;
    if (message->port == audio_core::Port::console) {
        console::show_reply(*message);
    } else if (!host_link::send(*message)) {
        return false;  // no room yet, so it stays at the front
    }
    const bool file_rejected = message->type == qsid::MSG_ACK && message->file_fault != qsid::FILE_OK;
    const bool tune_failed = message->type == qsid::MSG_EVENT && message->payload[0] == qsid::EVT_TUNE_ERROR;
    if (file_rejected || tune_failed) status_led::show_error(kTuneErrorMs);
    if (file_rejected) console::show_refused_file(message->file_fault);
    if (message->type == qsid::MSG_EVENT) console::show_event(message->payload[0]);
    audio_core::reply_done();
    return true;
}

}  // namespace

int main() {
    board_info::init();  // first: it needs the flash to itself and an almost empty stack
    fault::init();
    set_clock();
    status_led::init();
    console::init();
    host_link::init();
    temperature::init();

    const bool restarted = fault::last_reset().cause != fault::Cause::none;
    if (restarted) status_led::show_error(5000);
    qsid::engine::set_identity({board::kVersionMajor, board::kVersionMinor, board::kVersionPatch,
                                board_info::flash_bytes()});
    if (!fault::safe_mode()) audio_core::launch(!restarted);
    watchdog_enable(kWatchdogMs, true);

    bool marked_healthy = false;
    while (true) {
        // Core 1 has crashed. Its note must survive and the LED must stay red, so
        // this core does nothing more, and no longer feeds the watchdog.
        if (fault::stopping()) fault::wait_for_reset();
        watchdog_update();
        if (fault::safe_mode()) {
            status_led::show_error(1000);
        } else {
            watch_audio_core();
            if (!marked_healthy && audio_core::heartbeat() != 0 && time_us_64() > kHealthyUs) {
                marked_healthy = true;
                fault::healthy();
            }
        }
        host_link::poll();
        if (fault::safe_mode()) audio_core::answer_without_engine();
        console::poll();
        temperature::poll();
        const bool busy = route_reply();
        audio_core::set_dropped_frames(host_link::counters().dropped);
        const uint8_t levels[3] = {qsid::engine::light(0), qsid::engine::light(1), qsid::engine::light(2)};
        status_led::update(qsid::engine::state() != qsid::STATE_IDLE, levels);
        // Sleep until an interrupt or core 1 has something for us. A core that spins
        // here would compete with the audio core for RAM.
        if (!busy) best_effort_wfe_or_timeout(make_timeout_time_us(kIdleUs));
    }
}
