/*
 * console.cpp
 * Description: reads commands from the serial port, 115200 baud
 * Status: complete, not yet run on hardware
 * Required: commands.h, synth.h, usb_midi.h (host/esp32-web)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "console.h"

#include <stdio.h>

#include "board.h"
#include "commands.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"
#include "synth.h"
#if SOC_USB_OTG_SUPPORTED
#include "usb_midi.h"
#endif

namespace console {
namespace {

using commands::Verb;

// Without 8BIT the ESP32 would count memory that only holds code
constexpr uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

unsigned percent(uint32_t us) { return (us * 100 + audio::kBlockUs / 2) / audio::kBlockUs; }

#if SOC_USB_OTG_SUPPORTED
const char *keyboard(usb_midi::State s)
{
    switch (s) {
    case usb_midi::State::Empty: return "none";
    case usb_midi::State::NotMidi: return "a device without MIDI";
    case usb_midi::State::Ready: return "connected";
    case usb_midi::State::Retrying: return "recovering";
    case usb_midi::State::Stuck: return "stuck, unplug it";
    case usb_midi::State::Failed: return "USB did not start";
    }
    return "";
}
#endif

void print_status()
{
    const synth::State s = synth::state();
    const char *name = synth::name(s.sound);
    printf("sound %d %s, %d voices of %d that fit, volume %d%s%s\n", s.sound, name ? name : "(AMY's own)",
           s.voices, s.max_voices, s.volume, s.demo ? ", demo" : "", s.testing ? ", load test" : "");
    printf("core 0 %u%%, core 1 %u%%, average %u us, worst %u us of %u us, missed blocks %u\n",
           percent(s.load.core0_us), percent(s.load.core1_us), static_cast<unsigned>(s.load.average_us),
           static_cast<unsigned>(s.load.worst_us), static_cast<unsigned>(audio::kBlockUs),
           static_cast<unsigned>(s.missed));
    if (s.refused) printf("AMY got no memory %u times, notes or sounds are missing\n", static_cast<unsigned>(s.refused));
    printf("free: %u KB internal, lowest so far %u KB, largest piece %u KB, %u KB PSRAM\n",
           static_cast<unsigned>(heap_caps_get_free_size(kInternal) / 1024),
           static_cast<unsigned>(heap_caps_get_minimum_free_size(kInternal) / 1024),
           static_cast<unsigned>(heap_caps_get_largest_free_block(kInternal) / 1024),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#if SOC_USB_OTG_SUPPORTED
    const usb_midi::Info usb = usb_midi::info();
    printf("keyboard: %s %s\n", keyboard(usb.state), usb.name);
#endif
}

void run(const char *line, size_t length)
{
    commands::Command c;
    if (const char *wrong = commands::parse(line, length, synth::count(), c)) {
        printf("%s\n", wrong);
        return;
    }
    const synth::State s = synth::state();
    if (s.testing && c.verb != Verb::Stop && c.verb != Verb::Volume && c.verb != Verb::Nothing) {
        printf("the load test is running, stop ends it\n");
        return;
    }
    const int sound = c.number == commands::kNone ? (s.sound < 0 ? 0 : s.sound) : c.number;
    switch (c.verb) {
    case Verb::Nothing:
        return;
    case Verb::Help:
        printf("%s", commands::kHelp);
        return;
    case Verb::List:
        for (int i = 0; i < synth::count(); i++)
            printf("%c%2d  %-20s %s\n", i == s.sound ? '*' : ' ', i, synth::name(i), synth::group(i));
        return;
    case Verb::Status:
        print_status();
        return;
    case Verb::Sound:
        synth::choose(c.number);
        printf("%s\n", synth::name(c.number));
        return;
    case Verb::Demo:
        synth::demo(sound);
        printf("demo of %s\n", synth::name(sound));
        return;
    case Verb::Load:
        synth::load_test(c.number == commands::kAll ? synth::kAllSounds : sound,
                         c.notes == commands::kNone ? commands::kMaxNotes : c.notes);
        return;
    case Verb::Stop:
        synth::stop();
        break;
    case Verb::Volume:
        synth::volume(c.number);
        break;
    case Verb::Voices:
        synth::voices(c.number);
        break;
    case Verb::Patch:
#ifdef QSID_UPSTREAM_SOUNDS
        synth::choose_patch(c.number);
        break;
#else
        printf("only in the bench image\n");
        return;
#endif
    }
    printf("ok\n");
}

void task(void *)
{
    char line[commands::kMaxLine];
    size_t length = 0;
    bool too_long = false;
    for (;;) {
        char c;
        if (uart_read_bytes(kConsole, &c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\r' || c == '\n') {
            if (too_long) printf("line too long\n");
            else run(line, length);
            length = 0;
            too_long = false;
        } else if (c == 8 || c == 127) {
            if (length) length--;
        } else if (length < sizeof line) {
            line[length++] = c;
        } else {
            too_long = true;
        }
    }
}

}  // namespace

void start()
{
    if (uart_driver_install(kConsole, 512, 0, 0, nullptr, 0) != ESP_OK) {
        ESP_LOGE("console", "no console");
        return;
    }
    xTaskCreatePinnedToCore(task, "console", 4096, nullptr, kPrioConsole, nullptr, 0);
}

}  // namespace console
