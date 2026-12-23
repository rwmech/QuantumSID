/*
 * esp_now.h
 * Description: stands in for ESP-NOW in the PC tests: keeps what was sent, and the test says how it went
 * Status: complete, only what main/band_radio.cpp uses
 * Required: esp_wifi.h of the stubs
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <string.h>

#include <string>
#include <vector>

#include "esp_wifi.h"

constexpr esp_err_t ESP_ERR_ESPNOW_NO_MEM = 0x3067, ESP_ERR_ESPNOW_EXIST = 0x306b;
enum esp_now_send_status_t { ESP_NOW_SEND_SUCCESS, ESP_NOW_SEND_FAIL };
struct esp_now_recv_info_t {
    uint8_t *src_addr, *des_addr;
    wifi_pkt_rx_ctrl_t *rx_ctrl;
};
struct esp_now_peer_info_t {
    uint8_t peer_addr[6];
    uint8_t lmk[16];
    uint8_t channel;
    wifi_interface_t ifidx;
    bool encrypt;
    void *priv;
};
struct esp_now_rate_config_t {
    int phymode, rate;
    bool ersu, dcm;
};
using esp_now_recv_cb_t = void (*)(const esp_now_recv_info_t *, const uint8_t *, int);
using esp_now_send_cb_t = void (*)(const uint8_t *, esp_now_send_status_t);

struct FakeNow {
    struct Sent {
        std::string to, data;
    };
    bool on = false;
    esp_now_recv_cb_t receive = nullptr;
    esp_now_send_cb_t told = nullptr;
    std::vector<Sent> sent;
    std::vector<esp_now_peer_info_t> peers;
    size_t most_peers = 0;
    bool refuses = false;
    bool full = false;  // refuses for lack of memory
};
inline FakeNow fake_now;

inline esp_err_t esp_now_init()
{
    fake_now.on = true;
    return ESP_OK;
}
inline esp_err_t esp_now_deinit()
{
    fake_now = FakeNow();
    return ESP_OK;
}
inline esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t f)
{
    fake_now.receive = f;
    return ESP_OK;
}
inline esp_err_t esp_now_register_send_cb(esp_now_send_cb_t f)
{
    fake_now.told = f;
    return ESP_OK;
}
inline esp_err_t esp_now_unregister_recv_cb() { return esp_now_register_recv_cb(nullptr); }
inline esp_err_t esp_now_unregister_send_cb() { return esp_now_register_send_cb(nullptr); }
inline esp_err_t esp_now_add_peer(const esp_now_peer_info_t *p)
{
    if (fake_now.peers.size() >= 20) {
        return ESP_FAIL;
    }
    fake_now.peers.push_back(*p);
    return ESP_OK;
}
inline esp_err_t esp_now_del_peer(const uint8_t *who)
{
    for (size_t i = 0; i < fake_now.peers.size(); i++) {
        if (memcmp(fake_now.peers[i].peer_addr, who, 6) == 0) {
            fake_now.peers.erase(fake_now.peers.begin() + i);
            return ESP_OK;
        }
    }
    return ESP_FAIL;
}
inline esp_err_t esp_now_set_peer_rate_config(const uint8_t *, esp_now_rate_config_t *) { return ESP_OK; }
inline esp_err_t esp_now_send(const uint8_t *to, const uint8_t *data, size_t len)
{
    bool known = false;
    for (const auto &p : fake_now.peers) {
        known = known || memcmp(p.peer_addr, to, 6) == 0;
    }
    if (!known || fake_now.refuses) {
        return ESP_FAIL;
    }
    if (fake_now.full) {
        return ESP_ERR_ESPNOW_NO_MEM;
    }
    fake_now.sent.push_back({std::string(reinterpret_cast<const char *>(to), 6), std::string(reinterpret_cast<const char *>(data), len)});
    return ESP_OK;
}
