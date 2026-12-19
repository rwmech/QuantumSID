/*
 * sound.cpp
 * Description: the three parts being played and edited, the presets and the user's own sounds
 * Status: complete, not yet run against a module
 * Required: common/ instrument tables and presets, ESP-IDF 5.4 (nvs_flash, json)
 *
 * Each part has a working copy of an instrument in the module's last three slots, 61 to
 * 63. The editor and learned knobs change the working copy, and a task sends it on, so a
 * dragged slider becomes a few writes of the newest value and never a queue of old ones.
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
#include <vector>

#include "app.h"
#include "board.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "link.h"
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
constexpr size_t kMaxFields = 128;
constexpr int kCoalesceMs = 10;
constexpr int kRetryMs = 500;
constexpr int64_t kQuietUs = 2000000;
constexpr int kLastSavedId = INT16_MAX;

enum Mode : uint8_t { kSingle, kSplit, kChannels };
const char *kModeNames[] = {"single", "split", "channels"};

struct Setup {
    uint8_t mode;
    uint8_t voices;  // single: voices the sound may take
    uint8_t split[2];  // split: first key of parts 2 and 3
    uint8_t channel[kParts];
    int8_t transpose[kParts];
};

// Kept in NVS as it is
struct Work {
    uint32_t version;
    int32_t next_id;                         // for the next saved sound, a number is never used twice
    int32_t preset[kParts];
    char factory[kParts][qsid::kNameSize];  // name of that preset if it is a factory one
    uint8_t edited[kParts];
    Setup setup;
    qsid::Instrument instrument[kParts];
};
constexpr uint32_t kWorkVersion = 1;

struct Saved {
    int32_t id;
    qsid::Instrument instrument;
};

struct Message {
    enum Kind : uint8_t { Field, Step, Preset, Program } kind;
    uint8_t part;
    uint8_t value;
    bool flip;
    int16_t number;
    char key[20];
};

Lock g_lock;
Work g_work;
std::vector<Saved> g_saved;  // in the order they were made
uint8_t g_dirty_instruments = 0;
uint8_t g_dirty_parts = 0;
std::bitset<kMaxFields> g_touched[kParts];
bool g_unsaved = false;
int64_t g_changed_at = 0;

std::atomic<uint32_t> g_serial{1};
std::atomic<uint32_t> g_presets_serial{1};
QueueHandle_t g_queue = nullptr;
TaskHandle_t g_task = nullptr;

// All of these are called with the lock held --------------------------------

void changed()
{
    g_unsaved = true;
    g_changed_at = esp_timer_get_time();
}

void sound_changed(int part)
{
    g_dirty_instruments |= 1 << part;
    g_touched[part].reset();  // the page gets everything again
    g_serial++;
    changed();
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
    changed();
    return true;
}

// The module's view of part i
qsid::Part part_blob(int i)
{
    const Setup &s = g_work.setup;
    qsid::Part p;
    qsid::default_part(i, p);
    p.enabled = 0;
    p.slot = kFirstSlot + i;
    switch (s.mode) {
    case kSplit: {
        const int low[kParts] = {0, s.split[0], s.split[1]};
        const int high[kParts] = {s.split[0] - 1, s.split[1] - 1, 127};
        if (low[i] <= high[i]) {
            p.enabled = 1;
            p.key_low = low[i];
            p.key_high = high[i];
        }
        p.channel = 0;
        p.voices = 1 << i;
        p.transpose = s.transpose[i];
        break;
    }
    case kChannels:
        p.enabled = 1;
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

void set_defaults()
{
    memset(&g_work, 0, sizeof g_work);
    g_work.version = kWorkVersion;
    g_work.next_id = kFirstSavedId;
    for (int i = 0; i < kParts; i++) {
        const int id = i * qsid::preset_count() / kParts;  // three different ones
        g_work.preset[i] = id;
        g_work.instrument[i] = qsid::preset(id).instrument;
        g_work.setup.channel[i] = i + 1;
    }
    g_work.setup.mode = kSingle;
    g_work.setup.voices = 3;
    g_work.setup.split[0] = 48;
    g_work.setup.split[1] = 72;
}

bool setup_ok(const Setup &s)
{
    bool ok = s.mode <= kChannels && s.voices >= 1 && s.voices <= 3 && s.split[0] <= s.split[1] && s.split[1] <= 127;
    for (int i = 0; i < kParts; i++) {
        ok = ok && s.channel[i] >= 1 && s.channel[i] <= 16 && s.transpose[i] >= -36 && s.transpose[i] <= 36;
    }
    return ok;
}

std::string path_of(int id) { return "/fs/i/" + std::to_string(id); }

bool store(int id, const qsid::Instrument &i)
{
    return storage::ok() && write_file_atomic(path_of(id).c_str(), &i, sizeof i);
}

// The part a message is about. With one sound on the whole keyboard that is always the first.
int effective(int part) { return g_work.setup.mode == kSingle || part < 0 || part >= kParts ? 0 : part; }

void handle(const Message &m)
{
    Guard g(g_lock);
    const int part = effective(m.part);
    switch (m.kind) {
    case Message::Field: {
        const qsid::Field *f = qsid::find_field(qsid::instrument_fields(), m.key);
        if (!f || f->type == qsid::FIELD_TEXT) {
            return;
        }
        int v;
        if (m.flip) {
            const int now = qsid::field_get(*f, &g_work.instrument[part]);
            v = now - f->min > f->max - now ? f->min : f->max;
        } else {
            v = f->min + ((f->max - f->min) * m.value + 63) / 127;
        }
        change_field(part, *f, v);
        break;
    }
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
        if (m.value < preset_total()) {
            for (int i = 0; i < kParts; i++) {
                if (g_work.setup.mode == kChannels ? g_work.setup.channel[i] == m.number : i == 0) {
                    load_preset(i, id_at(m.value));
                }
            }
        }
        break;
    }
}

// Sends what changed. False if something has to be tried again.
bool send_pending()
{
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
    for (int i = 0; i < kParts; i++) {
        uint8_t p[1 + qsid::kInstrumentSize];
        bool send = false;
        {
            Guard g(g_lock);
            if (g_dirty_instruments & (1 << i)) {
                g_dirty_instruments &= ~(1 << i);
                p[0] = kFirstSlot + i;
                memcpy(p + 1, &g_work.instrument[i], qsid::kInstrumentSize);
                send = true;
            }
        }
        if (send) {
            const int r = modlink::command(qsid::CMD_INSTR_WRITE, p, sizeof p);
            if (r < 0) {
                Guard g(g_lock);
                g_dirty_instruments |= 1 << i;
                ok = false;
            } else if (r != modlink::kOk) {
                ESP_LOGE(TAG, "sound %d refused: %s", i + 1, modlink::result_text(r));
            }
        }
    }
    for (int i = 0; i < kParts; i++) {
        uint8_t p[1 + qsid::kPartSize];
        bool send = false;
        {
            Guard g(g_lock);
            if (g_dirty_parts & (1 << i)) {
                g_dirty_parts &= ~(1 << i);
                const qsid::Part blob = part_blob(i);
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
            } else if (r != modlink::kOk) {
                ESP_LOGE(TAG, "part %d refused: %s", i + 1, modlink::result_text(r));
            }
        }
    }
    return ok;
}

void drain_queue()
{
    Message m;
    while (xQueueReceive(g_queue, &m, 0) == pdTRUE) {
        handle(m);
    }
}

void task(void *)
{
    bool retry = false;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, retry ? pdMS_TO_TICKS(kRetryMs) : portMAX_DELAY);
        drain_queue();
        vTaskDelay(pdMS_TO_TICKS(kCoalesceMs));
        drain_queue();
        retry = !send_pending();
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

// Fills n numbers from an array that has exactly n. Leaves out alone if there is none.
template <typename T>
bool ints_of(const cJSON *object, const char *key, T *out, int n)
{
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!a) {
        return true;
    }
    if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) != n) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        const cJSON *v = cJSON_GetArrayItem(a, i);
        if (!cJSON_IsNumber(v) || v->valueint < -128 || v->valueint > 127) {
            return false;
        }
        out[i] = static_cast<T>(v->valueint);
    }
    return true;
}

const char *change_setup(const cJSON *body)
{
    Guard g(g_lock);
    Setup s = g_work.setup;
    const cJSON *mode = cJSON_GetObjectItemCaseSensitive(body, "mode");
    if (mode) {
        s.mode = 0xff;
        for (uint8_t i = 0; i <= kChannels; i++) {
            if (cJSON_IsString(mode) && strcmp(mode->valuestring, kModeNames[i]) == 0) {
                s.mode = i;
            }
        }
    }
    const int voices = int_of(body, "voices", s.voices);
    if (voices < 1 || voices > 3 || !ints_of(body, "split", s.split, 2) ||
        !ints_of(body, "channels", s.channel, kParts) || !ints_of(body, "transpose", s.transpose, kParts)) {
        return "That setup does not work";
    }
    s.voices = voices;
    if (!setup_ok(s)) {
        return "That setup does not work";
    }
    g_work.setup = s;
    g_dirty_parts = (1 << kParts) - 1;
    g_serial++;
    changed();
    return nullptr;
}

const char *kNotStored = "The sound could not be saved. Storage is full or does not open";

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
            g_work.next_id = std::max(g_work.next_id, s.id + 1);
        }
        id = g_work.next_id++;
    }
    if (id > kLastSavedId) {
        return "This board has used up its numbers for sounds. Erase the storage to start again";
    }
    qsid::set_instrument_name(copy, name);
    if (!store(id, copy)) {
        return kNotStored;
    }
    Guard g(g_lock);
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
    if (!store(id, copy)) {
        return kNotStored;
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
    if (!store(id, copy)) {
        return kNotStored;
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
    if (unlink(path_of(id).c_str()) != 0) {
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
    ESP_ERROR_CHECK(qsid::instrument_fields().count <= kMaxFields && qsid::preset_count() < kFirstSavedId
                        ? ESP_OK : ESP_ERR_INVALID_SIZE);
    set_defaults();
    nvs_handle_t h;
    if (nvs_open("sound", NVS_READONLY, &h) == ESP_OK) {
        static Work w;
        size_t len = sizeof w;
        if (nvs_get_blob(h, "work", &w, &len) == ESP_OK && len == sizeof w && w.version == kWorkVersion &&
            setup_ok(w.setup)) {
            for (int i = 0; i < kParts; i++) {
                w.instrument[i].name[qsid::kNameSize - 1] = 0;
                qsid::clamp_instrument(w.instrument[i]);
                if (w.preset[i] < kFirstSavedId) {
                    w.factory[i][qsid::kNameSize - 1] = 0;
                    w.preset[i] = factory_id(w.factory[i]);  // -1 is dealt with in load_saved()
                }
            }
            w.next_id = std::max<int32_t>(w.next_id, kFirstSavedId);
            g_work = w;
        }
        nvs_close(h);
    }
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

void save_if_needed()
{
    static Work copy;
    {
        Guard g(g_lock);
        if (!g_unsaved || esp_timer_get_time() - g_changed_at < kQuietUs) {
            return;
        }
        g_unsaved = false;
        copy = g_work;
    }
    for (int i = 0; i < kParts; i++) {
        memset(copy.factory[i], 0, sizeof copy.factory[i]);
        factory_name(copy.preset[i], copy.factory[i], sizeof copy.factory[i]);
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open("sound", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, "work", &copy, sizeof copy);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the current sounds were not saved: %s", esp_err_to_name(err));
    }
}

void push_all()
{
    settings::mark_all_for_module();
    {
        Guard g(g_lock);
        g_dirty_instruments = g_dirty_parts = (1 << kParts) - 1;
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

const char *action(const cJSON *body)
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
    j.obj().num("curves", qsid::kFilterCurves).arr("fields");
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
        j.obj().num("id", i).str("name", p.instrument.name).str("group", p.category).flag("saved", false).end_obj();
    }
    for (const Saved &s : g_saved) {
        j.obj().num("id", s.id).str("name", s.instrument.name).str("group", "Your sounds").flag("saved", true);
        j.end_obj();
    }
    j.end_arr();
}

void to_json(Json &j)
{
    Guard g(g_lock);
    const Setup &s = g_work.setup;
    j.obj().str("type", "sound");
    j.obj("setup").str("mode", kModeNames[s.mode]).num("voices", s.voices);
    j.arr("split").num(s.split[0]).num(s.split[1]).end_arr();
    j.arr("channels");
    for (uint8_t c : s.channel) {
        j.num(c);
    }
    j.end_arr().arr("transpose");
    for (int8_t t : s.transpose) {
        j.num(t);
    }
    j.end_arr().end_obj();
    j.arr("parts");
    for (int p = 0; p < kParts; p++) {
        j.obj().num("preset", g_work.preset[p]).flag("edited", g_work.edited[p]).obj("values");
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

bool factory_name(int id, char *out, size_t size)
{
    if (id < 0 || id >= static_cast<int>(qsid::preset_count())) {
        return false;
    }
    strlcpy(out, qsid::preset(id).instrument.name, size);
    return true;
}

int factory_id(const char *name)
{
    for (size_t i = 0; i < qsid::preset_count(); i++) {
        if (strcmp(qsid::preset(i).instrument.name, name) == 0) {
            return i;
        }
    }
    return -1;
}

bool has_field(const char *key)
{
    const qsid::Field *f = qsid::find_field(qsid::instrument_fields(), key);
    return f && f->type != qsid::FIELD_TEXT;
}

void control_field(int part, const char *key, uint8_t value, bool flip)
{
    Message m = {Message::Field, static_cast<uint8_t>(part), value, flip, 0, {}};
    strlcpy(m.key, key, sizeof m.key);
    post(m);
}

void control_step(int part, int by)
{
    post({Message::Step, static_cast<uint8_t>(part), 0, false, static_cast<int16_t>(by), {}});
}

void control_preset(int part, int preset)
{
    post({Message::Preset, static_cast<uint8_t>(part), 0, false, static_cast<int16_t>(preset), {}});
}

void control_program(int channel, int program)
{
    post({Message::Program, 0, static_cast<uint8_t>(program), false, static_cast<int16_t>(channel), {}});
}

}  // namespace sound
