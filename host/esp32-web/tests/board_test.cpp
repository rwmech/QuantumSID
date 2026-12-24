/*
 * board_test.cpp
 * Description: PC tests for midi.cpp, sound.cpp, profiles.cpp, library.cpp, lengths.cpp and storage.cpp
 *              working together, with files in memory and a module that hears controllers as the real one does
 * Status: complete
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo, common/, cJSON
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../main_board/conductor.h"
#include "app.h"
#include "band_unit.h"
#include "cJSON.h"
#include "demo.h"
#include "esp_idf.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "kept_room.h"
#include "lengths.h"
#include "library.h"
#include "link.h"
#include "midi.h"
#include "mutes.h"
#include "offers.h"
#include "player.h"
#include "profile.h"
#include "profiles.h"
#include "qsid_instrument.h"
#include "qsid_presets.h"
#include "qsid_protocol.h"
#include "settings.h"
#include "sound.h"
#include "storage.h"
#include "test.h"
#include "tune_builder.h"
#include "usb_midi.h"

int64_t fake_time = 1000000;
int fake_locks = 0;
int fake_held = 0;
void (*fake_task)(void *) = nullptr;
int fake_notes = 0;
uint32_t fake_sleep = portMAX_DELAY;
bool fake_timeout = false;
std::map<std::string, std::string> fake_files;

namespace {

int g_setting[kSettingCount];
usb_midi::Info g_usb = {};
uint32_t g_chosen = 0;  // what the player has
uint16_t g_chosen_song = 0;
bool g_disk_full = false;
bool g_disk_broken = false;
SemaphoreHandle_t g_storage_lock = nullptr;  // the one held while the file system is replaced
int g_file_changes = 0;
int g_unsafe_changes = 0;  // without that lock
bool g_early_refused = false;
int g_early_locks = -1;  // taken by saves during the first mount
std::string g_early_answer;  // to saving a sound then

void file_changes()
{
    g_file_changes++;
    g_unsafe_changes += !g_storage_lock || g_storage_lock->depth == 0;
}

// What engine/synth.cpp keeps for a part. It does not listen for one that is off.
struct {
    qsid::Part part;
    int vibrato, pedal, bend, brightness, resonance;
    int told[6];   // how often it was sent each of them, and the volume
    bool ringing;  // a note sounds, or fades after its end. That can take 30 seconds
    std::set<int> down;  // notes that have begun and not ended
    int64_t fades_until;  // a sound off takes the module up to 80 ms
} g_module[qsid::kPartCount];
std::vector<player::Cmd> g_player;   // what was sent to it
std::vector<std::string> g_configs;  // the module's settings as they came
std::map<int, std::string> g_slot;  // what was written to its instrument slots
bool g_module_there = true;
int g_refuse = 0;        // so many commands from now get no answer
int g_commands = 0;
bool g_tune = false;     // plays, until a note begins
int g_tune_at_command = 0;  // a tune starts with this command from now
struct Note {
    int64_t at;
    int slot, key, velocity;
    int volume;
    bool neutral;  // no wheel and no knob has its part away from rest
};
std::vector<Note> g_heard;  // what began, by the part that plays it
int g_volume = 127;   // one for all parts
int g_loudest = 127;  // since a test set it
bool g_volume_told = false;
int g_raised = 0;     // the highest it went up to while something rang, since then
bool g_raised_early = false;  // it went up while something rang or still faded
bool g_busy = false;  // the sound task does not get to run
int g_lift = 0;       // added to the output volume

}  // namespace

// Files ---------------------------------------------------------------------------

FakeDir *fake_opendir(const char *path) { return new FakeDir{std::string(path) + "/", fake_files.begin(), {}}; }

struct dirent *fake_readdir(FakeDir *d)
{
    for (; d->at != fake_files.end(); ++d->at) {
        if (d->at->first.compare(0, d->folder.size(), d->folder) == 0) {
            const std::string name = d->at->first.substr(d->folder.size());
            snprintf(d->entry.d_name, sizeof d->entry.d_name, "%s", name.c_str());
            ++d->at;
            return &d->entry;
        }
    }
    return nullptr;
}

int fake_closedir(FakeDir *d)
{
    delete d;
    return 0;
}

int fake_unlink(const char *path)
{
    fake_touch(path, 'w');
    file_changes();
    return fake_files.erase(path) ? 0 : -1;
}

int fake_rename(const char *from, const char *to)
{
    fake_touch(from, 'w');
    file_changes();
    const auto f = fake_files.find(from);
    if (f == fake_files.end()) {
        return -1;
    }
    const std::string data = f->second;
    fake_files.erase(f);
    fake_files[to] = data;
    return 0;
}

size_t fake_strlcpy(char *to, const char *from, size_t size)
{
    snprintf(to, size, "%s", from);
    return strlen(from);
}

bool write_file_atomic(const char *path, const void *data, size_t len)
{
    fake_touch(path, 'w');
    file_changes();
    if (!g_disk_full) {
        fake_files[path] = std::string(static_cast<const char *>(data), len);
    }
    return !g_disk_full;
}

bool read_file(const char *path, std::string &out, size_t max)
{
    fake_touch(path, 'r');
    const auto f = fake_files.find(path);
    out = f == fake_files.end() ? "" : f->second;
    return f != fake_files.end() && out.size() <= max;
}

esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t *)
{
    if (g_early_locks < 0) {  // the board starts. On its first start this goes on for seconds
        const int before = fake_locks;
        g_early_refused = !storage::save("/fs/i/1000", "", 0) && !storage::drop("/fs/i/1000") &&
                          !storage::move("/fs/i/1000", "/fs/i/1001");
        g_early_locks = fake_locks - before;
        const std::unique_ptr<cJSON, void (*)(cJSON *)> body(
            cJSON_Parse("{\"do\":\"duplicate\",\"part\":0,\"name\":\"Early\"}"), cJSON_Delete);
        const char *problem = sound::action(body.get());
        g_early_answer = problem ? problem : "";
    }
    return ESP_OK;
}
esp_err_t esp_vfs_littlefs_unregister(const char *) { return ESP_OK; }
bool esp_littlefs_mounted(const char *) { return true; }
esp_err_t esp_littlefs_format(const char *)
{
    g_storage_lock = fake_newest && fake_newest->depth ? fake_newest : nullptr;
    fake_files.clear();
    return g_disk_broken ? ESP_FAIL : ESP_OK;
}

// The rest of the board -------------------------------------------------------------

namespace app {
void changed() {}
}  // namespace app

namespace usb_midi {
Info info() { return g_usb; }
}  // namespace usb_midi

namespace player {
bool send(Cmd cmd, uint32_t, uint16_t)
{
    g_player.push_back(cmd);
    return true;
}
void chosen(uint32_t &id, uint16_t &song)
{
    id = g_chosen;
    song = g_chosen_song;
}
}  // namespace player

namespace settings {
int get(Set id) { return g_setting[static_cast<int>(id)]; }
bool set(Set id, int value)
{
    if (id == Set::Transpose && (value < -36 || value > 36)) {
        return false;
    }
    g_setting[static_cast<int>(id)] = value;
    return true;
}
void lift_volume(int by) { g_lift = by; }
uint32_t take_module_changes() { return 0; }
void put_back_module_change(uint8_t) {}
uint16_t module_value(uint8_t) { return 0; }
void mark_all_for_module() {}
}  // namespace settings

namespace modlink {
bool ready() { return g_module_there; }
const char *result_text(int) { return "refused"; }
void panic()
{
    for (auto &m : g_module) {
        m.vibrato = m.pedal = m.bend = 0;
        m.brightness = m.resonance = 64;
        m.ringing = false;
        m.fades_until = 0;
        m.down.clear();
    }
    g_volume = 127;  // silent, so this is not heard yet
}

int command(uint8_t type, const void *payload, size_t len)
{
    const uint8_t *p = static_cast<const uint8_t *>(payload);
    g_commands++;
    if (type == qsid::CMD_CONFIG) {
        g_configs.emplace_back(static_cast<const char *>(payload), len);
    }
    if (g_tune_at_command && --g_tune_at_command == 0) {
        sound::stop_demo();  // as player.cpp does before it starts one
        g_tune = true;
    }
    if (g_refuse) {
        g_refuse--;
        return kTimeout;
    }
    if (type == qsid::CMD_INSTR_WRITE) {
        g_slot[p[0]] = std::string(reinterpret_cast<const char *>(p + 1), qsid::kInstrumentSize);
    }
    if (type == qsid::CMD_PART_WRITE && memcmp(&g_module[p[0]].part, p + 1, qsid::kPartSize) != 0) {
        memcpy(&g_module[p[0]].part, p + 1, qsid::kPartSize);
        g_module[p[0]].pedal = 0;
        g_module[p[0]].down.clear();
    }
    return kOk;
}

bool midi(uint8_t status, uint8_t d1, uint8_t d2, int64_t, Hurry)
{
    if (!g_module_there) {
        return true;
    }
    const bool rings = std::any_of(std::begin(g_module), std::end(g_module), [](const decltype(g_module[0]) &m) { return m.ringing; });
    const bool fades = std::any_of(std::begin(g_module), std::end(g_module),
                                   [](const decltype(g_module[0]) &m) { return fake_time < m.fades_until; });
    for (auto &m : g_module) {
        if (m.part.channel && m.part.channel != (status & 15) + 1) {
            continue;
        }
        if ((status & 0xf0) == 0xb0 && d1 == 120) {  // also for a part that is off
            m.fades_until = m.ringing ? fake_time + 80000 : m.fades_until;
            m.ringing = false;
            m.down.clear();
        }
        if (!m.part.enabled) {
            continue;
        }
        if ((status & 0xf0) == 0x90) {
            m.ringing = true;
            m.down.insert(d1);
            g_tune = false;
            g_heard.push_back({fake_time / 1000, m.part.slot, d1, d2, g_volume,
                               !m.bend && !m.vibrato && m.brightness == 64 && m.resonance == 64});
        } else if ((status & 0xf0) == 0x80) {
            m.down.erase(d1);
        } else if ((status & 0xf0) == 0xe0) {
            m.bend = (d1 | d2 << 7) - 8192;
            m.told[0]++;
        } else if ((status & 0xf0) == 0xb0) {
            switch (d1) {
            case 1: m.vibrato = d2; m.told[1]++; break;
            case 7:
                g_raised = rings && d2 > g_volume ? std::max<int>(g_raised, d2) : g_raised;
                g_raised_early = g_raised_early || ((rings || fades) && d2 > g_volume);
                g_volume = d2;
                g_volume_told = true;
                g_loudest = std::max(g_loudest, g_volume);
                m.told[2]++;
                break;
            case 64: m.pedal = d2; m.told[3]++; break;
            case 71: m.resonance = d2; m.told[4]++; break;
            case 74: m.brightness = d2; m.told[5]++; break;
            default: break;
            }
        }
    }
    return true;
}
}  // namespace modlink

namespace {

struct Delete {
    void operator()(cJSON *p) const { cJSON_Delete(p); }
};

// The sound task, until it has nothing left to do
void settle()
{
    for (int i = 0; i < 1000000 && (fake_notes || fake_timeout) && !g_busy; i++) {  // a bug fails, it does not hang
        try {
            fake_task(nullptr);
        } catch (const Waits &) {
        }
    }
}

const char *request(const char *(*action)(const cJSON *), const std::string &json)
{
    const std::unique_ptr<cJSON, Delete> body(cJSON_Parse(json.c_str()));
    static std::string answer;
    const char *problem = body ? action(body.get()) : "no JSON";
    answer = problem ? problem : "";
    settle();
    return answer.c_str();
}

const char *midi_action(const cJSON *body) { return midi::action(body); }
bool on_midi(const std::string &json) { return *request(midi_action, json) == 0; }
int g_asking = 0;  // the page
const char *sound_action(const cJSON *body) { return sound::action(body, g_asking); }
bool on_sound(const std::string &json) { return *request(sound_action, json) == 0; }
bool on_profile(const std::string &json) { return *request(profiles::action, json) == 0; }

void key(int status, int d1, int d2)
{
    const uint8_t m[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
    midi::input(midi::kKeyboard, m, 3, fake_time);
    settle();
}

// How much stack a call needs: fill it, call, and look how far the filling is gone
constexpr int kPaint = 60000;
__attribute__((noinline)) void paint()
{
    volatile uint8_t room[kPaint];
    for (int i = 0; i < kPaint; i++) {
        room[i] = 0xa5;
    }
    (void)room[0];
}
__attribute__((noinline)) int painted_over()
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wuninitialized"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
    volatile uint8_t room[kPaint];
    int clean = 0;
    while (clean < kPaint && room[clean] == 0xa5) {
        clean++;
    }
#pragma GCC diagnostic pop
    return kPaint - clean;
}

bool g_booted = false;
int g_stack = 0;  // what starting the profiles took of it

void boot()
{
    if (g_booted) {
        return;
    }
    g_booted = true;
    sound::start();
    midi::start();
    storage::start();
    sound::load_saved();
    paint();
    profiles::start();
    g_stack = painted_over();
    settle();
}

void fresh()
{
    boot();
    CHECK(on_profile("{\"do\":\"reset\"}"));
    CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"single\",\"on\":[1,1,1],\"channels\":[1,2,3]}"));
}

// Two seconds pass, and the housekeeping comes by a few times
void wait_for_the_save()
{
    for (int i = 0; i < 20; i++) {
        fake_time += 1000000;
        profiles::tick();
        settle();
    }
}

// Time goes by, and the sound task wakes whenever it wanted to
void pass(int ms)
{
    const int64_t until = fake_time + ms * 1000LL;
    settle();
    while (fake_sleep != portMAX_DELAY && fake_time + fake_sleep * 1000LL <= until) {
        fake_time += fake_sleep * 1000LL;
        fake_timeout = true;
        settle();
    }
    fake_time = until;
}

size_t notes_down()
{
    size_t n = 0;
    for (const auto &m : g_module) {
        n += m.down.size();
    }
    return n;
}

// Everything a demo could leave changed: what the module plays and what the page shows
std::string everything()
{
    std::string s;
    for (const auto &m : g_module) {
        s.append(reinterpret_cast<const char *>(&m.part), sizeof m.part);
        s += "|" + std::to_string(m.vibrato) + "|" + std::to_string(m.pedal) + "|" + std::to_string(m.bend) + "|" +
             std::to_string(m.brightness) + "|" + std::to_string(m.resonance);
    }
    for (int i = qsid::kInstrumentSlots - qsid::kPartCount; i < qsid::kInstrumentSlots; i++) {
        s += g_slot[i];
    }
    Json j;
    sound::to_json(j);
    return s + std::to_string(g_volume) + j.take();
}

std::string demo_of(int id) { return "{\"do\":\"demo\",\"preset\":" + std::to_string(id) + "}"; }

std::string list()
{
    Json j;
    profiles::to_json(j);
    return j.take();
}

bool shows(const std::string &what) { return list().find(what) != std::string::npos; }

}  // namespace

// First, because the board starts only once
TEST(profiles_load_in_order_on_a_small_stack)
{
    if (!CHECK(!g_booted)) return;
    const std::unique_ptr<profile::Profile> p(new profile::Profile);
    for (int id = 1; id <= 20; id++) {
        profile::set_defaults(*p);
        p->used = 100 - id;
        snprintf(p->name, sizeof p->name, "Number %02d", id);
        fake_files["/fs/k/p" + std::to_string(id)] =
            std::string(reinterpret_cast<const char *>(p.get()), sizeof(profile::Profile));
    }
    fake_files["/fs/k/p21"] = "too short";
    fake_files["/fs/k/nothing"] = "";
    boot();
    size_t at = 0;
    const std::string all = list();
    for (int id = 1; id <= 20; id++) {
        char name[16];
        snprintf(name, sizeof name, "Number %02d", id);
        const size_t here = all.find(name);
        CHECK(here != std::string::npos && here > at);
        at = here;
    }
    // Less than one profile, so none is ever moved by way of the stack
    CHECK(g_stack > 0 && g_stack < static_cast<int>(sizeof(profile::Profile)));
}

TEST(a_part_that_comes_on_has_what_it_missed)
{
    fresh();
    CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"split\"}"));
    CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":36,\"channel\":10,\"target\":\"part\",\"part\":1}}"));
    key(0xb0, 1, 100);
    key(0xe0, 0, 127);
    CHECK_EQ(g_module[1].vibrato, 100);
    key(0x99, 36, 100);
    key(0x89, 36, 0);
    CHECK_EQ(g_module[1].part.enabled, 0);
    key(0xb0, 1, 0);
    key(0xe0, 0, 64);
    key(0xb0, 64, 127);
    key(0x99, 36, 100);
    CHECK_EQ(g_module[1].part.enabled, 1);
    for (const auto &m : g_module) {
        CHECK_EQ(m.vibrato, 0);
        CHECK_EQ(m.bend, 0);
        CHECK_EQ(m.pedal, 127);
    }
    key(0xb0, 64, 0);
    CHECK_EQ(g_module[1].pedal, 0);
}

TEST(a_learned_pad_holds_the_notes_of_every_part)
{
    fresh();
    CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"channels\"}"));
    CHECK(on_midi("{\"do\":\"learn\",\"target\":\"sustain\"}"));
    key(0x99, 36, 100);
    key(0x89, 36, 0);
    key(0x99, 36, 100);
    for (const auto &m : g_module) {
        CHECK_EQ(m.pedal, 127);
    }
    // Now one part plays on the channel of the pad, so it is for that one alone
    CHECK(on_sound("{\"do\":\"setup\",\"channels\":[1,10,3]}"));
    CHECK_EQ(g_module[0].pedal, 0);
    CHECK_EQ(g_module[1].pedal, 127);
    CHECK_EQ(g_module[2].pedal, 0);
}

TEST(nothing_is_written_while_the_storage_is_erased)
{
    fresh();
    g_storage_lock = nullptr;
    CHECK(storage::erase());  // shows which lock it holds
    if (!CHECK(g_storage_lock != nullptr)) return;
    library::start();
    sound::load_saved();
    const auto safely = [](const char *what, int changes) {
        if (!CHECK(g_file_changes >= changes && g_unsafe_changes == 0)) {
            printf("    %s: %d changes, %d without the lock\n", what, g_file_changes, g_unsafe_changes);
        }
        g_file_changes = g_unsafe_changes = 0;
    };
    g_file_changes = g_unsafe_changes = 0;

    profiles::save_all();
    wait_for_the_save();
    safely("saving profiles", 1);
    CHECK(on_profile("{\"do\":\"duplicate\",\"id\":1}"));
    CHECK(on_profile("{\"do\":\"delete\",\"id\":1}"));
    safely("deleting a profile", 1);

    CHECK(on_sound("{\"do\":\"duplicate\",\"part\":0,\"name\":\"Some sound\"}"));
    safely("saving a sound", 1);
    const std::string sound = fake_files.lower_bound("/fs/i/")->first.substr(6);
    CHECK(on_sound("{\"do\":\"delete\",\"preset\":" + sound + "}"));
    safely("deleting a sound", 1);
    CHECK(fake_files.count("/fs/i/" + sound) == 0);

    uint8_t tune[0x7c + 3] = {'P', 'S', 'I', 'D', 0, 2, 0, 0x7c, 0x10};
    tune[0x0f] = tune[0x11] = 1;
    uint32_t id = 0;
    CHECK(library::add("One", tune, sizeof tune, &id) == nullptr);
    safely("adding a tune", 1);
    CHECK(library::rename(id, "Two"));
    safely("renaming a tune", 1);
    CHECK_EQ(fake_files.count("/fs/t/1/00000001-Two"), 1);
    CHECK(library::reorder({id}));
    safely("saving the order", 1);
    CHECK(library::remove(id));
    safely("deleting a tune", 1);
    CHECK_EQ(fake_files.count("/fs/t/1/00000001-Two"), 0);
}

TEST(a_save_while_the_board_starts_is_refused_at_once)
{
    fresh();
    CHECK(g_early_refused);
    CHECK_EQ(g_early_locks, 0);  // it would wait until the storage is ready
    CHECK(g_early_answer.find("being prepared") != std::string::npos);
}

TEST(sound_buttons_from_another_board)
{
    fresh();
    CHECK(on_sound("{\"do\":\"duplicate\",\"part\":0,\"name\":\"Mine\"}"));
    Json j;
    sound::presets_json(j);
    const std::string mine = j.text().substr(0, j.text().find(",\"name\":\"Mine\""));
    const int id = atoi(mine.substr(mine.rfind(':') + 1).c_str());
    CHECK(id >= profile::kFirstSavedId);
    const auto button = [](int number, int there, const std::string &name) {
        return "{\"source\":\"key\",\"number\":" + std::to_string(number) + ",\"target\":\"sound\",\"sound\":" +
               std::to_string(there) + ",\"print\":0,\"name\":\"" + name + "\"}";
    };
    const std::string piano = qsid::preset(0).instrument.name;
    // Their sound has the number of one that is here, and ours has another number there
    CHECK(on_profile("{\"do\":\"import\",\"profile\":{\"type\":\"quantumsid-keyboard\",\"version\":1,\"name\":\"Theirs\",\"maps\":[" +
                     button(40, id, "Wanted") + "," + button(41, id + 7, "Mine") + "," + button(42, id, piano) + "]}}"));
    CHECK(shows("\"name\":\"Wanted\",\"sound\":-1"));
    CHECK(shows("\"name\":\"Mine\",\"sound\":" + std::to_string(id)));
    CHECK(shows("\"name\":\"" + piano + "\",\"sound\":-1"));
    // It is found once there is a sound of that name, and a built-in one never takes its place
    CHECK(on_sound("{\"do\":\"duplicate\",\"part\":0,\"name\":\"Wanted\"}"));
    const std::string all = list();
    const std::string active = all.substr(0, all.find("\"active\":true"));
    const std::string number = active.substr(active.rfind("\"id\":") + 5);
    CHECK(on_profile("{\"do\":\"use\",\"id\":" + std::to_string(atoi(number.c_str())) + "}"));
    CHECK(shows("\"name\":\"Wanted\",\"sound\":" + std::to_string(id + 1)));
    CHECK(shows("\"name\":\"" + piano + "\",\"sound\":-1"));
}

TEST(a_profile_that_is_not_saved_is_told)
{
    fresh();
    wait_for_the_save();
    CHECK(shows("\"problem\":\"\""));
    const uint32_t before = midi::serial();
    g_disk_full = true;
    key(0xb0, 7, 50);
    settings::set(Set::Transpose, 3);
    wait_for_the_save();
    CHECK(shows("could not be saved"));
    CHECK(midi::serial() != before);  // this is what makes the page ask
    g_disk_full = false;
    wait_for_the_save();
    CHECK(shows("\"problem\":\"\""));
}

TEST(a_storage_that_does_not_open_is_told)
{
    fresh();
    wait_for_the_save();
    CHECK(shows("\"problem\":\"\""));
    g_disk_broken = true;
    CHECK(!storage::erase());
    CHECK(storage::failed());
    settings::set(Set::Transpose, 5);
    wait_for_the_save();
    CHECK(shows("could not be saved"));
    g_disk_broken = false;
    CHECK(storage::erase());
    wait_for_the_save();
    CHECK(shows("\"problem\":\"\""));
}

TEST(a_demo_leaves_everything_as_it_was)
{
    for (const char *mode : {"single", "split", "channels"}) {
        fresh();
        CHECK(on_sound(std::string("{\"do\":\"setup\",\"mode\":\"") + mode + "\",\"on\":[1,0,1],\"channels\":[1,2,3]}"));
        CHECK(on_sound("{\"do\":\"load\",\"part\":0,\"preset\":20}"));
        CHECK(sound::set_field(0, "cutoff", 777));  // not saved
        key(0xb0, 1, 33);
        key(0xe0, 0, 80);
        key(0xb0, 71, 100);
        key(0xb0, 74, 20);
        sound::take_dirty();
        const uint32_t serial = sound::serial();
        const std::string before = everything();
        for (int id : {0, 30, 9, 103}) {
            g_heard.clear();
            CHECK(on_sound(demo_of(id)));
            CHECK_EQ(sound::playing_demo(), id);
            pass(100);
            CHECK(g_heard.size() >= 1 && notes_down() >= 1);
            for (const Note &n : g_heard) {  // in a slot of its own, with the sound that was asked for
                CHECK_EQ(n.slot, qsid::kInstrumentSlots - sound::kOwnSlots);
                CHECK(n.neutral);  // whatever the wheels and knobs of part 1 do
            }
            CHECK(memcmp(g_slot[qsid::kInstrumentSlots - sound::kOwnSlots].data(), &qsid::preset(id).instrument, qsid::kInstrumentSize) == 0);
            pass(12000);
            CHECK_EQ(sound::playing_demo(), -1);
            CHECK_EQ(notes_down(), 0);
            CHECK(everything() == before);
        }
        CHECK_EQ(sound::serial(), serial);
        CHECK(!sound::take_dirty());  // nothing to save
    }
}

TEST(a_demo_stops_at_once)
{
    fresh();
    midi::panic();  // the module it stands for begins with every controller at 0
    const std::string before = everything();
    const int chords = 0, other = 30;
    const auto stopped = [&](const char *by) {
        const size_t begun = g_heard.size();
        const bool good = sound::playing_demo() == -1 && notes_down() == 0 && everything() == before;
        pass(3000);
        if (!CHECK(good && g_heard.size() == begun)) {
            printf("    by %s\n", by);
        }
    };
    CHECK(on_sound(demo_of(chords)));
    pass(300);
    CHECK_EQ(notes_down(), 3);
    CHECK(on_sound("{\"do\":\"quiet\"}"));
    stopped("the button");

    CHECK(on_sound(demo_of(chords)));
    pass(300);
    CHECK(on_sound(demo_of(other)));  // another one takes over
    CHECK_EQ(sound::playing_demo(), other);
    CHECK_EQ(notes_down(), 1);
    midi::panic();
    settle();
    CHECK_EQ(sound::playing_demo(), -1);
    stopped("Stop all sound");

    CHECK(on_sound(demo_of(chords)));
    pass(300);
    sound::stop_demo();
    g_tune = true;
    settle();
    stopped("a tune");
    CHECK(g_tune);

    // It starts while the demo still waits for the answers of the module
    g_tune = false;
    g_tune_at_command = 2;
    CHECK(on_sound(demo_of(chords)));
    stopped("a tune in the middle of the start");
    CHECK(g_tune);

    CHECK(on_sound(demo_of(chords)));
    pass(300);
    sound::push_all();  // the module started again
    settle();
    stopped("the module");
}

// The next one waits for the end of its 150 ms, and goes with whatever ends the one that plays
TEST(a_waiting_demo_is_stopped_too)
{
    const uint8_t on[3] = {0x90, 64, 101};
    const std::string quiet = "{\"do\":\"quiet\"}";
    for (const bool one_plays : {true, false}) {
        for (const char *by : {"the button", "Stop all sound", "a tune", "a key", "a page", "a sound"}) {
            fresh();
            CHECK(on_sound(demo_of(0)));
            pass(20);
            if (!one_plays) {
                CHECK(on_sound(quiet));
            }
            CHECK(on_sound(demo_of(30)));
            CHECK_EQ(sound::playing_demo(), one_plays ? 0 : -1);
            const std::string what = by;
            g_heard.clear();
            g_tune = false;
            size_t expected = 0;
            if (what == "the button") {
                CHECK(on_sound(quiet));
            } else if (what == "Stop all sound") {
                midi::panic();
            } else if (what == "a tune") {
                sound::stop_demo();
                g_tune = true;
            } else if (what == "a sound") {
                CHECK(on_sound("{\"do\":\"load\",\"part\":0,\"preset\":12}"));
            } else {
                midi::input(what == "a key" ? midi::kKeyboard : 1, on, 3, fake_time);
                expected = 1;
            }
            settle();
            pass(1000);
            if (!CHECK(sound::playing_demo() == -1 && g_heard.size() == expected && notes_down() == expected) ||
                !CHECK(what != "a tune" || g_tune)) {
                printf("    by %s, %s\n", by, one_plays ? "while one plays" : "while none plays");
            }
            midi::release(midi::kKeyboard);
            midi::release(1);
            settle();
        }
    }
    g_tune = false;
}

// The volume was down when the keyboard went. It comes back for a demo as it does for a key.
TEST(a_demo_after_unplugging_is_heard)
{
    for (const char *setup : {"{\"do\":\"setup\",\"mode\":\"single\"}", "{\"do\":\"setup\",\"mode\":\"channels\",\"on\":[1,1,1]}",
                              "{\"do\":\"setup\",\"mode\":\"channels\",\"on\":[0,0,0]}"}) {
        fresh();
        CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"single\"}"));
        key(0x90, 60, 100);
        key(0xb0, 7, 0);
        CHECK(on_sound(setup));
        g_raised_early = false;
        midi::release(midi::kKeyboard);
        CHECK_EQ(g_volume, 0);
        g_heard.clear();
        CHECK(on_sound(demo_of(0)));
        pass(400);
        CHECK(!g_heard.empty());
        for (const Note &n : g_heard) {
            CHECK_EQ(n.volume, 127);
        }
        pass(12000);
        CHECK_EQ(sound::playing_demo(), -1);
        CHECK_EQ(g_volume, 127);
        CHECK(!g_raised_early);
    }
    // Unplugged in the middle of one: it ends, and the next note brings the volume back
    const uint8_t on[3] = {0x90, 64, 101};
    for (const int ms : {0, 5, 50, 300}) {
        fresh();
        midi::panic();
        key(0xb0, 7, 10);
        CHECK(on_sound(demo_of(0)));
        pass(500);
        CHECK_EQ(g_volume, 10);
        g_raised_early = false;
        midi::release(midi::kKeyboard);
        pass(ms);
        g_heard.clear();
        midi::input(1, on, 3, fake_time);
        pass(300);
        CHECK_EQ(sound::playing_demo(), -1);
        CHECK_EQ(g_volume, 127);
        if (CHECK_EQ(g_heard.size(), 1)) {
            CHECK_EQ(g_heard[0].volume, 127);
            CHECK_EQ(g_heard[0].slot, qsid::kInstrumentSlots - qsid::kPartCount);
        }
        CHECK(!g_raised_early);
        midi::release(1);
    }
}

// The same at random. While something rings or fades, only the slider makes it louder, and once
// the keyboard is gone nothing is played at less than the normal volume.
TEST(the_volume_works_during_a_demo)
{
    fresh();
    midi::panic();
    CHECK(on_sound(demo_of(0)));
    pass(300);
    key(0xb0, 7, 40);
    CHECK_EQ(g_volume, 40);
    key(0xb0, 7, 90);
    CHECK_EQ(g_volume, 90);
    g_raised = 0;
    CHECK(on_sound("{\"do\":\"quiet\"}"));
    CHECK_EQ(g_volume, 90);
    CHECK_EQ(g_raised, 0);
    key(0xb0, 7, 127);
    midi::panic();
}

TEST(demos_keep_to_the_rule_of_the_volume)
{
    fresh();
    midi::panic();
    test::Random random{5};
    const auto below = [&](int n) { return static_cast<int>(random.below(n)); };
    bool gone = true;
    int demos = 0, from_low = 0;
    for (int i = 0; i < 60000; i++) {
        const char *what = "";
        g_raised_early = false;
        g_heard.clear();
        bool slider = false;
        switch (below(12)) {
        case 0: case 1: what = "slider"; key(0xb0, 7, below(3) ? below(128) : 0); gone = false; slider = true; break;
        case 2: {
            what = "unplugged";
            const bool waits = sound::playing_demo() < 0;
            midi::release(midi::kKeyboard);
            settle();
            gone = true;
            if (waits) {
                pass(100);  // a key this soon after it is another matter
            }
            break;
        }
        case 3: what = "a key"; key(below(2) ? 0x90 : 0x80, 60 + below(4), 90); gone = gone && true; break;
        case 4: case 5: {
            what = "a page";
            const uint8_t m[3] = {static_cast<uint8_t>(below(3) ? 0x90 : 0x80), static_cast<uint8_t>(60 + below(6)), 90};
            midi::input(1, m, 3, fake_time);
            settle();
            break;
        }
        case 6: case 7:
            what = "a demo";
            from_low += gone && g_volume < 127;
            demos++;
            CHECK(on_sound(demo_of(below(100))));
            break;
        case 8: what = "quiet"; CHECK(on_sound("{\"do\":\"quiet\"}")); break;
        case 9:
            what = "setup";
            CHECK(on_sound(below(2) ? "{\"do\":\"setup\",\"mode\":\"single\"}"
                                    : "{\"do\":\"setup\",\"mode\":\"channels\",\"on\":[" + std::to_string(below(2)) + ",1,1]}"));
            break;
        default: what = "time"; pass(below(3) ? below(200) : below(4000)); break;
        }
        const char *wrong = !slider && g_raised_early ? "louder too early" : nullptr;
        for (const Note &n : g_heard) {
            wrong = gone && n.volume != 127 ? "a note too soft" : wrong;
        }
        if (wrong) {
            printf("    step %d, %s: %s\n", i, what, wrong);
            CHECK(false);
            break;
        }
    }
    CHECK(demos > 5000 && from_low > 100);
    CHECK(on_sound("{\"do\":\"quiet\"}"));
    midi::release(1);
    midi::release(midi::kKeyboard);
    midi::panic();
    settle();
}

TEST(a_demo_ends_with_its_page)
{
    fresh();
    const std::string before = everything();
    g_asking = 2;
    CHECK(on_sound(demo_of(0)));
    pass(300);
    sound::page_closed(1);  // another page
    settle();
    CHECK_EQ(sound::playing_demo(), 0);
    CHECK_EQ(notes_down(), 3);
    sound::page_closed(2);
    settle();
    CHECK_EQ(sound::playing_demo(), -1);
    CHECK_EQ(notes_down(), 0);
    CHECK(everything() == before);
    // Also one that had no time to begin
    CHECK(on_sound(demo_of(0)));
    pass(20);
    CHECK(on_sound(demo_of(5)));
    CHECK_EQ(sound::playing_demo(), 0);
    sound::page_closed(2);
    pass(1000);
    CHECK_EQ(sound::playing_demo(), -1);
    g_asking = 0;
}

TEST(a_key_ends_the_demo_and_sounds)
{
    fresh();
    key(0x90, 72, 90);  // held all the time
    CHECK(on_sound(demo_of(0)));
    pass(300);
    CHECK_EQ(notes_down(), 3);
    g_heard.clear();
    const uint8_t on[3] = {0x90, 64, 101}, off[3] = {0x80, 64, 0};
    midi::input(midi::kKeyboard, on, 3, fake_time);
    CHECK(g_heard.empty());  // not with the sound of the demo
    settle();
    CHECK_EQ(sound::playing_demo(), -1);
    if (CHECK_EQ(g_heard.size(), 1)) {
        CHECK_EQ(g_heard[0].slot, qsid::kInstrumentSlots - qsid::kPartCount);
        CHECK_EQ(g_heard[0].key, 64);
        CHECK_EQ(g_heard[0].velocity, 101);
    }
    key(0x80, 64, 0);
    key(0x80, 72, 0);
    CHECK_EQ(notes_down(), 0);
    // Let go before the parts are back: it must not come late and stay
    CHECK(on_sound(demo_of(0)));
    pass(300);
    g_heard.clear();
    midi::input(midi::kKeyboard, on, 3, fake_time);
    midi::input(midi::kKeyboard, off, 3, fake_time);
    settle();
    CHECK_EQ(notes_down(), 0);
    CHECK(g_heard.empty());
    // The same from a page
    CHECK(on_sound(demo_of(0)));
    pass(300);
    midi::input(1, on, 3, fake_time);
    settle();
    CHECK_EQ(notes_down(), 1);
    midi::release(1);
    CHECK_EQ(notes_down(), 0);
}

TEST(choosing_a_sound_ends_the_demo)
{
    fresh();
    CHECK(on_sound(demo_of(30)));
    pass(300);
    CHECK(on_sound("{\"do\":\"load\",\"part\":0,\"preset\":12}"));
    CHECK_EQ(sound::playing_demo(), -1);
    CHECK_EQ(notes_down(), 0);
    CHECK_EQ(g_module[0].part.slot, qsid::kInstrumentSlots - qsid::kPartCount);
    CHECK(memcmp(g_slot[qsid::kInstrumentSlots - qsid::kPartCount].data(), &qsid::preset(12).instrument, qsid::kInstrumentSize) == 0);
    CHECK(on_sound(demo_of(30)));
    pass(300);
    CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"split\"}"));
    CHECK_EQ(sound::playing_demo(), -1);
    CHECK_EQ(g_module[1].part.enabled, 1);
    CHECK_EQ(g_module[1].part.channel, 0);
}

TEST(demo_requests_cannot_flood_the_module)
{
    fresh();
    for (const char *bad : {"{\"do\":\"demo\"}", "{\"do\":\"demo\",\"preset\":-1}", "{\"do\":\"demo\",\"preset\":999}",
                            "{\"do\":\"demo\",\"preset\":1e99}", "{\"do\":\"demo\",\"preset\":\"0\"}"}) {
        CHECK(!on_sound(bad));
    }
    CHECK_EQ(sound::playing_demo(), -1);
    pass(1000);
    g_commands = 0;
    int asked = 0;
    for (const int64_t until = fake_time + 1000000; fake_time < until; asked++) {
        CHECK(on_sound(demo_of(asked % 100)));
    }
    CHECK(asked >= 80);
    CHECK(g_commands <= 7 * 4);
    pass(200);
    CHECK_EQ(sound::playing_demo(), (asked - 1) % 100);  // the last one
    CHECK(on_sound("{\"do\":\"quiet\"}"));
    g_module_there = false;
    CHECK(!on_sound(demo_of(0)));
    g_module_there = true;
}

TEST(a_module_that_does_not_answer_gets_its_parts_later)
{
    fresh();
    const std::string before = everything();
    CHECK(on_sound(demo_of(0)));
    pass(300);
    g_refuse = 4;
    CHECK(on_sound("{\"do\":\"quiet\"}"));
    CHECK_EQ(notes_down(), 0);
    CHECK(everything() != before);
    pass(2000);
    CHECK(everything() == before);
    g_refuse = 1;  // the sound does not get there
    CHECK(on_sound(demo_of(0)));
    CHECK_EQ(sound::playing_demo(), -1);
    pass(2000);
    CHECK(everything() == before);
}

// Everything that can happen, at random, against what Expected works out by itself from the
// rules in README.md:
// - Each part has the controllers it should have, and hears of a change once.
// - Nothing but the player moving a control for the volume makes the module louder than it was,
//   or than where the player left the volume of a part. Only once nothing rings any more may it
//   go back to normal: for Stop all sound, and with the first note after unplugging.
// - It is never quieter than the player made it, so never silent unless a control was left at 0.
namespace {

using mapping::Map;
using mapping::Mode;
using mapping::Source;
using mapping::Target;

class Expected {
public:
    static constexpr int kAll = 6;
    static constexpr int kVolume = 3;       // order of Target: vibrato, bend, sustain, volume and so on
    static constexpr int kUnknown = -9999;

    bool sure = false;    // of the volume. Not after a change that only says how loud it may be
    bool owed = false;    // unplugged, and no note since
    int slider = -1;      // at most where the player left the volume of a part
    int lowest = 127;     // the player has made it since it was normal
    bool learning = false;

    Expected()
    {
        parts();
        load();
    }

    // What the part should have, or kUnknown
    int has(int part, int what) const
    {
        const int own = part_[part].channel - 1;
        return value(what, own < 0 || what == kVolume ? last_[what] : own);
    }

    void load()
    {
        refresh();
        knobs_.clear();
        for (const Map &m : now_) {
            knobs_.push_back({m});
        }
        rest();
        std::fill_n(touch_, 16, 0);
        learning = false;
        changed();
    }

    // The list was changed. at: the place of the new map, -1 for none. gone: which went, or
    // none to find out
    void list(int at, const std::vector<int> &gone)
    {
        refresh();
        std::vector<Knob> before;
        before.swap(knobs_);
        size_t next = 0;
        int held = -1;  // the channel of the same button for the same thing, whose place it takes
        for (size_t i = 0; i < before.size(); i++) {
            next += static_cast<int>(next) == at && !gone.empty();
            const bool stays = gone.empty() ? next < now_.size() - (at >= 0) && memcmp(&now_[next], &before[i].map, sizeof(Map)) == 0
                                            : std::find(gone.begin(), gone.end(), static_cast<int>(i)) == gone.end();
            if (stays) {
                knobs_.push_back(before[i]);
                next++;
                continue;
            }
            const Map &m = before[i].map;
            const int what = index(m.target);
            if (at >= 0 && holds(before[i]) && now_[at].mode == Mode::Hold && mapping::same_source(m, now_[at]) &&
                mapping::same_target(m, now_[at])) {
                held = std::max(held, before[i].channel);
            }
            for (int c = 0; c < 16 && what >= 0 && what != kVolume && !mapping::adds(m); c++) {
                base_[what][c] = m.channel == 0 || m.channel == c + 1 ? kRest[what] : base_[what][c];
            }
        }
        if (at >= 0) {
            knobs_.insert(knobs_.begin() + at, {now_[at]});
            knobs_[at].down = held >= 0;
            knobs_[at].channel = held;
        }
        CHECK_EQ(knobs_.size(), now_.size());
        changed();
    }

    int find_same_source(int keep, std::vector<int> &gone) const
    {
        for (int i = 0; i < static_cast<int>(knobs_.size()); i++) {
            if (i != keep && mapping::same_source(knobs_[i].map, knobs_[keep].map)) {
                gone.push_back(i);
            }
        }
        return static_cast<int>(gone.size());
    }

    // After the sound task: other channels, or other parts on
    void parts()
    {
        bool same = true;
        for (int p = 0; p < qsid::kPartCount; p++) {
            const qsid::Part &is = g_module[p].part;
            same = same && part_[p].channel == is.channel && part_[p].on == (is.enabled != 0);
            part_[p] = {is.channel, is.enabled != 0};
        }
        if (same) {
            return;
        }
        for (int c = 0; c < 16 && !heard(last_[kVolume]); c++) {
            last_[kVolume] = heard(c) ? c : last_[kVolume];
        }
        changed();
    }

    // As quiet as the controls make it wherever the parts are, if it was no quieter than `before`
    int quietest(int before) const
    {
        int pulled = 0, left = 127;
        for (const Knob &k : knobs_) {
            pulled += k.map.target == Target::KeyVolume ? std::min(k.amount, 0) : 0;
        }
        for (const int base : base_[kVolume]) {
            left += std::max(base, 0) - 127;
        }
        return std::min({before, lowest, left}) + pulled;
    }

    // Every note of the keyboard has ended, and what its buttons hold as well, see rest()
    enum class Held { Gone, Quiet, Stays };
    void let_go(Held then = Held::Quiet)
    {
        memset(held_, 0, sizeof held_);
        std::fill_n(touch_, 16, 0);
        rest(then);
        sure = false;
    }

    // How many buttons are held that have a part on, which goes off if the keyboard or the map goes
    int held_parts() const
    {
        return std::count_if(knobs_.begin(), knobs_.end(), [](const Knob &k) {
            return holds(k) && k.map.target == Target::Part && !(k.map.flags & mapping::kReversed);
        });
    }

    void unplugged()
    {
        let_go(Held::Gone);
        left_.clear();
        learning = false;
        normal();
        owed = owed || g_volume < 127;
        g_volume_told = false;
    }

    void silenced()
    {
        let_go(Held::Stays);
        normal();
        owed = false;
        const int only = settings::get(Set::MidiChannel);
        for (size_t i = left_.size() > 8 ? left_.size() - 8 : 0; i < left_.size(); i++) {  // it remembers 8
            const Left &l = left_[i];
            const bool works = (heard(l.channel) || strays(kVolume, l.channel)) && std::any_of(knobs_.begin(), knobs_.end(), [&](const Knob &k) {
                return k.map.target == Target::KeyVolume && !mapping::adds(k.map) && k.map.source == l.source &&
                       k.map.number == l.number && (k.map.channel ? k.map.channel == l.channel + 1 : !only || only == l.channel + 1);
            });
            if (works) {
                held_at_ = l.value;
                slider = plays(l.channel) ? (l.value == kUnknown ? 127 : l.value) : slider;
                lowest = std::min(lowest, std::max(l.value, 0));
            }
        }
    }

    // A message of the keyboard. learned: it was what learning waited for. True if the player
    // has moved the volume by it. played: it was a note
    bool input(int kind, int channel, int d1, int d2, bool learned, bool &played)
    {
        const int only = settings::get(Set::MidiChannel);
        if (only != only_) {
            only_ = only;
            let_go();
        }
        const bool hears = !only || only == channel + 1, pressed = kind == 0x90 && d2, key = kind == 0x90 || kind == 0x80;
        const Source source = key ? Source::Key : kind == 0xb0 ? Source::Controller : kind == 0xe0 ? Source::Bend : Source::Pressure;
        // Nobody looks at the pressure while nothing is tied to it
        const bool pressure = learning || std::any_of(knobs_.begin(), knobs_.end(), [](const Knob &k) { return k.map.source == Source::Pressure; });
        bool used = true, moved = false;
        int pos = key ? (pressed ? mapping::kFull : 0) : kind == 0xe0 ? d1 | d2 << 7 : (kind == 0xb0 ? d2 : d1) * 129;
        const bool same = kind == 0xd0 && touch_[channel] == d1;
        if (kind == 0xd0 && pressure) {
            touch_[channel] = d1;
        }
        if (learned) {
            learning = false;
            refresh();
            const Map &m = now_.back();
            if (m.source == source && (!(key || kind == 0xb0) || m.number == d1) && m.channel == channel + 1) {
                list(static_cast<int>(now_.size()) - 1, {});
                knobs_.back().down = kind == 0xb0 && pos > mapping::kFull / 2;
                const bool was_owed = owed;
                moved = m.mode == Mode::Knob && run(knobs_.back(), channel, pos);
                owed = was_owed && has(0, kVolume) == 127;  // no difference, so nothing was sent
            }
        } else if (!same && !(learning && pressed)) {
            used = spread(source, d1, channel, pos, hears, moved);
        }
        played = false;
        if (key && !pressed) {
            held_[channel][d1] = false;
            const bool any = std::any_of(knobs_.begin(), knobs_.end(), [](const Knob &k) { return k.map.source == Source::Pressure; });
            if ((any || learning) && touch_[channel] && std::none_of(held_[channel], held_[channel] + 128, [](bool h) { return h; })) {
                touch_[channel] = 0;
                spread(Source::Pressure, 0, channel, 0, hears, moved);
            }
        } else if (key && !used && hears) {
            held_[channel][d1] = true;
            played = true;
        }
        return moved;
    }

private:
    struct Knob {
        Map map;
        int amount = 0, channel = -1;
        bool down = false;
    };
    struct Part {
        int channel;
        bool on;
    };
    struct Left {
        Source source;
        int number, channel, value;
    };
    static constexpr int kRest[kAll] = {0, 0, 0, 127, 0, 0};
    static constexpr int kLow[kAll] = {0, -8192, 0, 0, -64, -64};
    static constexpr int kHigh[kAll] = {127, 8191, 127, 127, 63, 63};

    static int index(Target t)
    {
        const int i = static_cast<int>(t) - static_cast<int>(Target::Vibrato);
        return i >= 0 && i < kAll ? i : -1;
    }

    void refresh()
    {
        now_.resize(mapping::kMaxMaps);
        now_.resize(midi::snapshot(now_.data()));
    }

    // Whether a part is on this channel, on or off. One that hears all of them is always there
    bool plays(int channel, bool on = false) const
    {
        return std::any_of(std::begin(part_), std::end(part_), [=](const Part &p) {
            return p.channel == 0 || (p.channel == channel + 1 && (!on || p.on));
        });
    }
    bool heard(int channel) const { return plays(channel, true); }

    // Tied to a channel no part plays on, so it is for all of them
    bool strays(int what, int channel) const
    {
        return !plays(channel) && std::any_of(knobs_.begin(), knobs_.end(), [=](const Knob &k) {
            return index(k.map.target) == what && k.map.channel == channel + 1;
        });
    }

    int value(int what, int channel) const
    {
        int sum = 0;
        for (int c = 0; c < 16; c++) {
            if (c == channel || strays(what, c)) {
                if (base_[what][c] == kUnknown) {
                    return kUnknown;
                }
                sum += base_[what][c] - kRest[what];
            }
        }
        if (what == kVolume) {
            if (held_at_ == kUnknown) {
                return kUnknown;
            }
            sum = std::min(sum, held_at_ - 127);
        }
        for (const Knob &k : knobs_) {
            if (index(k.map.target) == what && k.amount && (k.channel == channel || strays(what, k.channel))) {
                sum += k.amount;
            }
        }
        return std::clamp(kRest[what] + sum, kLow[what], kHigh[what]);
    }

    // In Hold mode on something that is kept, or on the volume
    static bool holds(const Knob &k)
    {
        return k.down && k.map.mode == Mode::Hold && (k.map.target == Target::KeyVolume || mapping::kind(k.map.target) == mapping::Kind::Value);
    }

    // A button on the volume is let go by the player only, unless its keyboard is gone. The others
    // with the keyboard, also for a moment, but not for Stop all sound
    void rest(Held then = Held::Gone)
    {
        for (int what = 0; what < kAll; what++) {
            std::fill_n(base_[what], 16, kRest[what]);
        }
        for (Knob &k : knobs_) {
            k.amount = 0;
            k.down = holds(k) && (!only_ || k.map.channel || k.channel + 1 == only_) &&
                     (then == Held::Stays || (then == Held::Quiet && k.map.target == Target::KeyVolume));
        }
    }

    void normal()
    {
        sure = true;
        slider = -1;
        lowest = held_at_ = 127;
    }

    // Nobody played this, so the volume stays about where it was
    void changed()
    {
        for (int c = 0; c < 16; c++) {
            if (std::none_of(knobs_.begin(), knobs_.end(), [c](const Knob &k) {
                    return k.map.target == Target::KeyVolume && !mapping::adds(k.map) && (!k.map.channel || k.map.channel == c + 1);
                })) {
                base_[kVolume][c] = 127;
            }
        }
        sure = false;
    }

    void emit(int what, int channel)
    {
        const bool all = strays(what, channel);
        for (int c = 0; c < 16; c++) {
            if ((all ? plays(c) : c == channel) && heard(c)) {
                last_[what] = c;
                owed = owed && what != kVolume;
            }
        }
    }

    bool spread(Source source, int number, int channel, int pos, bool hears, bool &moved)
    {
        bool used = false;
        for (Knob &k : knobs_) {
            const bool numbered = source == Source::Key || source == Source::Controller;
            if (k.map.source == source && (!numbered || k.map.number == number) && (k.map.channel ? k.map.channel == channel + 1 : hears)) {
                used = true;
                moved = run(k, channel, pos) || moved;
            }
        }
        return used;
    }

    bool run(Knob &k, int channel, int pos)
    {
        const Map &m = k.map;
        const int what = index(m.target);
        const bool down = pos > mapping::kFull / 2, changed = down != k.down, volume = what == kVolume;
        k.down = down;
        k.channel = mapping::adds(m) ? k.channel : channel;
        if (what < 0) {
            return false;
        }
        if (mapping::adds(m)) {
            k.amount = mapping::amount(m, pos);
            const int before = k.channel;
            k.channel = channel;
            if (before >= 0 && before != channel) {
                emit(what, before);
            }
            emit(what, channel);
            return volume;
        }
        if (m.mode == Mode::Knob || (changed && (down || m.mode == Mode::Hold))) {
            int &base = base_[what][channel];
            const bool unknown = volume && m.mode == Mode::Toggle && (!sure || base == kUnknown || held_at_ == kUnknown);
            const int now = volume ? std::min(base, held_at_) : base;
            base = unknown                  ? kUnknown
                   : m.mode == Mode::Toggle ? (now - m.low > m.high - now ? m.low : m.high)
                                            : mapping::scale(m, m.mode == Mode::Hold && !down ? 0 : m.mode == Mode::Hold ? mapping::kFull : pos);
            if (volume) {
                if (strays(what, channel) ? std::any_of(std::begin(part_), std::end(part_), [](const Part &p) { return p.on; }) : heard(channel)) {
                    sure = true;
                    held_at_ = 127;
                }
                left_.erase(std::remove_if(left_.begin(), left_.end(), [&](const Left &l) {
                    return l.source == m.source && l.number == m.number && l.channel == channel;
                }), left_.end());
                left_.push_back({m.source, m.number, channel, base});
                slider = plays(channel) ? (unknown ? std::max<int>(slider, m.high) : base) : slider;
                lowest = std::min<int>(lowest, unknown ? m.low : base);
            }
            emit(what, channel);
        }
        return volume;
    }

    std::vector<Knob> knobs_;
    std::vector<Map> now_;
    std::vector<Left> left_;  // the newest last
    int base_[kAll][16] = {};
    int last_[kAll] = {};
    int touch_[16] = {};
    bool held_[16][128] = {};
    int only_ = 0;
    int held_at_ = 127;  // by Stop all sound
    Part part_[qsid::kPartCount] = {};  // as the board set them, also while the module starts again
};

struct Chance {
    test::Random random{11};
    Expected expected;
    int device = 0;
    const char *what = "";
    bool moved = false;       // the player has moved the volume
    bool one_change = true;   // so there is one message at most for each controller
    bool may_rise = false;    // back to normal, if nothing rings
    bool restarted = false;

    int below(int n) { return static_cast<int>(random.below(n)); }
    template <typename T, size_t N>
    T one_of(const T (&list)[N]) { return list[random.below(N)]; }
    std::string number(int n) { return std::to_string(below(n)); }

    std::string map()
    {
        static const char *const sources[] = {"controller", "controller", "key", "touch", "bend"};
        static const char *const targets[] = {"keyvolume", "keyvolume", "keyvolume", "sustain", "vibrato", "bend",
                                              "brightness", "resonance", "volume", "field", "part"};
        static const char *const modes[] = {"knob", "knob", "knob", "knob", "knob", "knob", "toggle", "hold"};
        static const int numbers[] = {1, 7, 30, 31, 64, 71, 74};
        static const int channels[] = {0, 0, 1, 2, 10, 10, 11};
        std::string s = std::string("{\"source\":\"") + one_of(sources) + "\",\"target\":\"" + one_of(targets) +
                        "\",\"mode\":\"" + one_of(modes) + "\",\"number\":" + std::to_string(one_of(numbers)) +
                        ",\"channel\":" + std::to_string(one_of(channels)) + ",\"part\":" + number(3) + ",\"name\":\"cutoff\"";
        return s + (below(4) ? "}" : ",\"reversed\":true}");
    }

    std::string maps(int n)
    {
        std::string s = map();
        while (--n > 0) {
            s += "," + map();
        }
        return s;
    }

    int profile(int &count)
    {
        const std::string all = list();
        std::vector<int> ids;
        for (size_t at = all.find("\"profiles\""); (at = all.find("{\"id\":", at)) != std::string::npos; at++) {
            ids.push_back(atoi(all.c_str() + at + 6));
        }
        count = ids.size();
        return ids[below(count)];
    }

    static std::string active()
    {
        const std::string all = list(), before = all.substr(0, all.find("\"active\":true"));
        return before.substr(before.rfind("\"id\":"), 10);
    }

    void change_list()
    {
        mapping::Map now[mapping::kMaxMaps];
        const int n = midi::snapshot(now), i = n ? below(n) : 0;
        const std::string at = "\"index\":" + std::to_string(i) + ",\"serial\":" + std::to_string(midi::serial());
        static const char *const ways[] = {"add", "add", "edit", "remove", "only"};
        what = one_of(ways);
        std::vector<int> gone = {i};
        const bool only = strcmp(what, "only") == 0;
        if (only && n) {
            gone.clear();
            if (expected.find_same_source(i, gone) == 0) {
                gone = {-1};
            }
        }
        if (on_midi(std::string("{\"do\":\"") + what + "\"," + at + ",\"map\":" + map() + "}")) {
            const bool add = strcmp(what, "add") == 0;
            expected.list(add ? midi::snapshot(now) - 1 : strcmp(what, "edit") == 0 ? i : -1, add ? std::vector<int>() : gone);
        }
    }

    void change_profile()
    {
        int count;
        const std::string id = ",\"id\":" + std::to_string(profile(count)) + "}", before = active();
        bool loaded = false;
        switch (below(6)) {
        case 0: what = "reset"; loaded = on_profile("{\"do\":\"reset\"}"); break;
        case 1:
            what = "import";
            if (count < 8) {
                loaded = on_profile("{\"do\":\"import\",\"profile\":{\"type\":\"quantumsid-keyboard\",\"version\":1,\"name\":\"X\","
                                    "\"channel\":" + std::to_string(below(3) * 5) + ",\"maps\":[" + maps(below(8) ? 5 : 60) + "]}}");
            }
            break;
        case 2:
            what = "duplicate";
            if (count < 8) {
                loaded = on_profile("{\"do\":\"duplicate\"" + id);
            }
            break;
        case 3: what = "delete"; on_profile("{\"do\":\"delete\"" + id); break;
        case 4:
            what = "another keyboard";
            device = 1 - device;
            g_usb.state = usb_midi::State::Ready;
            g_usb.vid = 1 + device;
            profiles::tick();
            settle();
            break;
        default: what = "use"; loaded = on_profile("{\"do\":\"use\"" + id); break;
        }
        if (loaded || active() != before) {
            expected.load();
        }
    }

    void change_parts()
    {
        static const char *const modes[] = {"single", "split", "channels", "channels", "channels"};
        static const char *const channels[] = {"1,2,3", "1,2,3", "2,1,10", "1,1,3", "4,5,6"};
        what = "setup";
        CHECK(on_sound(std::string("{\"do\":\"setup\",\"mode\":\"") + one_of(modes) + "\",\"on\":[" + number(2) + "," +
                       number(2) + ",1],\"channels\":[" + one_of(channels) + "]}"));
    }

    // The first one brings the volume back
    void note()
    {
        may_rise = may_rise || expected.owed;
        expected.owed = false;
    }

    void play(bool a_note)
    {
        static const int numbers[] = {1, 7, 7, 30, 31, 64, 71, 74};
        static const int kinds[] = {0xb0, 0xb0, 0xb0, 0x90, 0x80, 0xd0, 0xe0};
        static const int channels[] = {0, 1, 2, 9, 10};
        const int kind = a_note ? 0x90 : one_of(kinds), on = a_note ? 0 : one_of(channels);
        const int d2 = a_note ? 64 : below(4) ? below(128) : 0, d1 = a_note ? 100 : kind == 0xd0 ? d2 : one_of(numbers);
        const uint32_t serial = midi::serial();
        what = a_note ? "a note" : "playing";
        key(kind | on, d1, d2);
        const bool learned = midi::serial() != serial;
        bool played;
        moved = expected.input(kind, on, d1, d2, learned, played) || moved;
        if (learned) {
            what = "learned";
        }
        if (played) {
            note();
        }
        one_change = one_change && (a_note || learned);
    }

    void step()
    {
        switch (below(32)) {
        case 0: case 1: case 2: case 3: change_list(); break;
        case 4: change_profile(); break;
        case 5: change_parts(); break;
        case 6:  // the next message makes the change, and is one of its own
            what = "channel";
            settings::set(Set::MidiChannel, below(3));
            play(false);
            one_change = false;
            break;
        case 7: what = "stall"; midi::stalled(); expected.let_go(); break;
        case 8: case 9: what = "unplugged"; midi::release(midi::kKeyboard); expected.unplugged(); break;
        case 10: what = "panic"; on_midi("{\"do\":\"panic\"}"); expected.silenced(); may_rise = true; break;
        case 11:
            what = "learn";
            expected.learning = on_midi(below(2) ? "{\"do\":\"learn\",\"target\":\"keyvolume\"}" : "{\"do\":\"learn\",\"target\":\"vibrato\"}");
            break;
        case 12:  // the same keys on and on, so this is no new note every time
        case 13: {
            what = "a key on a page";
            const uint8_t m[3] = {static_cast<uint8_t>(0x90 | below(3)), 50, 100};
            midi::input(1 + below(2), m, 3, fake_time);
            note();
            break;
        }
        case 14:
            what = "a module that starts again";
            modlink::panic();
            for (auto &m : g_module) {
                memset(&m.part, 0, sizeof m.part);
            }
            sound::push_all();
            restarted = true;
            break;
        case 15: case 16: play(true); break;
        default: play(false); break;
        }
    }
};

bool any_part_on()
{
    return std::any_of(std::begin(g_module), std::end(g_module), [](const decltype(g_module[0]) &m) { return m.part.enabled; });
}

int parts_on()
{
    int on = 0;
    for (int p = 0; p < qsid::kPartCount; p++) {
        on |= g_module[p].part.enabled ? 1 << p : 0;
    }
    return on;
}

}  // namespace

TEST(a_held_button_ends_with_its_keyboard)
{
    static const char *const ends[] = {"unplugged", "stall", "remove", "reset"};
    for (const char *end : ends) {
        fresh();
        CHECK(on_profile("{\"do\":\"reset\"}"));
        CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"split\",\"on\":[1,0,0]}"));
        CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":40,\"target\":\"part\",\"part\":1,\"mode\":\"hold\"}}"));
        CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":40,\"target\":\"volume\",\"mode\":\"hold\",\"low\":100,\"high\":200}}"));
        CHECK_EQ(parts_on(), 1);
        key(0x90, 40, 100);
        CHECK_EQ(parts_on(), 3);
        CHECK_EQ(settings::get(Set::Volume), 200);
        if (!strcmp(end, "unplugged")) {
            midi::release(midi::kKeyboard);
        } else if (!strcmp(end, "stall")) {
            midi::stalled();
        } else if (!strcmp(end, "remove")) {
            for (int i = 0; i < 2; i++) {
                CHECK(on_midi("{\"do\":\"remove\",\"index\":7,\"serial\":" + std::to_string(midi::serial()) + "}"));
            }
        } else {
            CHECK(on_profile("{\"do\":\"reset\"}"));
        }
        settle();
        CHECK_EQ(parts_on(), 1);
        CHECK_EQ(settings::get(Set::Volume), 100);
        key(0x80, 40, 0);
    }
    fresh();
}

TEST(a_held_button_that_is_no_longer_heard_is_a_new_press_later)
{
    for (const char *target : {"volume", "keyvolume", "volume of one of two"}) {
        const bool output = strcmp(target, "keyvolume") != 0;
        midi::shared(strlen(target) > 9);
        target = output ? "volume" : target;
        const auto now = [&] { return output ? settings::get(Set::Volume) : g_volume; };
        for (const bool own : {false, true}) {  // a map for one channel is heard whatever the player listens to
            fresh();
            settings::set(Set::MidiChannel, 1);
            CHECK(on_midi(std::string("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":21,\"target\":\"") + target +
                          "\",\"mode\":\"hold\",\"low\":40,\"high\":120,\"reversed\":true,\"channel\":" + (own ? "1" : "0") + "}}"));
            key(0xb0, 21, 127);
            CHECK_EQ(now(), 40);
            settings::set(Set::MidiChannel, 2);
            key(0xb1, 100, 0);  // the next message makes the change
            CHECK_EQ(now(), 40);
            if (own) {
                key(0xb0, 21, 0);
                CHECK_EQ(now(), 120);
                continue;
            }
            if (output) {
                settings::set(Set::Volume, 200);  // on the page
            } else {
                midi::panic();
                settle();
            }
            key(0xb1, 21, 127);
            CHECK_EQ(now(), 40);
            key(0xb1, 21, 0);
            CHECK_EQ(now(), 120);
        }
        settings::set(Set::MidiChannel, 0);
        midi::release(midi::kKeyboard);
        midi::shared(false);
        midi::panic();
    }
    // One that is still heard is let go as ever
    fresh();
    CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":21,\"target\":\"volume\",\"mode\":\"hold\",\"low\":40,\"high\":120,\"reversed\":true}}"));
    key(0xb1, 21, 127);
    settings::set(Set::MidiChannel, 2);
    key(0xb1, 100, 0);
    CHECK_EQ(settings::get(Set::Volume), 40);
    key(0xb1, 21, 0);
    CHECK_EQ(settings::get(Set::Volume), 120);
    settings::set(Set::MidiChannel, 0);
    midi::release(midi::kKeyboard);
    midi::panic();
}

TEST(only_the_player_makes_it_louder)
{
    fresh();
    midi::release(midi::kKeyboard);  // whatever the tests before have left
    midi::panic();
    g_lift = 0;
    Chance chance;
    Expected &expected = chance.expected;
    expected.unplugged();
    expected.silenced();
    expected.parts();
    int silences = 0, sure = 0;
    for (int i = 0; i < 300000; i++) {
        const int before = g_volume, lift = g_lift, quietest = expected.quietest(before), slider = expected.slider;
        const bool heard = any_part_on();
        for (auto &m : g_module) {
            memset(m.told, 0, sizeof m.told);
        }
        g_loudest = g_raised = 0;
        chance.moved = chance.may_rise = chance.restarted = false;
        chance.one_change = true;
        // Now and then a lot happens before the sound task gets to run
        const int steps = chance.below(8) ? 1 : 2 + chance.below(4);
        g_busy = steps > 1;
        const bool owed = expected.owed;
        const int output = settings::get(Set::Volume), on = parts_on();
        const int held_parts = expected.held_parts();
        for (int k = 0; k < steps; k++) {
            chance.step();
        }
        g_busy = false;
        settle();
        expected.parts();
        const char *wrong = nullptr;
        // Only a control or the page does that
        const bool by_itself = steps == 1 && strcmp(chance.what, "playing") != 0 && strcmp(chance.what, "channel") != 0;
        if (by_itself && settings::get(Set::Volume) > output) {
            wrong = "the output louder";
        }
        const bool leaves = !strcmp(chance.what, "stall") || !strcmp(chance.what, "unplugged") || !strcmp(chance.what, "panic");
        if (by_itself && leaves && parts_on() & ~on) {
            wrong = "a part on";
        }
        const int after = g_volume;
        const bool one = steps == 1 && heard && any_part_on();
        if (one && !chance.moved) {
            const int most = std::max({before, slider, expected.slider});
            if (g_raised > most || (std::max(g_loudest, after) > most && !chance.may_rise && !owed)) {
                wrong = "louder";
            }
            if (after < std::min(quietest, expected.quietest(before))) {
                wrong = "quieter";
            }
            if (chance.restarted && after != (owed ? 127 : before)) {
                wrong = "another volume after a restart";
            }
        }
        if (steps == 1 && chance.one_change && g_lift > std::max(lift, 0)) {
            wrong = "more added to the output volume";
        }
        // A part that goes off with the keyboard or the list is a change of its own
        const int most_told = expected.held_parts() < held_parts ? 2 : 1;
        for (const auto &m : g_module) {
            if (steps == 1 && chance.one_change && !chance.restarted && m.part.enabled && *std::max_element(m.told, m.told + 6) > most_told) {
                wrong = "told too often";
            }
        }
        // Something else may have brought it the right volume
        expected.owed = expected.owed && !g_volume_told;
        int volume = Expected::kUnknown;
        for (int p = 0; p < qsid::kPartCount; p++) {
            const auto &m = g_module[p];
            if (!m.part.enabled) {
                continue;
            }
            volume = expected.sure && !expected.owed ? expected.has(p, Expected::kVolume) : Expected::kUnknown;
            if (m.vibrato != expected.has(p, 0) || m.bend != expected.has(p, 1) || m.pedal != expected.has(p, 2) ||
                m.brightness != expected.has(p, 4) + 64 || m.resonance != expected.has(p, 5) + 64) {
                wrong = "not what it should have";
            }
        }
        if (volume != Expected::kUnknown) {
            sure++;
            silences += volume == 0;
            if (after != volume) {
                wrong = after < volume ? "too quiet" : "too loud";
            }
        }
        if (chance.moved || steps > 1 || !heard) {
            expected.lowest = std::min(expected.lowest, after);
        }
        if (wrong) {
            printf("    step %d (%d), %s: %s. Volume %d, then %d, should be %d, slider %d, lowest %d\n", i, steps, chance.what, wrong,
                   before, after, volume, expected.slider, expected.lowest);
            CHECK(false);
            return;
        }
    }
    // It did look at something
    CHECK(sure > 50000 && silences > 1000);
}

// How long the tunes are --------------------------------------------------------------

namespace {

using test::TuneFile;
constexpr double kFrameMs = 63 * 312 / 985.248;

// One voice that plays `steps` notes of 8 frames each, over and over
TuneFile looping(int steps, int songs = 1, int first = 1)
{
    TuneFile f;
    f.at(0x1000, {0xA9, 0x0F, 0x8D, 0x18, 0xD4, 0xA9, 0xF0, 0x8D, 0x06, 0xD4, 0xA9, 0x11, 0x8D, 0x04, 0xD4,
                  0xA9, 0x08, 0x85, 0x03, 0xA9, 0x10, 0x8D, 0x01, 0xD4, 0x60});
    f.at(0x1040, {0xC6, 0x03, 0xD0, 0x17, 0xA9, 0x08, 0x85, 0x03, 0xE6, 0x02, 0xA5, 0x02, 0xC9, steps, 0xD0, 0x04,
                  0xA9, 0x00, 0x85, 0x02, 0x0A, 0x18, 0x69, 0x10, 0x8D, 0x01, 0xD4, 0x60, 0x60});
    f.set16(14, songs);
    f.set16(16, first);
    return f;
}

// Counts up in 16 bits and plays that as the pitch, which takes 22 minutes to come again
TuneFile endless(int songs = 1)
{
    TuneFile f = looping(10, songs);
    f.at(0x1040, {0xE6, 0x10, 0xD0, 0x02, 0xE6, 0x11, 0xA5, 0x10, 0x8D, 0x00, 0xD4, 0xA5, 0x11, 0x8D, 0x01, 0xD4, 0x60});
    return f;
}

uint32_t upload(const TuneFile &f, const char *name = "Tune")
{
    uint32_t id = 0;
    CHECK(library::add(name, f.bytes, f.size, &id) == nullptr);
    return id;
}

std::string beside(uint32_t id, char kind)
{
    char path[32];
    snprintf(path, sizeof path, "/fs/l/%x/%08x-%c", unsigned(id & 15), unsigned(id), kind);
    return path;
}

std::string scan_stats()
{
    Json j;
    j.obj();
    lengths::stats_json(j, "x");
    j.end_obj();
    return j.take();
}

int stat_of(const std::string &key)
{
    const std::string s = scan_stats();
    const size_t at = s.find("\"" + key + "\":");
    return at == std::string::npos ? -1 : atoi(s.c_str() + at + key.size() + 3);
}

// Whether these were the last ones, as "tune/song ", the oldest first. Tunes count from `base`
bool finishes(const std::string &expected, int base)
{
    const std::string s = scan_stats();
    std::string all;
    for (size_t at = s.find("\"last\":"); all.size() < expected.size() && (at = s.find("{\"id\":", at)) != std::string::npos;) {
        at += 6;
        all = std::to_string(atoi(s.c_str() + at) - base) + "/" + std::to_string(atoi(s.c_str() + s.find("\"song\":", at) + 7)) + " " + all;
    }
    if (all != expected) {
        printf("    finished %s\n", all.c_str());
    }
    return all == expected;
}

// The scan has the board for itself until it has nothing left to do, or this many turns. A scan
// that waits for 10 s in a row, for a key that a bug left held, fails instead of hanging.
bool work(int turns = 2000000)
{
    fake_tick = 100;
    int idle = 0, paused = 0;
    for (int i = 0; i < turns && idle < 3 && paused < 500; i++) {
        const int ms = lengths::turn();
        fake_time += ms * 1000LL;
        idle = ms == 250 ? idle + 1 : 0;
        paused = ms == 20 ? paused + 1 : 0;
    }
    fake_tick = 0;
    if (paused >= 500) {
        printf("    the scan waited for 10 s: %s\n", scan_stats().c_str());
    }
    return idle == 3;
}

void no_tunes()
{
    fresh();
    static bool started = false;
    if (!started) {
        lengths::start();
        started = true;
    }
    g_chosen = g_chosen_song = 0;
    g_disk_full = fake_no_memory = false;
    fake_used = 0;
    if (fake_reset != ESP_RST_POWERON) {
        fake_reset = ESP_RST_POWERON;
        lengths::start();
    }
    const lengths::Hold hold;
    library::stop();
    CHECK(storage::erase());
    library::start();
    fake_time += 5000000;  // no key has been touched for a while
}

// The board starts again with the same files. The erase that no_tunes() does is left out.
void start_again()
{
    const lengths::Hold hold;
    library::stop();
    library::start();
}

// The same after a crash, or whatever else it was. What was in work has left its mark, but is
// gone from memory, and so is what was worked out and not stored.
void crash(esp_reset_reason_t why = ESP_RST_PANIC)
{
    const auto access = std::move(fake_access);
    fake_access = nullptr;
    fake_reset = why;
    lengths::start();
    {
        const auto files = fake_files;
        const lengths::Hold hold;  // this is what empties the memory here. It also stores something
        fake_files = files;
        library::stop();
        library::start();
    }
    fake_access = access;
}

// A board that crashes whenever it does this with a file, until it comes to rest. Returns how
// often it had to start again.
struct Crash {};
int crashes_at(std::function<bool(const std::string &, char)> bad)
{
    fake_access = [bad](const std::string &path, char how) {
        if (bad(path, how)) {
            throw Crash();
        }
    };
    int crashes = 0;
    int tries = 0;  // a scan that waits for ever fails instead of hanging
    for (bool rests = false; !rests && crashes < 10 && ++tries <= 20;) {
        try {
            rests = work();
        } catch (const Crash &) {
            crashes++;
            crash();
        }
    }
    fake_access = nullptr;
    fake_tick = 0;
    return crashes;
}

bool off() { return scan_stats().find("\"off\":true") != std::string::npos; }

// A slow board, so that the time for a song is up before the tune is
void work_slowly(int until_done)
{
    for (int turns = 0; stat_of("done") < until_done && turns < 2000000; turns++) {
        fake_tick = 20000;
        fake_time += lengths::turn() * 1000;
    }
    fake_tick = 0;
}

std::string songs_of(uint32_t id)
{
    Json j;
    CHECK(lengths::songs_json(j, id));
    return j.take();
}

bool near(const Length &l, int steps, Length::How how = Length::How::Known)
{
    return l.how == how && std::abs(l.ms - steps * 8 * kFrameMs) < 200;
}

}  // namespace

TEST(lengths_of_all_songs_with_few_writes)
{
    no_tunes();
    const uint32_t id = upload(looping(12, 63, 5));
    CHECK(lengths::of(id, 5).how == Length::How::Wait);
    g_file_changes = 0;
    CHECK(work());
    library::Tune t;
    CHECK(library::get(id, t));
    CHECK(near(t.length, 12));
    CHECK_EQ(t.todo, 0);
    for (int song = 1; song <= 63; song++) {
        if (!CHECK(near(lengths::of(id, song), 12))) return;
    }
    CHECK(lengths::of(id, 64).how == Length::How::None);
    CHECK(g_file_changes >= 1 && g_file_changes <= 2);
    CHECK_EQ(fake_blocks, 0);  // the memory is free again
    // After a restart nothing is worked out again, and nothing written
    const int done = stat_of("done");
    g_file_changes = 0;
    start_again();
    CHECK(near(lengths::of(id, 63), 12));
    CHECK(work());
    CHECK(library::get(id, t));
    CHECK(near(t.length, 12));
    CHECK_EQ(stat_of("done"), done);
    CHECK_EQ(g_file_changes, 0);
}

TEST(a_new_tune_goes_first_then_the_one_that_is_chosen)
{
    no_tunes();
    const int a = upload(looping(11, 3));
    upload(looping(12, 3, 2));
    upload(looping(13, 2));
    start_again();  // so that none of them is new
    CHECK(work());
    CHECK(finishes("1/1 2/2 3/1 1/2 1/3 2/1 2/3 3/2 ", a - 1));
    no_tunes();
    const uint32_t second = upload(looping(11, 3)) + 1;
    upload(looping(12, 3, 2));
    upload(looping(13, 2));
    start_again();
    g_chosen = second;
    g_chosen_song = 3;
    work(4);
    CHECK_EQ(stat_of("id"), second);
    CHECK_EQ(stat_of("song"), 3);
    upload(looping(14, 2));  // meanwhile
    CHECK(work());
    CHECK(finishes("4/1 2/3 1/1 2/2 3/1 1/2 1/3 2/1 3/2 4/2 ", second - 2));
}

TEST(the_scan_waits_for_keys_and_demos)
{
    no_tunes();
    const uint32_t id = upload(endless());
    work(50);
    CHECK_EQ(stat_of("id"), id);
    const auto waits = [](const char *why) {
        const int before = stat_of("workMs");
        for (int i = 0; i < 20; i++) {
            fake_tick = 100;
            const int ms = lengths::turn();
            fake_tick = 0;
            if (!CHECK(ms == 20 && stat_of("workMs") == before)) {
                printf("    while %s\n", why);
                return;
            }
        }
        CHECK(scan_stats().find("\"paused\":true") != std::string::npos);
    };
    const auto goes_on = [] {
        fake_time += 2000000;
        const int before = stat_of("workMs");
        work(5);
        CHECK(stat_of("workMs") > before);
    };
    key(0x90, 60, 100);
    fake_time += 5000000;
    waits("a key is held");
    key(0x80, 60, 0);
    waits("the key was just let go");
    goes_on();
    const uint8_t down[3] = {0x90, 60, 100}, up[3] = {0x80, 60, 0};
    midi::input(1, down, 3, fake_time);
    fake_time += 5000000;
    waits("a page holds a key");
    midi::input(1, up, 3, fake_time);
    goes_on();
    CHECK(on_sound(demo_of(0)));
    fake_time += 2000000;
    waits("a demo plays");
    sound::stop_demo();
    pass(1000);
    goes_on();
    // The same for who plays from the main board of a band
    midi::shared(true);
    fake_time += 5000000;
    midi::input(midi::kBand, down, 3, fake_time);
    fake_time += 5000000;
    waits("a key that came by radio is held");
    const uint8_t pedal[3] = {0xb0, 64, 127};
    midi::input(midi::kBand, pedal, 3, fake_time);
    midi::input(midi::kBand, up, 3, fake_time);
    fake_time += 5000000;
    waits("only the pedal of that keyboard holds the note");
    midi::band_quiet();
    goes_on();
    midi::shared(false);
    fake_time += 2000000;
    lengths::stand_back();
    waits("a tune waits for its time, or starts");
    goes_on();
}

TEST(the_scan_holds_no_lock_while_it_rests)
{
    no_tunes();
    upload(endless());
    for (int i = 0; i < 40; i++) {
        work(1);
        if (!CHECK_EQ(fake_held, 0)) return;
    }
}

TEST(an_update_stops_the_scan_and_frees_its_memory)
{
    no_tunes();
    const uint32_t a = upload(looping(12, 40));
    upload(endless());
    // Bounded, so that a key left held by a bug fails the test instead of pausing the scan for ever
    int rounds = 0;
    while (stat_of("firstSongs") > 1 && work(20) == false && ++rounds < 5000) {
    }
    CHECK(rounds < 5000);
    work(200);  // into the other one
    CHECK(fake_blocks > 0);
    {
        const lengths::Hold hold;
        CHECK_EQ(fake_blocks, 0);
        CHECK_EQ(fake_files.count(beside(a, 'f')), 1);  // saved before
        const int changes = g_file_changes;
        for (int i = 0; i < 10; i++) {
            CHECK_EQ(lengths::turn(), 250);
        }
        CHECK_EQ(fake_blocks, 0);
        CHECK_EQ(g_file_changes, changes);
    }
    work(20);
    CHECK(fake_blocks > 0);
    CHECK(stat_of("id") > 0);
}

TEST(lengths_belong_to_what_is_in_the_file)
{
    no_tunes();
    const uint32_t id = upload(looping(12)), other = upload(looping(20));
    CHECK(lengths::type(other, 1, 99) == nullptr);
    CHECK(work());
    const int done = stat_of("done");
    CHECK(library::rename(id, "Another name"));
    CHECK(library::reorder({other, id}));
    start_again();
    CHECK(work());
    CHECK_EQ(stat_of("done"), done);
    CHECK(near(lengths::of(id, 1), 12));
    // Another tune is there under the same number, and one file is damaged
    const TuneFile f = looping(25);
    for (auto &file : fake_files) {
        if (file.first.find("Another name") != std::string::npos) {
            file.second.assign(reinterpret_cast<const char *>(f.bytes), f.size);
        }
    }
    fake_files[beside(other, 'f')][20] ^= 1;
    start_again();
    CHECK(lengths::of(id, 1).how == Length::How::Wait);
    CHECK(work());
    CHECK_EQ(stat_of("done"), done + 2);
    CHECK(near(lengths::of(id, 1), 25));
    CHECK_EQ(lengths::of(other, 1).ms, 99000);
}

TEST(a_typed_length_wins_until_it_is_cleared)
{
    no_tunes();
    const uint32_t id = upload(looping(12, 2));
    CHECK(lengths::type(id, 1, 75) == nullptr);  // before anything was worked out
    CHECK(work());
    library::Tune t;
    CHECK(library::get(id, t));
    CHECK(t.length.how == Length::How::Typed);
    CHECK_EQ(t.length.ms, 75000);
    CHECK(near(lengths::of(id, 2), 12));
    start_again();
    CHECK(work());
    CHECK_EQ(lengths::of(id, 1).ms, 75000);
    g_disk_full = true;
    CHECK(lengths::type(id, 1, 76) != nullptr);
    CHECK_EQ(lengths::of(id, 1).ms, 75000);
    g_disk_full = false;
    const uint32_t serial = library::length_serial();
    CHECK(lengths::type(id, 1, 0) == nullptr);
    CHECK(near(lengths::of(id, 1), 12));
    CHECK(library::length_serial() > serial);  // so the page asks for it
    CHECK_EQ(fake_files.count(beside(id, 't')), 0);
    for (const int bad : {-1, 3601}) {
        CHECK(lengths::type(id, 1, bad) != nullptr);
    }
    CHECK(lengths::type(id, 0, 5) != nullptr);
    CHECK(lengths::type(id, 3, 5) != nullptr);
    CHECK(lengths::type(99, 1, 5) != nullptr);
    Json j;
    CHECK(lengths::type(id, 2, 3600) == nullptr);
    CHECK(lengths::songs_json(j, id));
    CHECK(j.text().find("[\"typed\",3600000,\"known\",") != std::string::npos);
    CHECK(!lengths::songs_json(j, 99));
}

TEST(the_lengths_go_with_the_tune)
{
    no_tunes();
    const uint32_t id = upload(looping(12));
    CHECK(work());
    CHECK(lengths::type(id, 1, 75) == nullptr);
    CHECK_EQ(fake_files.count(beside(id, 'f')) + fake_files.count(beside(id, 't')), 2);
    CHECK(library::remove(id));
    CHECK_EQ(fake_files.count(beside(id, 'f')) + fake_files.count(beside(id, 't')), 0);
    CHECK(lengths::of(id, 1).how == Length::How::None);
    CHECK(work());
    CHECK_EQ(fake_files.count(beside(id, 'f')), 0);
}

TEST(a_tune_deleted_in_the_middle_is_left)
{
    no_tunes();
    const uint32_t id = upload(endless());
    work(50);
    CHECK_EQ(stat_of("id"), id);
    CHECK(library::remove(id));
    work(1);
    CHECK_EQ(stat_of("id"), 0);
    const uint32_t next = upload(looping(12));
    CHECK(work());
    CHECK(near(lengths::of(next, 1), 12));
    CHECK_EQ(fake_files.count(beside(id, 'f')), 0);
}

TEST(one_song_and_one_file_have_their_limits)
{
    no_tunes();
    const uint32_t id = upload(endless(40));
    const int before = stat_of("done");
    const int64_t from = fake_time;
    int turns = 0;
    for (; stat_of("done") == before && turns < 100000; turns++) {
        fake_tick = 20000;  // a slow board, so that the time is up before the tune is
        fake_time += lengths::turn() * 1000;
    }
    CHECK(scan_stats().find("\"end\":\"out of time\"") != std::string::npos);
    CHECK_NEAR((fake_time - from) / 1e6, 60, 10);
    CHECK(lengths::of(id, 1).how == Length::How::None);
    CHECK(lengths::of(id, 40).how == Length::How::Wait);
    for (; turns < 2000000 && (stat_of("firstSongs") || stat_of("otherSongs")); turns++) {
        fake_tick = 20000;
        fake_time += lengths::turn() * 1000;
    }
    fake_tick = 0;
    CHECK_NEAR(stat_of("done") - before, 15, 1);
    CHECK(lengths::of(id, 40).how == Length::How::None);
    const int done = stat_of("done");
    CHECK(work());
    start_again();
    CHECK(work());
    CHECK_EQ(stat_of("done"), done);  // and it is not tried again
    CHECK(lengths::of(id, 40).how == Length::How::None);
}

TEST(no_memory_and_no_room)
{
    no_tunes();
    const uint32_t id = upload(looping(12));
    fake_no_memory = true;
    CHECK(work());
    CHECK(lengths::of(id, 1).how == Length::How::Wait);
    fake_no_memory = false;
    CHECK(work());
    CHECK(lengths::of(id, 1).how == Length::How::Wait);
    fake_time += 61000000;
    g_disk_full = true;
    CHECK(work());
    library::Tune t;
    CHECK(library::get(id, t));
    CHECK(near(t.length, 12));  // known until the board restarts
    CHECK(near(lengths::of(id, 1), 12));
    const int done = stat_of("done");
    CHECK(work());
    CHECK_EQ(stat_of("done"), done);  // not over and over
    g_disk_full = false;
    const uint32_t other = upload(looping(20));
    CHECK(library::remove(other));  // now there may be room
    CHECK(work());
    CHECK_EQ(fake_files.count(beside(id, 'f')), 1);
}

TEST(a_file_that_cannot_be_read_does_not_stop_the_others)
{
    no_tunes();
    const uint32_t id = upload(looping(12), "Broken"), other = upload(looping(20));
    for (auto &file : fake_files) {
        if (file.first.find("Broken") != std::string::npos) {
            file.second.resize(200);
        }
    }
    start_again();
    CHECK(work());
    CHECK(near(lengths::of(other, 1), 20));
    CHECK(lengths::of(id, 1).how != Length::How::Wait);
    // Shorter than it was when the board started
    no_tunes();
    const uint32_t shrunk = upload(looping(12), "Broken"), next = upload(looping(20));
    start_again();
    for (auto &file : fake_files) {
        if (file.first.find("Broken") != std::string::npos) {
            file.second.resize(200);
        }
    }
    CHECK(work());
    CHECK(near(lengths::of(next, 1), 20));
    CHECK(lengths::of(shrunk, 1).how != Length::How::Wait);
}

TEST(a_song_that_crashes_the_board_is_left_out)
{
    for (const auto why : {ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_CPU_LOCKUP}) {
        no_tunes();
        const uint32_t id = upload(looping(12, 3)), other = upload(looping(20));
        work(3);
        CHECK_EQ(stat_of("id"), id);
        const int song = stat_of("song");
        CHECK_EQ(song, 1);
        crash(why);
        CHECK_EQ(stat_of("crashedId"), id);
        CHECK_EQ(stat_of("crashedSong"), 1);
        CHECK_EQ(stat_of("crashes"), 1);
        CHECK(work());
        CHECK(lengths::of(id, 1).how == Length::How::None);
        CHECK(near(lengths::of(id, 2), 12) && near(lengths::of(id, 3), 12));
        CHECK(near(lengths::of(other, 1), 20));
        // Also after the next start, and without another try
        const int done = stat_of("done");
        crash(ESP_RST_SW);
        CHECK_EQ(stat_of("crashes"), 0);
        CHECK(work());
        CHECK(lengths::of(id, 1).how == Length::How::None);
        CHECK_EQ(stat_of("done"), done);
    }
}

// The files of a tune are read and written for its length. Whatever of that crashes the board, it
// does so once, and the other tunes get their turn.
TEST(a_crash_at_the_files_of_a_tune_does_not_repeat_itself)
{
    for (int i = 0; i < 4; i++) {
        no_tunes();
        const uint32_t id = upload(looping(12, 3), "Bad"), other = upload(looping(20));
        start_again();
        const std::string path = i == 0 ? "-Bad" : beside(id, i == 3 ? 't' : 'f');
        const int crashes = crashes_at([&](const std::string &p, char how) {
            return p.find(path) != std::string::npos && how == (i == 2 ? 'w' : 'r');
        });
        if (!CHECK_EQ(crashes, 1)) {
            printf("    file %d\n", i);
        }
        CHECK_EQ(stat_of("crashedId"), id);
        CHECK_EQ(stat_of("crashedSong"), 0);
        CHECK(!off());
        CHECK(lengths::of(id, 1).how == Length::How::None);
        CHECK(near(lengths::of(other, 1), 20));
        // It was the board and not the tune, so a normal start gives it another chance
        crash(ESP_RST_SW);
        CHECK(work());
        CHECK(near(lengths::of(id, 3), 12));
    }
    // All of them crash it. Two are enough, then it touches none
    for (const char how : {'r', 'w'}) {
        no_tunes();
        for (int i = 0; i < 4; i++) {
            upload(looping(12 + i));
        }
        CHECK_EQ(crashes_at([&](const std::string &, char h) { return h == how; }), 2);
        CHECK(off());
    }
    // So are two songs, and then only the files of the second one, to note that in them
    no_tunes();
    for (int i = 0; i < 4; i++) {
        upload(looping(12 + i));
    }
    for (int i = 0; i < 2; i++) {
        work(6);
        crash();
    }
    CHECK(off());
    CHECK_EQ(crashes_at([](const std::string &, char) { return true; }), 1);
    CHECK(off());
}

TEST(a_result_is_marked_until_it_is_stored)
{
    no_tunes();
    const uint32_t id = upload(looping(12));
    for (int done = stat_of("done"), turns = 0; stat_of("done") == done && CHECK(++turns < 100000);) {
        work(1);
    }
    CHECK_EQ(fake_files.count(beside(id, 'f')), 0);
    crash();
    CHECK_EQ(stat_of("crashes"), 1);
    CHECK_EQ(stat_of("crashedId"), id);
    // Once it is stored a crash is none of its business
    crash(ESP_RST_SW);
    CHECK(work());
    CHECK_EQ(fake_files.count(beside(id, 'f')), 1);
    crash();
    CHECK_EQ(stat_of("crashes"), 0);
    CHECK(near(lengths::of(id, 1), 12));
}

TEST(a_crash_while_a_key_is_held_is_not_the_songs_fault)
{
    no_tunes();
    const uint32_t id = upload(looping(12));
    const uint8_t down[3] = {0x90, 60, 100}, up[3] = {0x80, 60, 0};
    work(3);
    midi::input(1, down, 3, fake_time);
    work(100);
    CHECK(scan_stats().find("\"paused\":true") != std::string::npos);
    midi::input(1, up, 3, fake_time);
    crash();
    CHECK_EQ(stat_of("crashes"), 0);
    for (int by_radio = 0; by_radio < 2; by_radio++) {  // a key from there, and a tune it starts
        fake_time += 5000000;
        work(3);
        CHECK_EQ(stat_of("id"), id);
        if (by_radio) {
            lengths::stand_back();
        } else {
            midi::input(midi::kBand, down, 3, fake_time);
        }
        work(40);  // 0.8 s
        crash();
        midi::input(midi::kBand, up, 3, fake_time);
        CHECK_EQ(stat_of("crashes"), 0);
    }
    fake_time += 5000000;
    work(3);
    CHECK_EQ(stat_of("id"), id);
    midi::input(1, down, 3, fake_time);
    work(100);
    midi::input(1, up, 3, fake_time);
    fake_time += 5000000;
    work(1);  // it goes on, so now it is the song again
    crash();
    CHECK_EQ(stat_of("crashes"), 1);
    CHECK_EQ(stat_of("crashedSong"), 1);
    CHECK(work());
    CHECK(lengths::of(id, 1).how == Length::How::None);
}

TEST(another_try_for_a_song_that_crashed_the_board)
{
    no_tunes();
    const uint32_t id = upload(looping(12, 3));
    work(3);
    crash();
    CHECK(work());
    CHECK(songs_of(id).find("[[\"none\",0,\"crash\",0],[\"known\"") != std::string::npos);
    CHECK(lengths::type(id, 1, 60) == nullptr);
    CHECK(lengths::type(id, 1, 0) == nullptr);
    CHECK(lengths::of(id, 1).how == Length::How::Wait);
    work(3);
    crash();  // the same again, and it is left out again
    CHECK(off());
    work();
    crash(ESP_RST_SW);
    CHECK(work());
    CHECK(songs_of(id).find("[[\"none\",0,\"crash\",0],[\"known\"") != std::string::npos);
    CHECK(lengths::type(id, 1, 0) == nullptr);
    CHECK(work());
    CHECK(near(lengths::of(id, 1), 12));
}

TEST(a_normal_start_leaves_nothing_out)
{
    for (const auto why : {ESP_RST_POWERON, ESP_RST_SW, ESP_RST_BROWNOUT}) {
        no_tunes();
        const uint32_t id = upload(looping(12));
        work(3);
        CHECK_EQ(stat_of("id"), id);
        crash(why);
        CHECK_EQ(stat_of("crashedId"), 0);
        CHECK(work());
        CHECK(near(lengths::of(id, 1), 12));
    }
    // Nor does a crash while nothing was in work
    const uint32_t id = upload(looping(12));
    CHECK(work());
    crash();
    crash();
    CHECK_EQ(stat_of("crashes"), 0);
    CHECK(near(lengths::of(id, 1), 12));
    upload(looping(13));
    work(3);
    { const lengths::Hold hold; }  // put away
    crash();
    CHECK_EQ(stat_of("crashes"), 0);
}

TEST(two_crashes_stop_it_until_a_normal_start)
{
    no_tunes();
    const uint32_t known = upload(looping(12, 2));
    CHECK(work());
    const uint32_t half = upload(looping(12, 3));
    for (int from = stat_of("done"), turns = 0; stat_of("done") < from + 2 && CHECK(++turns < 100000);) {
        work(1);
    }
    const uint32_t a = upload(looping(13)), b = upload(looping(14)), c = upload(looping(15));
    CHECK(lengths::type(known, 2, 99) == nullptr);
    work(3);
    crash();
    work(6);
    CHECK_EQ(stat_of("id"), b);
    crash();
    CHECK(off());
    CHECK(lengths::of(c, 1).how == Length::How::None);  // asked for before the scan has had a turn
    const int done = stat_of("done");
    CHECK(work());
    CHECK_EQ(stat_of("done"), done);
    CHECK_EQ(stat_of("waiting"), 0);
    CHECK_EQ(fake_blocks, 0);
    for (const uint32_t id : {a, b, c, upload(looping(16))}) {
        work();
        CHECK(lengths::of(id, 1).how == Length::How::None);  // and not "working out the length"
        CHECK(songs_of(id).find("wait") == std::string::npos);
        library::Tune t;
        CHECK(library::get(id, t) && t.length.how == Length::How::None);
    }
    CHECK(near(lengths::of(known, 1), 12));  // what is known stays
    CHECK(near(lengths::of(half, 2), 12));
    CHECK(lengths::of(half, 3).how == Length::How::None);
    CHECK(lengths::of(known, 2).how == Length::How::Typed);
    CHECK(lengths::type(c, 1, 50) == nullptr);
    CHECK(lengths::of(c, 1).how == Length::How::Typed);
    CHECK(lengths::type(c, 1, 0) == nullptr);
    CHECK(lengths::of(c, 1).how == Length::How::None);
    crash();  // of something else. It does not start again because of that
    CHECK(work());
    CHECK_EQ(stat_of("done"), done);
    crash(ESP_RST_SW);
    CHECK(work());
    CHECK(near(lengths::of(c, 1), 15));
    CHECK(lengths::of(a, 1).how == Length::How::None);
    CHECK(lengths::of(b, 1).how == Length::How::None);
}

TEST(a_typed_length_counts_for_a_tune_that_is_given_up)
{
    no_tunes();
    const uint32_t id = upload(looping(12, 2));
    CHECK(lengths::type(id, 2, 30) == nullptr);
    g_disk_full = true;  // so what is worked out can not be kept
    CHECK(work());
    library::Tune t;
    CHECK(library::get(id, t) && (t.todo & library::kGivenUp));
    const Length l = lengths::of(id, 2);  // the player asks for the song that plays
    CHECK(l.how == Length::How::Typed);
    CHECK_EQ(l.ms, 30000);
    CHECK(near(lengths::of(id, 1), 12));  // and this one is known until the board restarts
    CHECK(library::get(id, t) && near(t.length, 12));
    CHECK(lengths::type(id, 2, 40) != nullptr);  // refused, the storage is still full
    CHECK(library::get(id, t) && near(t.length, 12));
    CHECK(lengths::type(id, 1, 40) != nullptr);
    CHECK(library::get(id, t) && near(t.length, 12));
    g_disk_full = false;
    CHECK(lengths::type(id, 2, 50) == nullptr);
    CHECK(library::get(id, t) && near(t.length, 12));
    CHECK_EQ(lengths::of(id, 2).ms, 50000);
    CHECK(lengths::type(id, 1, 40) == nullptr);
    CHECK(library::get(id, t) && t.length.how == Length::How::Typed);
}

TEST(a_new_tune_gets_no_number_that_is_in_the_stored_order)
{
    // The tune with the highest number was deleted, and the board started again. The stored order
    // still has it, so a new tune with its number would jump to its place at the next start.
    no_tunes();
    const uint32_t first = upload(looping(12), "First"), second = upload(looping(12), "Second");
    const uint32_t order[] = {second + 40, second, first};
    fake_files["/fs/order"] = std::string(reinterpret_cast<const char *>(order), sizeof order);
    start_again();
    const uint32_t added = upload(looping(13), "New");
    CHECK(added > second + 40);
    CHECK_EQ(library::index_of(added), 2);
    start_again();
    CHECK_EQ(library::index_of(added), 2);
    // Garbage in it does not use up the numbers. The page can not name a tune above 7fffffff
    uint32_t last = added;
    for (const uint32_t bad : {0xffffffffu, 0x80000001u, 0x7ffffffeu, 0x01000000u}) {
        fake_files["/fs/order"] = std::string(reinterpret_cast<const char *>(&bad), sizeof bad);
        start_again();
        const uint32_t next = upload(looping(14), "Next");
        CHECK_EQ(next, last + 1);
        last = next;
    }
}

TEST(an_order_keeps_only_tunes_that_are_there)
{
    no_tunes();
    const uint32_t a = upload(looping(12), "A"), b = upload(looping(12), "B");
    CHECK(library::reorder({0x7ffffffe, b, b + 500, a, 0}));
    CHECK_EQ(library::index_of(b), 0);
    const uint32_t kept[] = {b, a};
    CHECK(fake_files["/fs/order"] == std::string(reinterpret_cast<const char *>(kept), sizeof kept));
    CHECK_EQ(upload(looping(13), "C"), b + 1);
    start_again();
    CHECK_EQ(library::index_of(b), 0);
    CHECK_EQ(upload(looping(13), "D"), b + 2);
}

TEST(a_new_tune_gets_no_number_of_a_file_that_is_not_read)
{
    // If it could only not be read at this start, there would be two with this number after the
    // next one, and deleting the one would delete the other
    no_tunes();
    const uint32_t id = upload(looping(12)) + 32;
    char path[64];
    snprintf(path, sizeof path, "/fs/t/%x/%08x-Broken", unsigned(id & 15), unsigned(id));
    fake_files[path] = "cut short";
    start_again();
    CHECK(library::index_of(id) < 0);
    CHECK(upload(looping(13)) > id);
}

TEST(lengths_leave_room_for_the_rest)
{
    no_tunes();
    const uint32_t id = upload(looping(12));
    fake_used = 12000000 - 32768 - 10;
    CHECK(work());
    CHECK(near(lengths::of(id, 1), 12));  // until the board restarts
    CHECK_EQ(fake_files.count(beside(id, 'f')), 1);  // the old count says there is room
    storage::count_after_change(1);
    const uint32_t next = upload(looping(13, 2));
    storage::written(12000000);  // now it counts again
    CHECK(work());
    CHECK_EQ(fake_files.count(beside(next, 'f')), 0);
    CHECK(lengths::type(next, 1, 60) != nullptr);
    CHECK_EQ(fake_files.count(beside(next, 't')), 0);
    CHECK(lengths::of(next, 1).how != Length::How::Typed);
    // Given up, so the dialog does not promise anything
    CHECK(songs_of(next).find("wait") == std::string::npos);
    // It may only have been the estimate
    fake_used = 1000;
    storage::written(12000000);
    storage::drop("/fs/i/1000");
    CHECK(lengths::type(next, 1, 60) == nullptr);
    CHECK_EQ(fake_files.count(beside(next, 't')), 1);
}

TEST(the_space_is_counted_now_and_then)
{
    no_tunes();
    uint32_t last = 0;
    for (int i = 0; i < 40; i++) {
        last = upload(looping(12));
    }
    const uint32_t before = lengths::files_serial();
    size_t total = 0, used = 0, more = 0;
    storage::usage(&total, &used);
    CHECK(work());
    storage::usage(&total, &more);
    CHECK(more > used);
    CHECK_EQ(lengths::files_serial() - before, 3);  // after 16, after 32 and at the end
    CHECK(work());
    CHECK_EQ(lengths::files_serial() - before, 3);
    CHECK(lengths::type(last, 1, 60) == nullptr);
    CHECK(work());
    CHECK_EQ(lengths::files_serial() - before, 4);
    CHECK_EQ(stat_of("stackFree"), 4321);
}

TEST(another_try_for_a_song_that_ran_out_of_time)
{
    no_tunes();
    const uint32_t id = upload(endless(40)), other = upload(looping(12));
    const int done = stat_of("done");
    work_slowly(done + 16);  // 15 songs of 60 s use up what the file has
    CHECK(lengths::of(id, 1).how == Length::How::None);
    CHECK(songs_of(id).find("[\"none\",0,\"late\",0]") != std::string::npos);
    CHECK(work());
    // Only on request
    start_again();
    CHECK(work());
    CHECK_EQ(stat_of("done"), done + 16);
    CHECK(near(lengths::of(other, 1), 12));
    CHECK(lengths::type(id, 3, 60) == nullptr);
    CHECK(lengths::type(id, 2, 0) == nullptr);
    CHECK(lengths::of(id, 2).how == Length::How::Wait);
    start_again();  // it is remembered
    CHECK(lengths::of(id, 2).how == Length::How::Wait);
    CHECK(lengths::type(id, 3, 0) == nullptr);  // the same when a typed one is cleared
    const int64_t from = fake_time;
    work_slowly(done + 17);
    CHECK(finishes(std::to_string(id) + "/2 ", 0));
    CHECK_NEAR((fake_time - from) / 1e6, 300, 10);
    CHECK(lengths::of(id, 2).how == Length::How::None);  // and no longer than that
    CHECK(work());
    CHECK_EQ(stat_of("done"), done + 18);
    CHECK(lengths::of(id, 40).how == Length::How::None);
}

TEST(every_request_gets_its_try)
{
    no_tunes();
    const uint32_t id = upload(endless(20));
    const int done = stat_of("done");
    work_slowly(done + 15);
    CHECK(work());
    for (const int song : {7, 8, 2}) {
        CHECK(lengths::type(id, song, 0) == nullptr);
        for (int i = 0; i < 100; i++) {  // the first of them is in work meanwhile
            fake_tick = 20000;
            fake_time += lengths::turn() * 1000;
        }
        fake_tick = 0;
    }
    start_again();
    for (const int song : {7, 8, 2}) {
        CHECK(lengths::of(id, song).how == Length::How::Wait);
    }
    const int64_t from = fake_time;
    work_slowly(done + 18);
    CHECK(finishes(std::to_string(id) + "/2 " + std::to_string(id) + "/7 " + std::to_string(id) + "/8 ", 0));
    CHECK_NEAR((fake_time - from) / 1e6, 3 * 300, 30);  // each with the longer time
    CHECK(work());
    CHECK_EQ(stat_of("done"), done + 18);
}

TEST(another_try_does_not_use_up_the_time_of_the_file)
{
    no_tunes();
    const uint32_t id = upload(endless(12));  // of 60 s each, so there are 3 minutes left
    int done = stat_of("done");
    work_slowly(done + 1);
    CHECK(lengths::type(id, 1, 0) == nullptr);
    for (int i = 0; i < 100000 && !(stat_of("song") == 1 && stat_of("workMs") > 250000); i++) {
        fake_tick = 20000;
        fake_time += lengths::turn() * 1000;
    }
    upload(looping(12));  // it has to start over
    work_slowly(done + 14);
    CHECK(work());
    CHECK_EQ(stat_of("done"), done + 14);  // every song once, the first one twice, and the new tune
    // Nor is it dropped when that time is up
    no_tunes();
    const uint32_t other = upload(endless(20));
    done = stat_of("done");
    work_slowly(done + 14);
    work(2);
    CHECK_EQ(stat_of("song"), 15);
    CHECK(lengths::type(other, 2, 0) == nullptr);
    work_slowly(done + 15);
    CHECK(lengths::of(other, 20).how == Length::How::None);
    CHECK(lengths::of(other, 2).how == Length::How::Wait);
    work_slowly(done + 16);
    CHECK(finishes(std::to_string(other) + "/2 ", 0));
}

TEST(another_try_of_a_file_that_is_gone_comes_to_an_end)
{
    no_tunes();
    const uint32_t id = upload(endless(20), "Gone");
    work_slowly(stat_of("done") + 15);
    CHECK(work());
    for (const auto &file : fake_files) {
        if (file.first.find("-Gone") != std::string::npos) {
            fake_files.erase(file.first);
            break;
        }
    }
    CHECK(lengths::type(id, 7, 0) == nullptr);
    CHECK(work(20000));
    CHECK(lengths::of(id, 7).how == Length::How::None);
    const uint32_t later = upload(looping(13));
    CHECK(work());
    CHECK(near(lengths::of(later, 1), 13));
}

TEST(a_typed_length_stays_if_another_try_cannot_be_stored)
{
    no_tunes();
    const uint32_t id = upload(endless(20));
    work_slowly(stat_of("done") + 15);
    CHECK(work());
    CHECK(lengths::type(id, 7, 60) == nullptr);
    fake_used = 12000000 - 32768 - 10;
    storage::written(12000000);
    CHECK(lengths::type(id, 7, 0) != nullptr);
    CHECK(lengths::of(id, 7).how == Length::How::Typed);
    CHECK(songs_of(id).find("[\"typed\",60000,\"late\",0]") != std::string::npos);
    start_again();
    CHECK(lengths::of(id, 7).how == Length::How::Typed);
    const int done = stat_of("done");
    CHECK(work());
    CHECK_EQ(stat_of("done"), done);
}

// It takes long, and the player waits for these locks
TEST(the_space_is_counted_without_the_locks_of_the_lists)
{
    no_tunes();
    upload(looping(12));
    fake_used = 12000000 - 60000;
    storage::written(12000000);
    fake_counts = fake_held_then = 0;
    const uint32_t id = upload(looping(13, 2));
    CHECK_EQ(fake_counts, 1);
    CHECK_EQ(fake_held_then, 1);  // the storage's own
    fake_held_then = 0;
    for (int i = 0; i < 3; i++) {
        fake_used += 12000;
        upload(looping(14 + i));
        CHECK(work());
    }
    CHECK(fake_counts > 3);
    CHECK_EQ(fake_held_then, 2);  // and the turn's
    storage::written(12000000);
    storage::drop("/fs/i/1000");
    fake_counts = fake_held_then = 0;
    lengths::type(id, 1, 60);
    CHECK_EQ(fake_counts, 1);
    CHECK_EQ(fake_held_then, 1);
    // Not again while nothing has changed
    CHECK(work());
    fake_counts = 0;
    CHECK(work());
    CHECK_EQ(fake_counts, 0);
}

TEST(a_new_tune_interrupts_another_try)
{
    no_tunes();
    const uint32_t id = upload(endless(20));
    const int done = stat_of("done");
    work_slowly(done + 15);
    CHECK(work());
    CHECK(lengths::type(id, 7, 0) == nullptr);
    work(5);
    CHECK_EQ(stat_of("song"), 7);
    const uint32_t other = upload(looping(12));
    work(2);
    CHECK_EQ(stat_of("id"), other);
    CHECK(lengths::of(id, 7).how == Length::How::Wait);  // the time it took is not held against it
    CHECK(work());
    CHECK(lengths::of(id, 7).how == Length::How::None);
    CHECK_EQ(fake_files[beside(id, 'f')][16 + 6 * 9], Found::NotFound);
}

// The last one, because only a restart ends it
TEST(after_an_update_nothing_is_worked_out)
{
    no_tunes();
    upload(endless());
    {
        lengths::Hold hold;
        hold.keep();
    }
    CHECK_EQ(lengths::turn(), 250);
    CHECK_EQ(fake_blocks, 0);
}

// What a main board sees and moves ----------------------------------------------------

namespace {

std::vector<band::SettingRow> rows()
{
    uint16_t now[BandUnit::kMostRows];
    CHECK(offers::rows() <= BandUnit::kMostRows && offers::rows() <= Conductor::kMostRows);
    offers::values(now);
    std::vector<band::SettingRow> all(offers::rows());
    for (size_t i = 0; i < all.size(); i++) {
        offers::row(static_cast<int>(i), all[i]);
        CHECK_EQ(now[i], all[i].kind == band::SETTING_PRESS ? 0xffff : all[i].value);
    }
    return all;
}

int sound_count()
{
    Json j;
    sound::presets_json(j);
    const std::string s = j.take();
    int n = 0;
    for (size_t at = 0; (at = s.find("{\"id\":", at)) != std::string::npos; at++) {
        n++;
    }
    return n;
}

const band::SettingRow &row(const std::vector<band::SettingRow> &all, int number)
{
    return *std::find_if(all.begin(), all.end(), [&](const band::SettingRow &r) { return r.number == number; });
}

}  // namespace

// A unit offers kMostRows settings at most, and values() of the SID writes one for each of them
// into the room of the BandUnit. 254 of 256 are taken (the review of d14251f)
TEST(the_settings_of_the_sid_fit_into_a_unit)
{
    fresh();
    offers::start();
    CHECK(offers::rows() <= BandUnit::kMostRows);
    CHECK(offers::rows() <= Conductor::kMostRows);
}

// What a song keeps of the SID, see band::in_song(): 241 of its 254, as the docs say. A new setting
// of the SID is kept too, unless it is pressed, so this count tells whoever adds one to say so
TEST(a_song_keeps_the_sounds_of_the_sid)
{
    fresh();
    offers::start();
    int kept = 0;
    for (const band::SettingRow &r : rows()) {
        const bool in = band::in_song(band::UNIT_SID, r.number, r.kind);
        kept += in;
        CHECK(in == (r.number == band::SET_VOLUME || (r.number >= band::SET_OWN && r.kind != band::SETTING_PRESS)));
    }
    CHECK_EQ(static_cast<int>(rows().size()), 254);
    CHECK_EQ(kept, 241);
}

TEST(every_setting_fits_into_the_list_of_a_band)
{
    fresh();
    offers::start();
    const auto all = rows();
    std::set<int> numbers;
    std::set<std::string> names;
    for (const band::SettingRow &r : all) {
        numbers.insert(r.number);
        names.insert(r.name);
        CHECK(r.name[0] && r.number && r.low <= r.high && r.value <= r.high - r.low);
        CHECK(r.kind != band::SETTING_SWITCH || (r.low == 0 && r.high == 1));
        band::SettingsPage page = {}, back = {};
        page.total = static_cast<uint16_t>(all.size());
        page.count = 1;
        page.row[0] = r;
        uint8_t bytes[band::kMaxFrame];
        const size_t n = band::encode(page, bytes);
        CHECK(n && band::decode(bytes, n, back) && back.count == 1);
        CHECK(strcmp(back.row[0].name, r.name) == 0 && back.row[0].value == r.value);
    }
    CHECK_EQ(numbers.size(), all.size());
    CHECK_EQ(names.size(), all.size());
    // Two of the fields have the longest names there are. None is cut
    const qsid::FieldTable table = qsid::instrument_fields();
    for (const qsid::Field &f : table) {
        if (f.type != qsid::FIELD_TEXT) {
            for (int part = 0; part < qsid::kPartCount; part++) {
                const std::string name = row(all, 0x1000 + part * 0x100 + f.offset).name;
                const std::string label = f.label;
                CHECK(name.size() > label.size() && name[0] == '1' + part);
                CHECK(strcasecmp(name.c_str() + name.size() - label.size(), label.c_str()) == 0);
            }
        }
    }
    // These are stored by main boards, so they never move
    CHECK_EQ(all.size(), 254);
    CHECK(row(all, 1).name == std::string("Volume") && row(all, 16).name == std::string("Chip model"));
    CHECK(row(all, band::SET_SHARES_PORT).kind == band::SETTING_SWITCH);
    CHECK_EQ(row(all, 22).high, sound_count() - 1);
    CHECK_EQ(offers::sounds(), sound_count());
}

TEST(a_main_board_moves_every_setting)
{
    fresh();
    settings::set(Set::Transpose, 0);
    offers::start();
    for (const band::SettingRow &r : rows()) {
        if (r.kind == band::SETTING_PRESS) {
            continue;
        }
        const int steps = r.high - r.low;
        for (const int value : {steps, 0, steps / 2}) {
            offers::set(r.number, static_cast<uint16_t>(value));
            settle();
            if (row(rows(), r.number).value != value) {
                printf("%s is %d and not %d\n", r.name, row(rows(), r.number).value, value);
                CHECK(false);
            }
        }
        offers::set(r.number, static_cast<uint16_t>(steps + 1));  // nonsense changes nothing
        settle();
        CHECK_EQ(row(rows(), r.number).value, steps / 2);
    }
    offers::set(0, 1);
    offers::set(60, 1);
    offers::set(0x12fe, 1);
    offers::set(static_cast<uint16_t>(0x1300 + offsetof(qsid::Instrument, resonance)), 1);
    offers::set(0xffff, 1);
    settle();
    // The module has it too, and the page shows it
    fresh();
    const band::SettingRow cutoff = row(rows(), 0x1100 + offsetof(qsid::Instrument, resonance));
    offers::set(cutoff.number, 3);
    settle();
    pass(1000);
    CHECK_EQ(reinterpret_cast<const qsid::Instrument *>(g_slot[g_module[1].part.slot].data())->resonance, cutoff.low + 3);
    // A voice of a tune that is on is one that is not muted
    settings::set(Set::Mute, 0);
    offers::set(band::SET_VOICE2, 0);
    CHECK_EQ(settings::get(Set::Mute), 2);
    offers::set(band::SET_VOICE2, 1);
    CHECK_EQ(settings::get(Set::Mute), 0);
    // Presses
    g_player.clear();
    offers::set(27, 1);
    offers::set(28, 1);
    offers::set(28, 0);
    CHECK(g_player == (std::vector<player::Cmd>{player::Cmd::Stop, player::Cmd::Next}));
    settings::set(Set::Transpose, 30);
    offers::set(31, 1);
    CHECK_EQ(settings::get(Set::Transpose), 30);
    offers::set(32, 1);
    CHECK_EQ(settings::get(Set::Transpose), 18);
    settings::set(Set::Transpose, 0);
}

// What midi.cpp has to know to share the voices. Four notes with the pedal, in a band
TEST(the_module_tells_how_many_notes_fit)
{
    fresh();
    midi::shared(true);
    const auto play = [](int part, int mode) {
        offers::set(static_cast<uint16_t>(0x1000 + part * 0x100 + offsetof(qsid::Instrument, mode)), static_cast<uint16_t>(mode));
        settle();
    };
    const auto ring = [&] {
        key(0xb0, 64, 127);
        for (const int n : {60, 62, 64, 65}) {
            key(0x90, n, 100);
            key(0x80, n, 0);
        }
        const size_t left = g_module[0].down.size();
        key(0xb0, 64, 0);
        return left;
    };
    offers::start();
    play(0, qsid::MODE_POLY);
    play(1, qsid::MODE_STACK3);  // off, so it ends nothing
    CHECK_EQ(ring(), 3);
    play(0, qsid::MODE_STACK2);
    CHECK_EQ(ring(), 1);
    midi::shared(false);
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(a_new_sound_and_a_change_of_it_come_in_one_message)
{
    fresh();
    offers::start();
    const int field = 0x1000 + offsetof(qsid::Instrument, resonance);
    const auto set = [](int number, int value) { offers::set(static_cast<uint16_t>(number), static_cast<uint16_t>(value)); };
    const auto now = [&] {
        settle();
        const auto all = rows();
        return std::pair<int, int>(row(all, 22).value, row(all, field).value);
    };
    set(22, 41);
    const int own = now().second;  // as that sound has it
    const int other = own ^ 1;
    set(22, 40);
    const int theirs = now().second;
    CHECK(now().first == 40);
    // The sound and then the knob
    set(22, 41);
    set(field, other);
    CHECK(now() == std::make_pair(41, other));
    // The knob and then the sound: it belonged to the one before, and the new one is as it was made
    set(field, theirs ^ 2);
    set(22, 40);
    CHECK(now() == std::make_pair(40, theirs));
    // The knob moves on over the change of the sound
    set(field, theirs ^ 2);
    set(22, 41);
    set(field, other);
    CHECK(now() == std::make_pair(41, other));
    // The sound that plays already is not loaded once more, and loses nothing
    set(field, own ^ 2);
    set(22, 41);
    CHECK(now() == std::make_pair(41, own ^ 2));
    set(22, 40);
    set(field, theirs ^ 2);
    set(22, 40);
    CHECK(now() == std::make_pair(40, theirs ^ 2));
    // Another part is not touched by any of it
    set(field + 0x100, 5);
    set(22, 41);
    settle();
    CHECK_EQ(row(rows(), field + 0x100).value, 5);
}

TEST(the_band_does_not_wait_for_the_sounds)
{
    fresh();
    offers::start();
    const int field = 0x1000 + offsetof(qsid::Instrument, resonance);
    const int before = row(rows(), field).value;
    offers::set(static_cast<uint16_t>(field), static_cast<uint16_t>(before ^ 1));
    settle();
    fake_busy = true;  // somebody has every lock
    uint16_t now[BandUnit::kMostRows];
    const int locks = fake_locks;
    offers::values(now);
    CHECK_EQ(fake_locks, locks);
    CHECK_EQ(row(rows(), field).value, before);
    fake_busy = false;
    CHECK_EQ(row(rows(), field).value, before ^ 1);
}

TEST(silence_from_a_main_board_ends_when_it_is_gone)
{
    fresh();
    const auto minute = [](bool in, bool wanted) {
        for (int i = 0; i < 301; i++) {
            fake_time += 200000;
            offers::tick(in, wanted);
        }
    };
    offers::tick(true, true);
    offers::set(band::SET_MUTE, 1);
    minute(true, true);
    CHECK_EQ(settings::get(Set::Silent), 1);
    for (int i = 0; i < 250; i++) {  // a gap in the radio is not the end
        fake_time += 200000;
        offers::tick(false, true);
    }
    CHECK_EQ(settings::get(Set::Silent), 1);
    offers::tick(true, true);
    offers::tick(false, true);
    CHECK_EQ(settings::get(Set::Silent), 1);
    minute(false, true);
    CHECK_EQ(settings::get(Set::Silent), 0);
    offers::tick(true, true);
    offers::set(band::SET_MUTE, 1);
    offers::tick(false, false);  // back to Solo
    CHECK_EQ(settings::get(Set::Silent), 0);
    settings::set(Set::Silent, 1);  // by somebody here, who can see it on the page
    minute(false, true);
    offers::tick(false, false);
    CHECK_EQ(settings::get(Set::Silent), 1);
    settings::set(Set::Silent, 0);
}

TEST(the_keyboard_at_the_main_board_has_its_profile)
{
    fresh();
    g_usb = {};
    profiles::far_keyboard(true, 0x1111, 0x2222, "Far keys");
    profiles::tick();
    settle();
    CHECK(shows("Far keys"));
    settings::set(Set::Transpose, 5);
    profiles::tick();
    // One here goes first, and the other one's is as it was afterwards
    g_usb.state = usb_midi::State::Ready;
    g_usb.vid = 0x3333;
    g_usb.pid = 0x4444;
    strcpy(g_usb.name, "Near keys");
    profiles::tick();
    settle();
    CHECK(shows("Near keys"));
    settings::set(Set::Transpose, 7);
    profiles::tick();
    g_usb = {};
    profiles::tick();
    settle();
    CHECK_EQ(settings::get(Set::Transpose), 5);
    profiles::far_keyboard(false, 0, 0, "");
    profiles::tick();
    settle();
    CHECK_EQ(settings::get(Set::Transpose), 5);  // gone, and nothing jumps
    wait_for_the_save();
    settings::set(Set::Transpose, 0);
}

// The tests before have left many. The one in use is the last of its keyboard and stays
void few_profiles()
{
    const std::string all = list();
    for (size_t at = 0; (at = all.find("\"id\":", at)) != std::string::npos; at++) {
        on_profile("{\"do\":\"delete\",\"id\":" + std::to_string(atoi(all.c_str() + at + 5)) + "}");
    }
    settle();
}

namespace {

const auto active_profile = [] {
    const std::string all = list(), before = all.substr(0, all.find("\"active\":true"));
    return atoi(before.c_str() + before.rfind("\"id\":") + 5);
};
const auto set_now = [] {
    static profile::Play play;
    sound::snapshot(play);
    return std::to_string(play.setup.on) + " " + std::to_string(play.instrument[0].cutoff) + " " + std::to_string(settings::get(Set::Transpose));
};
const auto stored_in = [](int id) {
    static profile::Profile p;
    const std::string &data = fake_files["/fs/k/p" + std::to_string(id)];
    if (!CHECK_EQ(data.size(), sizeof p)) {
        return std::string();
    }
    memcpy(&p, data.data(), sizeof p);
    return std::to_string(p.play.setup.on) + " " + std::to_string(p.play.instrument[0].cutoff) + " " + std::to_string(p.transpose);
};
// The parts that are on, the cutoff of the first and the transpose
const auto same = [](const std::string &got, const std::string &want) {
    if (got != want) {
        printf("    is \"%s\", should be \"%s\"\n", got.c_str(), want.c_str());
    }
    return got == want;
};
const auto hold_key = [](int note, const char *target, const std::string &more) {
    CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":" + std::to_string(note) + ",\"mode\":\"hold\",\"target\":\"" +
                  target + "\"," + more + "}}"));
};

// What somebody else sets: as the page and the main board do it for a volume and a transpose, and
// as the main board does it for a song that is opened
void set_meanwhile(int volume, int cutoff, int transpose)
{
    settings::set(Set::Volume, volume);
    settings::set(Set::Transpose, transpose);
    const qsid::FieldTable all = qsid::instrument_fields();
    sound::control_set(0, static_cast<int>(qsid::find_field(all, "cutoff") - all.begin()), cutoff);
    settle();
}

std::string all_now() { return std::to_string(settings::get(Set::Volume)) + " " + set_now(); }

void far_key(int status, int d1, int d2)
{
    const uint8_t m[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
    midi::input(midi::kBand, m, 3, fake_time);
    settle();
}

void hold_three()
{
    fresh();
    few_profiles();
    CHECK(on_profile("{\"do\":\"reset\"}"));
    CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"split\",\"on\":[1,0,0]}"));
    hold_key(40, "volume", "\"low\":100,\"high\":200");
    hold_key(41, "field", "\"name\":\"cutoff\",\"low\":100,\"high\":900,\"part\":0");
    hold_key(42, "transpose", "\"low\":-12,\"high\":12");
}

void three_keys(void (*press)(int, int, int), bool down)
{
    for (const int note : {40, 41, 42}) {
        press(down ? 0x90 : 0x80, note, down ? 100 : 0);
    }
}

}  // namespace

TEST(what_somebody_else_has_set_stays_when_a_held_button_ends)
{
    for (const char *end : {"unplugged", "stall", "channel", "remove", "let go"}) {
        hold_three();
        three_keys(key, true);
        CHECK(same(all_now(), "200 1 900 12"));
        set_meanwhile(150, 500, 5);
        profiles::tick();
        wait_for_the_save();
        CHECK(same(stored_in(active_profile()), "1 500 5"));  // it plays, so that is what is kept
        if (!strcmp(end, "unplugged")) {
            midi::release(midi::kKeyboard);
        } else if (!strcmp(end, "stall")) {
            midi::stalled();
        } else if (!strcmp(end, "channel")) {
            settings::set(Set::MidiChannel, 3);
            key(0xb0, 100, 0);
            settings::set(Set::MidiChannel, 0);
        } else if (!strcmp(end, "remove")) {
            for (int i = 0; i < 3; i++) {
                CHECK(on_midi("{\"do\":\"remove\",\"index\":7,\"serial\":" + std::to_string(midi::serial()) + "}"));
            }
        } else {
            three_keys(key, false);  // the player does, and that counts as ever
            CHECK(same(all_now(), "100 1 100 -12"));
            continue;
        }
        settle();
        CHECK(same(all_now(), "150 1 500 5"));
        three_keys(key, false);
        CHECK(same(all_now(), "150 1 500 5"));
    }
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(a_button_two_players_hold_lasts_until_the_last_one_lets_go)
{
    for (const char *end : {"unplugged", "stall", "far", "remove"}) {
        hold_three();
        midi::shared(true);
        three_keys(key, true);
        three_keys(far_key, true);
        CHECK(same(all_now(), "200 1 900 12"));
        const bool far_first = !strcmp(end, "far");
        if (!strcmp(end, "unplugged")) {
            midi::release(midi::kKeyboard);
        } else if (!strcmp(end, "stall")) {
            midi::stalled();
        } else if (far_first) {
            midi::release(midi::kBand);
        } else {  // with its map it is over for both
            for (int i = 0; i < 3; i++) {
                CHECK(on_midi("{\"do\":\"remove\",\"index\":7,\"serial\":" + std::to_string(midi::serial()) + "}"));
            }
            settle();
            CHECK(same(all_now(), "100 1 100 -12"));
            midi::shared(false);
            continue;
        }
        settle();
        CHECK(same(all_now(), "200 1 900 12"));
        // A profile has neither of them
        profiles::tick();
        wait_for_the_save();
        CHECK(same(stored_in(active_profile()), "1 100 -12"));
        midi::release(far_first ? midi::kKeyboard : midi::kBand);
        settle();
        CHECK(same(all_now(), "100 1 100 -12"));
        midi::shared(false);
    }
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(the_last_of_two_buttons_puts_back_what_the_other_has_left)
{
    // One here has the lower value, one at the main board the higher one, which would be louder
    const auto start = [] {
        hold_three();
        midi::shared(true);
        hold_key(43, "volume", "\"low\":50,\"high\":250");
        hold_key(44, "field", "\"name\":\"cutoff\",\"low\":50,\"high\":1200,\"part\":0");
        far_key(0x90, 43, 100);
    };
    const auto cutoff = [] { return set_now().substr(2, set_now().rfind(' ') - 2); };
    start();
    key(0x90, 40, 100);
    midi::release(midi::kKeyboard);
    CHECK_EQ(settings::get(Set::Volume), 200);  // no louder
    midi::release(midi::kBand);
    CHECK_EQ(settings::get(Set::Volume), 50);

    start();
    key(0x90, 40, 100);
    CHECK(on_profile("{\"do\":\"reset\"}"));
    CHECK_EQ(settings::get(Set::Volume), 50);

    // Both go before the sound task has heard of the first
    start();
    key(0x90, 41, 100);
    far_key(0x90, 44, 100);
    CHECK(same(cutoff(), "1200"));
    g_busy = true;
    midi::release(midi::kBand);
    midi::release(midi::kKeyboard);
    g_busy = false;
    settle();
    CHECK(same(cutoff(), "100"));
    start();
    key(0x90, 41, 100);
    far_key(0x90, 44, 100);
    g_busy = true;
    midi::shared(false);
    g_busy = false;
    settle();
    CHECK(same(cutoff(), "100"));
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(a_profile_hears_of_the_buttons_at_the_main_board_too)
{
    for (const char *way : {"far", "both"}) {
        hold_three();
        const int other = active_profile();
        CHECK(on_profile("{\"do\":\"duplicate\",\"id\":" + std::to_string(other) + "}"));
        const int mine = active_profile();
        midi::shared(true);
        set_meanwhile(150, 500, 5);
        if (!strcmp(way, "far")) {
            three_keys(far_key, true);
            g_busy = true;  // the sound task has not heard of it yet when the profile changes
            three_keys(far_key, false);
        } else {  // the last one to do something is here
            three_keys(key, true);
            g_busy = true;
            three_keys(far_key, true);
            three_keys(key, false);
        }
        CHECK(on_profile("{\"do\":\"use\",\"id\":" + std::to_string(other) + "}"));
        g_busy = false;
        settle();
        wait_for_the_save();
        CHECK(same(stored_in(mine), "1 100 -12"));
        midi::release(midi::kBand);
        midi::shared(false);
    }
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(a_sound_gets_no_louder_when_a_held_button_ends)
{
    const auto sustain = [] {
        static profile::Play play;
        sound::snapshot(play);
        return static_cast<int>(play.instrument[0].osc[1].sustain);
    };
    for (const char *end : {"unplugged", "stall", "forwards"}) {
        fresh();
        CHECK(on_profile("{\"do\":\"reset\"}"));
        const bool backwards = strcmp(end, "forwards") != 0;
        hold_key(43, "field", std::string("\"name\":\"osc2_sustain\",\"low\":2,\"high\":15,\"part\":0") + (backwards ? ",\"reversed\":true" : ""));
        key(0x90, 43, 100);
        CHECK_EQ(sustain(), backwards ? 2 : 15);
        strcmp(end, "stall") ? midi::release(midi::kKeyboard) : midi::stalled();
        settle();
        CHECK_EQ(sustain(), 2);
        key(0x80, 43, 0);  // too late after unplugging
        CHECK_EQ(sustain(), strcmp(end, "stall") ? 2 : 15);
    }
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(many_held_buttons_are_all_let_go)
{
    fresh();
    CHECK(on_profile("{\"do\":\"reset\"}"));
    CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"split\",\"on\":[1,1,1]}"));
    static profile::Play play;
    const auto at = [](int part, const char *name) { return qsid::field_get(*qsid::find_field(qsid::instrument_fields(), name), &play.instrument[part]); };
    static const char *const names[] = {"cutoff", "resonance", "filter_attack", "filter_decay", "osc1_attack", "osc1_decay", "osc2_attack", "osc2_decay"};
    int note = 36;
    for (int part = 0; part < 3; part++) {  // more than the sound task takes at once
        for (const char *name : names) {
            hold_key(note, "field", std::string("\"name\":\"") + name + "\",\"low\":3,\"high\":9,\"part\":" + std::to_string(part));
            key(0x90, note++, 100);
        }
    }
    const auto how_many = [&](int value) {
        sound::snapshot(play);
        int n = 0;
        for (int part = 0; part < 3; part++) {
            n += std::count_if(std::begin(names), std::end(names), [&](const char *name) { return at(part, name) == value; });
        }
        return n;
    };
    CHECK_EQ(how_many(9), 24);
    CHECK(on_profile("{\"do\":\"reset\"}"));
    settle();
    CHECK_EQ(how_many(3), 24);
    midi::release(midi::kKeyboard);
    fresh();
}

namespace {

// Two players with three buttons in Hold mode for each of four things, as plain as it can be said:
// who holds what, in which order, and who has set the value last
struct HeldButtons {
    enum { kVolumes, kCutoffs, kParts, kSustains, kThings };
    struct Button {
        int up, down;
        bool there;
    };
    struct Press {
        int side, button, value;
    };
    struct Thing {
        Button button[3];
        std::vector<Press> held;  // the last one pressed comes last
        int now;
        bool counts;  // the last of them has set what is set now, if nobody else did since
    } thing[kThings];

    void press(int t, int side, int b)
    {
        Thing &x = thing[t];
        x.held.push_back({side, b, x.button[b].down});
        x.now = x.button[b].down;
        x.counts = true;
    }
    void release(int t, int side, int b)
    {
        Thing &x = thing[t];
        const auto same = [=](const Press &p) { return p.side == side && p.button == b; };
        x.held.erase(std::remove_if(x.held.begin(), x.held.end(), same), x.held.end());
        x.now = x.button[b].up;
        x.counts = false;
    }
    bool holds(int t, int side, int b) const
    {
        return std::any_of(thing[t].held.begin(), thing[t].held.end(), [=](const Press &p) { return p.side == side && p.button == b; });
    }
    // Without anybody letting go. b: this button, or -1 for the whole keyboard. there: it is only
    // silent for a moment
    void gone(int t, int side, int b, bool there = false)
    {
        Thing &x = thing[t];
        std::vector<Press> left;
        for (const Press &p : x.held) {
            if (p.side != side || (b >= 0 && p.button != b)) {
                left.push_back(p);
            }
        }
        if (left.size() == x.held.size()) {
            return;
        }
        const Press last = x.held.back();
        const bool counted = x.counts && (last.side == side && (b < 0 || last.button == b));
        if (counted) {
            const int to = left.empty() ? x.button[last.button].up : left.back().value;
            const bool louder = t != kCutoffs && to > last.value;
            if (louder && left.empty() && there) {
                left.push_back(last);
            } else if (louder && !left.empty()) {
                left.back().value = last.value;
            } else if (!louder && x.now == last.value) {
                x.now = to;
            }
            x.counts = !left.empty();
        }
        x.held = left;
    }
};

// kept: what a profile gets
int is_now(int t, bool kept = false)
{
    static profile::Play play;
    sound::snapshot(play);
    if (kept) {
        midi::without_held(&play);
    }
    switch (t) {
    case HeldButtons::kVolumes: return settings::get(Set::Volume);
    case HeldButtons::kCutoffs: return play.instrument[0].cutoff;
    case HeldButtons::kParts: return play.setup.on >> 1 & 1;
    default: return play.instrument[0].osc[0].sustain;
    }
}

int map_of(int note)
{
    static mapping::Map maps[mapping::kMaxMaps];
    const int n = midi::snapshot(maps);
    int at = 0;
    while (at < n && !(maps[at].source == mapping::Source::Key && maps[at].number == note)) {
        at++;
    }
    return at;
}

}  // namespace

TEST(held_buttons_of_two_players_in_any_order)
{
    static const HeldButtons::Button kButtons[HeldButtons::kThings][3] = {
        {{100, 200, true}, {50, 250, true}, {220, 60, true}},  // the third ones are backwards
        {{100, 900, true}, {50, 1200, true}, {1500, 300, true}},
        {{0, 1, true}, {0, 1, true}, {1, 0, true}},
        {{1, 9, true}, {2, 14, true}, {6, 3, true}},
    };
    static const char *const kTargets[] = {"volume", "field", "part", "field"};
    static const char *const kMore[] = {"", "\"name\":\"cutoff\",\"part\":0,", "\"part\":1,", "\"name\":\"osc1_sustain\",\"part\":0,"};
    const auto map = [&](int t, int b, const HeldButtons::Button &x) {
        std::string s = "{\"source\":\"key\",\"number\":" + std::to_string(40 + 3 * t + b) + ",\"mode\":\"hold\",\"target\":\"" + kTargets[t] + "\"," + kMore[t];
        s += t == HeldButtons::kParts ? "" : "\"low\":" + std::to_string(std::min(x.up, x.down)) + ",\"high\":" + std::to_string(std::max(x.up, x.down)) + ",";
        return s + "\"reversed\":" + (x.up > x.down ? "true" : "false") + "}";
    };
    std::mt19937 dice(20261223);
    const auto roll = [&](int n) { return static_cast<int>(dice() % n); };
    bool fine = true;
    for (int round = 0; round < 400 && fine; round++) {
        fresh();
        CHECK(on_sound("{\"do\":\"setup\",\"mode\":\"split\",\"on\":[1,0,0]}"));
        midi::shared(true);
        HeldButtons model = {};
        for (int t = 0; t < HeldButtons::kThings; t++) {
            for (int b = 0; b < 3; b++) {
                model.thing[t].button[b] = kButtons[t][b];
                CHECK(on_midi("{\"do\":\"add\",\"map\":" + map(t, b, kButtons[t][b]) + "}"));
            }
            model.thing[t].now = is_now(t);
        }
        std::string log;
        const int steps = 5 + roll(30);
        const auto all_gone = [&](int side, bool there) {
            for (int t = 0; t < HeldButtons::kThings; t++) {
                model.gone(t, side, -1, there);
            }
        };
        for (int step = 0; step <= steps && fine; step++) {
            const int what = roll(20), t = roll(HeldButtons::kThings), b = roll(3), side = roll(2);
            HeldButtons::Thing &x = model.thing[t];
            const std::string which = " " + std::to_string(side) + "/" + std::to_string(t) + "/" + std::to_string(b);
            const auto send = [&](int status) {
                const uint8_t m[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(40 + 3 * t + b), 100};
                midi::input(side ? midi::kBand : midi::kKeyboard, m, 3, fake_time);
            };
            if (step == steps) {  // nobody holds anything any more
                log += " end" + std::to_string(what % 2);
                if (what % 2) {
                    CHECK(on_profile("{\"do\":\"reset\"}"));
                }
                for (const int s : {0, 1}) {
                    midi::release(s ? midi::kBand : midi::kKeyboard);
                    all_gone(s, false);
                }
                g_busy = false;
            } else if (what < 9) {
                if (x.button[b].there && !model.holds(t, side, b)) {
                    log += " press" + which;
                    send(0x90);
                    model.press(t, side, b);
                }
            } else if (what < 13) {
                if (model.holds(t, side, b)) {
                    log += " release" + which;
                    send(0x80);
                    model.release(t, side, b);
                }
            } else if (what == 13) {
                log += " unplug" + std::to_string(side);
                midi::release(side ? midi::kBand : midi::kKeyboard);
                all_gone(side, false);
            } else if (what == 14) {
                log += " silent" + std::to_string(side);
                side ? midi::band_quiet() : midi::stalled();
                all_gone(side, true);
            } else if (what == 15 && x.button[b].there) {
                log += " remove" + which;
                CHECK(on_midi("{\"do\":\"remove\",\"index\":" + std::to_string(map_of(40 + 3 * t + b)) + ",\"serial\":" + std::to_string(midi::serial()) + "}"));
                model.gone(t, 0, b);
                model.gone(t, 1, b);
                x.button[b].there = false;
            } else if (what == 16 && x.button[b].there && t < HeldButtons::kParts) {
                log += " edit" + which;
                x.button[b].down += b == 2 ? -1 : 1;
                x.button[b].up += b == 2 ? 1 : -1;
                CHECK(on_midi("{\"do\":\"edit\",\"index\":" + std::to_string(map_of(40 + 3 * t + b)) + ",\"serial\":" + std::to_string(midi::serial()) + ",\"map\":" +
                              map(t, b, x.button[b]) + "}"));
            } else if (what == 17 && !g_busy && t < HeldButtons::kParts) {  // somebody at the page
                log += " set" + which;
                x.now = t == HeldButtons::kVolumes ? 150 : 500;
                t == HeldButtons::kVolumes ? static_cast<void>(settings::set(Set::Volume, x.now)) : static_cast<void>(CHECK(sound::set_field(0, "cutoff", x.now)));
            } else if (what > 17) {
                g_busy = !g_busy;
                log += g_busy ? " (" : " )";
            }
            settle();
            for (int k = 0; k < HeldButtons::kThings && fine; k++) {
                const HeldButtons::Thing &y = model.thing[k];
                const int now = is_now(k);
                fine = g_busy || CHECK_EQ(now, y.now);
                // A profile gets it without the buttons, also before the sound task has heard of them
                if (k != HeldButtons::kVolumes) {
                    const bool pressed = y.counts && y.now == y.held.back().value;
                    fine = CHECK_EQ(is_now(k, true), pressed ? y.button[y.held.back().button].up : y.now) && fine;
                }
                if (!fine) {
                    printf("    round %d, thing %d is %d, should be %d:%s\n", round, k, now, y.now, log.c_str());
                }
            }
        }
        g_busy = false;
        midi::shared(false);
    }
    midi::release(midi::kKeyboard);
    fresh();
}

TEST(a_profile_keeps_what_is_set_without_a_held_button)
{
    for (const char *way : {"stay", "duplicate", "use", "keyboard", "let go"}) {
        for (const char *mode : {"split", "single"}) {
            fresh();
            few_profiles();
            const int other = active_profile();
            CHECK(on_profile("{\"do\":\"duplicate\",\"id\":" + std::to_string(other) + "}"));
            const int mine = active_profile();
            CHECK(mine != other);
            CHECK(on_profile("{\"do\":\"reset\"}"));
            CHECK(on_sound(std::string("{\"do\":\"setup\",\"mode\":\"") + mode + "\",\"on\":[1,0,0]}"));
            // With one sound on the whole keyboard every part is the first one
            const bool split = !strcmp(mode, "split");
            hold_key(40, "part", split ? "\"part\":1" : "\"part\":0,\"reversed\":true");
            hold_key(42, "field", std::string("\"name\":\"cutoff\",\"low\":100,\"high\":900,\"part\":") + (split ? "0" : "2"));
            hold_key(43, "transpose", "\"low\":-12,\"high\":12");
            for (const int note : {40, 42, 43}) {
                key(0x90, note, 100);
            }
            CHECK(same(set_now(), (split ? "3 900 12" : "0 900 12")));
            if (strcmp(way, "let go")) {  // that one is not noticed before the profile changes
                profiles::tick();
            }
            const auto let_go = [] {
                for (const int note : {40, 42, 43}) {
                    key(0x80, note, 0);
                }
            };
            if (!strcmp(way, "stay")) {
                wait_for_the_save();
                CHECK(same(set_now(), (split ? "3 900 12" : "0 900 12")));  // it still sounds as pressed
                const int writes = g_file_changes;
                for (int i = 0; i < 5; i++) {
                    wait_for_the_save();
                }
                CHECK_EQ(g_file_changes, writes);  // and is no change over and over
            } else if (!strcmp(way, "duplicate")) {
                CHECK(on_profile("{\"do\":\"duplicate\",\"id\":" + std::to_string(mine) + "}"));
                CHECK(active_profile() != mine);
                CHECK(same(set_now(), "1 100 -12"));
                let_go();
                CHECK(same(set_now(), "1 100 -12"));
                wait_for_the_save();
                CHECK(same(stored_in(active_profile()), "1 100 -12"));
            } else if (!strcmp(way, "use")) {
                CHECK(on_profile("{\"do\":\"use\",\"id\":" + std::to_string(other) + "}"));
                let_go();
            } else if (!strcmp(way, "keyboard")) {
                g_usb = {};
                g_usb.state = usb_midi::State::Ready;
                g_usb.vid = 0x5555;
                strcpy(g_usb.name, mode);
                profiles::tick();
                settle();
                CHECK(active_profile() != mine);
                let_go();
            } else {
                g_busy = true;  // the sound task has not heard of it yet when the profile changes
                let_go();
                CHECK(on_profile("{\"do\":\"use\",\"id\":" + std::to_string(other) + "}"));
                g_busy = false;
                settle();
            }
            wait_for_the_save();
            CHECK(same(stored_in(mine), "1 100 -12"));
            g_usb = {};
            profiles::tick();
            settle();
            midi::release(midi::kKeyboard);
        }
    }
    CHECK(on_profile("{\"do\":\"reset\"}"));
    fresh();
}

// Anybody can send names over the radio, and what somebody has set up at this board stays
TEST(names_from_the_radio_push_out_no_profile)
{
    fresh();
    few_profiles();
    const auto own = [](const char *name) {
        g_usb = {};
        g_usb.state = usb_midi::State::Ready;
        g_usb.vid = 0x3333;
        g_usb.pid = 0x4445;
        strcpy(g_usb.name, name);
        profiles::tick();
        settle();
    };
    const auto files = [](const std::string &name) {
        return std::count_if(fake_files.begin(), fake_files.end(), [&](const auto &f) {
            return f.second.size() == sizeof(profile::Profile) && f.second.find(name) != std::string::npos;
        });
    };
    const auto listed = [] {
        const std::string all = list();
        int n = 0;
        for (size_t at = 0; (at = all.find("\"id\":", at)) != std::string::npos; at++) {
            n++;
        }
        return n;
    };
    const auto far = [](int n) {
        char name[16];
        snprintf(name, sizeof name, "Forged %d", n);
        profiles::far_keyboard(true, 1, static_cast<uint16_t>(n), name);
        profiles::tick();
        settle();
    };
    midi::shared(true);
    own("Owner keys");
    settings::set(Set::Transpose, 7);
    profiles::tick();
    wait_for_the_save();
    CHECK_EQ(files("Owner keys"), 1);
    g_usb = {};
    profiles::tick();
    // A new name five times a second. One of them gets a profile, and the rest play without
    const int before = listed();
    for (int i = 0; i < 300; i++) {
        far(i);
        fake_time += 200000;
    }
    CHECK(shows("has no profile here. What its knobs do is forgotten with the next keyboard. It gets one within a minute"));
    fake_time += 60000000;
    wait_for_the_save();
    CHECK(shows("Forged 299") && !shows("has no profile here"));
    const int made = files("Forged");
    CHECK(made >= 2 && made <= 3 && listed() == before + made);
    // For hours: the list fills up, and then it stays as it is
    for (int i = 1000; i < 1100; i++) {
        far(i);
        fake_time += 61000000;
        profiles::tick();
        settle();
    }
    for (int i = 0; i < 4; i++) {
        wait_for_the_save();
    }
    CHECK_EQ(listed(), 33);
    CHECK_EQ(files("Forged"), 32 - before);
    CHECK_EQ(files("Owner keys"), 1);
    CHECK(shows("There is room for 32 profiles. Delete one to keep it") && shows("\"id\":0"));
    // That one plays, and its knobs do what they were told to, until it goes
    CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":77,\"target\":\"vibrato\"}}"));
    const uint8_t knob[3] = {0xb0, 77, 90};
    midi::input(midi::kBand, knob, 3, fake_time);
    settle();
    CHECK_EQ(g_module[0].vibrato, 90);
    const int writes = g_file_changes;
    wait_for_the_save();
    CHECK(shows("\"number\":77") && g_file_changes == writes);
    for (const char *what : {"rename", "duplicate", "copy", "delete", "use"}) {
        CHECK(!on_profile(std::string("{\"do\":\"") + what + "\",\"id\":0,\"name\":\"x\",\"to\":0}"));
    }
    CHECK(on_profile("{\"do\":\"reset\"}") && !shows("\"number\":77"));
    profiles::save_all();
    profiles::save_at_once();
    CHECK_EQ(files("Forged"), 32 - before);
    // Room again: it is kept from now on, with what it has
    CHECK(on_midi("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":78,\"target\":\"vibrato\"}}"));
    const size_t at = list().find("Forged 1005");
    CHECK(at != std::string::npos);
    const size_t id = list().rfind("\"id\":", at);
    CHECK(on_profile("{\"do\":\"delete\",\"id\":" + std::to_string(atoi(list().c_str() + id + 5)) + "}"));
    profiles::tick();
    settle();
    CHECK(shows("\"number\":78") && !shows("has no profile here") && !shows("\"id\":0"));
    wait_for_the_save();
    CHECK(files("Forged 1099") == 1 && files("Forged") == 32 - before && listed() == 32);
    // The owner's keyboard is as it was. A new one at this board still gets a place
    profiles::far_keyboard(false, 0, 0, "");
    own("Owner keys");
    CHECK_EQ(settings::get(Set::Transpose), 7);
    own("New keys");
    wait_for_the_save();
    CHECK(files("New keys") == 1 && files("Owner keys") == 1 && listed() == 32);
    settings::set(Set::Transpose, 0);
    g_usb = {};
    profiles::tick();
    midi::shared(false);
    few_profiles();
}

// What the owner did first: nothing in the port here, and a click on the icon of a knob
TEST(the_keyboard_at_the_main_board_maps_its_knobs)
{
    fresh();
    fake_time += 61000000;
    midi::shared(true);
    g_usb = {};
    profiles::far_keyboard(true, 0x5678, 0x61, "Stage 61");
    profiles::tick();
    settle();
    const auto far = [](int status, int d1, int d2) {
        const uint8_t m[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
        midi::input(midi::kBand, m, 3, fake_time);
        settle();
    };
    CHECK(shows("\"connected\":true") && shows("Stage 61"));
    CHECK(on_midi("{\"do\":\"learn\",\"target\":\"vibrato\"}"));
    far(0xb0, 21, 10);
    far(0xb0, 21, 40);
    CHECK(shows("\"number\":21"));
    far(0xb0, 21, 99);
    CHECK_EQ(g_module[0].vibrato, 99);
    CHECK(on_midi("{\"do\":\"learn\",\"target\":\"stop\"}"));
    far(0x90, 61, 80);
    far(0x80, 61, 0);
    CHECK(shows("\"source\":\"key\"") && shows("\"number\":61"));
    wait_for_the_save();
    // After a restart it comes from this file
    int found = 0;
    for (const auto &f : fake_files) {
        profile::Profile p;
        if (f.second.size() != sizeof p) {
            continue;
        }
        memcpy(&p, f.second.data(), sizeof p);
        if (strcmp(p.device, "Stage 61") != 0 || !profile::clean(p)) {
            continue;
        }
        found += std::count_if(p.maps, p.maps + p.count, [](const mapping::Map &m) {
            return (m.source == mapping::Source::Controller && m.number == 21 && m.target == mapping::Target::Vibrato) ||
                   (m.source == mapping::Source::Key && m.number == 61 && m.target == mapping::Target::Stop);
        });
    }
    CHECK_EQ(found, 2);
    midi::shared(false);
    profiles::far_keyboard(false, 0, 0, "");
    profiles::tick();
    settle();
}

// The room for a message of the page is asked for once, and one moment without memory was enough
// to close the line from the page for good
TEST(room_that_was_not_there_is_asked_for_again)
{
    KeptRoom room;
    const int before = fake_blocks;
    fake_no_memory = true;
    CHECK(room.get(100) == nullptr && room.get(100) == nullptr);
    fake_no_memory = false;
    uint8_t *const p = room.get(100);
    CHECK(p != nullptr && room.get(100) == p && fake_blocks == before + 1);
}

// The voices of a tune that are off ------------------------------------------------------

namespace {

constexpr int kMuteChanged = 3;  // seconds

uint32_t some_tune(int songs) { return upload(looping(2, songs)); }

std::string mute_file(uint32_t id)
{
    const auto f = fake_files.find(beside(id, 'v'));
    return f == fake_files.end() ? "" : f->second;
}

bool rest(int seconds = kMuteChanged)
{
    bool ok = true;
    for (int i = 0; i < seconds * 10; i++) {
        fake_time += 100000;
        ok = mutes::tick() && ok;
    }
    return ok;
}

}  // namespace

TEST(the_voices_of_a_tune_are_remembered)
{
    no_tunes();
    const uint32_t a = some_tune(3), b = some_tune(1);
    settings::set(Set::Mute, 0);
    mutes::tune(a, 100);
    mutes::song(2);
    const int writes = g_file_changes;
    for (int i = 0; i < 20; i++) {  // somebody plays with a pad
        settings::set(Set::Mute, i % 2 ? 4 : 5);
        fake_time += 500000;
        CHECK(mutes::tick());
    }
    CHECK_EQ(g_file_changes, writes);
    CHECK(rest());
    CHECK_EQ(g_file_changes, writes + 1);
    CHECK(mute_file(a) == std::string("\x64\0\0\0\0\4", 6));
    // Another song of it, and back. The module hears of it before the first note
    g_configs.clear();
    mutes::song(3);
    CHECK_EQ(settings::get(Set::Mute), 0);
    CHECK(g_configs.back() == std::string("\5\0\0", 3));
    mutes::song(2);
    CHECK_EQ(settings::get(Set::Mute), 4);
    CHECK(g_configs.back() == std::string("\5\4\0", 3));
    // Changed, and at once another song
    settings::set(Set::Mute, 5);
    mutes::song(1);
    CHECK_EQ(settings::get(Set::Mute), 0);
    mutes::song(2);
    CHECK_EQ(settings::get(Set::Mute), 5);
    // Changed, and at once another tune. That one has all its voices
    settings::set(Set::Mute, 1);
    mutes::tune(b, 200);
    mutes::song(1);
    CHECK_EQ(settings::get(Set::Mute), 0);
    CHECK(mute_file(a) == std::string("\x64\0\0\0\0\1", 6));
    CHECK(mute_file(b).empty());
    mutes::tune(a, 100);
    mutes::song(2);
    CHECK_EQ(settings::get(Set::Mute), 1);
    // All on again: no file is left
    settings::set(Set::Mute, 0);
    CHECK(rest());
    CHECK(mute_file(a).empty());
    // The demo has all its voices, and what is off in it is not kept
    settings::set(Set::Mute, 6);
    mutes::tune(0, 0);
    mutes::song(1);
    CHECK_EQ(settings::get(Set::Mute), 0);
    const size_t files = fake_files.size();
    settings::set(Set::Mute, 3);
    CHECK(rest() && fake_files.size() == files);
    mutes::tune(a, 100);
    mutes::song(2);
    CHECK_EQ(settings::get(Set::Mute), 6);
}

TEST(the_voices_go_with_their_tune)
{
    no_tunes();
    const uint32_t a = some_tune(1);
    mutes::tune(a, 100);
    mutes::song(1);
    settings::set(Set::Mute, 2);
    CHECK(rest());
    CHECK(!mute_file(a).empty());
    // Left over from a file that was another one
    mutes::tune(0, 0);
    mutes::tune(a, 101);
    mutes::song(1);
    CHECK_EQ(settings::get(Set::Mute), 0);
    // A damaged one is none
    mutes::tune(0, 0);
    const std::string path = beside(a, 'v');
    for (const std::string &bad : {std::string("\x64\0\0", 3), std::string("\x64\0\0\0", 4), std::string("\x64\0\0\0", 4) + std::string(400, '\7')}) {
        fake_files[path] = bad;
        mutes::tune(0, 0);
        mutes::tune(a, 100);
        mutes::song(1);
        CHECK_EQ(settings::get(Set::Mute), 0);
    }
    fake_files[path] = std::string("\x64\0\0\0\xfa", 5);
    mutes::tune(0, 0);
    mutes::tune(a, 100);
    mutes::song(1);
    CHECK_EQ(settings::get(Set::Mute), 2);
    CHECK(library::remove(a));
    CHECK(mute_file(a).empty());
    settings::set(Set::Mute, 1);
    CHECK(rest());
    CHECK(mute_file(a).empty());
    settings::set(Set::Mute, 0);
}

TEST(voices_that_cannot_be_stored_are_told_once)
{
    no_tunes();
    const uint32_t a = some_tune(1);
    mutes::tune(a, 100);
    mutes::song(1);
    g_disk_full = true;
    settings::set(Set::Mute, 2);
    CHECK(!rest());
    CHECK(rest());
    g_disk_full = false;
    mutes::song(1);  // it is still known
    CHECK_EQ(settings::get(Set::Mute), 2);
    settings::set(Set::Mute, 3);
    CHECK(rest());
    CHECK(!mute_file(a).empty());
    settings::set(Set::Mute, 0);
    CHECK(rest());
}
