/*
 * stats.cpp
 * Description: reads the figures for the Stats tab, see stats.h
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4 (esp_driver_tsens, esp_hw_support, spi_flash), FreeRTOS run time stats
 *
 * The sensor is the one that the Wi-Fi uses for its own calibration. ESP-IDF counts its users, and
 * chip_sensor.cpp lets one read at a time and for a limited time, so the two do not get in each
 * other's way. The range of -10 to 80 degrees is the most precise one.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "stats.h"

#include <math.h>

#include "board.h"
#include "chip_sensor.h"
#include "driver/temperature_sensor.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "health.h"
#include "util.h"
#include "web.h"
#include "wifi.h"

#ifdef QSID_MAIN_BOARD
#include "loop_task.h"
#include "stage.h"
#else
#include "lengths.h"
#include "link.h"
#include "unit.h"
#endif

#if !CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
#error "The sdkconfig of this environment is older than sdkconfig.defaults. Delete it and build again, see README.md"
#endif

namespace stats {
namespace {

const char *TAG = "stats";
// The tasks of this firmware and the busiest of ESP-IDF, by name, so no two may share one. Those
// a board does not have are left out
const char *const kTasks[] = {"main",  "usb_lib", "usb_midi", "radio",   "loops",   "errand", "errand2",
                              "band",  "link",    "link_rx",  "sound",   "player",  "lengths", "name",
                              "light", "httpd",   "tiT",      "wifi",    "sys_evt"};

// Each with what its stack never used since the start, in bytes, so that a stack can be made as
// small as it may, with a margin of 1 KB at least. Not with uxTaskGetSystemState(), which measures
// every stack inside the kernel's critical section and so holds up both cores, keys too. Here
// only the look for the name is in there, and the measuring is not
void stacks(Json &j)
{
    j.arr("stacks");
    for (const char *name : kTasks) {
        if (TaskHandle_t t = xTaskGetHandle(name)) {
            j.obj().str("task", name).num("free", uxTaskGetStackHighWaterMark(t)).end_obj();
        }
    }
    j.end_arr();
}

temperature_sensor_handle_t g_sensor = nullptr;

#ifndef QSID_MAIN_BOARD
const char *module_reason(uint8_t start)
{
    switch (start) {
    case qsid::START_NORMAL:
        return "";
    case qsid::START_AUDIO_HUNG:
    case qsid::START_HUNG:
        return "hang";
    default:
        return "crash";
    }
}

#endif

// In tenths of a degree, as the module does. Null where there is no reading.
void temperature(Json &j, bool known, int tenths)
{
    if (known) {
        j.num("temperature", tenths);
    } else {
        j.null("temperature");
    }
}

#ifndef QSID_MAIN_BOARD
void module_json(Json &j)
{
    qsid::Board b = {};
    const ModuleFigures::State state = modlink::figures(b);
    j.obj("module").flag("tooOld", state == ModuleFigures::State::TooOld);
    j.flag("known", state == ModuleFigures::State::Known);
    if (state == ModuleFigures::State::Known) {
        j.num("chip", b.chip).num("revision", b.revision).num("cores", b.cores).num("hz", b.clock_hz);
        temperature(j, b.temperature_x10 != qsid::kNoTemperature, b.temperature_x10);
        j.num("worst", b.worst_load).num("uptime", b.uptime_s).str("restart", module_reason(b.last_start));
        j.num("lineErrors", b.line_errors).num("lostBytes", b.lost_bytes);
    }
    j.end_obj();
}
#endif

}  // namespace

void start()
{
    temperature_sensor_config_t conf = {};
    conf.range_min = -10;
    conf.range_max = 80;
    conf.clk_src = TEMPERATURE_SENSOR_CLK_SRC_DEFAULT;
    esp_err_t err = temperature_sensor_install(&conf, &g_sensor);
    if (err == ESP_OK) {
        err = temperature_sensor_enable(g_sensor);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no chip temperature: %s", esp_err_to_name(err));
        g_sensor = nullptr;
    }
}

// Only the web server's task comes here, so nothing needs a lock.
void to_json(Json &j)
{
    j.obj();
#ifdef QSID_MAIN_BOARD
    stage::radio_json(j);
#else
    module_json(j);
#endif

    j.obj("board");
    esp_chip_info_t chip = {};
    esp_chip_info(&chip);
    j.num("revision", chip.revision).num("cores", chip.cores);
    j.num("hz", esp_rom_get_cpu_ticks_per_us() * 1000000LL);
    uint32_t flash = 0;
    if (esp_flash_get_size(nullptr, &flash) == ESP_OK) {
        j.num("flash", flash);
    }
    static CoreLoad load[portNUM_PROCESSORS];
    j.arr("load");
    for (int core = 0; core < portNUM_PROCESSORS; core++) {
        uint32_t spare = ulTaskGetIdleRunTimeCounterForCore(core);
#ifndef QSID_MAIN_BOARD
        spare += core == kCoreWeb ? lengths::run_time() : 0;
#endif
        j.num(load[core].percent(esp_timer_get_time(), spare));
    }
    j.end_arr();
    float celsius = 0;
    const bool known = g_sensor && temperature_sensor_get_celsius(g_sensor, &celsius) == ESP_OK &&
                       !chip_sensor::figures().stale;
    temperature(j, known, static_cast<int>(lroundf(celsius * 10)));
    j.num("heap", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    j.num("heapLow", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    // Without the 32 KB that ESP-IDF keeps back for DMA, the radio and new tasks. Once these are used
    // up, everything that asks by malloc() goes outside or fails. See main_board/README.md, "Memory while a page loads"
    constexpr uint32_t kPlain = MALLOC_CAP_INTERNAL | MALLOC_CAP_DEFAULT;
    j.num("heapPlain", heap_caps_get_free_size(kPlain)).num("heapPlainLow", heap_caps_get_minimum_free_size(kPlain));
    web::stats_json(j);
    j.num("psram", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    j.num("psramTotal", heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
    j.num("psramLow", heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    stacks(j);
    j.num("uptime", esp_timer_get_time() / 1000000);
    health::json(j);
    j.num("hotspotDevices", wifi::hotspot_devices());  // -1 while it is off
#ifdef QSID_MAIN_BOARD
    j.num("playing", stage::playing());  // tools/bench/page_heap.py asks before it restarts the board
    j.num("hotspotRoom", wifi::hotspot_room());
    j.num("slowestKey", stage::slowest_key_us());
    j.num("keyLockWait", stage::key_wait_us()).num("radioLockHold", stage::radio_hold_us());
    j.num("latestLoop", loops::latest_us()).num("loopStack", loops::stack_left());
    j.end_obj();
#else
    j.end_obj();
    lengths::stats_json(j, "lengths");
    unit::stats_json(j, "radio");
#endif
    j.end_obj();
}

}  // namespace stats
