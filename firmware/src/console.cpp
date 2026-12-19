// console.cpp
// USB serial console, see console.h.
// Status: complete, not yet run on hardware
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
#include "qsid_protocol.h"
#include "spsc_queue.h"
#include "status_led.h"
#include "tusb.h"

namespace console {
namespace {

// Text waits here until USB has room, so a terminal that stops reading cannot
// hold up the UART link.
ByteRing<4096> text;
char line[64];
size_t line_length;
bool was_connected;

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

void send(uint8_t type, std::initializer_list<uint8_t> payload) {
    audio_core::Message* slot = audio_core::command_slot();
    if (fault::safe_mode() || slot == nullptr) {
        print("The sound engine is not running.\n");
        return;
    }
    slot->port = audio_core::Port::console;
    slot->type = type;
    slot->seq = 0;
    slot->length = static_cast<uint8_t>(payload.size());
    std::copy(payload.begin(), payload.end(), slot->payload);
    audio_core::send_command();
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
    print("audio   %lu.%02lu Hz, load %lu.%lu%% over the last second, underruns %lu\n", rate / 100,
          rate % 100, load / 10, load % 10, audio_out::underruns());
    const audio_core::Timing render = audio_core::render_timing();
    print("render  each block of sound took %lu.%lu us on average and %lu us at worst. "
          "There are %lu us for each. %lu blocks\n",
          render.average_x10 / 10, render.average_x10 % 10, render.worst, audio_core::kBlockUs, render.count);
    const audio_core::Timing command = audio_core::command_timing();
    if (command.count == 0) {
        print("command none run yet\n");
    } else {
        print("command each took %lu.%lu us on average and %lu us at worst, by %s. "
              "It should stay under 1000 us. %lu commands\n",
              command.average_x10 / 10, command.average_x10 % 10, command.worst,
              command_name(audio_core::worst_command()), command.count);
    }
    const host_link::Counters link = host_link::counters();
    print("link    %lu baud, %lu frames, %lu dropped, %lu line errors, %lu lost bytes\n", link.baud,
          link.frames, link.dropped, link.line_errors, link.lost_bytes);
    print("board   %lu MHz, flash %lu KB (ID %06lX), free stack %lu and %lu bytes\n",
          clock_get_hz(clk_sys) / 1'000'000, board_info::flash_bytes() / 1024, board_info::flash_id(),
          board_info::stack_free_bytes(), audio_core::stack_free_bytes());
    const fault::Report& reset = fault::last_reset();
    print("start   %s", fault::name(reset.cause));
    if (reset.cause == fault::Cause::crash || reset.cause == fault::Cause::panic) {
        print(" on core %u at %08lX", reset.core, reset.address);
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
    audio_core::mute();
    const uint32_t start = time_us_32();
    while (time_us_32() - start < 100'000) {  // the fade takes 12 ms, the text a little more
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
          "on 0-127      note on (60 is middle C)\n"
          "off 0-127     note off\n");
    print("preset 0-127  choose the keyboard sound\n"
          "status        timing, load, counters and board\n"
          "status reset  start the timing again from zero\n"
          "led           show red, green, blue for one second each\n"
          "boot          restart as a USB drive for a new UF2\n");
}

void run_line() {
    const char* word = strtok(line, " ");
    const char* argument = strtok(nullptr, " ");
    if (word == nullptr) return;
    const auto is = [word](const char* name) { return strcmp(word, name) == 0; };
    uint8_t value;
    if (is("help") || is("?")) {
        show_help();
    } else if (is("tone")) {
        audio_core::set_tone(!audio_core::tone_on());
        print("tone %s\n", audio_core::tone_on() ? "on" : "off");
    } else if (is("demo")) {
        send(qsid::CMD_PLAY_DEMO, {});
    } else if (is("stop")) {
        audio_core::set_tone(false);
        send(qsid::CMD_PANIC, {});
    } else if (is("vol")) {
        if (number(argument, 0, 255, value)) send(qsid::CMD_CONFIG, {qsid::CFG_VOLUME, value, 0});
    } else if (is("on")) {
        if (number(argument, 0, 127, value)) send(qsid::CMD_MIDI, {0, 0x90, value, 100});
    } else if (is("off")) {
        if (number(argument, 0, 127, value)) send(qsid::CMD_MIDI, {0, 0x80, value, 0});
    } else if (is("preset")) {
        if (number(argument, 0, 127, value)) send(qsid::CMD_MIDI, {0, 0xc0, value, 0});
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
    qsid::Status status;
    if (m.type == qsid::MSG_ACK && m.length == 1) {
        print("\r%s\n> ", qsid::result_text(m.payload[0]));
    } else if (m.type == qsid::MSG_STATUS && qsid::decode_status(m.payload, m.length, status)) {
        show_tune_status(status);
    }
}

}  // namespace console
