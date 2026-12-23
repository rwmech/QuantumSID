/*
 * player.cpp
 * Description: plays tunes from the library on the module, with playlist, shuffle and repeat
 * Status: complete, not yet run against a module
 * Required: library.h, link.h, common/ protocol constants
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "player.h"

#include <string.h>

#include <algorithm>
#include <atomic>
#include <vector>

#include "app.h"
#include "band_protocol.h"
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"

#include "freertos/queue.h"
#include "freertos/task.h"
#include "lengths.h"
#include "library.h"
#include "link.h"
#include "mutes.h"
#include "qsid_crc.h"
#include "qsid_protocol.h"
#include "settings.h"
#include "sound.h"

namespace player {
namespace {

const char *TAG = "player";

// Tune data goes out in short frames so that a key pressed during a load waits for
// one of them at most: 128 bytes are 1.4 ms on the wire.
constexpr size_t kChunk = 128;
constexpr int kMaxSkips = 5;
constexpr size_t kMaxHistory = 50;

enum class State : uint8_t { Stopped, Loading, Playing, Paused };
const char *kStateNames[] = {"stopped", "loading", "playing", "paused"};

struct Message {
    Cmd cmd;
    uint16_t song;
    uint32_t id;
};

QueueHandle_t g_queue = nullptr;
std::atomic<uint32_t> g_stops{0};
uint8_t *g_buffer = nullptr;

Lock g_lock;  // guards what to_json() reads
State g_state = State::Stopped;
library::Tune g_tune = {};
bool g_demo = false;
uint16_t g_song = 0;
std::string g_notice;

// Only the player task touches these
std::vector<uint32_t> g_history;
std::vector<uint32_t> g_bag;  // for shuffle, what is still to come
bool g_bag_filled = false;    // since the last end of the list
uint32_t g_status_serial = 0;
int g_idle_seen = 0;
SongEnd g_end;

void set(State s, const char *notice = "")
{
    {
        Guard g(g_lock);
        g_state = s;
        g_notice = notice;
    }
    app::changed();
}

State state()
{
    Guard g(g_lock);
    return g_state;
}

bool post(Cmd cmd, uint32_t id = 0, uint16_t song = 0)
{
    const Message m = {cmd, song, id};
    return g_queue && xQueueSend(g_queue, &m, 0) == pdTRUE;
}

// Stops a load early if the user has already asked for something else. A pause waits until
// the tune is there, so that playing on finds it.
bool newer_command()
{
    Message next;
    return xQueuePeek(g_queue, &next, 0) == pdTRUE && next.cmd != Cmd::Pause && next.cmd != Cmd::PlayPause;
}

enum class Load { Ok, Failed, Cancelled };

Load upload(uint32_t size, int &result)
{
    uint8_t head[4];
    qsid::put_u32(head, size);
    result = modlink::command(qsid::CMD_TUNE_BEGIN, head, 4);
    if (result != modlink::kOk) {
        return Load::Failed;
    }
    for (uint32_t at = 0; at < size; at += kChunk) {
        if (newer_command()) {
            return Load::Cancelled;
        }
        const size_t n = std::min<size_t>(kChunk, size - at);
        uint8_t frame[4 + kChunk];
        qsid::put_u32(frame, at);
        memcpy(frame + 4, g_buffer + at, n);
        result = modlink::command(qsid::CMD_TUNE_DATA, frame, 4 + n);
        if (result != modlink::kOk) {
            return Load::Failed;
        }
    }
    uint8_t tail[4];
    qsid::put_u32(tail, qsid::crc32(g_buffer, size));
    result = modlink::command(qsid::CMD_TUNE_END, tail, 4);
    return result == modlink::kOk ? Load::Ok : Load::Failed;
}

bool start_song(uint16_t song)
{
    const uint8_t n = song > 255 ? 0 : song;
    sound::stop_demo();  // its next note would stop the tune again
    mutes::song(song);
    const int r = modlink::command(qsid::CMD_PLAY, &n, 1);
    if (r != modlink::kOk) {
        set(State::Stopped, modlink::result_text(r));
        return false;
    }
    {
        Guard g(g_lock);
        g_song = song;
    }
    g_idle_seen = 0;
    g_end.start();
    g_status_serial = modlink::status().serial + 1;  // skip an answer already on its way
    set(State::Playing);
    modlink::poll_now();
    return true;
}

// Before the module was told of a new tune. The one before it would play on, with nothing on the page.
void give_up(const char *why)
{
    if (state() != State::Stopped && modlink::module().connected) {
        modlink::command(qsid::CMD_STOP, nullptr, 0);
    }
    set(State::Stopped, why);
}

// Returns false only if this tune cannot play and the list may move on.
bool load_and_play(uint32_t id, uint16_t song)
{
    library::Tune t;
    if (!library::get(id, t)) {
        give_up("That tune is no longer in the library");
        return false;
    }
    {
        Guard g(g_lock);
        g_tune = t;
        g_demo = false;
        g_song = song ? song : t.first;
    }
    const modlink::Module m = modlink::module();
    if (!m.connected) {
        set(State::Stopped, "The sound module is not connected");
        return true;
    }
    if (m.max_tune && t.size > m.max_tune) {
        give_up("This tune is too large for the module");
        return false;
    }
    set(State::Loading);
    const size_t size = library::load(id, g_buffer, library::kMaxFile);
    if (size == 0) {
        give_up("The tune could not be read from storage");
        return false;
    }
    mutes::tune(id, qsid::crc32(g_buffer, size));
    mutes::song(song ? song : t.first);  // now, so that what is moved during the upload is moved for this one
    // A lost ACK leaves it open whether the module has the data, so the whole
    // upload starts again instead of guessing.
    int result = modlink::kOk;
    for (int tries = 0; tries < 3; tries++) {
        const Load l = upload(size, result);
        if (l == Load::Cancelled) {
            set(State::Stopped);
            return true;
        }
        if (l == Load::Ok) {
            return start_song(song ? song : t.first);
        }
        if (result == modlink::kRejected || result == modlink::kOffline ||
            result == modlink::kMismatch || result == qsid::RES_SOUND_OFF) {
            break;  // trying again changes nothing
        }
        ESP_LOGW(TAG, "upload failed (%s), starting over", modlink::result_text(result));
    }
    set(State::Stopped, result == modlink::kRejected ? "The module cannot play this tune"
                                                  : modlink::result_text(result));
    return result != modlink::kRejected;
}

// The tune after the current one, 0 at the end of the list
uint32_t pick_next(bool by_user)
{
    const int n = library::count();
    if (n == 0) {
        return 0;
    }
    const bool wrap = by_user || settings::get(Set::Repeat) == 1;
    library::Tune t;
    if (settings::get(Set::Shuffle)) {
        for (int pass = 0; pass < 2; pass++) {
            while (!g_bag.empty()) {
                const size_t i = esp_random() % g_bag.size();
                const uint32_t id = g_bag[i];
                g_bag[i] = g_bag.back();
                g_bag.pop_back();
                if (library::index_of(id) >= 0 && (id != g_tune.id || n == 1)) {
                    return id;
                }
            }
            if (pass == 1 || (!wrap && g_bag_filled)) {
                break;
            }
            for (int i = 0; i < n; i++) {
                if (library::at(i, t) && (t.id != g_tune.id || (wrap && n == 1))) {
                    g_bag.push_back(t.id);
                }
            }
            g_bag_filled = true;
        }
        g_bag_filled = false;
        return 0;
    }
    g_bag.clear();
    g_bag_filled = false;
    int i = library::index_of(g_tune.id) + 1;
    if (i >= n) {
        if (!wrap) {
            return 0;
        }
        i = 0;
    }
    return library::at(i, t) ? t.id : 0;
}

uint32_t pick_previous()
{
    while (!g_history.empty()) {
        const uint32_t id = g_history.back();
        g_history.pop_back();
        if (library::index_of(id) >= 0 && id != g_tune.id) {
            return id;
        }
    }
    const int n = library::count();
    library::Tune t;
    const int i = library::index_of(g_tune.id);
    return n && library::at(i > 0 ? i - 1 : n - 1, t) ? t.id : 0;
}

void remember_current()
{
    if (g_tune.id && !g_demo) {
        g_history.push_back(g_tune.id);
        if (g_history.size() > kMaxHistory) {
            g_history.erase(g_history.begin());
        }
    }
}

void advance(bool by_user)
{
    for (int skips = 0; skips < kMaxSkips; skips++) {
        const uint32_t id = pick_next(by_user);
        if (id == 0) {
            modlink::command(qsid::CMD_STOP, nullptr, 0);
            set(State::Stopped, library::count() ? "End of the list" : "The library is empty");
            return;
        }
        remember_current();
        if (load_and_play(id, 0)) {
            return;
        }
    }
}

void handle(const Message &m)
{
    switch (m.cmd) {
    case Cmd::Play:
        if (m.id != g_tune.id) {
            remember_current();
            g_bag.erase(std::remove(g_bag.begin(), g_bag.end(), m.id), g_bag.end());
        }
        load_and_play(m.id, m.song);
        break;
    case Cmd::Song:
        // The module keeps the file after a stop, but not over a restart, so a tune
        // that is not playing is sent again.
        if (!g_tune.id || m.song < 1 || m.song > g_tune.songs) {
            break;
        }
        if (state() == State::Playing || state() == State::Paused) {
            start_song(m.song);
        } else {
            load_and_play(g_tune.id, m.song);
        }
        break;
    case Cmd::Pause:
        if (state() == State::Playing && modlink::command(qsid::CMD_PAUSE, nullptr, 0) == modlink::kOk) {
            set(State::Paused);
            g_status_serial = modlink::status().serial + 1;
        }
        break;
    case Cmd::Resume:
        if (state() == State::Paused && modlink::command(qsid::CMD_RESUME, nullptr, 0) == modlink::kOk) {
            set(State::Playing);
            g_status_serial = modlink::status().serial + 1;
        } else if (state() == State::Stopped && g_tune.id) {
            load_and_play(g_tune.id, g_song);
        }
        break;
    case Cmd::Stop: {
        const int r = modlink::command(qsid::CMD_STOP, nullptr, 0);
        set(State::Stopped, r == modlink::kOk ? "" : modlink::result_text(r));
        break;
    }
    case Cmd::PlayPause:
        if (state() == State::Stopped && !g_tune.id) {
            advance(true);
        } else {
            handle({state() == State::Playing ? Cmd::Pause : Cmd::Resume, 0, 0});
        }
        break;
    case Cmd::NextSong:
        if (g_tune.id) {
            handle({Cmd::Song, static_cast<uint16_t>(g_song % g_tune.songs + 1), 0});
        }
        break;
    case Cmd::Next:
        advance(true);
        break;
    case Cmd::Previous:
        if (const uint32_t id = pick_previous()) {
            load_and_play(id, 0);
        }
        break;
    case Cmd::Demo: {
        sound::stop_demo();
        mutes::tune(0, 0);
        mutes::song(1);
        const int r = modlink::command(qsid::CMD_PLAY_DEMO, nullptr, 0);
        if (r == modlink::kOk) {
            {
                Guard g(g_lock);
                g_tune = {};
                g_demo = true;
                g_song = 1;
            }
            g_idle_seen = 0;
            g_status_serial = modlink::status().serial + 1;
            set(State::Playing);
        } else {
            set(State::Stopped, modlink::result_text(r));
        }
        break;
    }
    case Cmd::KeyStop:
        if (state() != State::Stopped) {
            set(State::Stopped, "Stopped by a key");
        }
        break;
    case Cmd::Error:
        set(State::Stopped, "The module stopped this tune because it failed");
        break;
    case Cmd::Lost:
        if (state() != State::Stopped) {
            set(State::Stopped, "The module restarted");
        }
        break;
    }
    modlink::poll_now();
}

// Compares what the module reports with what should be happening.
void follow_module()
{
    const modlink::Status s = modlink::status();
    if (int32_t(s.serial - g_status_serial) <= 0) {
        return;
    }
    g_status_serial = s.serial;
    const State now = state();
    if (now != State::Playing && now != State::Paused) {
        return;
    }
    if (s.state == 0 || s.state == 3) {
        // Two answers in a row, so one that crossed a command does not count
        if (++g_idle_seen >= 2) {
            set(State::Stopped, s.state == 3 ? "Stopped by a key" : "");
        }
        return;
    }
    g_idle_seen = 0;
    if (now == State::Playing && !g_demo &&
        g_end.reached(s.ms, lengths::of(g_tune.id, g_song), settings::get(Set::AutoNext),
                      settings::get(Set::SongLength) * 1000u)) {
        if (settings::get(Set::Repeat) == 2) {
            start_song(g_song);
        } else {
            advance(false);
        }
    }
}

void task(void *)
{
    for (;;) {
        Message m;
        if (xQueueReceive(g_queue, &m, pdMS_TO_TICKS(100)) == pdTRUE) {
            handle(m);
        } else {
            follow_module();
        }
        if (!mutes::tick()) {
            set(state(), "The tune storage is full, so the voices that are off are not remembered");
        }
    }
}

}  // namespace

void start()
{
    g_queue = xQueueCreate(16, sizeof(Message));
    g_buffer = static_cast<uint8_t *>(heap_caps_malloc(library::kMaxFile, MALLOC_CAP_SPIRAM));
    if (!g_buffer) {
        ESP_LOGE(TAG, "no memory for the tune buffer");
        return;
    }
    xTaskCreatePinnedToCore(task, "player", 6144, nullptr, kPrioPlayer, nullptr, kCoreWeb);
}

bool send(Cmd cmd, uint32_t id, uint16_t song)
{
    g_stops += cmd == Cmd::Stop;
    return post(cmd, id, song);
}

uint32_t stops() { return g_stops; }

void forget(uint32_t id)
{
    bool current;
    {
        Guard g(g_lock);
        current = g_tune.id == id;
    }
    if (current) {
        post(Cmd::Stop);
    }
}

void chosen(uint32_t &id, uint16_t &song)
{
    Guard g(g_lock);
    id = g_tune.id;
    song = g_song;
}

void describe(band::TuneState &out)
{
    static const uint8_t kPhases[] = {band::TUNE_NONE, band::TUNE_LOADING, band::TUNE_PLAYING, band::TUNE_PAUSED};
    const modlink::Status s = modlink::status();
    uint32_t id;
    uint16_t song;
    chosen(id, song);
    const Length length = lengths::of(id, song);
    out = {};
    Guard g(g_lock);
    out.phase = kPhases[static_cast<int>(g_state)];
    out.song = static_cast<uint8_t>(std::min<int>(g_song, 255));
    out.songs = static_cast<uint8_t>(g_demo ? 1 : std::min<int>(g_tune.songs, 255));
    out.voices = static_cast<uint8_t>(7 & ~settings::get(Set::Mute));
    out.id = g_tune.id;
    out.position_ms = g_state == State::Playing || g_state == State::Paused ? s.ms : 0;
    out.length_ms = length.ms;
    const std::string title = g_demo ? "Built-in demo" : latin1_to_utf8(g_tune.title, 32);
    strlcpy(out.name, clean_utf8(title.c_str(), sizeof out.name - 1).c_str(), sizeof out.name);
}

void to_json(Json &j, const char *key)
{
    const modlink::Status s = modlink::status();
    uint32_t id;
    uint16_t song;
    chosen(id, song);
    const Length length = lengths::of(id, song);  // not with our lock held, see lengths.cpp
    Guard g(g_lock);
    j.obj(key);
    j.str("state", kStateNames[static_cast<int>(g_state)]);
    j.num("id", g_tune.id).flag("demo", g_demo);
    j.num("song", g_song).num("songs", g_demo ? 1 : g_tune.songs);
    j.str("title", g_demo ? "Built-in demo" : latin1_to_utf8(g_tune.title, 32));
    j.str("author", latin1_to_utf8(g_tune.author, 32));
    j.str("year", latin1_to_utf8(g_tune.year, 32));
    j.str("name", g_tune.name);
    j.num("ms", g_state == State::Playing || g_state == State::Paused ? s.ms : 0);
    j.num("length", length.ms).str("lengthIs", how_name(length.how));
    j.num("chip", s.chip).num("clock", g_demo ? 0 : g_tune.clock).str("notice", g_notice);
    j.end_obj();
}

}  // namespace player
