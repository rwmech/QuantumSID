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

// Protocol message types and values, from docs/protocol.md.
enum : uint8_t {
    kStatus = 0x02,
    kPlayDemo = 0x17,
    kMidi = 0x20,
    kPanic = 0x21,
    kConfig = 0x40,
    kAckReply = 0x80,
    kStatusReply = 0x82,
    kConfigVolume = 1,
};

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

void show_board_status() {
    const uint32_t rate = audio_out::true_rate_x100();
    const audio_core::Load load = audio_core::load();
    print("audio   %lu.%02lu Hz, underruns %lu, lost events %lu\n", rate / 100, rate % 100,
          audio_out::underruns(), audio_core::lost_events());
    print("load    %lu.%lu%% average, %lu.%lu%% worst, %lu.%lu%% worst since start, longest command %lu us\n",
          load.average / 10, load.average % 10, load.worst / 10, load.worst % 10, load.worst_ever / 10,
          load.worst_ever % 10, load.longest_command);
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
    print(", up %lu s%s\n", static_cast<uint32_t>(time_us_64() / 1'000'000),
          fault::safe_mode() ? ", sound is off after repeated failures" : "");
}

void show_tune_status(const audio_core::Message& m) {
    static const char* const kStates[] = {"idle", "playing", "paused", "keyboard"};
    const uint8_t* p = m.payload;
    const uint32_t ms = p[4] | static_cast<uint32_t>(p[5]) << 8 | static_cast<uint32_t>(p[6]) << 16 |
                        static_cast<uint32_t>(p[7]) << 24;
    print("\rsound   %s, subtune %u of %u, %s, %lu:%02lu\n> ", p[0] < count_of(kStates) ? kStates[p[0]] : "?",
          p[1], p[2], p[3] == 2 ? "8580" : "6581", ms / 60000, ms / 1000 % 60);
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
          "status        counters, load and board\n"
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
        send(kPlayDemo, {});
    } else if (is("stop")) {
        audio_core::set_tone(false);
        send(kPanic, {});
    } else if (is("vol")) {
        if (number(argument, 0, 255, value)) send(kConfig, {kConfigVolume, value, 0});
    } else if (is("on")) {
        if (number(argument, 0, 127, value)) send(kMidi, {0, 0x90, value, 100});
    } else if (is("off")) {
        if (number(argument, 0, 127, value)) send(kMidi, {0, 0x80, value, 0});
    } else if (is("preset")) {
        if (number(argument, 0, 127, value)) send(kMidi, {0, 0xc0, value, 0});
    } else if (is("status")) {
        show_board_status();
        if (!fault::safe_mode()) send(kStatus, {});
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
        print("\nQuantumSID. Type help.\n> ");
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
    static const char* const kResults[] = {"ok",          "unknown command", "bad length", "bad value",
                                           "wrong state", "file rejected",   "busy"};
    if (m.type == kAckReply && m.length == 1) {
        print("\r%s\n> ", m.payload[0] < count_of(kResults) ? kResults[m.payload[0]] : "unknown result");
    } else if (m.type == kStatusReply && m.length >= 8) {
        show_tune_status(m);
    }
}

}  // namespace console
