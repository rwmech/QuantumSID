/*
 * main.cpp
 * Description: starts every part of the web player and MIDI host, then does the slow chores
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4
 *
 * The order matters. The keyboard works before Wi-Fi and the tune storage are up, and the
 * storage comes last because preparing it on the very first start takes several seconds.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <atomic>

#include "app.h"
#include "board.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "library.h"
#include "link.h"
#include "midi.h"
#include "name_service.h"
#include "nvs_flash.h"
#include "player.h"
#include "profiles.h"
#include "settings.h"
#include "sound.h"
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
void wake_sound() { sound::wake(); }

}  // namespace app

namespace {

const char *TAG = "main";
// A new firmware that runs this long and can be reached is kept. One that nobody can reach
// any more could not be replaced from the page either.
constexpr int64_t kProvenUs = 30000000;

void start_nvs()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "settings could not be read and start from scratch. Tunes are not affected.");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

}  // namespace

extern "C" void app_main()
{
    const esp_app_desc_t *me = esp_app_get_description();
    ESP_LOGI(TAG, "QuantumSID web player %s, %u KB PSRAM", me->version,
             unsigned(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024));
    vTaskPrioritySet(nullptr, kPrioHouse);
    start_nvs();
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    settings::start();
    sound::start();
    midi::start();
    player::start();
    modlink::start();
    usb_midi::start();
    wifi::start();
    name_service::start();
    const bool web_up = web::start();
    storage::start();
    sound::load_saved();
    profiles::start();  // before the tunes, reading 2000 of them takes a while
    library::start();

    bool proven = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(200));
        wifi::tick();
        settings::save_if_quiet();
        midi::tick();
        profiles::tick();
        usb_midi::save_if_needed();
        storage::count_after_change(library::serial() + sound::presets_serial());
        if (!proven && web_up && wifi::reachable() && esp_timer_get_time() > kProvenUs) {
            proven = true;
            esp_ota_mark_app_valid_cancel_rollback();
        }
        if (web::restart_due()) {
            ESP_LOGI(TAG, "restarting into the new firmware");
            settings::save_if_quiet(true);
            profiles::save_at_once();
            esp_restart();
        }
    }
}
