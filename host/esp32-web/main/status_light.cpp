/*
 * status_light.cpp
 * Description: the RGB light on the board: idle, notes, a beat, looking for the band, errors
 * Status: complete, not yet run on hardware
 * Required: light_mix.h, ESP-IDF 5.4 (esp_driver_rmt)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "status_light.h"

#include <atomic>

#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "light_mix.h"

namespace status_light {
namespace {

const char *TAG = "light";
constexpr uint32_t kStepMs = 20;
constexpr uint32_t kAgainMs = 1000;  // the same colour again, in case a spike changed it

rmt_channel_handle_t g_channel = nullptr;
rmt_encoder_handle_t g_encoder = nullptr;
std::atomic<bool> g_works{false};

// Moments are milliseconds since the start, 0 for never
std::atomic<int> g_percent{light::kStartPercent};
std::atomic<uint32_t> g_levels{0};  // the three of them in one word, so they belong together
std::atomic<uint32_t> g_levels_at{0}, g_note_at{0}, g_beat_at{0}, g_error_until{0};
std::atomic<bool> g_bar{false}, g_looking{false}, g_dark{false};

uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000) + 1; }

uint32_t since(uint32_t now, uint32_t then)
{
    if (then == 0) {
        return light::kNever;
    }
    return now - then < UINT32_MAX / 2 ? now - then : 0;  // it may have happened just after `now`
}

void show(light::Colour c)
{
    static uint8_t bytes[3];  // the driver reads it after we are back
    if (rmt_tx_wait_all_done(g_channel, 10) != ESP_OK) {
        return;
    }
    bytes[0] = c.green;
    bytes[1] = c.red;
    bytes[2] = c.blue;
    const rmt_transmit_config_t once = {};
    rmt_transmit(g_channel, g_encoder, bytes, sizeof bytes, &once);
}

void light_task(void *)
{
    light::Colour shown = {};
    uint32_t shown_at = now_ms();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kStepMs));
        const uint32_t now = now_ms();
        const uint32_t levels = g_levels, until = g_error_until;
        light::Now n;
        n.percent = g_dark ? 0 : g_percent.load();
        n.error = until != 0 && static_cast<int32_t>(until - now) > 0;
        n.looking = g_looking;
        for (int i = 0; i < 3; i++) {
            n.level[i] = static_cast<uint8_t>(levels >> 8 * i);
        }
        n.levels_ago = since(now, g_levels_at);
        n.flash_ago = since(now, g_note_at);
        n.beat_ago = since(now, g_beat_at);
        n.bar = g_bar;
        n.clock = now;
        const light::Colour c = light::mix(n);
        if (!(c == shown) || now - shown_at >= kAgainMs) {
            show(c);
            shown = c;
            shown_at = now;
        }
    }
}

// Before a restart. The task sends the dark colour, so that two never send at once.
void go_dark()
{
    g_dark = true;
    vTaskDelay(pdMS_TO_TICKS(2 * kStepMs + 5));
}

}  // namespace

void start(int pin)
{
    rmt_tx_channel_config_t channel = {};
    channel.gpio_num = static_cast<gpio_num_t>(pin);
    channel.clk_src = RMT_CLK_SRC_DEFAULT;
    channel.resolution_hz = 10000000;
    channel.mem_block_symbols = 64;
    channel.trans_queue_depth = 1;
    rmt_bytes_encoder_config_t bits = {};  // 0.4 and 0.8 microseconds, as a WS2812 wants them
    bits.bit0.duration0 = 4;
    bits.bit0.level0 = 1;
    bits.bit0.duration1 = 8;
    bits.bit1.duration0 = 8;
    bits.bit1.level0 = 1;
    bits.bit1.duration1 = 4;
    bits.flags.msb_first = 1;
    if (rmt_new_tx_channel(&channel, &g_channel) != ESP_OK || rmt_new_bytes_encoder(&bits, &g_encoder) != ESP_OK ||
        rmt_enable(g_channel) != ESP_OK) {
        ESP_LOGW(TAG, "the light on GPIO %d does not work", pin);
        return;
    }
    show({});
    if (xTaskCreate(light_task, "light", 2560, nullptr, tskIDLE_PRIORITY + 2, nullptr) == pdPASS) {
        g_works = true;
        esp_register_shutdown_handler(go_dark);
    }
}

void brightness(int percent) { g_percent = percent; }
bool on() { return g_works && g_percent > 0; }

void levels(uint8_t green, uint8_t blue, uint8_t amber)
{
    g_levels = green | blue << 8 | amber << 16;
    g_levels_at = now_ms();
}

void idle() { g_levels_at = 0; }
void note() { g_note_at = now_ms(); }

void beat(bool bar)
{
    g_bar = bar;
    g_beat_at = now_ms();
}

void looking(bool yes) { g_looking = yes; }
void error(uint32_t ms) { g_error_until = now_ms() + ms; }

}  // namespace status_light
