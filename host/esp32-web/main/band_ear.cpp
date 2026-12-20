/*
 * band_ear.cpp
 * Description: the radio of a unit that works alone: hears which main boards look for units, and
 *              nothing else. Without a task and almost without memory
 * Status: complete, not yet run on hardware
 * Required: band_free.h, ESP-IDF 5.4 (esp_wifi). Not while band_radio.h runs
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_ear.h"

#include <string.h>

#include <atomic>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "util.h"

namespace band_ear {
namespace {

const char *TAG = "ear";
constexpr size_t kMost = 72;  // CALL and INVITE, and room for what a later version adds
constexpr unsigned kPlaces = 4;
constexpr uint8_t kAll[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

struct Heard {
    struct {
        uint8_t from[6];
        bool to_all;
        uint8_t len;
        uint8_t data[kMost];
    } place[kPlaces];
};
Heard &g_heard = in_psram<Heard>();
std::atomic<unsigned> g_in{0}, g_out{0};  // each of them is written by one task only
bool g_open = false;
uint8_t g_peer[6] = {};
bool g_has_peer = false;

// In the Wi-Fi task. Everything that uses ESP-NOW nearby comes by here, also a whole band that plays
void received(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (!info || !data || len < static_cast<int>(band::kHeaderSize) + 2 || len > static_cast<int>(kMost) ||
        data[0] != 'Q' || data[1] != 'B' || (data[3] != band::MSG_CALL && data[3] != band::MSG_INVITE)) {
        return;
    }
    const unsigned in = g_in.load();
    if (in - g_out.load() >= kPlaces) {
        return;  // it comes again
    }
    auto &p = g_heard.place[in % kPlaces];
    memcpy(p.from, info->src_addr, 6);
    p.to_all = memcmp(info->des_addr, kAll, 6) == 0;
    p.len = static_cast<uint8_t>(len);
    memcpy(p.data, data, len);
    g_in = in + 1;
}

}  // namespace

bool open()
{
    if (g_open) {
        return true;
    }
    esp_err_t err = esp_now_init();
    if (err == ESP_OK) {
        g_out = g_in.load();
        err = esp_now_register_recv_cb(received);
        g_open = err == ESP_OK;
        if (!g_open) {
            esp_now_deinit();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ESP-NOW: %s", esp_err_to_name(err));
    }
    g_has_peer = false;
    return g_open;
}

void close()
{
    if (g_open) {
        g_open = false;
        esp_now_unregister_recv_cb();
        esp_now_deinit();
    }
}

void listen(FreeUnit &unit, int64_t now)
{
    for (unsigned out = g_out.load(); out != g_in.load(); g_out = ++out) {
        const auto &p = g_heard.place[out % kPlaces];
        band::Frame f;
        if (band::decode_frame(p.data, p.len, f) == band::Bad::Nothing) {
            unit.received(p.from, p.to_all, f, now);
        }
    }
}

void say(const uint8_t to[6], const uint8_t *frame, size_t len)
{
    if (!g_open) {
        return;
    }
    if (!g_has_peer || memcmp(g_peer, to, 6) != 0) {
        if (g_has_peer) {
            esp_now_del_peer(g_peer);
        }
        esp_now_peer_info_t peer = {};
        memcpy(peer.peer_addr, to, 6);
        peer.ifidx = WIFI_IF_STA;  // the unit's id is that address
        g_has_peer = esp_now_add_peer(&peer) == ESP_OK;
        memcpy(g_peer, to, 6);
    }
    if (!g_has_peer || esp_now_send(to, frame, len) != ESP_OK) {
        ESP_LOGW(TAG, "the answer to a main board did not go out");
    }
}

}  // namespace band_ear
