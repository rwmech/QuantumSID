/*
 * wifi.cpp
 * Description: own hotspot on first start, joins a home network from the page, hotspot returns on failure
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (esp_wifi, esp_netif, nvs_flash)
 *
 * A new network is only stored once it has given this board an address. Until then the
 * last one that worked stays in NVS, so a typing mistake never locks anyone out.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "wifi.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <vector>

#include "app.h"
#include "band_net.h"
#include "band_protocol.h"
#include "band_search.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "timing.h"
#include "web.h"

#ifdef QSID_MAIN_BOARD
#include "stage.h"
#endif

namespace wifi {
namespace {

const char *TAG = "wifi";
constexpr int64_t kJoinTimeMs = 20000;  // how long a join may take
constexpr int64_t kGraceMs = 60000;     // hotspot stays after a join, so the page can show the address
constexpr int kMaxNetworks = 24;
constexpr uint16_t kHomeQuiet = 6;  // s without a beacon until a connection counts as lost. 6 is the usual
constexpr uint16_t kBandQuiet = 3;  // and 3 the least

struct Network {
    std::string ssid;
    int8_t rssi;
    bool secure;
    uint8_t channel;
};

struct MainBoard {
    std::string name;
    std::string id;  // the address of its hotspot, 12 hex digits
    int8_t rssi;
    uint8_t channel;
};

Lock g_lock;
std::atomic<uint32_t> g_hotspot_run{0};
esp_netif_t *g_ap_if = nullptr;
esp_netif_t *g_sta_if = nullptr;
std::string g_ap_ssid;
std::string g_ssid, g_password;          // stored network
std::string g_new_ssid, g_new_password;  // being tried
std::string g_problem;
std::string g_called_off;  // a scan that was asked for and did not take place
std::vector<Network> g_networks;
std::vector<MainBoard> g_main_boards;
bool g_hotspot = false;
bool g_trying_new = false;
bool g_wants_join = false;
bool g_scanning = false;
bool g_start_join = false;  // set by the web task, acted on in tick()
bool g_start_scan = false;
bool g_start_forget = false;
bool g_start_again = false;
bool g_asked = false;  // somebody waits for this try of the stored network
int64_t g_join_deadline = 0;
HomeSearch g_search;
int64_t g_hotspot_off_at = 0;
char g_own_name[24];  // set once, before anybody asks
Band g_band = {};
BandNet g_band_net;
BandSearch g_look;     // for a main board, while nobody has this unit
uint8_t g_listen = 0;  // the channel it wants the hotspot on, 0 for the usual one

std::atomic<bool> g_associated{false};
std::atomic<bool> g_joined{false};
std::atomic<bool> g_got_address{false};
std::atomic<int> g_drop_reason{0};
std::atomic<bool> g_dropped{false};
std::atomic<bool> g_scan_done{false};
std::atomic<int> g_hotspot_room{0};

int64_t now_ms() { return esp_timer_get_time() / 1000; }

// On the main board the units need the radio. Here: it stays on its channel by itself.
// Playing: also when somebody asks for something else
#ifdef QSID_MAIN_BOARD
bool units_here() { return stage::in_use(); }
bool units_playing() { return stage::playing(); }
bool units_told(uint8_t channel) { return stage::move_to(channel); }  // where the hotspot goes next
#else
bool units_here() { return false; }
bool units_playing() { return false; }
bool units_told(uint8_t) { return true; }
#endif

bool nvs_text(const char *key, std::string &out)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    char buf[80];
    size_t len = sizeof buf;
    const bool ok = nvs_get_str(h, key, buf, &len) == ESP_OK;
    nvs_close(h);
    if (ok) {
        out = buf;
    }
    return ok;
}

void nvs_save(const char *key, const std::string &v)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "could not store %s", key);
        return;
    }
    if (nvs_set_str(h, key, v.c_str()) != ESP_OK || nvs_commit(h) != ESP_OK) {
        ESP_LOGE(TAG, "could not store %s", key);
    }
    nvs_close(h);
}

// Earlier firmware kept a password for the hotspot, which is open now
void drop_old_password()
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_erase_key(h, "ap_password") == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
}

const char *reason_text(int r)
{
    switch (r) {
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
        return "The network refused the password";
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return "The network was not found. This board only sees 2.4 GHz networks";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        return "The network uses a security type this board cannot join";
    default:
        return "The network did not answer";
    }
}

void on_event(void *, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && (id == WIFI_EVENT_AP_START || id == WIFI_EVENT_AP_STOP)) {
        static uint32_t starts = 0;
        g_hotspot_run = id == WIFI_EVENT_AP_START ? ++starts : 0;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        g_associated = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        g_associated = false;
        g_drop_reason = static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
        g_joined = false;
        g_dropped = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        g_scan_done = true;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        g_joined = true;
        g_got_address = true;
    }
}

// 14 is only for 802.11b in Japan, and the driver may refuse it. A main board there is looked for
// on all channels
bool usable(int channel) { return channel >= 1 && channel <= 13; }

// Where the main board of the band was last, so that it is heard when it comes back
uint8_t hotspot_channel() { return g_listen ? g_listen : g_band.ssid[0] && usable(g_band.channel) ? g_band.channel : 6; }

uint8_t g_ap_channel = 0;  // as the driver has it

esp_err_t set_up_hotspot()
{
    wifi_config_t c = {};
    strlcpy(reinterpret_cast<char *>(c.ap.ssid), g_ap_ssid.c_str(), sizeof c.ap.ssid);
    c.ap.ssid_len = g_ap_ssid.size();
    c.ap.channel = hotspot_channel();
    c.ap.max_connection = kMostDevices;
    c.ap.authmode = WIFI_AUTH_OPEN;  // setting up needs no password, see README.md
    c.ap.csa_count = 3;  // beacons that say so before it goes to another channel. What ESP-IDF calls its default
    const esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &c);
    g_ap_channel = err == ESP_OK ? c.ap.channel : 0;
    if (err == ESP_OK && esp_wifi_get_config(WIFI_IF_AP, &c) == ESP_OK) {
        g_hotspot_room = c.ap.max_connection;  // may be less than asked for
    }
    return err;
}

void hotspot(bool on)
{
    if (on == g_hotspot) {
        return;
    }
    g_hotspot = on;
    if (!on) {
        // What it starts with when it comes again, as that can only be written while it is on.
        // Not without need: the driver starts the hotspot anew for it, which takes memory
        if (g_ap_channel != hotspot_channel()) {
            set_up_hotspot();
        }
        esp_wifi_set_mode(WIFI_MODE_STA);
        ESP_LOGI(TAG, "hotspot off");
        return;
    }
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    const esp_err_t err = set_up_hotspot();  // it has this since start(), so this only makes sure
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "hotspot: %s", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "hotspot on: join \"%s\", then open http://192.168.4.1", g_ap_ssid.c_str());
}

// As of the last scan, 0 if it was not there
uint8_t channel_of(const std::string &ssid)
{
    const auto n = std::find_if(g_networks.begin(), g_networks.end(), [&](const Network &k) { return k.ssid == ssid; });
    return n == g_networks.end() ? 0 : n->channel;
}

void begin_join()
{
    esp_netif_set_hostname(g_sta_if, kHostName);
    const std::string &ssid = g_trying_new ? g_new_ssid : g_ssid;
    const std::string &password = g_trying_new ? g_new_password : g_password;
    wifi_config_t c = {};
    // Both fields may use their full length without a terminator
    memcpy(c.sta.ssid, ssid.data(), std::min(ssid.size(), sizeof c.sta.ssid));
    memcpy(c.sta.password, password.data(), std::min(password.size(), sizeof c.sta.password));
    c.sta.threshold.authmode = password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
    c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    if (units_here() && channel_of(ssid)) {  // they hear nothing while the radio looks elsewhere
        c.sta.channel = channel_of(ssid);
        c.sta.scan_method = WIFI_FAST_SCAN;
    }
    c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    g_drop_reason = 0;  // that was the try before, see join_failed()
    esp_wifi_disconnect();
    esp_wifi_set_inactive_time(WIFI_IF_STA, kHomeQuiet);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &c);
    if (err == ESP_OK) {
        err = esp_wifi_connect();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "join: %s", esp_err_to_name(err));
    }
    g_wants_join = true;
    g_join_deadline = now_ms() + kJoinTimeMs;
    ESP_LOGI(TAG, "joining \"%s\"", ssid.c_str());
}

void collect_scan()
{
    uint16_t n = 40;
    std::vector<wifi_ap_record_t> found(n);
    std::vector<Network> list;
    std::vector<MainBoard> mains;
    if (esp_wifi_scan_get_ap_records(&n, found.data()) == ESP_OK) {
        for (int i = 0; i < n && list.size() < kMaxNetworks; i++) {
            const wifi_ap_record_t &r = found[i];
            char raw[33];
            strlcpy(raw, reinterpret_cast<const char *>(r.ssid), sizeof raw);
            if (band::is_main_hotspot(raw)) {  // not a home network
                if (r.authmode == WIFI_AUTH_OPEN && mains.size() < kMaxNetworks) {
                    char id[13];
                    snprintf(id, sizeof id, "%02X%02X%02X%02X%02X%02X", r.bssid[0], r.bssid[1], r.bssid[2], r.bssid[3], r.bssid[4], r.bssid[5]);
                    mains.push_back({raw, id, r.rssi, r.primary});
                }
                continue;
            }
            // A name that is not clean UTF-8 could not be sent back unchanged
            const std::string name = clean_utf8(raw, 32);
            if (name.empty() || name != raw ||
                std::any_of(list.begin(), list.end(), [&](const Network &k) { return k.ssid == name; })) {
                continue;
            }
            // Company networks need more than a password, and WEP is not secure. Neither is
            // supported, so they are not offered.
            if (r.authmode == WIFI_AUTH_WPA2_ENTERPRISE || r.authmode == WIFI_AUTH_WPA3_ENTERPRISE ||
                r.authmode == WIFI_AUTH_WPA2_WPA3_ENTERPRISE || r.authmode == WIFI_AUTH_WPA3_ENT_192 ||
                r.authmode == WIFI_AUTH_WEP) {
                continue;
            }
            list.push_back({name, r.rssi, r.authmode != WIFI_AUTH_OPEN, r.primary});
        }
    }
    esp_wifi_clear_ap_list();
    g_networks = list;
    g_main_boards = mains;
}

void joined()
{
    esp_netif_ip_info_t ip = {};
    esp_netif_get_ip_info(g_sta_if, &ip);
    g_problem.clear();
    g_wants_join = true;
    g_asked = false;
    if (g_trying_new) {
        g_ssid = g_new_ssid;
        g_password = g_new_password;
        nvs_save("ssid", g_ssid);
        nvs_save("password", g_password);
        g_trying_new = false;
        g_new_password.clear();
    }
    if (g_hotspot && !kStaysOn) {
        g_hotspot_off_at = now_ms() + kGraceMs;
    }
    ESP_LOGI(TAG, "joined \"%s\". Open http://" IPSTR " or http://%s.local", g_ssid.c_str(),
             IP2STR(&ip.ip), kHostName);
}

void join_failed()
{
    g_problem = reason_text(g_drop_reason);
    ESP_LOGW(TAG, "could not join: %s (reason %d)", g_problem.c_str(), g_drop_reason.load());
    g_wants_join = false;
    g_trying_new = g_asked = false;
    g_new_password.clear();
    esp_wifi_disconnect();
    g_hotspot_off_at = 0;
    hotspot(true);
    g_search.failed(esp_timer_get_time());
}

void forget_network()
{
    g_ssid.clear();
    g_password.clear();
    nvs_save("ssid", "");
    nvs_save("password", "");
    g_wants_join = false;
    g_trying_new = g_asked = false;
    g_start_join = g_start_again = false;
    g_problem.clear();
    g_hotspot_off_at = 0;
    if (g_band.ssid[0]) {
        return;  // it rests anyway
    }
    esp_wifi_disconnect();
    hotspot(true);
}

// Out of a band: the hotspot, or the home network
void home_tick()
{
    const int64_t now = now_ms();
    if (g_start_join && units_told(channel_of(g_new_ssid))) {
        g_start_join = false;
        g_trying_new = true;
        g_problem.clear();
        g_got_address = false;
        g_joined = false;
        begin_join();
        app::changed();
    }
    if (g_start_again && !g_scanning && units_told(channel_of(g_ssid))) {
        g_start_again = false;
        if (!g_wants_join && !g_ssid.empty()) {
            g_asked = true;
            g_problem.clear();
            begin_join();
        }
        app::changed();
    }
    if (g_got_address.exchange(false)) {
        joined();
        app::changed();
    }
    if (g_dropped.exchange(false) && g_wants_join) {
        app::changed();
        g_join_deadline = try_home_until(now, g_join_deadline, kJoinTimeMs, g_trying_new || g_asked, units_here());
        if (now < g_join_deadline) {
            ESP_LOGW(TAG, "no network, trying again");
            esp_wifi_connect();
        }
    }
    if (g_wants_join && !g_joined && now >= g_join_deadline) {
        join_failed();
        app::changed();
    }
    if (g_hotspot && g_joined && g_hotspot_off_at && now >= g_hotspot_off_at) {
        g_hotspot_off_at = 0;
        hotspot(false);
        app::changed();
    }
    // Hotspot is up because the home network was away: look for it now and then
    const int64_t now_us = esp_timer_get_time();
    if (g_hotspot && !g_wants_join && !g_ssid.empty() && g_search.due(now_us)) {
        wifi_sta_list_t devices = {};
        esp_wifi_ap_get_sta_list(&devices);
        const bool busy = g_scanning || g_start_scan || units_here();
        if (g_search.go(now_us, devices.num, web::use(), busy)) {
            begin_join();
        }
    }
}

// In a band -----------------------------------------------------------------------------

void join_band()
{
    esp_netif_set_hostname(g_sta_if, g_own_name);
    wifi_config_t c = {};
    strlcpy(reinterpret_cast<char *>(c.sta.ssid), g_band.ssid, sizeof c.sta.ssid);
    memcpy(c.sta.bssid, g_band.address, sizeof c.sta.bssid);
    c.sta.bssid_set = true;
    c.sta.channel = usable(g_band.channel) ? g_band.channel : 0;  // it looks there first
    c.sta.scan_method = WIFI_FAST_SCAN;
    c.sta.threshold.authmode = WIFI_AUTH_OPEN;
    esp_wifi_set_inactive_time(WIFI_IF_STA, kBandQuiet);  // so that a main board that moves is found soon
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &c);
    if (err == ESP_OK) {
        err = esp_wifi_connect();
    }
    ESP_LOGI(TAG, "joining the band on \"%s\": %s", g_band.ssid, esp_err_to_name(err));
}

// Into a band, out of it, or to another one
void change_band(const Band &to)
{
    const bool was = g_band.ssid[0] != 0;
    g_band = to;
    g_look = BandSearch();
    g_listen = 0;
    g_start_join = g_wants_join = g_trying_new = g_start_again = g_asked = false;
    g_new_password.clear();
    g_hotspot_off_at = 0;
    if (to.ssid[0]) {
        g_problem.clear();
        esp_wifi_disconnect();
        // Of the network before. What its end still says comes with ASSOC_LEAVE
        g_associated = g_joined = g_got_address = g_dropped = false;
        g_band_net.start(esp_timer_get_time(), g_hotspot);
        return;
    }
    g_band_net.stop();
    if (!was) {
        return;
    }
    if (g_ssid.empty()) {
        esp_wifi_disconnect();
        hotspot(true);
    } else {
        g_joined = false;
        begin_join();
    }
}

void band_tick()
{
    const int64_t now = esp_timer_get_time();
    const bool scanning = g_scanning || g_start_scan;
    g_got_address = false;
    const BandNet::State before = g_band_net.state();
    bool search = false;
    if (before == BandNet::State::Alone && !g_band.busy && g_search.due(now)) {
        wifi_sta_list_t devices = {};
        esp_wifi_ap_get_sta_list(&devices);
        search = g_search.go(now, devices.num, web::use(), scanning);
    }
    // A scan ends a try to join, and the other way round
    const bool dropped = g_dropped.exchange(false) && g_drop_reason != WIFI_REASON_ASSOC_LEAVE;  // that was us
    const BandNet::Out out =
        g_band_net.step({now, g_associated, g_joined, dropped, g_band.heard, g_band.busy || scanning, g_band.holding, search});
    if (out.leave) {
        esp_wifi_disconnect();
        g_search.failed(now);
    }
    if (out.leave && g_hotspot) {
        set_up_hotspot();  // it goes to the channel of the main board
    }
    hotspot(out.hotspot);
    if (out.connect) {
        join_band();
    } else if (dropped && !g_hotspot && !scanning && usable(g_band.channel)) {
        // A try that found nothing may leave the radio on the last channel it looked at
        const esp_err_t err = esp_wifi_set_channel(g_band.channel, WIFI_SECOND_CHAN_NONE);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "back to channel %d: %s", g_band.channel, esp_err_to_name(err));
        }
    }
    if (g_band_net.state() != before) {
        static const char *const kNames[] = {"off", "joining", "joined", "alone"};
        ESP_LOGI(TAG, "band: %s", kNames[static_cast<int>(g_band_net.state())]);
        app::changed();
    }
}

// The radio leaves the hotspot for this, 2 to 3 s in all, and is back on it in between. So only
// while nobody is there, and not when a home network decides about the channel.
void look_for_bands()
{
    const BandNet::State net = g_band_net.state();
    wifi_sta_list_t devices = {};
    const bool may = g_band.free && !g_band.busy && g_hotspot && !g_associated && !g_wants_join && !g_start_join &&
                     !g_start_scan && (!g_scanning || g_look.scans()) &&
                     (net == BandNet::State::Off || net == BandNet::State::Alone) &&
                     esp_wifi_ap_get_sta_list(&devices) == ESP_OK && devices.num == 0;
    if (net == BandNet::State::Joined) {
        g_look.home();  // or the hotspot would come back on the channel it was listening on
    }
    const BandSearch::Out out = g_look.step(esp_timer_get_time(), may, g_band.called);
    if (out.stop) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        g_scanning = false;
    }
    if (out.scan) {
        g_scan_done = false;
        g_scanning = esp_wifi_scan_start(nullptr, false) == ESP_OK;
        if (!g_scanning) {
            g_look.found(nullptr, 0, 0);
        }
    }
    if (out.listen != g_listen) {
        g_listen = out.listen;
        if (g_hotspot) {  // otherwise it gets this when it starts
            ESP_LOGI(TAG, "listening for a main board on %s %d", g_listen ? "channel" : "the usual channel", g_listen);
            set_up_hotspot();
        }
    }
}

void found_bands()
{
    uint8_t here = 0;
    wifi_second_chan_t second;
    esp_wifi_get_channel(&here, &second);
    std::vector<BandSearch::Found> list;
    for (const MainBoard &m : g_main_boards) {
        list.push_back({m.channel, m.rssi});
    }
    g_look.found(list.data(), static_cast<int>(list.size()), here);
}

Address address_of(esp_netif_t *netif)
{
    esp_netif_ip_info_t ip = {};
    if (!netif || esp_netif_get_ip_info(netif, &ip) != ESP_OK) {
        return {0, 0};
    }
    return {ip.ip.addr, ip.netmask.addr};
}

}  // namespace

void start(const Band &first)
{
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    char name[24];
    snprintf(name, sizeof name, "%s%02X%02X", kHotspotPrefix, mac[4], mac[5]);
    g_ap_ssid = name;
    if (kMany) {
        snprintf(g_own_name, sizeof g_own_name, "%s-%02x%02x", kHostName, mac[4], mac[5]);
    } else {
        strlcpy(g_own_name, kHostName, sizeof g_own_name);
    }
    drop_old_password();

    ESP_ERROR_CHECK(esp_netif_init());
    g_ap_if = esp_netif_create_default_wifi_ap();
    g_sta_if = esp_netif_create_default_wifi_sta();
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr));
    // The hotspot gets its name while the radio is still off. Its settings only go in while
    // its mode is on, and without them it would have another name for a moment.
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(set_up_hotspot());
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);  // the board has its own supply, and power saving adds key delay

    printf("\n"
           "  Hotspot:             %s, no password\n"
           "  Page on the hotspot: http://192.168.4.1, should open by itself\n\n",
           g_ap_ssid.c_str());

    Guard g(g_lock);
    if (nvs_text("ssid", g_ssid) && !g_ssid.empty()) {
        nvs_text("password", g_password);
    }
    if (first.ssid[0]) {
        change_band(first);
        band_tick();
    } else if (!g_ssid.empty()) {
        if (kStaysOn) {
            hotspot(true);
        }
        begin_join();
    } else {
        hotspot(true);
    }
}

void tick()
{
    Guard g(g_lock);
    if (g_start_forget) {
        g_start_forget = false;
        forget_network();
        app::changed();
    }
    if (g_band.ssid[0]) {
        band_tick();
    } else {
        home_tick();
    }
    if (g_start_scan && units_playing()) {  // it waited, and by now somebody plays
        g_start_scan = false;
        g_called_off = "The board did not look for networks, because an instrument started playing. Look again when nobody plays";
        app::changed();
    }
    if (g_start_scan && !g_scanning && !(g_wants_join && !g_joined) &&
        g_band_net.state() != BandNet::State::Joining) {
        g_start_scan = false;
        g_scan_done = false;
        g_scanning = esp_wifi_scan_start(nullptr, false) == ESP_OK;
        app::changed();
    }
    if (g_scan_done.exchange(false) && g_scanning) {
        collect_scan();
        g_scanning = false;
        found_bands();
        app::changed();
    }
    look_for_bands();
}

void band(const Band &now)
{
    Guard g(g_lock);
    if (strcmp(now.ssid, g_band.ssid) != 0 || (now.ssid[0] && now.choice != g_band.choice)) {
        change_band(now);
        app::changed();
    }
    g_band = now;
}

uint32_t band_address()
{
    Guard g(g_lock);
    return g_band.ssid[0] ? home_address().ip : 0;
}

void main_boards_json(Json &j, const char *key)
{
    Guard g(g_lock);
    j.arr(key);
    for (const MainBoard &m : g_main_boards) {
        j.obj().str("name", m.name).str("id", m.id).num("signal", m.rssi).end_obj();
    }
    j.end_arr();
}

bool reachable() { return g_hotspot_run || g_joined; }

void scan()
{
    Guard g(g_lock);
    g_start_scan = true;
    g_called_off.clear();
}

bool join(const std::string &ssid, const std::string &password)
{
    if (ssid.empty() || ssid.size() > 32 || password.size() > 64 ||
        (!password.empty() && password.size() < 8)) {
        return false;
    }
    Guard g(g_lock);
    g_new_ssid = ssid;
    g_new_password = password;
    g_start_join = true;
    g_called_off.clear();
    return true;
}

bool again()
{
    Guard g(g_lock);
    g_start_again = !g_ssid.empty() && !g_band.ssid[0];
    g_called_off.clear();
    return g_start_again;
}

void forget()
{
    Guard g(g_lock);
    g_start_forget = true;
}

std::string hotspot_name() { return g_ap_ssid; }
const char *own_name() { return g_own_name; }
uint32_t hotspot_run() { return g_hotspot_run; }

// ESP-IDF reports success and leaves the name empty while the interface is not there yet, and
// SO_BINDTODEVICE takes an empty name as "all interfaces"
bool hotspot_interface(char (&name)[6])
{
    name[0] = 0;
    return esp_netif_get_netif_impl_name(g_ap_if, name) == ESP_OK && name[0] != 0;
}

Address hotspot_address() { return g_hotspot ? address_of(g_ap_if) : Address{0, 0}; }
Address home_address() { return g_joined ? address_of(g_sta_if) : Address{0, 0}; }

int hotspot_room() { return g_hotspot_room; }

int hotspot_devices()
{
    wifi_sta_list_t devices = {};
    return g_hotspot_run && esp_wifi_ap_get_sta_list(&devices) == ESP_OK ? devices.num : -1;
}

void to_json(Json &j, const char *key, bool with_networks)
{
    wifi_ap_record_t ap = {};
    const bool in_band = band_address() != 0;
    const bool is_joined = g_joined && !in_band;
    const bool have_signal = is_joined && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    char ip[16] = "";
    const Address a = home_address();
    if (a.ip) {
        const uint8_t *b = reinterpret_cast<const uint8_t *>(&a.ip);
        snprintf(ip, sizeof ip, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    }
    Guard g(g_lock);
    j.obj(key);
    j.flag("hotspot", g_hotspot).str("hotspotName", g_ap_ssid);
    j.flag("joined", is_joined).flag("joining", g_start_join || g_start_again || (g_wants_join && !is_joined));
    j.str("network", g_trying_new || g_start_join ? g_new_ssid : g_ssid);
    j.str("address", ip).str("host", g_band.ssid[0] ? g_own_name : kHostName).num("signal", have_signal ? ap.rssi : 0);
    j.flag("resting", g_band.ssid[0] != 0);  // the home network, because of the band
    // It was away, and home_tick() does not look for it because of the units
    j.flag("waits", g_hotspot && !g_wants_join && !g_start_again && !g_ssid.empty() && !g_band.ssid[0] && units_here());
    j.str("problem", g_problem + (g_problem.empty() || g_called_off.empty() ? "" : ". ") + g_called_off).flag("scanning", g_scanning || g_start_scan);
    if (with_networks) {
        j.arr("networks");
        for (const Network &n : g_networks) {
            j.obj().str("name", n.ssid).num("signal", n.rssi).flag("secure", n.secure).end_obj();
        }
        j.end_arr();
    }
    j.end_obj();
}

}  // namespace wifi
