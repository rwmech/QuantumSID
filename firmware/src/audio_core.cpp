// audio_core.cpp
// The audio core's loop, see audio_core.h.
// Status: complete, first run on hardware 2026-12-19
// Required libraries: pico-sdk 2.1.1 (pico_multicore, hardware_timer), common/, engine/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_core.h"

#include <algorithm>
#include <atomic>
#include <iterator>

#include "audio_out.h"
#include "board_info.h"
#include "engine.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico/multicore.h"
#include "spsc_queue.h"
#include "test_tone.h"
#include "tune_watch.h"

namespace audio_core {
namespace {

using board::kBlockFrames;
namespace engine = qsid::engine;

constexpr auto kRelaxed = std::memory_order_relaxed;

SpscQueue<Message, 16> commands;
SpscQueue<Message, 16> replies;

TestTone tone;
int16_t engine_block[kBlockFrames];
int32_t mix_block[kBlockFrames];

std::atomic<bool> tone_wanted{false};
std::atomic<bool> clear_wanted{false};
std::atomic<uint32_t> beat{0};
std::atomic<uint32_t> dropped_frames{0};
std::atomic<uint32_t> load{0};
std::atomic<uint32_t> start_ms{0};
std::atomic<uint8_t> worst_command_type{0};
std::atomic<uint32_t> overloads{0};
std::atomic<fault::Breakage> breakage{fault::Breakage::none};

constexpr uint32_t kStackPaint = 0xa5a5a5a5;
// Overflow is caught: the SDK sets the stack limit register of each core to the
// bottom of its stack (PICO_USE_STACK_GUARDS), and fault_handlers.cpp reports it.
// tools/check_stack.py compares the size with the deepest chain of calls.
alignas(8) uint32_t stack[2048];  // 8 KB
bool launched;

TuneWatch tune_watch(kBlockUs, board::kBlockCount * kBlockUs);
bool overload_event;  // EVENT 2 is still to be sent

uint32_t true_rate() { return (audio_out::true_rate_x100() + 50) / 100; }

// Kept by core 1 and read by core 0. A reader may catch the three numbers one
// call apart, which does not matter on a display.
class Stopwatch {
public:
    // Returns true if this call was the longest so far.
    bool add(uint32_t us) {
        total_ += us;
        const uint32_t count = count_.load(kRelaxed) + 1;
        count_.store(count, kRelaxed);
        average_x10_.store(static_cast<uint32_t>(total_ * 10 / count), kRelaxed);
        if (count > 1 && us <= worst_.load(kRelaxed)) return false;
        worst_.store(us, kRelaxed);
        return true;
    }
    void clear() {
        total_ = 0;
        count_.store(0, kRelaxed);
        average_x10_.store(0, kRelaxed);
        worst_.store(0, kRelaxed);
    }
    Timing read() const {
        return {average_x10_.load(kRelaxed), worst_.load(kRelaxed), count_.load(kRelaxed)};
    }

private:
    uint64_t total_ = 0;
    std::atomic<uint32_t> average_x10_{0};
    std::atomic<uint32_t> worst_{0};
    std::atomic<uint32_t> count_{0};
};
Stopwatch render_watch;
Stopwatch command_watch;

// There is no fade here. The engine fades every start, stop and change of volume,
// and the test tone has its own.
void render_block(uint32_t* out) {
    const uint32_t start = time_us_32();
    engine::render(engine_block, kBlockFrames);
    render_watch.add(time_us_32() - start);

    std::copy(engine_block, engine_block + kBlockFrames, mix_block);
    tone.mix(mix_block, kBlockFrames);
    for (uint32_t i = 0; i < kBlockFrames; ++i) {
        const uint32_t sample = static_cast<uint16_t>(std::clamp<int32_t>(mix_block[i], INT16_MIN, INT16_MAX));
        out[i] = sample << 16 | sample;  // the same on both channels
    }
}

// All work of this core since the last report, commands included.
uint32_t work_us;

// Once a second, tells the engine what only the firmware knows.
void report_health() {
    constexpr uint32_t kWindowBlocks = board::kSampleRate / kBlockFrames;
    static uint32_t blocks;
    if (++blocks < kWindowBlocks) return;
    const uint32_t permille = work_us / (kWindowBlocks * kBlockUs / 1000);
    load.store(permille, kRelaxed);
    engine::set_health(static_cast<uint8_t>(std::min<uint32_t>((permille + 5) / 10, 255)),
                       audio_out::underruns(), dropped_frames.load(kRelaxed));
    work_us = blocks = 0;
}

// Events wait in the engine while the queue is full, so none is lost.
void pass_on_events() {
    while (Message* message = replies.back()) {
        message->port = Port::uart;
        message->seq = 0;
        if (overload_event) {
            overload_event = false;
            message->type = qsid::MSG_EVENT;
            message->length = 1;
            message->payload[0] = qsid::EVT_TUNE_ERROR;
        } else if (engine::poll_event(&message->payload[0])) {
            message->type = qsid::MSG_EVENT;
            message->length = 1;
        } else if (engine::poll_monitor(message->payload)) {
            message->type = qsid::MSG_MONITOR;
            message->length = qsid::kMonitorSize;
        } else {
            return;
        }
        replies.push();
        __sev();
    }
}

// A tune that keeps rendering behind real time is stopped. Until then the gaps are
// silence, and commands still run between blocks.
void stop_tune_if_overloaded(uint32_t block_work_us) {
    if (!tune_watch.too_slow(block_work_us)) return;
    uint8_t reply_type;
    uint8_t reply_payload[qsid::kMaxPayload];
    size_t reply_length;
    engine::command(qsid::CMD_STOP, nullptr, 0, &reply_type, reply_payload, &reply_length);
    overloads.store(overloads.load(kRelaxed) + 1, kRelaxed);  // before the event that tells of it
    overload_event = true;
}

// Why the command that was just run has refused a file, or FILE_OK if it has not.
// Only this core may ask the engine, so the answer travels with the reply.
qsid::FileFault refusal(uint8_t command, uint8_t result) {
    // The size is all that TUNE_BEGIN checks. After a refused file, file_fault() still
    // has the reason for that one.
    if (command == qsid::CMD_TUNE_BEGIN && result == qsid::RES_BAD_VALUE) return qsid::FILE_BAD_SIZE;
    const bool refused = command == qsid::CMD_TUNE_END && result == qsid::RES_FILE_REJECTED;
    return refused ? engine::file_fault() : qsid::FILE_OK;
}

bool run_one_command() {
    // Take a command only when its reply is sure to have room.
    Message* answer = replies.back();
    const Message* command = commands.front();
    if (answer == nullptr || command == nullptr) return false;

    size_t reply_length = 0;
    answer->type = 0;
    const uint32_t start = time_us_32();
    engine::command(command->type, command->payload, command->length, &answer->type, answer->payload,
                    &reply_length);
    const uint32_t took_us = time_us_32() - start;
    work_us += took_us;
    if (command_watch.add(took_us)) worst_command_type.store(command->type, kRelaxed);

    const bool plays = command->type == qsid::CMD_PLAY || command->type == qsid::CMD_PLAY_DEMO;
    if (plays && answer->payload[0] == qsid::RES_OK) tune_watch.tune_started();

    const bool has_reply = answer->type != 0;
    if (has_reply) {
        answer->port = command->port;
        answer->seq = command->seq;
        answer->length = static_cast<uint8_t>(reply_length);
        answer->file_fault = refusal(command->type, answer->payload[0]);
        replies.push();
    }
    commands.pop();
    __sev();
    return true;
}

void start_engine() {
    const uint32_t start = time_us_32();
    engine::init(true_rate());
    start_ms.store((time_us_32() - start) / 1000, kRelaxed);
    const uint8_t volume[3] = {qsid::CFG_VOLUME, board::kStartVolume, 0};
    uint8_t reply_type;
    uint8_t reply_payload[qsid::kMaxPayload];
    size_t reply_length;
    engine::command(qsid::CMD_CONFIG, volume, sizeof volume, &reply_type, reply_payload, &reply_length);
}

void run() {
    start_engine();  // may take a while, so before the DMA starts asking for audio
    audio_out::init();
    bool tone_playing = false;
    while (true) {
        bool worked = false;
        if (uint32_t* block = audio_out::acquire()) {
            const uint32_t start = time_us_32();
            if (clear_wanted.exchange(false, kRelaxed)) {
                render_watch.clear();
                command_watch.clear();
            }
            const bool tone_now = tone_wanted.load(kRelaxed);
            if (tone_now != tone_playing) {
                tone_playing = tone_now;
                tone.set_steady(tone_now);
            }
            render_block(block);
            audio_out::commit();
            stop_tune_if_overloaded(time_us_32() - start);
            pass_on_events();
            beat.store(beat.load(kRelaxed) + 1, kRelaxed);
            work_us += time_us_32() - start;
            report_health();
            fault::break_here(breakage.load(kRelaxed));
            worked = true;
        }
        if (run_one_command()) worked = true;
        gpio_put(board::kPinBusy, engine::busy());
        if (!worked) __wfe();  // until the next DMA interrupt or a command arrives
    }
}

}  // namespace

void launch(bool chirp) {
    tone.init(true_rate());
    if (chirp) tone.start_chirp();
    std::fill(std::begin(stack), std::end(stack), kStackPaint);
    launched = true;
    multicore_launch_core1_with_stack(run, stack, sizeof stack);
}

// This core takes the place of core 1 at both queues, since that one never started.
void answer_without_engine() {
    while (const Message* command = commands.front()) {
        if (qsid::command_has_reply(command->type)) {
            Message* answer = replies.back();
            if (answer == nullptr) return;  // the link is still sending the ones before
            size_t length = 1;
            answer->type = qsid::MSG_ACK;
            answer->payload[0] = qsid::RES_SOUND_OFF;
            if (command->type == qsid::CMD_HELLO) {  // the one command that needs no engine::init()
                engine::command(command->type, command->payload, command->length, &answer->type,
                                answer->payload, &length);
            }
            answer->port = command->port;
            answer->seq = command->seq;
            answer->length = static_cast<uint8_t>(length);
            answer->file_fault = qsid::FILE_OK;
            replies.push();
        }
        commands.pop();
    }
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

void set_tone(bool on) { tone_wanted.store(on, kRelaxed); }
bool tone_on() { return tone_wanted.load(kRelaxed); }
uint32_t heartbeat() { return beat.load(kRelaxed); }
void set_dropped_frames(uint32_t count) { dropped_frames.store(count, kRelaxed); }

Timing render_timing() { return render_watch.read(); }
Timing command_timing() { return command_watch.read(); }
uint8_t worst_command() { return worst_command_type.load(kRelaxed); }
void clear_timing() { clear_wanted.store(true, kRelaxed); }
uint32_t engine_start_ms() { return start_ms.load(kRelaxed); }
uint32_t overload_stops() { return overloads.load(kRelaxed); }
void break_core(fault::Breakage how) { breakage.store(how, kRelaxed); }
uint32_t load_permille() { return load.load(kRelaxed); }

board_info::StackUse stack_use() {
    if (!launched) return {0, sizeof stack};  // nothing has painted it
    const uint32_t* const deepest = std::find_if(std::cbegin(stack), std::cend(stack),
                                                 [](uint32_t word) { return word != kStackPaint; });
    return {static_cast<uint32_t>(std::cend(stack) - deepest) * sizeof(uint32_t), sizeof stack};
}

}  // namespace audio_core
