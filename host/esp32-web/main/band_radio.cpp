/*
 * band_radio.cpp
 * Description: ESP-NOW for the band, beside the Wi-Fi that runs already. For main boards and units
 * Status: complete, not yet run on hardware
 * Required: band_outbox.h, common/band_protocol.h, ESP-IDF 5.4 (esp_wifi, esp_timer)
 *
 * Driven like examples/wifi/espnow of ESP-IDF: the two callbacks run in the Wi-Fi task and only
 * fill a queue, and the next message goes out after the callback of the one before.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_radio.h"

#include <string.h>

#include <algorithm>
#include <atomic>
#include <new>

#include "band_outbox.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace band_radio {
namespace {

const char *TAG = "radio";
constexpr int kQueue = 24;
constexpr int kKept = 4;  // places in it that frames leave free, for Sent and Wake

QueueHandle_t g_queue = nullptr;
Outbox *g_out = nullptr;
Peers g_peers;
wifi_interface_t g_from = WIFI_IF_STA;
std::atomic<bool> g_on{false};
std::atomic<bool> g_awake{false};  // a Wake is in the queue, and one is enough
std::atomic<uint32_t> g_words{0};  // how often the radio said how a frame went, since start()

struct {
    std::atomic<uint32_t> sent, confirmed, failed, to_all, received, dropped, refused, silent, full;
} g_count;

// In the Wi-Fi task ------------------------------------------------------------------------

void received(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (!info || !data || len <= 0 || len > static_cast<int>(band::kMaxFrame)) {
        return;
    }
    // Everything that uses ESP-NOW nearby comes by here, and only what may be ours gets a place
    if (static_cast<size_t>(len) < band::kHeaderSize + 2 || data[0] != 'Q' || data[1] != 'B') {
        return;
    }
    g_count.received++;
    if (uxQueueSpacesAvailable(g_queue) <= kKept) {
        g_count.dropped++;
        return;
    }
    Event e;
    e.kind = Event::Frame;
    e.to_all = memcmp(info->des_addr, kEverybody, 6) == 0;
    e.arrived = false;
    memcpy(e.peer, info->src_addr, 6);
    e.len = static_cast<uint8_t>(len);
    e.rssi = info->rx_ctrl ? static_cast<int8_t>(info->rx_ctrl->rssi) : 0;
    e.at = esp_timer_get_time();
    memcpy(e.data, data, len);
    if (xQueueSend(g_queue, &e, 0) != pdTRUE) {
        g_count.dropped++;
    }
}

void sent(const uint8_t *to, esp_now_send_status_t status)
{
    const uint32_t word = ++g_words;  // counted before anything can be lost, see Outbox::about()
    if (!to) {
        return;
    }
    Event e;
    e.word = word;
    e.kind = Event::Sent;
    e.to_all = memcmp(to, kEverybody, 6) == 0;
    e.arrived = status == ESP_NOW_SEND_SUCCESS;
    memcpy(e.peer, to, 6);
    e.len = 0;
    e.rssi = 0;
    e.at = esp_timer_get_time();
    xQueueSend(g_queue, &e, 0);  // if that is lost, Outbox::overdue() ends the wait
}

// In the task that owns the radio ------------------------------------------------------------

bool introduce(const uint8_t to[6])
{
    uint8_t gone[6];
    bool full;
    if (g_peers.use(to, gone, full)) {
        return true;
    }
    if (full) {
        esp_now_del_peer(gone);
    }
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, to, 6);
    peer.ifidx = g_from;  // channel 0 is the one the Wi-Fi is on
    esp_err_t err = esp_now_add_peer(&peer);
    if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) {
        g_peers.forget(to);
        ESP_LOGW(TAG, "new peer: %s", esp_err_to_name(err));
        return false;
    }
    // 1 Mbit/s is what it starts with. Eight units asked four times a second would take 7 % of
    // the air with that.
    esp_now_rate_config_t rate = {};
    rate.phymode = WIFI_PHY_MODE_11G;
    rate.rate = WIFI_PHY_RATE_6M;
    err = esp_now_set_peer_rate_config(to, &rate);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "rate: %s", esp_err_to_name(err));  // it works at 1 Mbit/s too
    }
    return true;
}

// The one in the air is done with. True if e tells the owner.
bool land(bool arrived, Event &e)
{
    const Outbox::Item &i = g_out->current();
    const bool tell = !i.to_all();
    if (tell) {
        memcpy(e.peer, i.to, 6);
        e.kind = Event::Sent;
        e.arrived = arrived;
        e.to_all = false;
        e.len = 0;
    }
    g_out->done();
    return tell;
}

// Gives the next one to the radio. True if e tells the owner that it did not even take it.
bool pump(Event &e)
{
    while (const Outbox::Item *i = g_out->take(esp_timer_get_time())) {
        const esp_err_t err = introduce(i->to) ? esp_now_send(i->to, i->frame, i->len) : ESP_FAIL;
        if (err == ESP_OK) {
            g_out->took();  // its word may be in the queue already, which is read after this
            return false;
        }
        g_count.full += err == ESP_ERR_ESPNOW_NO_MEM;
        g_count.refused++;
        if (land(false, e)) {
            e.at = esp_timer_get_time();
            return true;
        }
    }
    return false;
}

}  // namespace

bool start(Role role)
{
    if (g_on) {
        return true;
    }
    if (!g_queue) {
        g_queue = xQueueCreate(kQueue, sizeof(Event));
    }
    if (!g_out) {
        void *room = heap_caps_malloc(sizeof(Outbox), MALLOC_CAP_SPIRAM);
        g_out = room ? new (room) Outbox : nullptr;
    }
    if (!g_queue || !g_out) {
        ESP_LOGE(TAG, "no memory");
        return false;
    }
    g_from = role == Role::Main ? WIFI_IF_AP : WIFI_IF_STA;
    g_out->clear();
    g_words = 0;  // the callback is not registered yet
    g_peers.clear();
    xQueueReset(g_queue);
    g_awake = false;
    esp_err_t err = esp_now_init();
    if (err == ESP_OK) {
        err = esp_now_register_recv_cb(received);
    }
    if (err == ESP_OK) {
        err = esp_now_register_send_cb(sent);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ESP-NOW: %s", esp_err_to_name(err));
        esp_now_deinit();
        return false;
    }
    g_on = true;
    return true;
}

void stop()
{
    if (g_on.exchange(false)) {
        esp_now_unregister_recv_cb();
        esp_now_unregister_send_cb();
        esp_now_deinit();
    }
}

bool on() { return g_on; }

bool next(Event &e, uint32_t wait_ms)
{
    if (!g_on) {
        vTaskDelay(std::max<TickType_t>(pdMS_TO_TICKS(wait_ms), 1));
        return false;
    }
    const int64_t until = esp_timer_get_time() + wait_ms * 1000LL;
    for (;;) {
        if (g_out->overdue(esp_timer_get_time())) {
            g_count.silent++;
            if (land(false, e)) {
                e.at = esp_timer_get_time();
                return true;
            }
        }
        if (pump(e)) {
            return true;
        }
        // Not longer than it takes to give up the one in the air
        int64_t left = until - esp_timer_get_time();
        left = g_out->flying() ? std::min(left, Outbox::kOverdueUs) : left;
        // At least one, or the last part of a millisecond would go by in circles
        const TickType_t ticks = left > 0 ? std::max<TickType_t>(pdMS_TO_TICKS(left / 1000), 1) : 0;
        if (xQueueReceive(g_queue, &e, ticks) == pdTRUE) {
            if (e.kind == Event::Wake) {
                g_awake = false;  // before the owner looks for what is new, so that none is missed
                return false;
            }
            if (e.kind == Event::Frame) {
                return true;
            }
            // Every word counts here, late ones too, and nothing else does: RadioWatch takes both
            // figures as the sign that the radio works
            if (!e.to_all) {
                (e.arrived ? g_count.confirmed : g_count.failed)++;
            }
            // Only the word about the one in the air lands it. One about a frame given up as
            // overdue can come after all, and is not about the next one (Outbox::about()).
            if (g_out->about(e.word, e.peer) && land(e.arrived, e)) {
                return true;
            }
        } else if (esp_timer_get_time() >= until) {
            return false;
        }
    }
}

void wake()
{
    static const Event kWake = {Event::Wake, false, false, {}, 0, 0, 0, {}, 0};
    if (g_on && !g_awake.exchange(true) && xQueueSend(g_queue, &kWake, 0) != pdTRUE) {
        g_awake = false;  // the queue is full, so next() is about to return anyway
    }
}

bool send(const uint8_t to[6], const uint8_t *frame, size_t len)
{
    if (!g_on || !g_out->add(to, frame, len)) {
        g_count.refused++;
        return false;
    }
    g_count.sent++;
    return true;
}

bool send_all(const uint8_t *frame, size_t len)
{
    if (!g_on || !g_out->add(kEverybody, frame, len)) {
        g_count.refused++;
        return false;
    }
    g_count.to_all++;
    return true;
}

uint64_t clock()
{
    if (!g_on) {
        return 0;
    }
    const int64_t t = esp_wifi_get_tsf_time(g_from);
    return t > 0 ? static_cast<uint64_t>(t) : 0;
}

Figures figures()
{
    return {g_count.sent,     g_count.confirmed, g_count.failed,  g_count.to_all,
            g_count.received, g_count.dropped,   g_count.refused, g_count.silent, g_count.full};
}

}  // namespace band_radio
