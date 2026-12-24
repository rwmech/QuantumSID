/*
 * loop_task.cpp
 * Description: runs the loops on the main board: their task, their memory and their files
 * Status: complete for loops and for a song as a MIDI file, not yet run on hardware
 * Required: loop_task.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "loop_task.h"

#include <errno.h>
#include <stdio.h>

#include <algorithm>
#include <new>

#include "app.h"
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "status_light.h"
#include "storage.h"
#include "util.h"

namespace loops {
namespace {

const char *TAG = "loops";
constexpr int64_t kLongestUs = 20000;  // an instrument that comes or goes is noticed after this
constexpr int64_t kShortestUs = 100;   // and whoever is next in line gets this much
constexpr int64_t kNewsUs = 50000;

Lock g_lock;
TaskHandle_t g_task = nullptr;
esp_timer_handle_t g_timer = nullptr;
Looping *g_loops = nullptr;  // neither goes away again
Inbox *g_inbox = nullptr;

struct Own : Looping::Gate {
    void take() override { g_lock.take(); }
    void give(bool) override { g_lock.give(); }
} g_gate;

// One file for each instrument, named by its id. The partition is the one that a SID keeps its
// tunes in
struct Disk : Looping::Files {
    Is read(const uint8_t id[6], uint8_t *to, size_t room, size_t &size) override
    {
        if (storage::starting()) {
            return Is::NotYet;
        }
        if (!storage::ok()) {
            return Is::Broken;
        }
        char path[32];
        FILE *const f = fopen(name(id, path), "rb");
        if (!f) {
            return errno == ENOENT ? Is::None : Is::Broken;
        }
        size = fread(to, 1, room, f);
        const bool good = !ferror(f);
        fclose(f);
        return good ? Is::There : Is::Broken;
    }
    bool write(const uint8_t id[6], const uint8_t *data, size_t size) override
    {
        char path[32];
        const bool ok = storage::make_folder("/fs/b") && storage::save(name(id, path), data, size);
        if (!ok) {
            ESP_LOGE(TAG, "could not store %s", path);
        }
        return ok;
    }
    static const char *name(const uint8_t id[6], char (&path)[32])
    {
        snprintf(path, sizeof path, "/fs/b/%02x%02x%02x%02x%02x%02x", id[0], id[1], id[2], id[3], id[4], id[5]);
        return path;
    }
} g_disk;

// The songs kept on the board, in the same partition, see loops/song_list.h
struct Shelf : song_list::Store {
    Is read(const char *path, uint8_t *to, size_t room, size_t &size) override
    {
        if (!storage::ok()) {
            return Is::Broken;
        }
        FILE *const f = fopen(path, "rb");
        if (!f) {
            return errno == ENOENT ? Is::None : Is::Broken;
        }
        size = fread(to, 1, room, f);
        const bool good = !ferror(f);
        fclose(f);
        return good ? Is::There : Is::Broken;
    }
    bool save(const char *path, const void *data, size_t size) override
    {
        storage::count_if_tight(size);
        const bool ok = storage::make_folder("/fs/s") && storage::save(path, data, size);
        if (!ok) {
            ESP_LOGE(TAG, "could not store %s", path);
        }
        return ok;
    }
    bool drop(const char *path) override { return storage::drop(path); }
    size_t free_bytes() override
    {
        size_t total = 0, used = 0;
        storage::usage(&total, &used);
        return used < total ? total - used : 0;
    }
} g_shelf;

int64_t now_us() { return esp_timer_get_time(); }

void run(void *)
{
    int64_t news_at = 0;
    for (;;) {
        const int64_t due = g_loops->run(now_us());
        const int64_t now = now_us();
        if (now >= news_at) {
            news_at = now + kNewsUs;
            if (g_loops->news(now)) {
                app::changed();
            }
        }
        // FreeRTOS counts in whole milliseconds, which can be heard
        esp_timer_start_once(g_timer, static_cast<uint64_t>(std::clamp(due - now_us(), kShortestUs, kLongestUs)));
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2 * kLongestUs / 1000));
        esp_timer_stop(g_timer);
    }
}

}  // namespace

void start(Conductor &band, Looping::Gate &gate)
{
    Looping::Room &room = in_psram<Looping::Room>();
    void *const own = heap_caps_calloc(1, sizeof(Looping), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    void *const box = heap_caps_calloc(1, sizeof(Inbox), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(own && box ? ESP_OK : ESP_ERR_NO_MEM);
    g_inbox = new (box) Inbox();
    g_loops = new (own) Looping(room, band, *g_inbox, g_gate, gate);
    g_loops->count_from(1 + esp_random() % Looping::kMostStart);
    g_loops->use_shelf(g_shelf);
    band.listen(g_inbox);
    esp_timer_create_args_t args = {};
    args.callback = [](void *) { wake(); };
    args.name = "loops";
    ESP_ERROR_CHECK(esp_timer_create(&args, &g_timer));
    // The deepest path comes to about 4,750 bytes by adding up the frames of the image, with logging
    if (xTaskCreatePinnedToCore(run, "loops", 6144, nullptr, kPrioLoops, &g_task, kCoreMidi) != pdPASS) {
        ESP_LOGE(TAG, "the task of the loops did not start");
        status_light::error(INT32_MAX);
    }
    ESP_LOGI(TAG, "%u KB outside, %u bytes inside, %u KB left outside", unsigned(sizeof room / 1024),
             unsigned(sizeof(Looping) + sizeof(Inbox)), unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

void wake()
{
    if (g_task) {
        xTaskNotifyGive(g_task);
    }
}

void tick()
{
    g_loops->keep(g_disk, now_us());
    g_loops->keep_copy(now_us());
}
void save_at_once() { g_loops->keep(g_disk, now_us(), true); }

bool playing()
{
    loop_json::View v;
    g_loops->look(v, now_us());
    return std::any_of(std::begin(v.track), std::end(v.track), [](const loop_json::View::Track &t) {
        using State = band::Looper::State;
        return t.state == State::Playing || t.state == State::Recording || t.state == State::Over;
    });
}

void state_json(Json &j)
{
    static loop_json::View v;  // the web server is one task
    g_loops->look(v, now_us(), true);
    loop_json::state(j, "loops", v);
}

size_t pattern(int track, int slot, uint8_t *out, size_t room) { return g_loops->pattern(track, slot, out, room); }

bool song_json(Json &j) { return g_loops->song(j); }
void patterns_json(Json &j) { g_loops->patterns(j); }

const char *change(const cJSON *body, uint32_t &changed, uint32_t &song)
{
    const char *const problem = g_loops->change(body, now_us(), changed, &song);
    wake();
    return problem;
}

void keep_clock(const cJSON *body, int tempo, int beats) { g_loops->keep_clock(body, now_us(), tempo, beats); }

const char *edit(const uint8_t *data, size_t size, uint32_t &changed)
{
    const char *const problem = g_loops->edit(data, size, now_us(), changed);
    wake();
    return problem;
}

uint8_t *song_file() { return g_loops->song_file(); }
const char *open_song(size_t size, Json &offer) { return g_loops->open_song(size, now_us(), offer); }

const char *load_song(const cJSON *body, Json &left)
{
    const char *const problem = g_loops->load_song(body, now_us(), left);
    wake();
    return problem;
}

size_t write_song(int64_t date) { return g_loops->write_song(date, now_us()); }
const char *why_not_written() { return g_loops->why_not_written(); }

void hold_file()
{
    while (!g_loops->take_file()) {
        vTaskDelay(1);  // a recovery copy is being written, which takes a moment
    }
}
void let_file() { g_loops->give_file(); }
const char *shelf(const cJSON *body, Json &out) { return g_loops->shelf(body, now_us(), out); }
void shelf_list(Json &j) { g_loops->shelf_list(j); }
size_t read_size() { return g_loops->read_size(); }
const uint8_t *song_written() { return g_loops->song_written(); }

int latest_us() { return g_loops->latest_us(); }
int stack_left() { return g_task ? static_cast<int>(uxTaskGetStackHighWaterMark(g_task)) : 0; }

}  // namespace loops
