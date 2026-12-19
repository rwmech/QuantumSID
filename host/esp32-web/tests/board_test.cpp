/*
 * board_test.cpp
 * Description: PC tests for midi.cpp, sound.cpp, profiles.cpp, library.cpp and storage.cpp working
 *              together, with files in memory and a module that hears controllers as the real one does
 * Status: complete
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo, common/, cJSON
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "cJSON.h"
#include "esp_idf.h"
#include "freertos/task.h"
#include "library.h"
#include "link.h"
#include "midi.h"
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
#include "usb_midi.h"

int64_t fake_time = 1000000;
int fake_locks = 0;
int fake_held = 0;
void (*fake_task)(void *) = nullptr;
int fake_notes = 0;
std::map<std::string, std::string> fake_files;

namespace {

int g_setting[kSettingCount];
usb_midi::Info g_usb = {};
bool g_disk_full = false;
bool g_disk_broken = false;
SemaphoreHandle_t g_storage_lock = nullptr;  // the one held while the file system is replaced
int g_file_changes = 0;
int g_unsafe_changes = 0;  // without that lock
bool g_early_refused = false;
int g_early_locks = -1;  // taken by saves during the first mount

void file_changes()
{
    g_file_changes++;
    g_unsafe_changes += !g_storage_lock || g_storage_lock->depth == 0;
}

// What engine/synth.cpp keeps for a part. It does not listen for one that is off.
struct {
    qsid::Part part;
    int vibrato, pedal, bend;
} g_module[qsid::kPartCount];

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
    file_changes();
    return fake_files.erase(path) ? 0 : -1;
}

int fake_rename(const char *from, const char *to)
{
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
    file_changes();
    if (!g_disk_full) {
        fake_files[path] = std::string(static_cast<const char *>(data), len);
    }
    return !g_disk_full;
}

bool read_file(const char *path, std::string &out, size_t max)
{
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
bool send(Cmd, uint32_t, uint16_t) { return true; }
}  // namespace player

namespace settings {
int get(Set id) { return g_setting[static_cast<int>(id)]; }
bool set(Set id, int value)
{
    g_setting[static_cast<int>(id)] = value;
    return true;
}
void lift_volume(int) {}
uint32_t take_module_changes() { return 0; }
void put_back_module_change(uint8_t) {}
uint16_t module_value(uint8_t) { return 0; }
void mark_all_for_module() {}
}  // namespace settings

namespace modlink {
bool ready() { return true; }
const char *result_text(int) { return "refused"; }
void panic() {}

int command(uint8_t type, const void *payload, size_t)
{
    const uint8_t *p = static_cast<const uint8_t *>(payload);
    if (type == qsid::CMD_PART_WRITE && memcmp(&g_module[p[0]].part, p + 1, qsid::kPartSize) != 0) {
        memcpy(&g_module[p[0]].part, p + 1, qsid::kPartSize);
        g_module[p[0]].pedal = 0;
    }
    return kOk;
}

void midi(uint8_t status, uint8_t d1, uint8_t d2, int64_t, Hurry)
{
    for (auto &m : g_module) {
        if (!m.part.enabled || (m.part.channel && m.part.channel != (status & 15) + 1)) {
            continue;
        }
        if ((status & 0xf0) == 0xe0) {
            m.bend = (d1 | d2 << 7) - 8192;
        } else if ((status & 0xf0) == 0xb0) {
            (d1 == 1 ? m.vibrato : m.pedal) = d1 == 1 || d1 == 64 ? d2 : m.pedal;
        }
    }
}
}  // namespace modlink

namespace {

struct Delete {
    void operator()(cJSON *p) const { cJSON_Delete(p); }
};

// The sound task, until it has nothing left to do
void settle()
{
    while (fake_notes) {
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
bool on_sound(const std::string &json) { return *request(sound::action, json) == 0; }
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
