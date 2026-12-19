// audio_core.cpp
// The audio core's loop, see audio_core.h.
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1 (pico_multicore, hardware_timer)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_core.h"

#include <algorithm>
#include <atomic>
#include <iterator>

#include "audio_out.h"
#include "board_config.h"
#include "engine_stub.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico/multicore.h"
#include "spsc_queue.h"
#include "test_tone.h"

namespace audio_core {
namespace {

using board::kBlockFrames;

SpscQueue<Message, 16> commands;
SpscQueue<Message, 16> replies;

TestTone tone;
int16_t engine_block[kBlockFrames];
int32_t mix_block[kBlockFrames];

std::atomic<bool> tone_wanted{false};
std::atomic<bool> muted{false};
std::atomic<uint32_t> beat{0};
std::atomic<uint32_t> voice_word{0};  // active flag in the top byte, then levels
std::atomic<uint32_t> load_average{0};
std::atomic<uint32_t> load_worst{0};
std::atomic<uint32_t> load_worst_ever{0};
std::atomic<uint32_t> longest_command_us{0};
std::atomic<uint32_t> events_lost{0};

constexpr uint32_t kStackPaint = 0xa5a5a5a5;
alignas(32) uint32_t stack[2048];  // 8 KB

// The output fader: opens at start and closes before a planned reset.
constexpr int32_t kFaderOpen = 1 << 15;
constexpr int32_t kFaderStep = kFaderOpen / 512;  // 12 ms from end to end
int32_t fader;

// Share of each block's time spent rendering it.
class LoadMeter {
public:
    void add(uint32_t render_us) {
        sum_us_ += render_us;
        longest_us_ = std::max(longest_us_, render_us);
        if (++blocks_ < kWindowBlocks) return;
        const uint32_t worst = permille(longest_us_);
        load_average.store(permille(sum_us_ / kWindowBlocks), std::memory_order_relaxed);
        load_worst.store(worst, std::memory_order_relaxed);
        if (worst > load_worst_ever.load(std::memory_order_relaxed)) {
            load_worst_ever.store(worst, std::memory_order_relaxed);
        }
        sum_us_ = longest_us_ = blocks_ = 0;
    }

private:
    static constexpr uint32_t kWindowBlocks = board::kSampleRate / kBlockFrames;
    static constexpr uint32_t permille(uint32_t us) {
        return static_cast<uint32_t>(uint64_t{us} * board::kSampleRate / (kBlockFrames * 1000));
    }
    uint32_t sum_us_ = 0;
    uint32_t longest_us_ = 0;
    uint32_t blocks_ = 0;
};
LoadMeter meter;

void render_block(uint32_t* out) {
    const uint32_t start = time_us_32();
    engine_stub::render(engine_block, kBlockFrames);
    std::copy(engine_block, engine_block + kBlockFrames, mix_block);
    tone.mix(mix_block, kBlockFrames);
    const int32_t fader_target = muted.load(std::memory_order_relaxed) ? 0 : kFaderOpen;
    for (uint32_t i = 0; i < kBlockFrames; ++i) {
        fader += std::clamp(fader_target - fader, -kFaderStep, kFaderStep);
        const int32_t faded = static_cast<int32_t>(int64_t{mix_block[i]} * fader >> 15);
        const uint32_t sample = static_cast<uint16_t>(std::clamp<int32_t>(faded, INT16_MIN, INT16_MAX));
        out[i] = sample << 16 | sample;  // the same on both channels
    }
    meter.add(time_us_32() - start);
}

void publish_state() {
    beat.store(beat.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

bool run_one_command() {
    // Take a command only when its reply is sure to have room.
    Message* answer = replies.back();
    const Message* command = commands.front();
    if (answer == nullptr || command == nullptr) return false;
    const uint32_t start = time_us_32();
    commands.pop();
    const uint32_t took = time_us_32() - start;
    if (took > longest_command_us.load(std::memory_order_relaxed)) {
        longest_command_us.store(took, std::memory_order_relaxed);
    }
    return true;
}

void run() {
    const uint32_t rate = (audio_out::true_rate_x100() + 50) / 100;
    engine_stub::init(rate);
    audio_out::init();
    bool tone_playing = false;
    while (true) {
        bool worked = false;
        if (uint32_t* block = audio_out::acquire()) {
            const bool tone_now = tone_wanted.load(std::memory_order_relaxed);
            if (tone_now != tone_playing) {
                tone_playing = tone_now;
                tone.set_steady(tone_now);
            }
            render_block(block);
            audio_out::commit();
            publish_state();
            worked = true;
        }
        if (run_one_command()) worked = true;
        if (!worked) __wfe();  // until the next DMA interrupt or a command arrives
    }
}

}  // namespace

void launch(bool chirp) {
    tone.init((audio_out::true_rate_x100() + 50) / 100);
    if (chirp) tone.start_chirp();
    std::fill(std::begin(stack), std::end(stack), kStackPaint);
    multicore_launch_core1_with_stack(run, stack, sizeof stack);
}

Message* command_slot() { return commands.back(); }
void send_command() {
    commands.push();
    __sev();
}
const Message* reply() { return replies.front(); }
void reply_done() {
    replies.pop();
    __sev();
}

void set_tone(bool on) { tone_wanted.store(on, std::memory_order_relaxed); }
bool tone_on() { return tone_wanted.load(std::memory_order_relaxed); }
void mute() { muted.store(true, std::memory_order_relaxed); }
uint32_t heartbeat() { return beat.load(std::memory_order_relaxed); }

Load load() {
    return {load_average.load(std::memory_order_relaxed), load_worst.load(std::memory_order_relaxed),
            load_worst_ever.load(std::memory_order_relaxed),
            longest_command_us.load(std::memory_order_relaxed)};
}

Voices voices() {
    const uint32_t word = voice_word.load(std::memory_order_relaxed);
    return {(word >> 24) != 0,
            {static_cast<uint8_t>(word), static_cast<uint8_t>(word >> 8), static_cast<uint8_t>(word >> 16)}};
}

uint32_t lost_events() { return events_lost.load(std::memory_order_relaxed); }

uint32_t stack_free_bytes() {
    // The SDK puts a guard at the bottom, which reads as unpainted; skip it.
    const uint32_t* const first = stack + 8;
    const uint32_t* used = std::find_if(first, std::cend(stack),
                                        [](uint32_t word) { return word != kStackPaint; });
    return static_cast<uint32_t>(used - first) * sizeof(uint32_t);
}

}  // namespace audio_core
