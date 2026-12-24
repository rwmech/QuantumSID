/*
 * main.cpp
 * Description: starts the MIDI bridge, then does the slow chores
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4.0, unit, wifi, name_service, status_light and text of host/esp32-web
 *
 * The gear works before the Wi-Fi is up. On Solo the bridge has a hotspot of its own with a small
 * page for updates. In a band it is on the hotspot of the main board, which plays it by radio.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#include <atomic>

#include "app.h"
#include "band_radio.h"
#include "board.h"
#include "console.h"
#include "crash_trace.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gear.h"
#include "generated/build_id.h"
#include "keeper.h"
#include "member.h"
#include "name_service.h"
#include "nvs_flash.h"
#include "status_light.h"
#include "unit.h"
#include "web.h"
#include "wifi.h"

// What the shared code of a unit asks of every instrument
namespace app {
namespace {
std::atomic<uint32_t> g_changes{1};
}

void changed() { g_changes++; }
uint32_t change_count() { return g_changes; }

}  // namespace app

namespace {

const char *TAG = "main";

Member g_member;
Keeper g_keeper;

void start_nvs()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "settings could not be read and start from scratch");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

}  // namespace

extern "C" void app_main()
{
    crash_trace::start(QSID_BUILD_ID);
    status_light::start(kPinLight);  // first, it may still be bright from before
    // What is larger goes to the external memory. Stacks, the radio and DMA ask for internal by name
    heap_caps_malloc_extmem_enable(2048);
    vTaskPrioritySet(nullptr, kPrioHouse);
    start_nvs();
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    gear::listen(band_radio::wake);  // what the band asked for from the gear goes out at once, not with the next round
    gear::start();
    console::start();
    g_keeper.load();
    g_member.look(esp_timer_get_time());
    wifi::start(unit::network(g_member, g_keeper));
    unit::start();
    name_service::start();
    const bool web_up = web::start();
    printf("\nQuantumSID MIDI bridge %s. help lists the commands\n", esp_app_get_description()->version);

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (g_member.look(esp_timer_get_time())) {
            unit::introduce();  // other gear, or none: the main board shows its name
        }
        unit::tick();
        wifi::tick();
        if (web_up) {
            web::keep_if_proven();
        }
        if (web::restart_due()) {
            ESP_LOGI(TAG, "restarting into the new firmware");
            gear::release();
            vTaskDelay(pdMS_TO_TICKS(50));  // for the ends to get out to the gear
            esp_restart();
        }
    }
}
