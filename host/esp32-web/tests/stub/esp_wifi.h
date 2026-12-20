/*
 * esp_wifi.h
 * Description: the few names of the Wi-Fi driver that main/band_radio.cpp uses, for the PC tests
 * Status: complete, only what main/band_radio.cpp uses
 * Required: esp_idf.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "esp_idf.h"

enum wifi_interface_t { WIFI_IF_STA, WIFI_IF_AP };
enum { WIFI_PHY_MODE_11G, WIFI_PHY_RATE_6M };
struct wifi_pkt_rx_ctrl_t {
    int rssi;
};
inline int64_t fake_tsf[2] = {};
inline int64_t esp_wifi_get_tsf_time(wifi_interface_t from) { return fake_tsf[from]; }
