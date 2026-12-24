/*
 * fault_test.cpp
 * Description: crashes and hangs the board on purpose, one way after the other, to try out
 *              crash_trace.cpp and chip_sensor.cpp
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4.0 on an ESP32-S3, and an image built with QSID_FAULT_TEST, which is the
 *           environment mainboard_fault in platformio.ini. It is in no other image
 *
 * Each step comes 90 s after a start, so that the web page can be asked what the one before left, and
 * so that the image is past the 30 s after which it counts as good. Nothing sets a step off from
 * outside. After the last one the board stays on. Without power it begins again from the first. What
 * to expect of each step: tools/crash/README.md
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <iterator>

#include "chip_sensor.h"
#include "crash_trace.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_private/sar_periph_ctrl.h"
#include "esp_private/startup_internal.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/temperature_sensor_ll.h"

extern portMUX_TYPE rtc_spinlock;
extern "C" void xthal_window_spill(void);
extern "C" int16_t __real_temp_sensor_get_raw_value(bool *range_changed);

namespace {

const char *TAG = "fault";
constexpr int kEverySeconds = 90;
constexpr uint32_t kMagic = 0x4641554c;

RTC_NOINIT_ATTR uint32_t g_magic;
RTC_NOINIT_ATTR uint32_t g_step;  // the next one, from 1
RTC_NOINIT_ATTR uint32_t g_early;  // kMagic: crash once in the next start

void __attribute__((noinline)) fault_write()
{
    *reinterpret_cast<volatile uint32_t *>(4) = 0;
}

void __attribute__((noinline)) fault_crash()
{
    fault_write();
    asm volatile("nop");  // or fault_crash() would not be on the way back
}

void __attribute__((noinline)) fault_hang()
{
    portDISABLE_INTERRUPTS();
    for (;;) {
        asm volatile("nop");
    }
}

// What a function finds below its stack pointer is its caller. It leads nowhere here
void __attribute__((noinline)) fault_broken_stack()
{
    xthal_window_spill();
    uint32_t *sp;
    asm volatile("mov %0, a1" : "=r"(sp));
    sp[-4] = 0x82345678;
    sp[-3] = 0x00000005;
    fault_write();
    asm volatile("nop");
}

// The time limit, with a sensor that seems not to answer. Then what the real one does without power
void sensor_that_does_not_answer()
{
    chip_sensor::withhold(true);
    const uint32_t before = chip_sensor::figures().missed;
    for (int i = 0; i < 5; i++) {
        temp_sensor_get_raw_value(nullptr);
    }
    const uint32_t missed = chip_sensor::figures().missed - before;
    chip_sensor::withhold(false);
    portENTER_CRITICAL(&rtc_spinlock);
    temperature_sensor_ll_enable(false);
    SENS.sar_tctrl.tsens_dump_out = 1;
    esp_rom_delay_us(2000);
    const bool ready = SENS.sar_tctrl.tsens_ready;
    SENS.sar_tctrl.tsens_dump_out = 0;
    temperature_sensor_ll_enable(true);
    portEXIT_CRITICAL(&rtc_spinlock);
    ESP_LOGW(TAG, "5 reads of a sensor that does not answer: %u waits, 1 is right. Without power its ready bit is %d",
             unsigned(missed), ready);
}

// The wait that is suspected, if the bit stays off without power
void wait_of_esp_idf()
{
    portENTER_CRITICAL(&rtc_spinlock);
    temperature_sensor_ll_enable(false);
    portEXIT_CRITICAL(&rtc_spinlock);
    __real_temp_sensor_get_raw_value(nullptr);
    portENTER_CRITICAL(&rtc_spinlock);
    temperature_sensor_ll_enable(true);
    portEXIT_CRITICAL(&rtc_spinlock);
    ESP_LOGW(TAG, "the function of ESP-IDF came back, so this is no way to make it hang");
}

void crash_inside()
{
    crash_trace::test(crash_trace::Fault::Inside);
    fault_crash();
}

void crash_and_stay()
{
    crash_trace::test(crash_trace::Fault::Stuck);
    fault_crash();
}

void crash_early()
{
    g_early = kMagic;
    esp_restart();
}

struct Step {
    const char *what;
    int core;
    void (*run)();
};
const Step kSteps[] = {
    {"a sensor that does not answer", 0, sensor_that_does_not_answer},
    {"a write to address 4", 1, fault_crash},
    {"interrupts off for ever", 0, fault_hang},
    {"a crash with a broken stack", 1, fault_broken_stack},
    {"a second crash while the first is stored", 0, crash_inside},
    {"a panic handler that gets stuck", 0, crash_and_stay},
    {"ESP-IDF's wait for a sensor without power", 0, wait_of_esp_idf},
    {"a restart, and a crash early in the start after it", 0, crash_early},
};

void step(void *with)
{
    static_cast<const Step *>(with)->run();
    vTaskDelete(nullptr);
}

void task(void *)
{
    for (;;) {
        ESP_LOGW(TAG, "This image crashes on purpose. Step %u of %u in %d s: %s", unsigned(g_step), unsigned(std::size(kSteps)),
                 kEverySeconds, kSteps[g_step - 1].what);
        vTaskDelay(pdMS_TO_TICKS(kEverySeconds * 1000));
        const Step &now = kSteps[g_step - 1];
        g_step++;
        xTaskCreatePinnedToCore(step, "fault_step", 4096, const_cast<Step *>(&now), 5, nullptr, now.core);
        vTaskDelay(pdMS_TO_TICKS(3000));
        if (g_step > std::size(kSteps)) {
            ESP_LOGW(TAG, "that was the last step");
            vTaskDelete(nullptr);
        }
    }
}

}  // namespace

// In the start of ESP-IDF, before it sets up esp_timer, which has number 101
ESP_SYSTEM_INIT_FN(fault_early, CORE, BIT(0), 50)
{
    if (g_early == kMagic) {
        g_early = 0;
        fault_crash();
    }
    return ESP_OK;
}

// tools/check_wraps.py knows the image by this name
extern "C" void fault_test_image()
{
    if (g_magic != kMagic || g_step < 1 || g_step > std::size(kSteps) + 1) {
        g_magic = kMagic;
        g_step = 1;
    }
    if (g_step <= std::size(kSteps)) {
        xTaskCreatePinnedToCore(task, "fault", 3072, nullptr, 5, nullptr, 0);
    }
}

extern "C" int fault_test_next() { return g_step <= std::size(kSteps) ? g_step : 0; }
