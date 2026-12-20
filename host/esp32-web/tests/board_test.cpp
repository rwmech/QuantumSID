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
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app.h"
#include "cJSON.h"
#include "demo.h"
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
uint32_t fake_sleep = portMAX_DELAY;
bool fake_timeout = false;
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
bool send(Cmd, uint32_t, uint16_t) { return true; }
}  // namespace player

namespace settings {
int get(Set id) { return g_setting[static_cast<int>(id)]; }
bool set(Set id, int value)
{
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

int command(uint8_t type, const void *payload, size_t)
{
    const uint8_t *p = static_cast<const uint8_t *>(payload);
    g_commands++;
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

void midi(uint8_t status, uint8_t d1, uint8_t d2, int64_t, Hurry)
{
    if (!g_module_there) {
        return;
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
}
}  // namespace modlink

namespace {

struct Delete {
    void operator()(cJSON *p) const { cJSON_Delete(p); }
};

// The sound task, until it has nothing left to do
void settle()
{
    while ((fake_notes || fake_timeout) && !g_busy) {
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
            for (int c = 0; c < 16 && what >= 0 && what != kVolume && !mapping::adds(m); c++) {
                base_[what][c] = m.channel == 0 || m.channel == c + 1 ? kRest[what] : base_[what][c];
            }
        }
        if (at >= 0) {
            knobs_.insert(knobs_.begin() + at, {now_[at]});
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

    // Every note of the keyboard has ended
    void let_go()
    {
        memset(held_, 0, sizeof held_);
        std::fill_n(touch_, 16, 0);
        rest();
        sure = false;
    }

    void unplugged()
    {
        let_go();
        left_.clear();
        learning = false;
        normal();
        owed = owed || g_volume < 127;
        g_volume_told = false;
    }

    void silenced()
    {
        let_go();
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

    void rest()
    {
        for (int what = 0; what < kAll; what++) {
            std::fill_n(base_[what], 16, kRest[what]);
        }
        for (Knob &k : knobs_) {
            k.amount = 0;
            k.down = false;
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

}  // namespace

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
        for (int k = 0; k < steps; k++) {
            chance.step();
        }
        g_busy = false;
        settle();
        expected.parts();
        const char *wrong = nullptr;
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
        for (const auto &m : g_module) {
            if (steps == 1 && chance.one_change && !chance.restarted && m.part.enabled && *std::max_element(m.told, m.told + 6) > 1) {
                wrong = "told twice";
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
