/*
 * unit.cpp
 * Description: this board as a unit of a band: found, played and asked by a main board over radio
 * Status: complete for live playing, without loops.
 * Required: instrument.h, band_unit.h, band_radio.h, band_heal.h, band_ear.h, wifi.h, web.h, app.h, ESP-IDF 5.4
 *
 * The task in here owns the radio and the BandUnit. It runs on the core of the keys and never
 * waits for storage: what is slow to find out comes from tick(), and NVS is written there.
 * On Solo it rests, and tick() listens for main boards that look for units.
 * What the instrument is and how it plays comes from outside, see instrument.h.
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
#include "band_ear.h"
#include "band_heal.h"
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
#include "nvs.h"
#include "status_light.h"
#include "web.h"
#include "wifi.h"

namespace unit {
namespace {

const char *TAG = "unit";
constexpr uint32_t kGoodbyeMs = 50;      // for the radio to get BYE out
constexpr int64_t kClockEveryUs = 50000;

using State = BandUnit::State;

TaskHandle_t g_task = nullptr;

// From network(), before anything else in here runs
Instrument *g_instrument = nullptr;
Keeper *g_keeper = nullptr;
BandUnit *g_unit = nullptr;  // only the task uses it

// Between the tasks. Held for a copy only, never while anything waits.
Lock g_lock;
BandLife g_life;             // to which main board we belong
bool g_wanted = false;       // Band, and a main board was chosen
bool g_radio = false;        // the task has the radio, or is about to take it
uint32_t g_ip = 0;
band::Keyboard g_keyboard = {};  // of the main board, while it plays this one
struct {
    State state;
    bool holding, free;
    int64_t heard, called;
    uint32_t gaps, longest_ms, restarts;
} g_shown = {};
std::atomic<bool> g_save{false};  // g_life has changed
std::atomic<int> g_set_band{-1};  // what that setting is to be, for tick()
std::atomic<bool> g_news{false};  // introduce() was called
// The band's skin, as Instrument::set_skin() keeps it for an instrument without a setting of its
// own. Written to flash by tick() once it has been the same for kSkinQuietUs
std::atomic<uint8_t> g_skin{0};
std::atomic<bool> g_skin_unsaved{false};
std::atomic<int64_t> g_skin_at{0};
constexpr int64_t kSkinQuietUs = 2000000;

BandKeep g_keep;  // only tick() uses it
FreeUnit g_free;  // on Solo, where only tick() uses it

BandUnit::Home load()
{
    BandUnit::Home h = {};
    size_t len = sizeof h;
    nvs_handle_t nvs;
    if (nvs_open("band", NVS_READONLY, &nvs) != ESP_OK) {
        return {};
    }
    const bool found = nvs_get_blob(nvs, "home", &h, &len) == ESP_OK && len == sizeof h && BandUnit::good(h);
    nvs_close(nvs);
    return found ? h : BandUnit::Home{};
}

uint8_t load_skin()
{
    uint8_t skin = 0;
    nvs_handle_t nvs;
    if (nvs_open("band", NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_u8(nvs, "skin", &skin) != ESP_OK || skin > band::kMostSkin) {
            skin = 0;
        }
        nvs_close(nvs);
    }
    return skin;
}

// At most once in kSkinQuietUs, so a main board that keeps changing it does not wear out the flash
void store_skin(bool at_once)
{
    if (!g_skin_unsaved || (!at_once && esp_timer_get_time() - g_skin_at < kSkinQuietUs)) {
        return;
    }
    g_skin_unsaved = false;
    const uint8_t skin = g_skin;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("band", NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, "skin", skin);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the skin could not be stored: %s", esp_err_to_name(err));
    }
}

void store()
{
    g_keeper->store_now();
    BandUnit::Home h;
    {
        Guard g(g_lock);
        h = g_life.home();
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("band", NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = h.set() ? nvs_set_blob(nvs, "home", &h, sizeof h) : nvs_erase_key(nvs, "home");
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

// All that a main board is told before it has us
void who_we_are(band::Hello &h)
{
    g_instrument->about(h);
    esp_read_mac(h.id, ESP_MAC_WIFI_STA);
    unsigned v[3] = {};
    sscanf(esp_app_get_description()->version, "%u.%u.%u", &v[0], &v[1], &v[2]);
    std::copy(v, v + 3, h.fw);
    h.abilities |= band::CAN_SKIN;  // every instrument keeps it, see Instrument::set_skin()
}

bool takes_files() { return web::use().answering; }

// In the task of the radio --------------------------------------------------------------

SharedClock g_clock;
int g_sounds = 0;  // as described last
RadioHealth g_health;

bool radio_on()
{
    const band_radio::Figures f = band_radio::figures();
    g_health.start(esp_timer_get_time(), f.received + f.confirmed, f.refused + f.silent);
    return band_radio::start(band_radio::Role::Unit);
}

// Not seen to happen yet. Keys come only this way, so it is worth looking after
void keep_radio_on(bool linked)
{
    const band_radio::Figures f = band_radio::figures();
    if (!g_health.restart({esp_timer_get_time(), band_radio::on(), linked, g_unit->heard(), f.received + f.confirmed,
                           f.refused + f.silent})) {
        return;
    }
    ESP_LOGW(TAG, "nothing gets through, starting ESP-NOW again");
    band_radio::stop();
    g_unit->radio_restarted();
    band_radio::start(band_radio::Role::Unit);
}

void hear(const band_radio::Event &e)
{
    if (e.kind == band_radio::Event::Sent) {
        g_unit->sent(e.peer, e.arrived);
    } else if (e.kind == band_radio::Event::Frame) {
        g_unit->received(e.peer, e.to_all, e.data, e.len, e.at, esp_timer_get_time());
    }
}

// again: it starts with the same main board right after, see BandUnit::stop()
void leave(bool again)
{
    g_unit->stop(again);
    const int64_t until = esp_timer_get_time() + kGoodbyeMs * 1000;
    band_radio::Event e;
    while (esp_timer_get_time() < until) {
        band_radio::next(e, 10);  // what still comes is for nobody
    }
    band_radio::stop();
    g_instrument->begins(false);
}

// What the other tasks look at, and what is to be kept
void show(uint32_t choice)
{
    const int64_t now = esp_timer_get_time();
    const State state = g_unit->state(now);
    const bool kept = g_unit->take_changed();
    const bool over = g_unit->on() && g_unit->over() != BandUnit::Over::No;
    const bool is_free = g_unit->free(now);
    BandUnit::Home other;
    const bool invited = g_unit->take_invite(other) && !takes_files();  // or it comes again
    const BandUnit::Figures figures = g_unit->figures();
    bool news;
    {
        Guard g(g_lock);
        news = state != g_shown.state || is_free != g_shown.free;
        g_shown = {state, g_unit->holding(), is_free, g_unit->heard(), g_unit->called(),
                   figures.gaps, static_cast<uint32_t>(figures.longest_gap / 1000), g_health.count()};
        if (choice != g_life.choice() || !g_unit->on()) {
            // Somebody has chosen another one just now
        } else if (over) {
            g_life.over(g_unit->removed());
            g_set_band = 0;
            g_save = news = true;
        } else if (invited) {
            g_life.invited(other);
            g_save = news = true;
        } else {
            if (memcmp(&g_life.home(), &g_unit->home(), sizeof other) != 0) {
                g_life.update(g_unit->home());
                news = true;
            }
            if (kept) {
                g_save = true;
            }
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
    int64_t clock_read = 0;
    for (;;) {
        BandUnit::Home home, former;
        uint32_t now_choice, now_ip;
        bool wanted;
        {
            Guard g(g_lock);
            now_choice = g_life.choice();
            wanted = g_wanted;
            now_ip = g_ip;
            home = g_life.home();
            former = g_life.former();
            g_radio = wanted || g_unit->on();
        }
        if (now_choice != choice || wanted != g_unit->on()) {
            // Invited again by the main board it has, which keeps the band's skin
            const bool again = wanted && g_unit->on() && memcmp(home.main, g_unit->home().main, sizeof home.main) == 0;
            if (g_unit->on()) {
                leave(again);
            }
            choice = now_choice;
            if (wanted && radio_on()) {
                g_clock = SharedClock();
                g_instrument->begins(true);
                g_unit->start(home, esp_random(), esp_timer_get_time(), former);
                ip = now_ip;
            } else if (again) {
                g_instrument->set_skin(0);  // it did not get back after all
            }
            show(choice);
        }
        if (!g_unit->on()) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            continue;
        }
        if (now_ip != ip) {
            ip = now_ip;
            g_unit->introduce();
        }
        const int sounds = g_instrument->sounds();
        if (g_news.exchange(false) || g_sounds != sounds) {
            g_sounds = sounds;
            g_unit->introduce();  // the main board then asks for the list again, with the new range
        }
        band_radio::Event e;
        if (band_radio::next(e, 10)) {
            hear(e);
        }
        if (stops != g_instrument->stops()) {  // before tick(), or the tune could start just now
            stops = g_instrument->stops();
            g_unit->cancel_tune();
        }
        const int64_t now = esp_timer_get_time();
        if (now - clock_read >= kClockEveryUs) {
            clock_read = now;
            g_clock.at(band_radio::clock(), now);  // without the network it goes on from here
        }
        g_unit->tick(now);
        keep_radio_on(ip != 0);
        if (g_unit->waits()) {
            g_instrument->tune_waits();
        }
        show(choice);
    }
}

bool has_home()
{
    Guard g(g_lock);
    return g_life.home().set();
}

void choose(const BandUnit::Home &home)
{
    {
        Guard g(g_lock);
        g_life.choose(home);
    }
    g_save = true;
}

// With g_lock held
wifi::Band plan()
{
    wifi::Band b = {};
    if (g_wanted) {
        const BandUnit::Home &home = g_life.home();
        memcpy(b.ssid, home.ssid, sizeof b.ssid);
        memcpy(b.address, home.main, sizeof b.address);
        b.channel = home.channel;
        b.holding = g_shown.holding;
        b.choice = g_life.choice();
        b.heard = g_shown.heard;
    }
    b.free = !g_wanted || g_shown.free;
    b.called = g_wanted ? g_shown.called : g_free.called();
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

// On Solo, and with Band as long as no main board was chosen
void listen()
{
    const int64_t now = esp_timer_get_time();
    static uint32_t answers = 0;
    static bool first = true;
    if (first) {
        first = false;
        answers = esp_random();
        g_free.start(esp_random());
    }
    if (!band_ear::open()) {
        return;
    }
    band_ear::listen(g_free, now);
    uint8_t to[6];
    uint32_t number;
    if (g_free.due(now, to, number)) {
        band::Hello h = {};
        who_we_are(h);
        uint8_t frame[band::kMaxFrame];
        // No place: somebody has set this unit to Solo, so no band takes it back by itself
        const size_t len = FreeUnit::answer(h, 0, static_cast<uint16_t>(answers++), frame);
        band_ear::say(to, frame, len);
    }
    BandUnit::Home h;
    if (g_free.take_invite(h) && !takes_files()) {  // or it comes again
        ESP_LOGI(TAG, "taken into a band by \"%s\"", h.ssid);
        {
            Guard g(g_lock);
            g_life.invited(h);
        }
        g_save = true;
        g_set_band = 1;
        app::changed();
    }
}

}  // namespace

bool Instrument::send(const uint8_t to[6], const uint8_t *frame, size_t len)
{
    return band_radio::send(to, frame, len);
}

uint64_t Instrument::clock() { return g_clock.at(band_radio::clock(), esp_timer_get_time()); }
void Instrument::new_clock() { g_clock.restart(esp_timer_get_time()); }

void Instrument::describe(band::Hello &h)
{
    who_we_are(h);
    h.sounds = static_cast<uint16_t>(g_sounds = sounds());
    Guard g(g_lock);
    h.ip = g_ip;
}

void Instrument::keyboard(const band::Keyboard &k)
{
    ESP_LOGI(TAG, "the keyboard of the main board %s", k.plugged ? "plays here" : "is gone");
    Guard g(g_lock);
    g_keyboard = k;
}

bool Instrument::set_skin(uint8_t number)
{
    number = number <= band::kMostSkin ? number : 0;
    if (g_skin.exchange(number) != number) {
        g_skin_at = esp_timer_get_time();
        g_skin_unsaved = true;
        app::changed();
    }
    return true;
}

uint8_t Instrument::skin() { return g_skin; }

void Instrument::left()
{
    release();
    Guard g(g_lock);
    g_keyboard = {};
}

wifi::Band network(Instrument &instrument, Keeper &keeper)
{
    g_instrument = &instrument;
    g_keeper = &keeper;
    g_unit = &in_psram<BandUnit>(instrument);
    g_life = BandLife(load());
    g_skin = load_skin();
    if (!g_life.begin()) {  // it was there only until the power went off
        keeper.set_band(false);
        instrument.set_skin(0);  // and its skin with it
        store();  // now, or it would be back after the power goes off again
        store_skin(true);
    }
    g_wanted = keeper.band() && g_life.home().set();
    return plan();
}

// On Solo there is none, and its memory stays free. listen() needs none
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
    const bool busy = g_keeper->busy();
    const bool save = g_save.exchange(false);  // first, as the other task sets it last
    if (const int to = g_set_band.exchange(-1); to >= 0) {
        g_keeper->set_band(to);
        app::changed();
    }
    if (save) {
        g_keep.want(esp_timer_get_time());
    }
    if (g_keep.due(esp_timer_get_time(), !busy)) {
        store();
    }
    store_skin(false);
    const uint32_t ip = wifi::band_address();
    wifi::Band net;
    band::Keyboard keyboard;
    bool in, alone;
    const bool band = g_keeper->band();
    if (band && has_home()) {
        band_ear::close();  // before the task may start the other one
    }
    {
        Guard g(g_lock);
        keyboard = g_keyboard;
        g_ip = ip;
        const bool wanted = band && g_life.home().set();
        if (wanted != g_wanted) {
            g_wanted = wanted;
            g_shown = {};
            if (g_task) {
                xTaskNotifyGive(g_task);
            }
        }
        in = g_shown.state == State::In;
        alone = !g_wanted && !g_radio;
        net = plan();
        status_light::looking(wanted && g_shown.state == State::Looking);
    }
    static band::Keyboard told = {};
    if (memcmp(&keyboard, &told, sizeof told) != 0) {
        told = keyboard;
        g_keeper->keyboard(keyboard);
    }
    g_keeper->tick(in, g_wanted);
    if (alone) {
        listen();
    }
    start();  // if this is the first time, or there was no memory for it
    net.holding = net.holding || g_keeper->holding();
    net.busy = net.holding || busy || takes_files();
    wifi::band(net);
}

void introduce() { g_news = true; }

uint8_t skin() { return g_instrument ? g_instrument->skin() : 0; }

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

void stats_json(Json &j, const char *key)
{
    Guard g(g_lock);
    if (g_wanted) {
        j.obj(key).num("gaps", g_shown.gaps).num("longestMs", g_shown.longest_ms);
        j.num("restarts", g_shown.restarts).end_obj();
    }
}

void to_json(Json &j, const char *key)
{
    static const char *const kNames[] = {"off", "looking", "waiting", "in"};
    BandUnit::Home home;
    decltype(g_shown) shown;
    bool wanted, removed;
    band::Keyboard keyboard;
    {
        Guard g(g_lock);
        home = g_life.home();
        removed = g_life.removed();
        shown = g_shown;
        wanted = g_wanted;
        keyboard = g_keyboard;
    }
    j.obj(key).str("state", kNames[static_cast<int>(wanted ? shown.state : State::Off)]);
    char id[13] = "";
    if (home.set()) {
        const uint8_t *a = home.main;
        snprintf(id, sizeof id, "%02X%02X%02X%02X%02X%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
    }
    j.str("network", home.ssid).str("id", id).str("name", clean_utf8(home.name, sizeof home.name)).num("place", home.place);
    j.flag("removed", removed).flag("free", !wanted || shown.free).flag("forNow", home.for_now());
    j.str("keyboard", keyboard.plugged ? clean_utf8(keyboard.name, sizeof keyboard.name) : std::string());
    g_keeper->json(j, shown.holding);
    wifi::main_boards_json(j, "found");
    j.end_obj();
}

}  // namespace unit
