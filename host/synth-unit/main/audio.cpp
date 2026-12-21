/*
 * audio.cpp
 * Description: renders AMY on both cores and sends it to the amplifier over I2S
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (driver/i2s_std.h), AMY, started by engine::start()
 *
 * The order of the calls is the one of esp_fill_audio_buffer_task() and esp_render_task() in
 * AMY's i2s.c (MIT, Brian Whitman and Daniel P. W. Ellis), which Tulip runs on the same chip.
 * It is written anew here for three things AMY does not offer: the load of each core, the count
 * of missed blocks, and a volume that reaches true silence.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "audio.h"

#include <stdlib.h>

#include <atomic>

#include "board.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/i2s_ll.h"

extern "C" {
#include "amy.h"  // last, it defines true and false
}

namespace audio {
namespace {

const char *TAG = "audio";
// Blocks waiting in front of the amplifier. Each one adds 5.8 ms between key and sound, and
// with fewer a late block is heard sooner. AMY has 6.
constexpr int kDmaBlocks = 3;
static_assert(kBlock == AMY_BLOCK_SIZE && kRate == AMY_SAMPLE_RATE, "AMY was built for another block");

i2s_chan_handle_t g_tx;
TaskHandle_t g_helper;
SemaphoreHandle_t g_helper_done;
uint32_t g_helper_us;  // written before g_helper_done is given, read after it is taken
int32_t g_out[kBlock * 2];

std::atomic<int> g_gain{0};  // 0 to 65535
std::atomic<bool> g_mute{false};
std::atomic<bool> g_quiet{false};
std::atomic<int> g_level{0};
std::atomic<uint32_t> g_missed{0};
volatile bool g_sending = false;  // I2S0 has its clock

struct Sum {
    uint32_t blocks, worst;
    uint64_t core0, core1, total;
};
portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
Sum g_sum = {};

// Every block was sent and no new one had come: the amplifier gets silence now
bool IRAM_ATTR on_missed(i2s_chan_handle_t, i2s_event_data_t *, void *)
{
    g_missed.fetch_add(1, std::memory_order_relaxed);
    return false;
}

// Core 0: the first half of the oscillators
void helper_task(void *)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const int64_t t = esp_timer_get_time();
        amy_render(0, AMY_OSCS / 2, 1);
        g_helper_us = esp_timer_get_time() - t;
        xSemaphoreGive(g_helper_done);
    }
}

// Both channels get the same, whichever of them the amplifier listens to
void to_output(const int16_t *block)
{
    static int gain = 0;
    const int target = g_mute || g_quiet ? 0 : g_gain.load();
    const int from = gain, change = target - from;
    int peak = 0;
    for (int i = 0; i < kBlock; i++) {
        const int both = block[2 * i] + block[2 * i + 1];  // 17 bits
        const int now = from + change * (i + 1) / kBlock;  // at most 65535 * 256, fits
        g_out[2 * i] = g_out[2 * i + 1] = (both >> 1) * now;
        if (abs(both) > peak) peak = abs(both);
    }
    gain = target;
    g_level = peak >> 8 > 255 ? 255 : peak >> 8;
}

// Core 1: the other half, the effects and the mix
void fill_task(void *)
{
    for (;;) {
        const int64_t start = esp_timer_get_time();
        amy_grab_render_lock();
        amy_execute_deltas();
        xTaskNotifyGive(g_helper);
        amy_render(AMY_OSCS / 2, AMY_OSCS, 0);
        const int64_t mine = esp_timer_get_time();
        xSemaphoreTake(g_helper_done, portMAX_DELAY);
        const int64_t both = esp_timer_get_time();
        const uint32_t helper = g_helper_us;
        const int16_t *block = amy_fill_buffer();
        amy_release_render_lock();
        to_output(block);
        const int64_t end = esp_timer_get_time();
        const uint32_t total = end - start;

        portENTER_CRITICAL(&g_lock);
        g_sum.blocks++;
        g_sum.core0 += helper;
        g_sum.core1 += total - static_cast<uint32_t>(both - mine);
        g_sum.total += total;
        if (total > g_sum.worst) g_sum.worst = total;
        portEXIT_CRITICAL(&g_lock);

        size_t written;
        i2s_channel_write(g_tx, g_out, sizeof g_out, &written, portMAX_DELAY);
        // Too much to do and no pause in the write: without this the rest of the board would
        // never get a turn, the console that can stop it included
        if (total >= kBlockUs && esp_timer_get_time() - end < 150) vTaskDelay(1);
    }
}

bool start_i2s()
{
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = kDmaBlocks;
    chan.dma_frame_num = kBlock;
    chan.auto_clear_after_cb = true;  // silence when a block is missing, not the last one again
    i2s_std_config_t std = {};
    std.clk_cfg.sample_rate_hz = kRate;
    std.clk_cfg.clk_src = I2S_CLK_SRC_DEFAULT;
    std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    std.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    std.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    std.gpio_cfg.bclk = kPinBclk;
    std.gpio_cfg.ws = kPinLrclk;
    std.gpio_cfg.dout = kPinDin;
    std.gpio_cfg.din = I2S_GPIO_UNUSED;
    i2s_event_callbacks_t events = {};
    events.on_send_q_ovf = on_missed;
    return i2s_new_channel(&chan, &g_tx, nullptr) == ESP_OK &&
           i2s_channel_init_std_mode(g_tx, &std) == ESP_OK &&
           i2s_channel_register_event_callback(g_tx, &events, nullptr) == ESP_OK &&
           i2s_channel_enable(g_tx) == ESP_OK;
}

}  // namespace

// After a crash the DMA would play the last 17 ms over and over until the restart, because nothing
// refills or clears them any more. Shutdown handlers do not run then, so the linker puts this in
// front of ESP-IDF's panic handler (see CMakeLists.txt). Without its clock the amplifier should go quiet.
// One register and no flash, since a crash can come at any time.
extern "C" void __real_esp_panic_handler(void *info);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(void *info)
{
    if (audio::g_sending) i2s_ll_tx_stop(&I2S0);
    __real_esp_panic_handler(info);
}

bool start()
{
    g_helper_done = xSemaphoreCreateBinary();
    if (!g_helper_done || !start_i2s()) {
        ESP_LOGE(TAG, "I2S did not start");
        return false;
    }
    g_sending = true;
    // Stack sizes are AMY's
    return xTaskCreatePinnedToCore(helper_task, "audio0", 12 * 1024, nullptr, kPrioAudio, &g_helper, 0) == pdPASS &&
           xTaskCreatePinnedToCore(fill_task, "audio1", 16 * 1024, nullptr, kPrioAudio, nullptr, 1) == pdPASS;
}

void volume(int percent)
{
    if (percent < 0 || percent > 100) return;
    g_gain = static_cast<int>(65535ll * percent * percent / 10000);  // squared, as the ear hears it
}

void mute(bool on) { g_mute = on; }
void quiet(bool on) { g_quiet = on; }

Stats take()
{
    portENTER_CRITICAL(&g_lock);
    const Sum sum = g_sum;
    g_sum = {};
    portEXIT_CRITICAL(&g_lock);
    Stats s = {};
    s.blocks = sum.blocks;
    s.missed = g_missed.exchange(0);
    if (!sum.blocks) return s;
    s.core0_us = sum.core0 / sum.blocks;
    s.core1_us = sum.core1 / sum.blocks;
    s.average_us = sum.total / sum.blocks;
    s.worst_us = sum.worst;
    return s;
}

int level() { return g_level; }

}  // namespace audio
