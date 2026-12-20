/*
 * sound.cpp
 * Description: the three parts being played and edited, the presets and the user's own sounds
 * Status: complete, not yet run against a module
 * Required: common/ instrument tables and presets, ESP-IDF 5.4 (nvs_flash, json)
 *
 * Each part has a working copy of an instrument in the module's last three slots. The editor
 * and the knobs of the keyboard change the working copy, and a task sends it on, so a dragged
 * slider becomes a few writes of the newest value and never a queue of old ones.
 *
 * What aftertouch and the wheels add goes into the copy on its way to the module and nowhere
 * else, so it can neither be saved nor be seen by the editor.
 *
 * A demo plays a short phrase on a sound that nobody has chosen. It has a slot of its own and
 * takes over the module's parts for that time, on a channel of its own. Nothing of it gets into
 * g_work, so afterwards the parts are written again from there and everything is as before.
 *
 * profiles.cpp keeps all of it over a restart. Only the number for the next saved sound is
 * stored here.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "sound.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <bitset>
#include <memory>
#include <vector>

#include "app.h"
#include "board.h"
#include "cJSON.h"
#include "demo.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "link.h"
#include "midi.h"
#include "nvs.h"
#include "qsid_instrument.h"
#include "qsid_presets.h"
#include "settings.h"
#include "storage.h"

namespace sound {
namespace {

const char *TAG = "sound";
constexpr int kParts = qsid::kPartCount;
constexpr int kFirstSlot = qsid::kInstrumentSlots - kParts;
constexpr int kDemoSlot = kFirstSlot - 1;
constexpr uint8_t kDemoChannel = 15;  // 16 for people
constexpr int kDemoPauseMs = 150;     // between the starts of two demos, for whoever presses faster
constexpr int kFadeMs = 100;          // the module needs up to 80 to fade what a sound off cuts
constexpr int kLateKeys = 8;
constexpr int kCoalesceMs = 10;
constexpr int kRetryMs = 500;
constexpr int kJobs = 16;
constexpr int kLastSavedId = INT16_MAX;

using profile::kChannels;
using profile::kSingle;
using profile::kSplit;
using profile::Setup;

struct Work {
    int32_t preset[kParts];
    bool edited[kParts];
    Setup setup;
    qsid::Instrument instrument[kParts];
    // Why the module refused the sound, and the setup of the part, or null
    const char *sound_problem[kParts];
    const char *part_problem[kParts];
};

struct Saved {
    int32_t id;
    qsid::Instrument instrument;
};

struct Message {
    enum Kind : uint8_t { Step, Preset, Program } kind;
    uint8_t part;
    int16_t number;  // steps, preset or channel
    uint8_t program;
};

Lock g_lock;
Work g_work = {};
int g_next_id = kFirstSavedId;  // for the next saved sound, a number is never used twice
std::vector<Saved> g_saved;  // in the order they were made
uint8_t g_dirty_instruments = 0;
uint8_t g_dirty_parts = 0;
std::bitset<kMaxFields> g_touched[kParts];
std::atomic<bool> g_dirty{false};
std::atomic<uint8_t> g_lifted{0};

// The demo. Who asks for one leaves it in g_wanted, the sound task does the rest. It is one
// number, so that a key or a tune can take it back without a lock: the sound, above it the page
// that asked, and a bit that is always set. 0 for none.
std::atomic<uint32_t> g_wanted{0};
constexpr uint32_t wish(int id, int page) { return 1u << 31 | static_cast<uint32_t>(page + 1) << 16 | id; }
constexpr int page_of(uint32_t wanted) { return static_cast<int>(wanted >> 16 & 0x7fff) - 1; }
std::atomic<int32_t> g_demo_id{-1};       // the sound that plays, or -1
std::atomic<int> g_demo_page{0};
std::atomic<bool> g_demo_stop{false};
std::atomic<bool> g_demo_has_parts{false};  // the module's parts are not those of g_work
std::atomic<uint32_t> g_late_key[kLateKeys];  // pressed during a demo: 1, channel, note, velocity
std::atomic<uint32_t> g_late_keys{0};
demo::Run g_run;         // these two only in the sound task
int64_t g_demo_from = 0;  // ms, when the last one started
int64_t g_demo_cut = 0;   // and when one was cut off

// What control_set() has left. Of each thing only the newest value, with when it came: a new
// sound brings all its settings, so what was set before it must not land on it.
constexpr int kAhead = 2;
struct Asked {
    struct Part {
        int16_t value[kAhead + kMaxFields];
        uint32_t when[kAhead + kMaxFields];  // counted from 1, 0 for nothing
    } part[kParts];
    uint32_t count;
};
Asked &g_asked = in_psram<Asked>();
Lock g_asked_lock;  // held for a copy only
std::atomic<bool> g_asks{false};

std::atomic<uint32_t> g_serial{1};
std::atomic<uint32_t> g_presets_serial{1};
QueueHandle_t g_queue = nullptr;
TaskHandle_t g_task = nullptr;

// The one that plays and the one that waits. In this order, or the sound task could begin the
// second after it has ended the first.
void forget_demos()
{
    g_wanted = 0;
    g_demo_stop = true;
}

// All of these are called with the lock held --------------------------------

void sound_changed(int part)
{
    g_dirty_instruments |= 1 << part;
    g_touched[part].reset();  // the page gets everything again
    g_serial++;
    g_dirty = true;
    forget_demos();  // who chooses a sound wants to play that one
}

const qsid::Instrument *find_preset(int id)
{
    if (id >= 0 && id < static_cast<int>(qsid::preset_count())) {
        return &qsid::preset(id).instrument;
    }
    for (const Saved &s : g_saved) {
        if (s.id == id) {
            return &s.instrument;
        }
    }
    return nullptr;
}

Saved *find_saved(int id)
{
    for (Saved &s : g_saved) {
        if (s.id == id) {
            return &s;
        }
    }
    return nullptr;
}

bool load_preset(int part, int id)
{
    const qsid::Instrument *i = find_preset(id);
    if (!i) {
        return false;
    }
    g_work.instrument[part] = *i;
    g_work.preset[part] = id;
    g_work.edited[part] = 0;
    sound_changed(part);
    return true;
}

// Position in the list the page shows: built-in presets, then saved sounds
int position_of(int id)
{
    const int built_in = qsid::preset_count();
    if (id < built_in) {
        return std::max(id, 0);
    }
    for (size_t i = 0; i < g_saved.size(); i++) {
        if (g_saved[i].id == id) {
            return built_in + i;
        }
    }
    return 0;
}

int id_at(int position)
{
    const int built_in = qsid::preset_count();
    return position < built_in ? position : g_saved[position - built_in].id;
}

int preset_total() { return qsid::preset_count() + g_saved.size(); }

bool change_field(int part, const qsid::Field &f, int value)
{
    qsid::Instrument &i = g_work.instrument[part];
    const int32_t before = qsid::field_get(f, &i);
    if (qsid::field_set(f, &i, value) == before && value == before) {
        return false;
    }
    g_work.edited[part] = 1;
    g_dirty_instruments |= 1 << part;
    g_touched[part].set(&f - qsid::instrument_fields().begin());
    g_dirty = true;
    return true;
}

// The module's view of part i
qsid::Part part_blob(int i)
{
    const Setup &s = g_work.setup;
    qsid::Part p;
    qsid::default_part(i, p);
    p.enabled = 0;
    const bool on = s.on >> i & 1;
    p.slot = kFirstSlot + i;
    switch (s.mode) {
    case kSplit: {
        const int low[kParts] = {0, s.split[0], s.split[1]};
        const int high[kParts] = {s.split[0] - 1, s.split[1] - 1, 127};
        if (low[i] <= high[i]) {
            p.enabled = on;
            p.key_low = low[i];
            p.key_high = high[i];
        }
        p.channel = 0;
        p.voices = 1 << i;
        p.transpose = s.transpose[i];
        break;
    }
    case kChannels:
        p.enabled = on;
        p.channel = s.channel[i];
        p.voices = 1 << i;
        p.key_low = 0;
        p.key_high = 127;
        p.transpose = s.transpose[i];
        break;
    default:
        if (i == 0) {
            p.enabled = 1;
            p.channel = 0;
            p.voices = (1 << s.voices) - 1;
            p.key_low = 0;
            p.key_high = 127;
            p.transpose = 0;
        }
        break;
    }
    return p;
}

// ---------------------------------------------------------------------------

std::string path_of(int id) { return "/fs/i/" + std::to_string(id); }

// Returns null, or why it could not be saved
const char *store(int id, const qsid::Instrument &i)
{
    if (storage::starting()) {
        return "The storage is still being prepared. Try again in a moment";
    }
    return storage::save(path_of(id).c_str(), &i, sizeof i)
               ? nullptr : "The sound could not be saved. Storage is full or does not open";
}

// The part a message is about. With one sound on the whole keyboard that is always the first.
int effective(int part) { return g_work.setup.mode == kSingle || part < 0 || part >= kParts ? 0 : part; }

void handle(const Message &m)
{
    Guard g(g_lock);
    const int part = effective(m.part);
    switch (m.kind) {
    case Message::Step: {
        const int n = preset_total();
        load_preset(part, id_at((position_of(g_work.preset[part]) + m.number + n) % n));
        break;
    }
    case Message::Preset:
        load_preset(part, m.number);
        break;
    case Message::Program:
        // Program numbers count through the list. With a sound per channel each part
        // follows its own channel, otherwise the first part changes.
        if (m.program < preset_total()) {
            for (int i = 0; i < kParts; i++) {
                if (g_work.setup.mode == kChannels ? g_work.setup.channel[i] == m.number : i == 0) {
                    load_preset(i, id_at(m.program));
                }
            }
        }
        break;
    }
}

void switch_part(int part, bool on)
{
    g_work.setup.on = (g_work.setup.on & ~(1 << part)) | (on ? 1 << part : 0);
    g_dirty_parts |= 1 << part;
    g_serial++;
    g_dirty = true;
    g_demo_stop = true;
}

// A knob or button that moves a setting of a sound, or turns a part on and off. What is set
// now is known here, so here is decided whether the knob has reached it yet.
void work_job(mapping::Job &job)
{
    Guard g(g_lock);
    const int part = effective(job.map.part);
    int value;
    if (job.map.target == mapping::Target::Part) {
        const int now = g_work.setup.on >> part & 1;
        if (mapping::decide(job.map, job.pickup, job.pos, job.presses, now, value)) {
            switch_part(part, value != 0);
        }
        return;
    }
    const qsid::Field *f = qsid::find_field(qsid::instrument_fields(), job.map.name);
    if (f && mapping::decide(job.map, job.pickup, job.pos, job.presses,
                             qsid::field_get(*f, &g_work.instrument[part]), value)) {
        change_field(part, *f, value);
    }
}

void take_asked()
{
    if (!g_asks.exchange(false)) {
        return;
    }
    static Asked &asked = in_psram<Asked>();  // sound task only
    {
        Guard g(g_asked_lock);
        asked = g_asked;
        memset(&g_asked, 0, sizeof g_asked);
    }
    const qsid::FieldTable table = qsid::instrument_fields();
    Guard g(g_lock);
    for (int part = 0; part < kParts; part++) {
        const Asked::Part &p = asked.part[part];
        const uint32_t sound = p.when[kAhead + kWhich];
        const auto fields = [&](bool before) {
            for (size_t i = 0; i < table.count; i++) {
                const uint32_t when = p.when[kAhead + i];
                if (when && (when < sound) == before) {
                    change_field(part, table.fields[i], p.value[kAhead + i]);
                }
            }
        };
        fields(true);
        const int which = p.value[kAhead + kWhich];
        // The one that plays already stays as it was made, with those changes too
        if (sound && which >= 0 && which < preset_total() && which != position_of(g_work.preset[part])) {
            load_preset(part, id_at(which));
        }
        fields(false);
        const int on = p.value[kAhead + kOn];
        if (p.when[kAhead + kOn] && on != (g_work.setup.on >> part & 1)) {
            switch_part(part, on != 0);
        }
    }
}

// How many notes each part can play at once, and which. midi.cpp needs it in a band.
void tell_rooms()
{
    for (int i = 0; i < kParts; i++) {
        qsid::Part p;
        bool poly;
        {
            Guard g(g_lock);
            p = part_blob(i);
            poly = g_work.instrument[i].mode == qsid::MODE_POLY;
        }
        const int voices = (p.voices & 1) + (p.voices >> 1 & 1) + (p.voices >> 2 & 1);
        midi::room(i, {p.channel, p.key_low, p.key_high, static_cast<uint8_t>(!p.enabled ? 0 : poly ? voices : 1)});
    }
}

// Keeps why the module refused something, for the page
void note_result(const char *&problem, int result)
{
    const char *now = result == modlink::kOk ? nullptr : modlink::result_text(result);
    Guard g(g_lock);
    if (problem != now) {
        problem = now;
        g_serial++;
        app::changed();
    }
}

// Sends what changed. False if something has to be tried again.
bool send_pending()
{
    tell_rooms();
    if (!modlink::ready()) {
        return true;  // push_all() comes when it is back
    }
    bool ok = true;
    const uint32_t configs = settings::take_module_changes();
    for (uint8_t id = 1; id <= 5; id++) {
        if (configs & (1u << id)) {
            uint8_t p[3] = {id, 0, 0};
            qsid::put_u16(p + 1, settings::module_value(id));
            const int r = modlink::command(qsid::CMD_CONFIG, p, sizeof p);
            if (r < 0) {
                settings::put_back_module_change(id);
                ok = false;
            } else if (r != modlink::kOk) {
                ESP_LOGW(TAG, "setting %u refused: %s", id, modlink::result_text(r));
            }
        }
    }
    if (const uint8_t lifted = g_lifted.exchange(0)) {
        Guard g(g_lock);
        g_dirty_instruments |= g_work.setup.mode == kSingle ? 1 : lifted;
    }
    for (int i = 0; i < kParts; i++) {
        qsid::Instrument copy;
        bool single;
        {
            Guard g(g_lock);
            single = g_work.setup.mode == kSingle;
            if (!(g_dirty_instruments & (1 << i))) {
                continue;
            }
            g_dirty_instruments &= ~(1 << i);
            copy = g_work.instrument[i];
        }
        midi::lift(i, single, copy);
        uint8_t p[1 + qsid::kInstrumentSize];
        p[0] = kFirstSlot + i;
        memcpy(p + 1, &copy, qsid::kInstrumentSize);
        const int r = modlink::command(qsid::CMD_INSTR_WRITE, p, sizeof p);
        if (r < 0) {
            Guard g(g_lock);
            g_dirty_instruments |= 1 << i;
            ok = false;
            continue;
        }
        if (r != modlink::kOk) {
            ESP_LOGE(TAG, "sound %d refused: %s", i + 1, modlink::result_text(r));
        }
        note_result(g_work.sound_problem[i], r);
    }
    uint16_t came = 0;  // channels of the parts that were sent, 1 for one that hears all
    const bool demo = g_demo_id >= 0;  // then they wait until it has ended
    for (int i = 0; i < kParts && !demo; i++) {
        uint8_t p[1 + qsid::kPartSize];
        qsid::Part blob;
        bool send = false;
        {
            Guard g(g_lock);
            if (g_dirty_parts & (1 << i)) {
                g_dirty_parts &= ~(1 << i);
                blob = part_blob(i);
                p[0] = i;
                memcpy(p + 1, &blob, qsid::kPartSize);
                send = true;
            }
        }
        if (send) {
            const int r = modlink::command(qsid::CMD_PART_WRITE, p, sizeof p);
            if (r < 0) {
                Guard g(g_lock);
                g_dirty_parts |= 1 << i;
                ok = false;
            } else {
                if (r != modlink::kOk) {
                    ESP_LOGE(TAG, "part %d refused: %s", i + 1, modlink::result_text(r));
                }
                note_result(g_work.part_problem[i], r);
                if (r == modlink::kOk && blob.enabled) {
                    came |= 1 << (blob.channel ? blob.channel - 1 : 0);
                }
            }
        }
    }
    uint16_t channels = 0, on = 0;
    {
        Guard g(g_lock);
        for (int i = 0; i < kParts && g_work.setup.mode == kChannels; i++) {
            const uint16_t bit = 1 << (g_work.setup.channel[i] - 1);
            channels |= bit;
            on |= g_work.setup.on >> i & 1 ? bit : 0;
        }
    }
    midi::parts(channels, on, came);
    return ok;
}

// Demo -----------------------------------------------------------------------

int64_t now_ms() { return esp_timer_get_time() / 1000; }

struct : demo::Out {
    void note(uint8_t key, uint8_t velocity) override
    {
        // The end of a note must get there, the beginning can be left out
        modlink::midi((velocity ? 0x90 : 0x80) | kDemoChannel, key, velocity, 0,
                      velocity ? modlink::Hurry::CanWait : modlink::Hurry::Must);
    }
} g_demo_out;

void cut(uint8_t channel) { modlink::midi(0xb0 | channel, 120, 0, 0, modlink::Hurry::Must); }

// The parts go back to what they were with the next send_pending()
void end_demo(bool at_once)
{
    g_run.silence(g_demo_out);
    if (at_once || midi::owes_volume()) {
        cut(kDemoChannel);
        g_demo_cut = now_ms();
    }
    {
        Guard g(g_lock);
        g_dirty_parts = (1 << kParts) - 1;
    }
    g_demo_id = -1;
    app::changed();
}

bool take_parts()
{
    uint16_t channels = 0;
    {
        Guard g(g_lock);
        for (int i = 0; i < kParts; i++) {
            channels |= 1 << (g_work.setup.mode == kChannels ? g_work.setup.channel[i] - 1 : 0);
        }
    }
    g_demo_has_parts = true;  // from here on a key waits
    for (uint8_t c = 0; c < 16; c++) {
        if (channels >> c & 1) {
            cut(c);  // what still sounds would fade into the demo
        }
    }
    for (int i = 0; i < kParts; i++) {
        uint8_t p[1 + qsid::kPartSize];
        qsid::Part part;
        qsid::default_part(i, part);
        part.enabled = i == 0;
        part.channel = kDemoChannel + 1;
        part.slot = kDemoSlot;
        part.voices = 7;
        part.key_low = 0;
        part.key_high = 127;
        part.transpose = 0;
        p[0] = i;
        memcpy(p + 1, &part, qsid::kPartSize);
        if (modlink::command(qsid::CMD_PART_WRITE, p, sizeof p) != modlink::kOk) {
            return false;
        }
    }
    // The part keeps what the wheels and knobs did to it. It gets all of that back with its own
    // settings, see Mapper::parts().
    const uint8_t neutral[][3] = {{0xe0, 0, 64}, {0xb0, 1, 0}, {0xb0, 71, 64}, {0xb0, 74, 64}};
    for (const auto &m : neutral) {
        modlink::midi(m[0] | kDemoChannel, m[1], m[2], 0, modlink::Hurry::Must);
    }
    if (midi::owes_volume()) {  // after unplugging. Never right behind a sound off
        vTaskDelay(pdMS_TO_TICKS(kFadeMs));
        midi::pay_volume(kDemoChannel);
    }
    return true;
}

void start_demo(int id, int page)
{
    uint8_t p[1 + qsid::kInstrumentSize] = {kDemoSlot};
    qsid::Instrument sound;
    {
        Guard g(g_lock);
        const qsid::Instrument *i = find_preset(id);
        if (!i) {
            return;  // deleted meanwhile
        }
        sound = *i;
    }
    const bool built_in = id < static_cast<int>(qsid::preset_count());
    memcpy(p + 1, &sound, qsid::kInstrumentSize);
    g_demo_from = now_ms();
    g_demo_page = page;
    g_demo_id = id;
    if (modlink::command(qsid::CMD_INSTR_WRITE, p, sizeof p) != modlink::kOk || !take_parts()) {
        end_demo(true);
        return;
    }
    g_run.start(demo::phrase_for(sound, built_in ? qsid::preset(id).category : nullptr), now_ms());
    app::changed();
}

void run_demo()
{
    const bool playing = g_demo_id >= 0;
    if (g_demo_stop.exchange(false) || !modlink::ready()) {
        if (playing) {
            end_demo(true);
        }
        if (!modlink::ready()) {
            g_wanted = 0;
        }
    }
    if (const uint32_t wanted = now_ms() - g_demo_from >= kDemoPauseMs ? g_wanted.exchange(0) : 0) {
        if (g_demo_id >= 0) {
            g_run.silence(g_demo_out);
            cut(kDemoChannel);
        }
        start_demo(wanted & 0xffff, page_of(wanted));
    }
    // Starting takes a few answers of the module, and a tune may have started meanwhile. The
    // task that starts it does not run between this look and the next note.
    if (g_demo_id >= 0 && g_demo_stop.exchange(false)) {
        end_demo(true);
    } else if (g_demo_id >= 0) {
        g_run.tick(now_ms(), g_demo_out);
        if (!g_run.running()) {
            end_demo(false);
        }
    }
}

// ms. The keyboard went in the middle of a demo and left the volume down. The next key brings it
// back, and that must not be while the demo still fades.
int64_t fade_left() { return g_demo_has_parts && midi::owes_volume() ? g_demo_cut + kFadeMs - now_ms() : 0; }

// Once the parts are back, the keys that were pressed meanwhile sound
void after_demo()
{
    if (g_demo_id >= 0 || fade_left() > 0) {
        return;
    }
    if (g_demo_has_parts) {
        Guard g(g_lock);
        if (g_dirty_parts && modlink::ready()) {
            return;
        }
        g_demo_has_parts = false;
    }
    g_late_keys = 0;
    for (auto &late : g_late_key) {
        if (const uint32_t k = late.exchange(0)) {
            midi::play_late(k >> 16 & 15, k >> 8 & 127, k & 127);
        }
    }
}

// How long the task may sleep
TickType_t sleep_time(bool retry)
{
    int64_t ms = retry ? kRetryMs : INT64_MAX;
    if (g_demo_id >= 0) {
        ms = std::min(ms, g_run.next() - now_ms());
    } else if (const int64_t left = fade_left(); left > 0) {
        ms = std::min(ms, left);
    }
    if (g_wanted) {
        ms = std::min(ms, g_demo_from + kDemoPauseMs - now_ms());
    }
    return ms == INT64_MAX ? portMAX_DELAY : pdMS_TO_TICKS(std::max<int64_t>(ms, 1));
}

void drain_queue()
{
    Message m;
    while (xQueueReceive(g_queue, &m, 0) == pdTRUE) {
        handle(m);
    }
    take_asked();
    static mapping::Job jobs[kJobs];
    int n;
    do {
        n = midi::take(jobs, kJobs);
        for (int i = 0; i < n; i++) {
            work_job(jobs[i]);
        }
        midi::settle(jobs, n);
    } while (n == kJobs);
}

void task(void *)
{
    bool retry = false;
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, sleep_time(retry))) {
            drain_queue();
            vTaskDelay(pdMS_TO_TICKS(kCoalesceMs));
        }
        drain_queue();
        run_demo();
        retry = !send_pending();
        after_demo();
    }
}

void post(const Message &m)
{
    if (g_queue && xQueueSend(g_queue, &m, 0) == pdTRUE) {
        wake();
    }
}

int int_of(const cJSON *object, const char *key, int missing)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsNumber(v) ? v->valueint : missing;
}

const char *change_setup(const cJSON *body)
{
    Guard g(g_lock);
    if (const char *problem = profile::setup_from_json(body, g_work.setup)) {
        return problem;
    }
    // A part that comes into use may have something added by aftertouch
    g_dirty_instruments = g_dirty_parts = (1 << kParts) - 1;
    g_serial++;
    g_dirty = true;
    forget_demos();
    return nullptr;
}

const char *want_demo(int id, int page)
{
    if (!modlink::ready()) {
        return "The module does not answer, so nothing would be heard";
    }
    Guard g(g_lock);
    if (!find_preset(id)) {
        return "That sound is no longer there";
    }
    g_wanted = wish(id, page);  // only the newest counts, however fast they come
    return nullptr;
}

void keep_next_id(int id)
{
    nvs_handle_t h;
    if (nvs_open("sound", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "next", id);
        nvs_commit(h);
        nvs_close(h);
    }
}

// Saves the part as a new sound and selects it
const char *save_new(int part, const char *name)
{
    qsid::Instrument copy;
    int id = kFirstSavedId;
    {
        Guard g(g_lock);
        if (g_saved.size() >= kMaxSaved) {
            return "There is room for 200 sounds. Delete one first";
        }
        copy = g_work.instrument[part];
        for (const Saved &s : g_saved) {
            g_next_id = std::max<int>(g_next_id, s.id + 1);
        }
        id = g_next_id;
    }
    if (id > kLastSavedId) {
        return "This board has used up its numbers for sounds";
    }
    qsid::set_instrument_name(copy, name);
    if (const char *problem = store(id, copy)) {
        return problem;
    }
    keep_next_id(id + 1);
    Guard g(g_lock);
    g_next_id = id + 1;
    g_saved.push_back({id, copy});
    memcpy(g_work.instrument[part].name, copy.name, sizeof copy.name);
    g_work.preset[part] = id;
    g_work.edited[part] = 0;
    g_presets_serial++;
    sound_changed(part);
    return nullptr;
}

const char *save_over(int part, int id)
{
    qsid::Instrument copy;
    {
        Guard g(g_lock);
        const Saved *s = find_saved(id);
        if (!s) {
            return "Built-in sounds stay as they are. Use Save as";
        }
        copy = g_work.instrument[part];
        memcpy(copy.name, s->instrument.name, sizeof copy.name);
    }
    if (const char *problem = store(id, copy)) {
        return problem;
    }
    Guard g(g_lock);
    if (Saved *s = find_saved(id)) {
        s->instrument = copy;
    }
    memcpy(g_work.instrument[part].name, copy.name, sizeof copy.name);
    g_work.preset[part] = id;
    g_work.edited[part] = 0;
    sound_changed(part);
    return nullptr;
}

const char *rename_saved(int id, const char *name)
{
    qsid::Instrument copy;
    {
        Guard g(g_lock);
        const Saved *s = find_saved(id);
        if (!s) {
            return "Built-in sounds cannot be renamed";
        }
        copy = s->instrument;
    }
    qsid::set_instrument_name(copy, name);
    if (const char *problem = store(id, copy)) {
        return problem;
    }
    Guard g(g_lock);
    if (Saved *s = find_saved(id)) {
        s->instrument = copy;
    }
    for (int i = 0; i < kParts; i++) {
        if (g_work.preset[i] == id) {
            memcpy(g_work.instrument[i].name, copy.name, sizeof copy.name);
            sound_changed(i);
        }
    }
    g_presets_serial++;
    return nullptr;
}

const char *delete_saved(int id)
{
    Guard g(g_lock);
    const auto it = std::find_if(g_saved.begin(), g_saved.end(), [id](const Saved &s) { return s.id == id; });
    if (it == g_saved.end()) {
        return "Built-in sounds cannot be deleted";
    }
    if (!storage::drop(path_of(id).c_str())) {
        return "The sound could not be deleted";
    }
    g_saved.erase(it);
    for (int i = 0; i < kParts; i++) {
        if (g_work.preset[i] == id) {
            g_work.preset[i] = 0;  // it keeps sounding the same, as a changed first preset
            g_work.edited[i] = 1;
            sound_changed(i);
        }
    }
    g_presets_serial++;
    return nullptr;
}

const char *import(int part, const char *name, const cJSON *values)
{
    if (!cJSON_IsObject(values)) {
        return "That file holds no sound";
    }
    Guard g(g_lock);
    qsid::Instrument i = g_work.instrument[part];
    int found = 0;
    for (const qsid::Field &f : qsid::instrument_fields()) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(values, f.key);
        if (f.type != qsid::FIELD_TEXT && cJSON_IsNumber(v)) {
            qsid::field_set(f, &i, v->valueint);
            found++;
        }
    }
    if (!found) {
        return "That file holds no sound";
    }
    qsid::set_instrument_name(i, name);
    qsid::clamp_instrument(i);
    g_work.instrument[part] = i;
    g_work.edited[part] = 1;
    sound_changed(part);
    return nullptr;
}

}  // namespace

void start()
{
    // The module fills its first slots with the built-in sounds and the last four are ours.
    // tests/profile_test.cpp checks the same, so a list that is too long never gets this far.
    ESP_ERROR_CHECK(qsid::instrument_fields().count <= kMaxFields &&
                            qsid::preset_count() + kOwnSlots <= qsid::kInstrumentSlots
                        ? ESP_OK : ESP_ERR_INVALID_SIZE);
    nvs_handle_t h;
    if (nvs_open("sound", NVS_READWRITE, &h) == ESP_OK) {
        int32_t next = kFirstSavedId;
        nvs_get_i32(h, "next", &next);
        g_next_id = std::max<int>(next, kFirstSavedId);
        if (nvs_erase_key(h, "work") == ESP_OK) {  // from before there were profiles
            nvs_commit(h);
        }
        nvs_close(h);
    }
    const std::unique_ptr<profile::Profile> standard(new profile::Profile);
    profile::set_defaults(*standard);
    use(standard->play);
    g_queue = xQueueCreate(32, sizeof(Message));
    xTaskCreatePinnedToCore(task, "sound", 4096, nullptr, kPrioSound, &g_task, kCoreWeb);
}

void load_saved()
{
    std::vector<Saved> list;
    if (storage::ok()) {
        if (DIR *d = opendir("/fs/i")) {
            while (const dirent *e = readdir(d)) {
                char *end = nullptr;
                const long id = strtol(e->d_name, &end, 10);
                std::string data;
                if (*end || id < kFirstSavedId || id > kLastSavedId || list.size() >= kMaxSaved ||
                    !read_file(path_of(id).c_str(), data, sizeof(qsid::Instrument)) ||
                    data.size() != sizeof(qsid::Instrument)) {
                    continue;
                }
                Saved s;
                s.id = id;
                memcpy(&s.instrument, data.data(), sizeof s.instrument);
                if (s.instrument.format != qsid::kInstrumentFormat) {
                    continue;
                }
                s.instrument.name[qsid::kNameSize - 1] = 0;
                qsid::clamp_instrument(s.instrument);
                list.push_back(s);
            }
            closedir(d);
        }
    }
    std::sort(list.begin(), list.end(), [](const Saved &a, const Saved &b) { return a.id < b.id; });
    Guard g(g_lock);
    g_saved = std::move(list);
    for (int i = 0; i < kParts; i++) {
        if (!find_preset(g_work.preset[i])) {
            g_work.preset[i] = 0;
            g_work.edited[i] = 1;
        }
    }
    g_presets_serial++;
    g_serial++;
    app::changed();
}

void use(const profile::Play &play)
{
    {
        Guard g(g_lock);
        g_work.setup = play.setup;
        for (int i = 0; i < kParts; i++) {
            const profile::SoundRef &from = play.from[i];
            const int id = from.print ? profile::find_built_in(from.name, from.print) : from.id;
            const qsid::Instrument *preset = find_preset(id);
            g_work.preset[i] = preset ? id : 0;  // it sounds the same, as a changed first preset
            g_work.edited[i] = play.edited[i] || !preset;
            g_work.instrument[i] = g_work.edited[i] ? play.instrument[i] : *preset;
            g_touched[i].reset();
        }
        g_dirty_instruments = g_dirty_parts = (1 << kParts) - 1;
        g_serial++;
        g_dirty = false;
        forget_demos();
    }
    wake();
    app::changed();
}

void snapshot(profile::Play &play)
{
    Guard g(g_lock);
    memset(&play, 0, sizeof play);
    play.setup = g_work.setup;
    for (int i = 0; i < kParts; i++) {
        const int id = g_work.preset[i];
        if (id < kFirstSavedId) {
            profile::refer_to_built_in(id, play.from[i]);
        } else {
            play.from[i].id = id;
            if (const Saved *s = find_saved(id)) {
                memcpy(play.from[i].name, s->instrument.name, sizeof play.from[i].name);
            }
        }
        play.edited[i] = g_work.edited[i];
        play.instrument[i] = g_work.instrument[i];
    }
}

bool take_dirty() { return g_dirty.exchange(false); }

void push_all()
{
    settings::mark_all_for_module();
    {
        Guard g(g_lock);
        g_dirty_instruments = g_dirty_parts = (1 << kParts) - 1;
        g_demo_stop = true;
    }
    wake();
}

void wake()
{
    if (g_task) {
        xTaskNotifyGive(g_task);
    }
}

bool set_field(int part, const char *key, int value)
{
    const qsid::Field *f = qsid::find_field(qsid::instrument_fields(), key);
    if (part < 0 || part >= kParts || !f || f->type == qsid::FIELD_TEXT) {
        return false;
    }
    {
        Guard g(g_lock);
        if (!change_field(part, *f, value)) {
            return true;
        }
    }
    wake();
    return true;
}

const char *action(const cJSON *body, int page)
{
    const cJSON *what = cJSON_GetObjectItemCaseSensitive(body, "do");
    const cJSON *name_item = cJSON_GetObjectItemCaseSensitive(body, "name");
    const int part = int_of(body, "part", 0);
    const int preset = int_of(body, "preset", -1);
    if (!cJSON_IsString(what) || part < 0 || part >= kParts) {
        return "That request makes no sense";
    }
    const std::string name = cJSON_IsString(name_item) ? clean_utf8(name_item->valuestring, 60) : "";
    const auto is = [&](const char *s) { return strcmp(what->valuestring, s) == 0; };
    const char *problem = nullptr;
    if (is("load")) {
        Guard g(g_lock);
        problem = load_preset(part, preset) ? nullptr : "That sound is no longer there";
    } else if (is("setup")) {
        problem = change_setup(body);
    } else if (is("demo")) {
        problem = want_demo(preset, page);
    } else if (is("quiet")) {
        stop_demo();
    } else if (is("save") && preset >= 0) {
        problem = save_over(part, preset);
    } else if (is("save") || is("duplicate") || is("rename") || is("import")) {
        if (name.empty()) {
            problem = "Give the sound a name";
        } else if (is("rename")) {
            problem = rename_saved(preset, name.c_str());
        } else if (is("import")) {
            problem = import(part, name.c_str(), cJSON_GetObjectItemCaseSensitive(body, "values"));
        } else {
            problem = save_new(part, name.c_str());
        }
    } else if (is("delete")) {
        problem = delete_saved(preset);
    } else {
        problem = "That request makes no sense";
    }
    if (!problem) {
        wake();
        app::changed();
    }
    return problem;
}

void stop_demo()
{
    forget_demos();
    wake();
}

bool look(Now &out, bool wait)
{
    if (wait) {
        g_lock.take();
    } else if (!g_lock.try_take()) {
        return false;
    }
    const qsid::FieldTable table = qsid::instrument_fields();
    out.sounds = preset_total();
    out.on = g_work.setup.on;
    for (int part = 0; part < kParts; part++) {
        out.which[part] = position_of(g_work.preset[part]);
        for (size_t i = 0; i < table.count; i++) {
            const qsid::Field &f = table.fields[i];
            out.field[part][i] = static_cast<int16_t>(qsid::field_get(f, &g_work.instrument[part]));
        }
    }
    g_lock.give();
    return true;
}

void control_set(int part, int field, int value)
{
    if (part < 0 || part >= kParts || field < -kAhead || field >= kMaxFields) {
        return;
    }
    {
        Guard g(g_asked_lock);
        Asked::Part &p = g_asked.part[part];
        const int i = kAhead + field;
        // The same sound once more is nothing new, and what was set since then stays
        if (field != kWhich || !p.when[i] || p.value[i] != value) {
            p.value[i] = static_cast<int16_t>(value);
            p.when[i] = ++g_asked.count;
        }
    }
    g_asks = true;
    wake();
}

void page_closed(int page)
{
    uint32_t wanted = g_wanted;
    if (wanted && page_of(wanted) == page) {
        g_wanted.compare_exchange_strong(wanted, 0);  // unless another page has just asked
    }
    if (g_demo_id >= 0 && g_demo_page == page) {
        g_demo_stop = true;
        wake();
    }
}

bool key_waits(uint8_t channel, uint8_t note, uint8_t velocity)
{
    if (!g_demo_has_parts) {
        if (g_wanted) {
            stop_demo();  // it would cut this key off
        }
        return false;
    }
    const uint32_t at = g_late_keys++;
    if (at < kLateKeys) {
        g_late_key[at] = 1u << 24 | channel << 16 | note << 8 | velocity;
    }
    stop_demo();
    return true;
}

void demo_volume(int value, modlink::Hurry hurry)
{
    if (g_demo_has_parts) {
        modlink::midi(0xb0 | kDemoChannel, 7, value, 0, hurry);
    }
}

int playing_demo() { return g_demo_id; }

uint32_t serial() { return g_serial; }
uint32_t presets_serial() { return g_presets_serial; }

bool take_changes(Json &j)
{
    Guard g(g_lock);
    if (g_touched[0].none() && g_touched[1].none() && g_touched[2].none()) {
        return false;
    }
    const qsid::FieldTable table = qsid::instrument_fields();
    j.obj().str("type", "fields").arr("set");
    for (int p = 0; p < kParts; p++) {
        for (size_t i = 0; i < table.count; i++) {
            if (g_touched[p][i]) {
                const qsid::Field &f = table.fields[i];
                j.arr().num(p).str(nullptr, f.key).num(qsid::field_get(f, &g_work.instrument[p])).end_arr();
            }
        }
        g_touched[p].reset();
    }
    j.end_arr().end_obj();
    return true;
}

void fields_json(Json &j)
{
    static const char *const kControls[] = {"slider", "select", "toggle", "text"};
    j.obj().num("curves", qsid::kFilterCurves);
    profile::targets_to_json(j, "targets");
    j.arr("fields");
    for (const qsid::Field &f : qsid::instrument_fields()) {
        j.obj().str("key", f.key).str("label", f.label).str("group", f.group).str("unit", f.unit);
        j.str("control", kControls[f.control]).num("decimals", f.decimals).num("min", f.min).num("max", f.max);
        if (f.names) {
            j.arr("names");
            for (int i = 0; i <= f.max - f.min; i++) {
                j.str(nullptr, f.names[i]);
            }
            j.end_arr();
        }
        j.end_obj();
    }
    j.end_arr().end_obj();
}

void presets_json(Json &j)
{
    Guard g(g_lock);
    j.arr();
    for (size_t i = 0; i < qsid::preset_count(); i++) {
        const qsid::Preset &p = qsid::preset(i);
        j.obj().num("id", i).str("name", p.instrument.name).str("group", p.category).num("mode", p.instrument.mode);
        j.flag("saved", false).end_obj();
    }
    for (const Saved &s : g_saved) {
        j.obj().num("id", s.id).str("name", s.instrument.name).str("group", "Your sounds");
        j.num("mode", s.instrument.mode).flag("saved", true).end_obj();
    }
    j.end_arr();
}

void to_json(Json &j)
{
    Guard g(g_lock);
    j.obj().str("type", "sound");
    profile::setup_to_json(j, "setup", g_work.setup);
    j.arr("parts");
    for (int p = 0; p < kParts; p++) {
        std::string why;
        if (g_work.sound_problem[p]) {
            why = std::string("The module refused this sound: ") + g_work.sound_problem[p];
        } else if (g_work.part_problem[p]) {
            why = std::string("The module refused this part: ") + g_work.part_problem[p];
        }
        j.obj().num("preset", g_work.preset[p]).flag("edited", g_work.edited[p]);
        j.str("problem", why).obj("values");
        for (const qsid::Field &f : qsid::instrument_fields()) {
            if (f.type == qsid::FIELD_TEXT) {
                j.str(f.key, g_work.instrument[p].name);
            } else {
                j.num(f.key, qsid::field_get(f, &g_work.instrument[p]));
            }
        }
        j.end_obj().end_obj();
    }
    j.end_arr().end_obj();
}

void refer(mapping::Map &m, bool foreign)
{
    if (m.target != mapping::Target::Sound) {
        return;
    }
    if (m.sound >= kFirstSavedId || (m.sound < 0 && !m.print)) {
        m.print = 0;
        Guard g(g_lock);
        if (foreign || m.sound < 0) {
            m.sound = -1;
            for (size_t i = 0; i < g_saved.size() && m.sound < 0; i++) {
                m.sound = m.name[0] && strcmp(g_saved[i].instrument.name, m.name) == 0 ? g_saved[i].id : -1;
            }
        }
        if (const Saved *s = find_saved(m.sound)) {
            memcpy(m.name, s->instrument.name, sizeof s->instrument.name);
        }
        return;
    }
    const int given = m.sound;
    m.sound = profile::find_built_in(m.name, m.print);
    if (m.sound < 0 && !m.name[0] && given >= 0 && given < static_cast<int>(qsid::preset_count())) {
        m.sound = given;
    }
    if (m.sound >= 0) {
        profile::SoundRef now;
        profile::refer_to_built_in(m.sound, now);
        m.print = now.print;
        memcpy(m.name, now.name, sizeof now.name);
    }
}

void lifted(int part)
{
    g_lifted |= 1 << part;
    wake();
}

void control_step(int part, int by) { post({Message::Step, static_cast<uint8_t>(part), static_cast<int16_t>(by), 0}); }

void control_preset(int part, int preset)
{
    if (preset >= 0) {  // a button can outlive the sound it was for
        post({Message::Preset, static_cast<uint8_t>(part), static_cast<int16_t>(preset), 0});
    }
}

void control_program(int channel, int program)
{
    post({Message::Program, 0, static_cast<int16_t>(channel), static_cast<uint8_t>(program)});
}

}  // namespace sound
