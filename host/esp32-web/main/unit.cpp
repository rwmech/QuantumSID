/*
 * unit.cpp
 * Description: this board as a unit of a band: found, played and asked by a main board over radio
 * Status: complete for live playing, without loops. Not run between two boards
 * Required: band_unit.h, band_radio.h, offers.h, wifi.h, midi.h, player.h, profiles.h, ESP-IDF 5.4
 *
 * The task in here owns the radio and the BandUnit. It runs on the core of the keys and never
 * waits for storage: what is slow to find out comes from tick(), and NVS is written there.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "unit.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "app.h"
#include "band_radio.h"
#include "band_unit.h"
#include "board.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lengths.h"
#include "midi.h"
#include "nvs.h"
#include "offers.h"
#include "player.h"
#include "profiles.h"
#include "settings.h"
#include "sound.h"
#include "status_light.h"
#include "web.h"
#include "wifi.h"

namespace unit {
namespace {

const char *TAG = "unit";
constexpr uint32_t kGoodbyeMs = 50;      // for the radio to get BYE out
constexpr int64_t kPlaysUs = 1500000;    // the page shows a player this long after its last note

using State = BandUnit::State;

TaskHandle_t g_task = nullptr;

// Between the tasks. Held for a copy only, never while anything waits.
Lock g_lock;
BandUnit::Home g_home = {};  // chosen or remembered, ssid empty for none
uint32_t g_choice = 1;       // goes up when somebody chooses, forgets, or switches to Solo and back
bool g_wanted = false;       // Band, and a main board was chosen
band::TuneState g_tune = {};
uint32_t g_ip = 0;
band::Keyboard g_keyboard = {};  // of the main board, while it plays this one
struct {
    State state;
    bool removed, holding;
    int64_t heard;
} g_shown = {};
std::atomic<bool> g_save{false};

bool ready(const BandUnit::Home &h) { return h.ssid[0] != 0; }

void load()
{
    BandUnit::Home h = {};
    size_t len = sizeof h;
    nvs_handle_t nvs;
    if (nvs_open("band", NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    if (nvs_get_blob(nvs, "home", &h, &len) == ESP_OK && len == sizeof h && BandUnit::good(h)) {
        g_home = h;
    }
    nvs_close(nvs);
}

void save()
{
    BandUnit::Home h;
    {
        Guard g(g_lock);
        h = g_home;
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("band", NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = ready(h) ? nvs_set_blob(nvs, "home", &h, sizeof h) : nvs_erase_key(nvs, "home");
        err = err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the main board could not be stored: %s", esp_err_to_name(err));
    }
}

// In the task of the radio --------------------------------------------------------------

struct : BandUnit::Host {
    int64_t told = 0;  // who has played was last said then
    int sounds = 0;    // as described last

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        return band_radio::send(to, frame, len);
    }
    uint64_t clock() override { return band_radio::clock(); }
    void describe(band::Hello &h) override
    {
        esp_read_mac(h.id, ESP_MAC_WIFI_STA);
        h.kind = band::UNIT_SID;
        unsigned v[3] = {};
        sscanf(esp_app_get_description()->version, "%u.%u.%u", &v[0], &v[1], &v[2]);
        std::copy(v, v + 3, h.fw);
        h.channels = h.voices = 3;
        h.sounds = static_cast<uint16_t>(sounds = offers::sounds());
        h.abilities = band::CAN_TUNES | band::CAN_VOLUME | band::CAN_MUTE | band::CAN_SOUNDS | band::CAN_SETTINGS;
        strlcpy(h.name, wifi::hotspot_name().c_str(), sizeof h.name);
        Guard g(g_lock);
        h.ip = g_ip;
    }
    void midi(const uint8_t m[3], uint16_t) override
    {
        midi::input(midi::kBand, m, 3, esp_timer_get_time());
        if ((m[0] & 0xf0) == 0x90 && m[2]) {
            status_light::note();
        }
    }
    void rest() override { midi::band_quiet(); }
    void gone() override { midi::band_quiet(); }
    void keyboard(const band::Keyboard &k) override
    {
        ESP_LOGI(TAG, "the keyboard of the main board %s", k.plugged ? "plays here" : "is gone");
        Guard g(g_lock);
        g_keyboard = k;
    }
    void left() override
    {
        midi::release(midi::kBand);
        Guard g(g_lock);
        g_keyboard = {};
    }
    int rows() override { return offers::rows(); }
    void row(int i, band::SettingRow &out) override { offers::row(i, out); }
    void values(uint16_t *out) override { offers::values(out); }
    void set(uint16_t number, uint16_t value) override { offers::set(number, value); }
    void tune(const band::Tune &t) override
    {
        using player::Cmd;
        lengths::stand_back();
        switch (t.action) {
        case band::TUNE_STOP: player::send(Cmd::Stop); break;
        case band::TUNE_PAUSE: player::send(Cmd::Pause); break;
        case band::TUNE_RESUME: player::send(Cmd::Resume); break;
        default:
            // Without a number it is the one chosen last
            if (t.id) {
                player::send(Cmd::Play, t.id, t.song);
            } else {
                player::send(t.song ? Cmd::Song : Cmd::Resume, 0, t.song);
            }
            break;
        }
    }
    void tune_state(band::TuneState &out) override
    {
        Guard g(g_lock);
        out = g_tune;
    }
    void played(uint16_t &notes, uint8_t &who) override
    {
        const midi::Played p = midi::played();
        notes = p.notes;
        who = (p.keyboard > told ? band::PLAYED_KEYBOARD : 0) | (p.page > told ? band::PLAYED_PAGE : 0) |
              (p.band > told ? band::PLAYED_RADIO : 0) | (sound::playing_demo() >= 0 ? band::PLAYED_DEMO : 0);
        {
            Guard g(g_lock);
            who |= g_tune.phase == band::TUNE_PLAYING ? band::PLAYED_TUNE : 0;
        }
        told = esp_timer_get_time();
    }
} g_host;

BandUnit &g_unit = in_psram<BandUnit>(g_host);

void hear(const band_radio::Event &e)
{
    if (e.kind == band_radio::Event::Sent) {
        g_unit.sent(e.peer, e.arrived);
    } else if (e.kind == band_radio::Event::Frame) {
        g_unit.received(e.peer, e.to_all, e.data, e.len, e.at, esp_timer_get_time());
    }
}

void leave()
{
    g_unit.stop();
    const int64_t until = esp_timer_get_time() + kGoodbyeMs * 1000;
    band_radio::Event e;
    while (esp_timer_get_time() < until) {
        band_radio::next(e, 10);  // what still comes is for nobody
    }
    band_radio::stop();
    midi::shared(false);
}

// What the other tasks look at, and what is to be kept
void show(uint32_t choice)
{
    const State state = g_unit.state(esp_timer_get_time());
    const bool kept = g_unit.take_changed();
    bool news;
    {
        Guard g(g_lock);
        news = state != g_shown.state || g_unit.removed() != g_shown.removed;
        g_shown = {state, g_unit.removed(), g_unit.holding(), g_unit.heard()};
        // Somebody may have chosen another one just now
        if (choice == g_choice && g_unit.on() && memcmp(&g_home, &g_unit.home(), sizeof g_home) != 0) {
            g_home = g_unit.home();
            news = true;
        }
        if (kept && choice == g_choice) {
            g_save = true;
        }
    }
    if (news) {
        app::changed();
    }
}

void task(void *)
{
    uint32_t choice = 0;
    uint32_t ip = 0;
    uint32_t stops = 0;
    for (;;) {
        BandUnit::Home home;
        uint32_t now_choice, now_ip;
        bool wanted;
        {
            Guard g(g_lock);
            now_choice = g_choice;
            wanted = g_wanted;
            now_ip = g_ip;
            home = g_home;
        }
        if (now_choice != choice || wanted != g_unit.on()) {
            if (g_unit.on()) {
                leave();
            }
            choice = now_choice;
            if (wanted && band_radio::start(band_radio::Role::Unit)) {
                midi::shared(true);
                offers::start();
                g_unit.start(home, esp_random(), esp_timer_get_time());
                ip = now_ip;
            }
            show(choice);
        }
        if (!g_unit.on()) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            continue;
        }
        if (now_ip != ip) {
            ip = now_ip;
            g_unit.introduce();
        }
        if (g_host.sounds != offers::sounds()) {
            g_host.sounds = offers::sounds();
            g_unit.introduce();  // the main board then asks for the list again, with the new range
        }
        band_radio::Event e;
        if (band_radio::next(e, 10)) {
            hear(e);
        }
        if (stops != player::stops()) {  // before tick(), or the tune could start just now
            stops = player::stops();
            g_unit.cancel_tune();
        }
        g_unit.tick(esp_timer_get_time());
        if (g_unit.waits()) {
            lengths::stand_back();
        }
        show(choice);
    }
}

void choose(const BandUnit::Home &home)
{
    {
        Guard g(g_lock);
        g_home = home;
        g_choice++;
    }
    g_save = true;
}

// With g_lock held
wifi::Band plan()
{
    wifi::Band b = {};
    if (g_wanted) {
        memcpy(b.ssid, g_home.ssid, sizeof b.ssid);
        memcpy(b.address, g_home.main, sizeof b.address);
        b.channel = g_home.channel;
        b.busy = g_shown.holding;
        b.choice = g_choice;
        b.heard = g_shown.heard;
    }
    return b;
}

// 12 hex digits, as main_boards_json() writes them
bool address_from(const char *text, uint8_t out[6])
{
    unsigned v[6];
    int end = 0;
    if (strlen(text) != 12 || strspn(text, "0123456789ABCDEF") != 12 ||
        sscanf(text, "%2X%2X%2X%2X%2X%2X%n", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &end) != 6 || end != 12) {
        return false;
    }
    std::copy(v, v + 6, out);
    return true;
}

bool takes_files() { return web::use().answering; }

}  // namespace

wifi::Band network()
{
    load();
    g_wanted = settings::get(Set::Band) && ready(g_home);
    return plan();
}

// On Solo there is none, and its memory stays free
void start()
{
    if (!g_wanted || g_task) {
        return;
    }
    if (xTaskCreatePinnedToCore(task, "band", 5120, nullptr, kPrioBand, &g_task, kCoreMidi) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the task of the band");
    }
}

void tick()
{
    if (g_save.exchange(false)) {
        save();
    }
    band::TuneState tune = {};
    if (g_wanted) {  // only written in here
        player::describe(tune);
    }
    const uint32_t ip = wifi::band_address();
    wifi::Band net;
    band::Keyboard keyboard;
    bool in;
    {
        Guard g(g_lock);
        keyboard = g_keyboard;
        g_tune = tune;
        g_ip = ip;
        const bool wanted = settings::get(Set::Band) && ready(g_home);
        if (wanted != g_wanted) {
            g_wanted = wanted;
            g_shown = {};
            if (g_task) {
                xTaskNotifyGive(g_task);
            }
        }
        in = g_shown.state == State::In;
        net = plan();
        status_light::looking(wanted && g_shown.state == State::Looking);
    }
    static band::Keyboard told = {};
    if (memcmp(&keyboard, &told, sizeof told) != 0) {
        told = keyboard;
        profiles::far_keyboard(keyboard.plugged, keyboard.vendor, keyboard.product, keyboard.name);
    }
    offers::tick(in, g_wanted);
    start();  // if this is the first time, or there was no memory for it
    net.busy = net.busy || !midi::resting() || tune.phase != band::TUNE_NONE || sound::playing_demo() >= 0 ||
               takes_files();
    wifi::band(net);
}

const char *action(const cJSON *body)
{
    const cJSON *what = cJSON_GetObjectItemCaseSensitive(body, "do");
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(body, "name");
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(body, "id");
    if (cJSON_IsString(what) && strcmp(what->valuestring, "look") == 0) {
        wifi::scan();
        return nullptr;
    }
    BandUnit::Home h = {};
    if (cJSON_IsString(what) && strcmp(what->valuestring, "forget") == 0) {
        choose(h);
        return nullptr;
    }
    if (!cJSON_IsString(what) || strcmp(what->valuestring, "choose") != 0 || !cJSON_IsString(name) ||
        !cJSON_IsString(id)) {
        return "That request makes no sense";
    }
    h.magic = BandUnit::Home::kMagic;
    strlcpy(h.ssid, name->valuestring, sizeof h.ssid);
    if (!address_from(id->valuestring, h.main) || !BandUnit::good(h)) {
        return "That request makes no sense";
    }
    choose(h);
    return nullptr;
}

bool in_band()
{
    Guard g(g_lock);
    return g_wanted;
}

void to_json(Json &j, const char *key)
{
    static const char *const kNames[] = {"off", "looking", "waiting", "in"};
    const midi::Played p = midi::played();
    const int64_t now = esp_timer_get_time();
    const auto lately = [&](int64_t at) { return at && now - at < kPlaysUs; };
    BandUnit::Home home;
    decltype(g_shown) shown;
    bool wanted;
    band::Keyboard keyboard;
    {
        Guard g(g_lock);
        home = g_home;
        shown = g_shown;
        wanted = g_wanted;
        keyboard = g_keyboard;
    }
    j.obj(key).str("state", kNames[static_cast<int>(wanted ? shown.state : State::Off)]);
    char id[13] = "";
    if (ready(home)) {
        const uint8_t *a = home.main;
        snprintf(id, sizeof id, "%02X%02X%02X%02X%02X%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
    }
    j.str("network", home.ssid).str("id", id).str("name", clean_utf8(home.name, sizeof home.name)).num("place", home.place);
    j.flag("removed", wanted && shown.removed);
    j.str("keyboard", keyboard.plugged ? clean_utf8(keyboard.name, sizeof keyboard.name) : std::string());
    j.obj("plays").flag("keyboard", lately(p.keyboard)).flag("page", lately(p.page));
    j.flag("band", lately(p.band) || shown.holding).end_obj();
    wifi::main_boards_json(j, "found");
    j.end_obj();
}

}  // namespace unit
