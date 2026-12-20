/*
 * din_out.cpp
 * Description: the 5-pin MIDI OUT socket, 31250 baud on a UART
 * Status: complete, tested on a PC with a made-up UART, not yet run on hardware
 * Required: din_out.h
 *
 * Each message is handed over when the one before has left the pin. The UART has a buffer of 128
 * bytes, and what is in there could not be thinned out any more: that would be 41 ms.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "din_out.h"

#include <atomic>

#include "board.h"
#include "esp_log.h"
#include "esp_private/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace din_out {
namespace {

std::atomic<TaskHandle_t> g_task{nullptr};

void task(void *)
{
    g_task = xTaskGetCurrentTaskHandle();
    for (;;) {
        Message m;
        if (!on_next(m)) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        uart_write_bytes(kDinUart, m.data, m.size);
        uart_wait_tx_done(kDinUart, portMAX_DELAY);
    }
}

}  // namespace

bool start()
{
    uart_config_t conf = {};
    conf.baud_rate = kDinBaud;
    conf.data_bits = UART_DATA_8_BITS;
    conf.parity = UART_PARITY_DISABLE;
    conf.stop_bits = UART_STOP_BITS_1;
    conf.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    conf.source_clk = UART_SCLK_DEFAULT;
    // The driver wants a receive buffer larger than its hardware one, although nothing comes in
    if (uart_driver_install(kDinUart, 256, 0, 0, nullptr, 0) != ESP_OK ||
        uart_param_config(kDinUart, &conf) != ESP_OK ||
        uart_set_pin(kDinUart, kPinDin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK ||
        // Only pulls down, as CA-033 assumes for 3.3 V. gpio_set_direction() would take the pin away
        // from the UART again
        gpio_od_enable(kPinDin) != ESP_OK) {
        ESP_LOGE("din", "the 5-pin socket did not start");
        return false;
    }
    return xTaskCreatePinnedToCore(task, "din_out", 3072, nullptr, kPrioDin, nullptr, kCoreOut) == pdPASS;
}

void wake()
{
    const TaskHandle_t task = g_task;
    if (task) xTaskNotifyGive(task);
}

}  // namespace din_out
