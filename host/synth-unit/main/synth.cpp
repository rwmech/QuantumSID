/*
 * synth.cpp
 * Description: one task that owns the engine. Everybody else leaves messages for it. It also
 *              plays the demos, runs the load test and moves the light
 * Status: complete, not yet run on hardware
 * Required: engine.h, audio.h, demo.h, sounds.h, status_light.h (host/esp32-web)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "synth.h"

#include <stdio.h>

#include <atomic>

#include "board.h"
#include "demo.h"
#include "engine.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sounds.h"
#include "status_light.h"

namespace synth {
namespace {

const char *TAG = "synth";
constexpr int kFirstSound = 0;
constexpr int kFirstVolume = 64;
constexpr int kQueue = 128;
constexpr unsigned kOverloadPercent = 98;

enum class What : uint8_t { Note, Bend, Controller, Release, Choose, Patch, Voices, Demo, Test };
struct Message {
    What what;
    int16_t a, b;
};

QueueHandle_t g_queue;
std::atomic<bool> g_lost{false};  // a message was dropped, it may have been a key up
std::atomic<bool> g_lost_release{false};  // it was a release()
std::atomic<bool> g_stop{false};
std::atomic<bool> g_testing{false};
std::atomic<int> g_volume{kFirstVolume};
std::atomic<bool> g_muted{false};

portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
State g_state = {};  // what state() gives out, under g_lock

// Only the player task uses these
demo::Player g_player;
uint8_t g_last_key = 60;
uint32_t g_down[4] = {};  // the keys that are held, as the messages say
bool g_pedal = false;
bool g_struck = false;  // a key since the sound was loaded: something may sound, or fade

void let_go_all()
{
    for (uint32_t &w : g_down) w = 0;
    g_pedal = false;
}

int held()
{
    int n = g_pedal;
    for (const uint32_t w : g_down) n += __builtin_popcount(w);
    return n;
}

uint32_t now_ms() { return esp_timer_get_time() / 1000; }

void post(What what, int a = 0, int b = 0)
{
    if (!g_queue) return;
    const Message m = {what, static_cast<int16_t>(a), static_cast<int16_t>(b)};
    if (!g_testing && xQueueSend(g_queue, &m, 0) == pdTRUE) return;
    if (what == What::Release) g_lost_release = true;
    g_lost = true;  // last, catch_up() looks at the other one after it
}

void publish()
{
    const int sound = engine::chosen(), voices = engine::voices(), most = engine::max_voices();
    portENTER_CRITICAL(&g_lock);
    g_state.sound = sound;
    g_state.voices = voices;
    g_state.max_voices = most;
    g_state.held_back = engine::held_back();
    g_state.refused = engine::refused();
    g_state.demo = g_player.playing();
    g_state.held = held();
    portEXIT_CRITICAL(&g_lock);
}

// Loading takes some ten milliseconds, in which half a sound could be heard
template <typename Load>
bool quietly(Load load)
{
    audio::mute(true);
    vTaskDelay(pdMS_TO_TICKS(15));
    const bool ok = load();
    g_struck = false;
    vTaskDelay(pdMS_TO_TICKS(20));  // the chorus still has 12 ms of the old sound
    audio::mute(false);
    if (!ok) {
        ESP_LOGE(TAG, "the sound did not load");
        status_light::error(3000);
    }
    publish();
    return ok;
}

bool choose_now(int sound, int voices = 0)
{
    return quietly([=] { return engine::choose(sound, voices); });
}

void silence_now()
{
    let_go_all();
    quietly(engine::silence);
}

void key(uint8_t note, uint8_t velocity)
{
    if (!velocity) {
        engine::note_off(note);
        return;
    }
    engine::note_on(note, velocity);
    g_struck = true;
    g_last_key = note;
    status_light::note();
}

// The light glows as loud as it sounds, whatever the volume. Low keys amber, the middle green,
// high ones blue
void glow()
{
    const int loud = audio::level() * 2;
    const uint8_t v = loud > 255 ? 255 : loud;
    status_light::levels(g_last_key >= 52 && g_last_key < 69 ? v : 0, g_last_key >= 69 ? v : 0,
                         g_last_key < 52 ? v : 0);
}

// Load test ---------------------------------------------------------------------------------------

void catch_up();

bool wait(int ms)  // false: stop was asked for
{
    for (; ms > 0; ms -= 10) {
        if (g_stop) return false;
        glow();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

unsigned percent(uint32_t us) { return (us * 100 + audio::kBlockUs / 2) / audio::kBlockUs; }

bool test_one(int sound, int most)
{
    const sounds::Sound &s = sounds::kTable[sound];
    if (!choose_now(sound, engine::kMaxVoices)) return true;
    const bool drums = s.demo == demo::Style::Drums;
    // Below s.lowest the engine plays octaves up, and two of the keys would be one
    const int lowest = drums ? 35 : s.lowest > 36 ? s.lowest : 36;
    const int fit = drums ? 12 : engine::voices();
    if (most > fit) most = fit;
    printf("\n%d %s, %d oscillators a note, %u us a block\n", sound, s.name, s.oscs,
           static_cast<unsigned>(audio::kBlockUs));
    printf("notes  core0  core1  average    worst  missed  missed at the start\n");
    int good = 0;
    bool broke = false;
    for (int n = 1; n <= most && !broke; n++) {
        // Every step starts from silence and strikes all its keys. So sounds that fade are still
        // there, and no key of the step before sounds on and is counted in
        if (n > 1) silence_now();
        if (!engine::voices()) return true;
        audio::take();
        for (int i = 0; i < n; i++) engine::note_on(lowest + (drums ? i : i * 5 % 48), 100);
        if (!wait(150)) return false;
        const audio::Stats first = audio::take();
        if (!wait(500)) return false;
        const audio::Stats held = audio::take();
        // A block that fails now and then is as good as broken, it is heard as a crackle
        broke = held.missed || percent(held.average_us) >= kOverloadPercent;
        printf("%5d  %4u%%  %4u%%  %4u us  %4u us  %6u  %6u%s\n", n, percent(held.core0_us),
               percent(held.core1_us), static_cast<unsigned>(held.average_us),
               static_cast<unsigned>(held.worst_us), static_cast<unsigned>(held.missed),
               static_cast<unsigned>(first.missed), broke ? "  breaks up" : "");
        if (!broke) good = n;
    }
    printf("%s: %d notes%s\n", s.name, good, broke ? "" : ", no more were tried");
    return true;
}

void run_test(int sound, int most)
{
    const State before = state();
    g_testing = true;
    if (g_player.playing()) g_player.stop(key);
    engine::bend(0);
    engine::all_off();  // a held pedal would keep every key of the test
    bool whole = true;
    if (sound == kAllSounds) {
        for (int i = 0; i < sounds::kCount && whole; i++) whole = test_one(i, most);
    } else {
        whole = test_one(sound, most);
    }
    printf("%s\n", whole ? "load test done" : "load test stopped");
    // With the voices that were left out, so that the engine still says when the memory is short
    choose_now(before.sound < 0 ? kFirstSound : before.sound, before.sound < 0 ? 0 : before.voices + before.held_back);
    audio::take();
    g_stop = false;
    g_testing = false;
    catch_up();  // the pedal may have moved, or the keyboard gone
}

// --------------------------------------------------------------------------------------------------

void put_back()
{
    engine::controller(7, 127);
    engine::controller(74, 64);
    engine::controller(121, 0);
    engine::all_off();
}

void handle(const Message &m)
{
    // Whoever does something else than turning a knob ends the demo
    const bool ends_demo = m.what != What::Bend && m.what != What::Controller && (m.what != What::Note || m.b);
    if (ends_demo && g_player.playing()) g_player.stop(key);
    switch (m.what) {
    case What::Note:
        if (m.b) g_down[m.a >> 5] |= 1u << (m.a & 31);
        else g_down[m.a >> 5] &= ~(1u << (m.a & 31));
        key(m.a, m.b);
        break;
    case What::Bend:
        engine::bend(m.a);
        break;
    case What::Controller:
        // As the engine does it: 123 lets go of the pedal too, 120 does not
        if (m.a == 64) g_pedal = m.b >= 64;
        if (m.a == 121 || m.a == 123) g_pedal = false;
        if (m.a == 120 || m.a == 123) {
            for (uint32_t &w : g_down) w = 0;
        }
        // 120 loads the sound again, so it needs the same quiet as a stop. Once for a row of them: the
        // panic of the main board sends one on each of the 16 channels
        if (m.a != 120) engine::controller(m.a, m.b);
        else if (g_struck) quietly(engine::silence);
        break;
    case What::Release:
        let_go_all();
        put_back();
        break;
    case What::Choose:
        if (m.a != engine::chosen()) choose_now(m.a);
        break;
    case What::Patch:
#ifdef QSID_UPSTREAM_SOUNDS
        quietly([&] { return engine::choose_amy_patch(m.a); });
#endif
        break;
    case What::Voices:
        if (engine::chosen() >= 0) choose_now(engine::chosen(), m.a);
        break;
    case What::Demo:
        if (m.a == engine::chosen() || choose_now(m.a)) g_player.start(sounds::kTable[m.a].demo, now_ms());
        break;
    case What::Test:
        run_test(m.a, m.b);
        break;
    }
    publish();
}

// A message was dropped, or may have been. If it was a key up, its key down may still wait in the
// queue, so what waits goes first, without the keys in it, and then everything is let go. Keys
// pressed in this moment are lost, none is left hanging. The same goes for the pedal and the bend.
// A load test that waits is dropped too: it ends in here, so a row of them would fill the stack.
void catch_up()
{
    const bool released = g_lost_release.exchange(false);
    Message m;
    for (int waiting = uxQueueMessagesWaiting(g_queue); waiting > 0; waiting--) {
        if (xQueueReceive(g_queue, &m, 0) != pdTRUE) break;
        if (m.what == What::Test || (m.what == What::Note && m.b)) continue;
        handle(m);
    }
    engine::bend(0);
    engine::all_off();
    let_go_all();
    if (released) put_back();
}

// Twice a second: the figures for state(), and a way out when there is too much to render
void watch()
{
    static uint32_t last = 0;
    if (now_ms() - last < 500) return;
    last = now_ms();
    const audio::Stats s = audio::take();
    portENTER_CRITICAL(&g_lock);
    g_state.load = s;
    g_state.missed += s.missed;
    portEXIT_CRITICAL(&g_lock);
    if (!s.blocks || percent(s.average_us) < kOverloadPercent) return;
    ESP_LOGW(TAG, "too many notes for this sound, all let go");
    if (g_player.playing()) g_player.stop(key);
    silence_now();
    status_light::error(2000);
}

void player_task(void *)
{
    audio::take();
    g_player.start(demo::Style::Hello, now_ms());
    for (;;) {
        Message m;
        if (xQueueReceive(g_queue, &m, pdMS_TO_TICKS(g_player.playing() ? 2 : 20)) == pdTRUE) handle(m);
        if (g_lost.exchange(false)) {
            ESP_LOGW(TAG, "messages were lost, all keys let go");
            catch_up();
        }
        if (g_stop.exchange(false)) {
            if (g_player.playing()) g_player.stop(key);
            silence_now();
        }
        if (g_player.playing() && !g_player.tick(now_ms(), key)) publish();
        glow();
        watch();
    }
}

}  // namespace

bool start()
{
    g_state.sound = -1;  // until one is loaded, for the page. The main board shows its first sound then
    g_queue = xQueueCreate(kQueue, sizeof(Message));
    if (!g_queue || !engine::start(true) || !engine::choose(kFirstSound)) return false;
    audio::volume(kFirstVolume);
    publish();
    // AMY takes about 3 KB of stack to play a key of a drum kit, and more to load a sound
    return audio::start() && xTaskCreatePinnedToCore(player_task, "player", 16 * 1024, nullptr, kPrioPlayer,
                                                     nullptr, kCorePlayer) == pdPASS;
}

void note_on(uint8_t note, uint8_t velocity)
{
    if (note >= 1 && note <= 127 && velocity <= 127) post(What::Note, note, velocity);
}

void note_off(uint8_t note) { note_on(note, 0); }

void bend(int value)
{
    if (value >= -8192 && value <= 8191) post(What::Bend, value);
}

void controller(uint8_t number, uint8_t value)
{
    if (number <= 127 && value <= 127) post(What::Controller, number, value);
}

void sustain(bool down) { controller(64, down ? 127 : 0); }
void release() { post(What::Release); }
void stop() { g_stop = true; }

int count() { return sounds::kCount; }
const char *name(int sound) { return sound >= 0 && sound < sounds::kCount ? sounds::kTable[sound].name : nullptr; }
const char *group(int sound) { return sound >= 0 && sound < sounds::kCount ? sounds::kTable[sound].group : nullptr; }

void choose(int sound)
{
    if (name(sound)) post(What::Choose, sound);
}

void choose_patch(int number)
{
    if (number >= 0 && number <= 256) post(What::Patch, number);
}

void voices(int number)
{
    if (number >= 1 && number <= engine::kMaxVoices) post(What::Voices, number);
}

void volume(int percent)
{
    if (percent < 0 || percent > 100) return;
    g_volume = percent;
    audio::volume(percent);
}

void mute(bool on)
{
    g_muted = on;
    audio::quiet(on);
}

void demo(int sound)
{
    if (name(sound)) post(What::Demo, sound);
}

void load_test(int sound, int notes)
{
    if ((sound == kAllSounds || name(sound)) && notes >= 1 && notes <= engine::kMaxVoices)
        post(What::Test, sound, notes);
}

State state()
{
    portENTER_CRITICAL(&g_lock);
    State s = g_state;
    portEXIT_CRITICAL(&g_lock);
    s.volume = g_volume;
    s.testing = g_testing;
    s.muted = g_muted;
    return s;
}

}  // namespace synth
