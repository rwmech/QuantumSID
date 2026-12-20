// console.cpp
// USB serial console, see console.h.
// Status: complete, first run on hardware 2026-12-19
// Required libraries: pico-sdk 2.1.1 (pico_stdio_usb, pico_bootrom), TinyUSB
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opening the port at 1200 baud also resets to the bootloader; the SDK does that.

#include "console.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "audio_out.h"
#include "board_config.h"
#include "board_info.h"
#include "fault.h"
#include "hardware/clocks.h"
#include "hardware/timer.h"
#include "hardware/watchdog.h"
#include "host_link.h"
#include "pico/bootrom.h"
#include "pico/stdio/driver.h"
#include "pico/stdio_usb.h"
#include "qsid_presets.h"
#include "qsid_protocol.h"
#include "sound_names.h"
#include "spsc_queue.h"
#include "status_led.h"
#include "temperature.h"
#include "tusb.h"

namespace console {
namespace {

// Text waits here until USB has room, so a terminal that stops reading cannot
// hold up the UART link.
ByteRing<4096> text;
char line[64];
size_t line_length;
bool was_connected;

// Commands that nobody typed carry this seq. Their replies show only if they fail.
constexpr uint8_t kQuietSeq = 1;

static_assert(qsid::kInstrumentSlots <= 128, "a program change cannot reach more");

constexpr char kQueueFull[] = "Too many commands are waiting for the audio core. Try again in a moment.\n";

// The key that `play` holds down.
constexpr uint32_t kPlayUs = 1'500'000;
bool key_down;
uint8_t key_number;
uint32_t key_start_us;

// `sweep` moves the cutoff one step of the SID's 2048 at a time, up and down.
constexpr uint32_t kSweepHalfUs = 4'000'000;
constexpr uint32_t kSweepStepUs = 2'000;
bool sweeping;
uint32_t sweep_start_us;
uint32_t sweep_step_us;

// One call shows 255 characters at most, so split a longer text.
void __printflike(1, 2) print(const char* format, ...) {
    char buffer[256];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(buffer, sizeof buffer, format, arguments);
    va_end(arguments);
    for (const char* p = buffer; *p != '\0'; ++p) {
        if (*p == '\n') text.put('\r');
        text.put(static_cast<uint8_t>(*p));
    }
}

void send_text() {
    char chunk[64];
    const size_t room = std::min<size_t>(tud_cdc_write_available(), sizeof chunk);
    size_t size = 0;
    uint8_t value;
    while (size < room && text.get(value)) chunk[size++] = static_cast<char>(value);
    if (size != 0) stdio_usb.out_chars(chunk, static_cast<int>(size));
}

// Says so if there is no engine to talk to.
bool engine_is_off() {
    if (fault::safe_mode()) print("The sound engine is not running. Unplug the board to start it again.\n");
    return fault::safe_mode();
}

// False means that the queue is full or the engine is off.
bool try_send(uint8_t type, uint8_t seq, std::initializer_list<uint8_t> payload) {
    audio_core::Message* slot = audio_core::command_slot();
    if (fault::safe_mode() || slot == nullptr) return false;
    slot->port = audio_core::Port::console;
    slot->type = type;
    slot->seq = seq;
    slot->length = static_cast<uint8_t>(payload.size());
    std::copy(payload.begin(), payload.end(), slot->payload);
    audio_core::send_command();
    return true;
}

bool send(uint8_t type, std::initializer_list<uint8_t> payload) {
    if (engine_is_off()) return false;
    const bool sent = try_send(type, 0, payload);
    if (!sent) print(kQueueFull);
    return sent;
}

bool release_key() {
    if (key_down && try_send(qsid::CMD_MIDI, kQuietSeq, {0, 0x80, key_number, 0})) key_down = false;
    return !key_down;
}

void play_preset(char* argument) {
    // The last word is the key if it reads as one and there is something before it.
    uint8_t preset = 0;
    uint8_t key = 60;
    char* const space = argument != nullptr ? strrchr(argument, ' ') : nullptr;
    if (space != nullptr && sound_names::parse_key(space + 1, key)) *space = '\0';
    if (argument == nullptr || !sound_names::find_preset(argument, preset)) {
        print("Give a sound and a key, such as: play brass c3. Type presets for the list.\n");
        return;
    }
    sweeping = false;
    if (!release_key()) {
        print(kQueueFull);
        return;
    }
    if (!send(qsid::CMD_MIDI, {0, 0xc0, preset, 0}) ||
        !send(qsid::CMD_MIDI, {0, 0x90, key, 100})) {
        return;
    }
    key_down = true;
    key_number = key;
    key_start_us = time_us_32();
    print("%s, key %u\n", qsid::preset(preset).instrument.name, key);
}

void list_presets() {
    const char* category = "";
    for (size_t i = 0; i < qsid::preset_count(); ++i) {
        const qsid::Preset& preset = qsid::preset(i);
        if (strcmp(category, preset.category) != 0) {
            category = preset.category;
            print("%s%s:", i == 0 ? "" : "\n", category);
        }
        print(" %u %s%s", static_cast<unsigned>(i), preset.instrument.name,
              i + 1 < qsid::preset_count() && strcmp(category, qsid::preset(i + 1).category) == 0 ? "," : "");
    }
    print("\n");
}

// Two saws through the low pass at high resonance, by way of the SID's registers.
void start_sweep() {
    key_down = false;  // PANIC lets it go
    sweeping = send(qsid::CMD_PANIC, {}) &&
               send(qsid::CMD_RAW, {0,               //
                                    0, 0x51, 1, 0x07,    // voice 1: 110 Hz
                                    7, 0x5b, 8, 0x07,    // voice 2: a little higher
                                    5, 0x00, 6, 0xf8,    // full level at once, slow release
                                    12, 0x00, 13, 0xf8,  //
                                    21, 0x00, 22, 0x00,  // cutoff 0
                                    23, 0xa3, 24, 0x1f,  // resonance 10, low pass, volume 15
                                    4, 0x21, 11, 0x21});
    if (!sweeping) return;
    sweep_start_us = sweep_step_us = time_us_32();
    print("Filter sweep: 4 s up, 4 s down. chip 6581 and chip 8580 change the filter.\n");
}

// The sweep and the key of `play`, which go on while nobody types.
void run_timed_sounds() {
    const uint32_t now = time_us_32();
    if (key_down && now - key_start_us >= kPlayUs) release_key();
    if (!sweeping || now - sweep_step_us < kSweepStepUs) return;
    const uint32_t elapsed = now - sweep_start_us;
    if (elapsed >= 2 * kSweepHalfUs) {
        if (try_send(qsid::CMD_RAW, kQuietSeq, {0, 4, 0x20, 11, 0x20})) sweeping = false;
        return;
    }
    const uint32_t rising = elapsed < kSweepHalfUs ? elapsed : 2 * kSweepHalfUs - elapsed;
    const uint32_t cutoff = std::min<uint32_t>(rising / (kSweepHalfUs / 2048), 2047);
    if (try_send(qsid::CMD_RAW, kQuietSeq,
                 {0, 21, static_cast<uint8_t>(cutoff & 7), 22, static_cast<uint8_t>(cutoff >> 3)})) {
        sweep_step_us = now;
    }
}

// The number after the command word, if it is one and lies within the limits.
bool number(const char* argument, long minimum, long maximum, uint8_t& value) {
    char* end = nullptr;
    const long parsed = argument != nullptr ? strtol(argument, &end, 10) : 0;
    if (argument == nullptr || end == argument || *end != '\0' || parsed < minimum || parsed > maximum) {
        print("Give a number from %ld to %ld.\n", minimum, maximum);
        return false;
    }
    value = static_cast<uint8_t>(parsed);
    return true;
}

const char* command_name(uint8_t type) {
    switch (type) {
        case qsid::CMD_HELLO: return "HELLO";
        case qsid::CMD_STATUS: return "STATUS";
        case qsid::CMD_TUNE_BEGIN: return "TUNE_BEGIN";
        case qsid::CMD_TUNE_DATA: return "TUNE_DATA";
        case qsid::CMD_TUNE_END: return "TUNE_END";
        case qsid::CMD_PLAY: return "PLAY";
        case qsid::CMD_PAUSE: return "PAUSE";
        case qsid::CMD_RESUME: return "RESUME";
        case qsid::CMD_STOP: return "STOP";
        case qsid::CMD_PLAY_DEMO: return "PLAY_DEMO";
        case qsid::CMD_MIDI: return "MIDI";
        case qsid::CMD_PANIC: return "PANIC";
        case qsid::CMD_INSTR_WRITE: return "INSTR_WRITE";
        case qsid::CMD_INSTR_READ: return "INSTR_READ";
        case qsid::CMD_PART_WRITE: return "PART_WRITE";
        case qsid::CMD_CONFIG: return "CONFIG";
        case qsid::CMD_RAW: return "RAW";
        case qsid::CMD_MONITOR: return "MONITOR";
        default: return "an unknown command";
    }
}

void show_board_status() {
    const uint32_t rate = audio_out::true_rate_x100();
    const uint32_t load = audio_core::load_permille();
    const host_link::Counters link = host_link::counters();
    print("audio   %lu.%02lu Hz, load %lu.%lu%% over the last second, underruns %lu, dropped frames %lu, "
          "tunes stopped for load %lu\n",
          rate / 100, rate % 100, load / 10, load % 10, audio_out::underruns(), link.dropped,
          audio_core::overload_stops());
    const audio_core::Timing render = audio_core::render_timing();
    print("render  average %lu.%lu us (%lu%%), worst %lu us (%lu%%) of the %lu us per block, %lu blocks, "
          "code in %s\n",
          render.average_x10 / 10, render.average_x10 % 10, render.average_x10 * 10 / audio_core::kBlockUs,
          render.worst, render.worst * 100 / audio_core::kBlockUs, audio_core::kBlockUs, render.count,
          PICO_COPY_TO_RAM ? "RAM" : "flash");
    const audio_core::Timing command = audio_core::command_timing();
    if (command.count == 0) {
        print("command none run yet\n");
    } else {
        print("command average %lu.%lu us, worst %lu us by %s, goal under 1000 us, %lu commands\n",
              command.average_x10 / 10, command.average_x10 % 10, command.worst,
              command_name(audio_core::worst_command()), command.count);
    }
    print("link    %lu baud, %lu frames, %lu dropped, %lu line errors, %lu lost bytes\n", link.baud,
          link.frames, link.dropped, link.line_errors, link.lost_bytes);
    const board_info::StackUse stack0 = board_info::stack_use();
    const board_info::StackUse stack1 = audio_core::stack_use();
    char core1[40] = "not running";
    if (stack1.used != 0) snprintf(core1, sizeof core1, "%lu of %lu bytes", stack1.used, stack1.size);
    const int celsius_x10 = temperature::celsius_x10();
    char warm[24] = "not known";
    if (celsius_x10 != qsid::kNoTemperature) {
        snprintf(warm, sizeof warm, "%s%d.%d C", celsius_x10 < 0 ? "-" : "", abs(celsius_x10) / 10, abs(celsius_x10) % 10);
    }
    print("board   %lu MHz, flash %lu KB (ID %06lX), chip temperature %s\n", clock_get_hz(clk_sys) / 1'000'000,
          board_info::flash_bytes() / 1024, board_info::flash_id(), warm);
    print("stack   most used: core 0 %lu of %lu bytes, core 1 %s\n", stack0.used, stack0.size, core1);
    const fault::Report& reset = fault::last_reset();
    print("start   %s", fault::name(reset.cause));
    if (reset.cause == fault::Cause::crash || reset.cause == fault::Cause::panic ||
        reset.cause == fault::Cause::stack_overflow) {
        print(" on core %u", reset.core);
        if (reset.address != 0) print(" at %08lX", reset.address);
    }
    print(", engine ready in %lu ms, up %lu s%s\n", audio_core::engine_start_ms(), static_cast<uint32_t>(time_us_64() / 1'000'000),
          fault::safe_mode() ? ", sound is off after repeated failures" : "");
}

void show_tune_status(const qsid::Status& s) {
    static const char* const kStates[] = {"idle", "playing", "paused", "keyboard"};
    const uint32_t seconds = s.play_time_ms / 1000;
    print("\rsound   %s, subtune %u of %u, %s, %lu:%02lu\n> ",
          s.state < count_of(kStates) ? kStates[s.state] : "?", s.subtune, s.subtune_count,
          s.chip_model == qsid::CHIP_8580 ? "8580" : "6581", seconds / 60, seconds % 60);
}

void enter_bootloader() {
    print("Restarting as a USB drive.\n");
    audio_core::set_tone(false);
    try_send(qsid::CMD_PANIC, 0, {});
    const uint32_t start = time_us_32();
    while (time_us_32() - start < 100'000) {  // the fades take up to 30 ms
        watchdog_update();
        send_text();
    }
    watchdog_disable();
    rom_reset_usb_boot(0, 0);
}

void show_help() {
    print("tone          440 Hz test tone on or off\n"
          "demo          play the built-in tune\n"
          "stop          silence everything\n"
          "vol 0-255     output volume\n"
          "presets       list the sounds\n");
    print("play NAME KEY one note, such as: play brass c3\n"
          "sweep         filter sweep\n"
          "chip NAME     6581, 8580 or auto\n"
          "on 0-127      note on (60 is middle C, c4)\n"
          "off 0-127     note off\n"
          "preset 0-%-4u choose the keyboard sound\n", qsid::kInstrumentSlots - 1u);
    print("status        timing, load, counters and board\n"
          "status reset  start the timing again from zero\n"
          "led           show red, green, blue for one second each\n");
    print("break NAME    core0, core1, hang or stack: test the crash handling\n"
          "boot          restart as a USB drive for a new UF2\n");
}

void choose_chip(const char* name) {
    const auto is = [name](const char* choice) { return name != nullptr && strcmp(name, choice) == 0; };
    if (is("6581")) {
        send(qsid::CMD_CONFIG, {qsid::CFG_CHIP_MODEL, qsid::CHIP_6581, 0});
    } else if (is("8580")) {
        send(qsid::CMD_CONFIG, {qsid::CFG_CHIP_MODEL, qsid::CHIP_8580, 0});
    } else if (is("auto")) {
        send(qsid::CMD_CONFIG, {qsid::CFG_CHIP_MODEL, qsid::CHIP_FROM_TUNE, 0});
    } else {
        print("Give 6581, 8580 or auto. Auto is 8580 for the keyboard and the tune's own choice.\n");
    }
}

// Each of these ends in a restart, and `status` must then name the right cause.
void break_something(const char* what) {
    const auto is = [what](const char* choice) { return what != nullptr && strcmp(what, choice) == 0; };
    const bool core1 = is("core1");
    const bool hang = is("hang");
    if (is("core0")) {
        fault::break_here(fault::Breakage::crash);
    } else if (!core1 && !hang && !is("stack")) {
        print("Give core0, core1, hang or stack. The module then crashes and restarts.\n");
    } else if (!engine_is_off()) {
        audio_core::break_core(core1  ? fault::Breakage::crash
                               : hang ? fault::Breakage::hang
                                      : fault::Breakage::stack);
    }
}

void run_line() {
    const char* word = strtok(line, " ");
    if (word == nullptr) return;
    char* argument = strtok(nullptr, "");  // the rest of the line, without spaces around it
    if (argument != nullptr) {
        argument += strspn(argument, " ");
        size_t length = strlen(argument);
        while (length != 0 && argument[length - 1] == ' ') argument[--length] = '\0';
        if (length == 0) argument = nullptr;
    }
    const auto is = [word](const char* name) { return strcmp(word, name) == 0; };
    uint8_t value;
    if (is("help") || is("?")) {
        show_help();
    } else if (is("tone")) {
        if (engine_is_off()) return;
        audio_core::set_tone(!audio_core::tone_on());
        print("tone %s\n", audio_core::tone_on() ? "on" : "off");
    } else if (is("demo")) {
        sweeping = key_down = false;
        send(qsid::CMD_PLAY_DEMO, {});
    } else if (is("stop")) {
        audio_core::set_tone(false);
        sweeping = key_down = false;
        send(qsid::CMD_PANIC, {});
    } else if (is("vol")) {
        if (number(argument, 0, 255, value)) send(qsid::CMD_CONFIG, {qsid::CFG_VOLUME, value, 0});
    } else if (is("on")) {
        sweeping = false;
        if (number(argument, 0, 127, value)) send(qsid::CMD_MIDI, {0, 0x90, value, 100});
    } else if (is("off")) {
        if (number(argument, 0, 127, value)) send(qsid::CMD_MIDI, {0, 0x80, value, 0});
    } else if (is("presets")) {
        list_presets();
    } else if (is("play")) {
        play_preset(argument);
    } else if (is("sweep")) {
        start_sweep();
    } else if (is("chip")) {
        choose_chip(argument);
    } else if (is("break")) {
        break_something(argument);
    } else if (is("preset")) {
        if (number(argument, 0, qsid::kInstrumentSlots - 1, value)) send(qsid::CMD_MIDI, {0, 0xc0, value, 0});
    } else if (is("status") && argument != nullptr && strcmp(argument, "reset") == 0) {
        audio_core::clear_timing();
        print("render and command times start again from zero\n");
    } else if (is("status")) {
        show_board_status();
        if (!fault::safe_mode()) send(qsid::CMD_STATUS, {});
    } else if (is("led")) {
        print("Red, green, blue. If green comes first, flip kLedOrderIsRgb in board_config.h.\n");
        status_led::start_colour_test();
    } else if (is("boot")) {
        enter_bootloader();
    } else {
        print("Unknown command. Type help.\n");
    }
}

}  // namespace

void init() { stdio_usb_init(); }

void poll() {
    run_timed_sounds();  // also when the terminal has gone
    const bool connected = stdio_usb_connected();
    if (connected && !was_connected) {
        line_length = 0;
        print("\nQuantumSID %u.%u.%u. Type help.\n> ", board::kVersionMajor, board::kVersionMinor,
              board::kVersionPatch);
    }
    was_connected = connected;
    if (!connected) {  // nobody is reading
        uint8_t discard;
        while (text.get(discard)) {}
        return;
    }

    char typed[16];
    const int count = stdio_usb.in_chars(typed, sizeof typed);
    for (int i = 0; i < count; ++i) {
        const char c = typed[i];
        if (c == '\r' || c == '\n') {
            if (line_length == 0 && c == '\n') continue;  // second half of CR LF
            print("\n");
            line[line_length] = '\0';
            run_line();
            line_length = 0;
            print("> ");
        } else if (c == '\b' || c == 0x7f) {
            if (line_length != 0) {
                --line_length;
                print("\b \b");
            }
        } else if (c >= ' ' && c < 0x7f && line_length + 1 < sizeof line) {
            line[line_length++] = c;
            print("%c", c);
        }
    }
    send_text();
}

void show_reply(const audio_core::Message& m) {
    // The answer arrives after the next prompt was shown, so write over that.
    if (m.seq == kQuietSeq) {
        if (m.type == qsid::MSG_ACK && m.length == 1 && m.payload[0] == qsid::RES_OK) return;
        sweeping = false;  // a tune or another host has taken the SID
    }
    qsid::Status status;
    if (m.type == qsid::MSG_ACK && m.length == 1) {
        print("\r%s\n> ", qsid::result_text(m.payload[0]));
    } else if (m.type == qsid::MSG_STATUS && qsid::decode_status(m.payload, m.length, status)) {
        show_tune_status(status);
    }
}

void show_refused_file(qsid::FileFault fault) {
    print("\rFile from the host refused: %s.\n> ", qsid::file_fault_text(fault));
}

void show_event(uint8_t code) {
    static uint32_t overloads_shown;
    if (code != qsid::EVT_TUNE_ERROR) return;
    const uint32_t overloads = audio_core::overload_stops();
    if (overloads != overloads_shown) {
        overloads_shown = overloads;
        print("\rThe tune was stopped: the module could not render it in real time.\n> ");
    } else {
        print("\rThe tune stopped by itself: its code crashed or went silent.\n> ");
    }
}

}  // namespace console
