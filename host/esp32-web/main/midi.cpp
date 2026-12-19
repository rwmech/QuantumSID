/*
 * midi.cpp
 * Description: takes MIDI from the keyboard and the web page, applies channel, transpose
 *              and learned controls, and passes it to the module
 * Status: complete
 * Required: link.h, sound.h, ESP-IDF 5.4 (nvs_flash)
 *
 * input() runs inside the USB transfer callback. It must not wait for the module, the
 * web server or flash: notes go straight to the UART buffer, everything slower goes
 * to the sound task as a message.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "midi.h"

#include <string.h>

#include <atomic>

#include "app.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "link.h"
#include "nvs.h"
#include "settings.h"
#include "sound.h"

namespace midi {
namespace {

const char *TAG = "midi";
constexpr uint8_t kNone = 0xff;
constexpr int64_t kLearnTimeoutUs = 60LL * 1000000;

const char *kActionNames[] = {"field", "volume", "next", "previous", "preset", "panic"};

Lock g_lock;
Control g_controls[kMaxControls];
uint8_t g_last_value[kMaxControls];
int g_count = 0;
bool g_learning = false;
Control g_learn = {};
int64_t g_learn_until = 0;
std::atomic<bool> g_unsaved{false};

// What was sent for each held key, so the note-off always matches even if
// transpose changed in between. One table per source.
uint8_t g_held[2][16][128];
bool g_pedal[2][16];

QueueHandle_t g_monitor = nullptr;

struct Stored {
    uint32_t version;
    uint32_t count;
    Control controls[kMaxControls];
};
constexpr uint32_t kStoredVersion = 1;

void load()
{
    nvs_handle_t h;
    if (nvs_open("midi", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    static Stored s;
    size_t len = sizeof s;
    if (nvs_get_blob(h, "controls", &s, &len) == ESP_OK && len == sizeof s &&
        s.version == kStoredVersion && s.count <= kMaxControls) {
        for (uint32_t i = 0; i < s.count; i++) {
            Control c = s.controls[i];
            c.field[sizeof c.field - 1] = 0;
            if (c.action == Action::Preset && c.preset < sound::kFirstSavedId) {
                const int id = sound::factory_id(c.field);  // its place may have moved
                c.preset = id < 0 ? kNoPreset : id;
            }
            if (c.action < Action::Count && c.part < 3 && c.number < 128) {
                g_controls[g_count++] = c;
            }
        }
    }
    nvs_close(h);
}

// True if the message belongs to a learned control and is used up.
bool handle_control(uint8_t status, uint8_t number, uint8_t value)
{
    const uint8_t kind = status & 0xf0;
    const uint8_t channel = (status & 0x0f) + 1;
    const bool is_note = kind == 0x90 || kind == 0x80;
    if (!is_note && kind != 0xb0) {
        return false;
    }
    const bool down = is_note ? (kind == 0x90 && value > 0) : value >= 64;

    Guard g(g_lock);
    if (g_learning) {
        if (esp_timer_get_time() > g_learn_until) {
            g_learning = false;
            app::changed();
        } else if (is_note ? down : true) {
            g_learn.is_note = is_note;
            g_learn.number = number;
            g_learn.channel = channel;
            int slot = -1;
            for (int i = 0; i < g_count; i++) {
                if (g_controls[i].is_note == g_learn.is_note && g_controls[i].number == number &&
                    g_controls[i].channel == channel) {
                    slot = i;
                }
            }
            if (slot < 0 && g_count < kMaxControls) {
                slot = g_count++;
            }
            if (slot >= 0) {
                g_controls[slot] = g_learn;
                g_last_value[slot] = value;
                g_unsaved = true;
            }
            g_learning = false;
            app::changed();
            return true;
        }
    }
    for (int i = 0; i < g_count; i++) {
        const Control &c = g_controls[i];
        if (c.is_note != is_note || c.number != number || c.channel != channel) {
            continue;
        }
        const bool was_down = g_last_value[i] >= 64;
        const uint8_t now = is_note ? (down ? 127 : 0) : value;
        g_last_value[i] = now;
        const bool press = down && !was_down;
        switch (c.action) {
        case Action::Field:
            // A pad flips between the two ends of the range, a knob sweeps it
            if (!is_note || press) {
                sound::control_field(c.part, c.field, value, is_note);
            }
            break;
        case Action::Volume:
            if (!is_note) {
                settings::set(Set::Volume, value * 255 / 127);
            }
            break;
        case Action::NextPreset:
        case Action::PrevPreset:
            if (press) {
                sound::control_step(c.part, c.action == Action::NextPreset ? 1 : -1);
            }
            break;
        case Action::Preset:
            if (press) {
                sound::control_preset(c.part, c.preset);
            }
            break;
        case Action::Panic:
            if (press) {
                panic();
            }
            break;
        default:
            break;
        }
        return true;
    }
    return false;
}

}  // namespace

void start()
{
    memset(g_held, kNone, sizeof g_held);
    g_monitor = xQueueCreate(64, sizeof(Event));
    load();
}

void input(Source src, const uint8_t *msg, int len, int64_t t0)
{
    const uint8_t status = msg[0];
    if (status < 0x80 || status >= 0xf0) {
        return;  // clock, active sensing and other system messages
    }
    const uint8_t d1 = len > 1 ? msg[1] & 0x7f : 0;
    const uint8_t d2 = len > 2 ? msg[2] & 0x7f : 0;
    const Event ev = {static_cast<uint8_t>(src), status, d1, d2};
    xQueueSend(g_monitor, &ev, 0);  // a full monitor loses lines, never notes

    const uint8_t kind = status & 0xf0;
    const uint8_t channel = status & 0x0f;
    const int s = static_cast<int>(src);
    if (src == Source::Usb) {
        const int only = settings::get(Set::MidiChannel);
        const bool release_key = kind == 0x80 || (kind == 0x90 && d2 == 0);
        if (only && channel + 1 != only && !(release_key && g_held[s][channel][d1] != kNone)) {
            return;
        }
        if (handle_control(status, d1, d2)) {
            return;
        }
    }

    switch (kind) {
    case 0x90:
        if (d2 > 0) {
            const int shift = src == Source::Usb ? settings::get(Set::Transpose) : 0;
            const int note = d1 + shift;
            if (note < 0 || note > 127) {
                return;
            }
            if (g_held[s][channel][d1] != kNone && g_held[s][channel][d1] != note) {
                modlink::midi(0x80 | channel, g_held[s][channel][d1], 0, t0);
            }
            g_held[s][channel][d1] = note;
            modlink::midi(status, note, d2, t0);
            return;
        }
        [[fallthrough]];  // a note-on with velocity 0 is a note-off
    case 0x80:
        if (g_held[s][channel][d1] != kNone) {
            modlink::midi(0x80 | channel, g_held[s][channel][d1], d2, t0);
            g_held[s][channel][d1] = kNone;
        }
        return;
    case 0xb0:
        if (d1 == 64) {
            g_pedal[s][channel] = d2 >= 64;
        } else if (d1 == 120 || d1 == 123) {
            memset(g_held[s][channel], kNone, 128);
        }
        modlink::midi(status, d1, d2, t0);
        return;
    case 0xc0:
        // The preset list lives on this board, so the module never sees this one
        sound::control_program(channel + 1, d1);
        return;
    case 0xe0:
        modlink::midi(status, d1, d2, t0);
        return;
    default:
        return;  // aftertouch: the module has no use for it
    }
}

void panic()
{
    memset(g_held, kNone, sizeof g_held);
    memset(g_pedal, 0, sizeof g_pedal);
    modlink::panic();
}

void release(Source src)
{
    const int s = static_cast<int>(src);
    const int64_t t0 = esp_timer_get_time();
    for (int ch = 0; ch < 16; ch++) {
        if (g_pedal[s][ch]) {
            g_pedal[s][ch] = false;
            modlink::midi(0xb0 | ch, 64, 0, t0);
        }
        for (int n = 0; n < 128; n++) {
            if (g_held[s][ch][n] != kNone) {
                modlink::midi(0x80 | ch, g_held[s][ch][n], 0, t0);
                g_held[s][ch][n] = kNone;
            }
        }
    }
}

size_t drain(Event *out, size_t max)
{
    size_t n = 0;
    while (n < max && xQueueReceive(g_monitor, &out[n], 0) == pdTRUE) {
        n++;
    }
    return n;
}

void learn(const Control &what)
{
    {
        Guard g(g_lock);
        g_learn = what;
        if (what.action == Action::Preset) {
            g_learn.field[0] = 0;
            sound::factory_name(what.preset, g_learn.field, sizeof g_learn.field);
        }
        g_learn_until = esp_timer_get_time() + kLearnTimeoutUs;
        g_learning = true;
    }
    app::changed();
}

void stop_learning()
{
    {
        Guard g(g_lock);
        g_learning = false;
    }
    app::changed();
}

bool learning()
{
    Guard g(g_lock);
    if (g_learning && esp_timer_get_time() > g_learn_until) {
        g_learning = false;
    }
    return g_learning;
}

bool remove(int index)
{
    {
        Guard g(g_lock);
        if (index < 0 || index >= g_count) {
            return false;
        }
        for (int i = index; i + 1 < g_count; i++) {
            g_controls[i] = g_controls[i + 1];
            g_last_value[i] = g_last_value[i + 1];
        }
        g_count--;
        g_unsaved = true;
    }
    app::changed();
    return true;
}

const char *action_name(Action a)
{
    return a < Action::Count ? kActionNames[static_cast<int>(a)] : "";
}

bool action_from_name(const char *name, Action &a)
{
    for (int i = 0; i < static_cast<int>(Action::Count); i++) {
        if (strcmp(name, kActionNames[i]) == 0) {
            a = static_cast<Action>(i);
            return true;
        }
    }
    return false;
}

void to_json(Json &j, const char *key)
{
    j.obj(key);
    j.flag("learning", learning());
    j.arr("controls");
    Guard g(g_lock);
    for (int i = 0; i < g_count; i++) {
        const Control &c = g_controls[i];
        j.obj().flag("note", c.is_note).num("number", c.number).num("channel", c.channel);
        j.str("action", action_name(c.action)).num("part", c.part);
        j.num("preset", c.preset).str("field", c.field).end_obj();
    }
    j.end_arr().end_obj();
}

void save_if_needed()
{
    if (!g_unsaved.exchange(false)) {
        return;
    }
    static Stored s;
    {
        Guard g(g_lock);
        memset(&s, 0, sizeof s);
        s.version = kStoredVersion;
        s.count = g_count;
        memcpy(s.controls, g_controls, sizeof(Control) * g_count);
    }
    nvs_handle_t h;
    bool ok = false;
    if (nvs_open("midi", NVS_READWRITE, &h) == ESP_OK) {
        ok = nvs_set_blob(h, "controls", &s, sizeof s) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    if (!ok) {
        ESP_LOGE(TAG, "learned controls were not saved");
    }
}

}  // namespace midi
