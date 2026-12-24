/*
 * main.cpp
 * Description: starts every part of the main board of the band, then does the slow chores
 * Status: complete for live playing and loops
 * Required: ESP-IDF 5.4
 *
 * The light comes first, because it keeps its last colour through a restart and may be bright.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <atomic>

#include "app.h"
#include "board.h"
#include "crash_trace.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "generated/build_id.h"
#include "name_service.h"
#include "nvs_flash.h"
#include "settings.h"
#include "stage.h"
#include "stats.h"
#include "status_light.h"
#include "storage.h"
#include "usb_midi.h"
#include "web.h"
#include "wifi.h"

namespace app {
namespace {
std::atomic<uint32_t> g_changes{1};
}

void changed() { g_changes++; }
uint32_t change_count() { return g_changes; }
void wake_sound() {}  // there is none on this board

}  // namespace app

extern "C" void app_main()
{
    static const char *const TAG = "main";
    crash_trace::start(QSID_BUILD_ID);
    // What is larger goes to the external memory, 16 KB is the rule of ESP-IDF. Web answers would
    // take the internal memory while they grow. Stacks, queues, the conductor and the buffers of
    // USB ask for internal memory by name, and what they allocate without it is smaller than this.
    heap_caps_malloc_extmem_enable(2048);
    status_light::start(kPinLight);
    ESP_LOGI(TAG, "QuantumBand main board %s, %u KB PSRAM", esp_app_get_description()->version,
             unsigned(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024));
    vTaskPrioritySet(nullptr, kPrioHouse);
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "what was stored could not be read. The band starts from scratch");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    settings::start();
    wifi::start();
    stage::start();
    usb_midi::start();
    name_service::start();
    stats::start();
    const bool web_up = web::start();
    storage::start();  // for the loops. Takes some seconds the first time, and everything else works meanwhile

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        wifi::tick();
        settings::save_if_quiet();
        stage::tick();
        usb_midi::save_if_needed();
        if (web_up) {
            web::keep_if_proven();
        }
        if (web::restart_due()) {
            ESP_LOGI(TAG, "restarting into the new firmware");
            settings::save_if_quiet(true);
            stage::save_at_once();
            esp_restart();
        }
    }
}
