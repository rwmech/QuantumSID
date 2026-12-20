/*
 * main.cpp
 * Description: starts the synth unit, which then plays a quiet chord
 * Status: prototype for sound and load, not yet run on hardware
 * Required: ESP-IDF 5.4.0, AMY (third_party/amy), usb_midi and status_light of host/esp32-web
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#include "board.h"
#include "console.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "soc/soc_caps.h"
#include "status_light.h"
#include "synth.h"
#if SOC_USB_OTG_SUPPORTED
#include "usb_midi.h"
#endif

extern "C" void app_main()
{
    if (kPinLight >= 0) status_light::start(kPinLight);  // first, it may still be bright from before
    esp_err_t err = nvs_flash_init();  // usb_midi remembers there whether a keyboard was seen
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) ESP_LOGW("main", "no settings store: %s", esp_err_to_name(err));
    if (!synth::start()) {
        ESP_LOGE("main", "the synth did not start");
        status_light::error(INT32_MAX / 2);  // days
    }
#if SOC_USB_OTG_SUPPORTED
    usb_midi::start();
#endif
    console::start();
    printf("\nQuantumSID synth unit %s, %d sounds. help lists the commands\n",
           esp_app_get_description()->version, synth::count());
}
