/*
 * profiles.cpp
 * Description: a profile for each MIDI keyboard: found when it is plugged in, saved by itself
 * Status: complete, not yet run on hardware
 * Required: profile.h, midi.h, sound.h, settings.h, usb_midi.h, storage.h, PSRAM, ESP-IDF 5.4
 *
 * One file for each profile, /fs/k/p<id>. It is written under another name and then renamed,
 * so a power cut leaves the old one or the new one. NVS would do that too, but its 4000 byte
 * limit for one value is near and 32 of them would fill it.
 *
 * A keyboard at the main board of a band comes by radio, where anybody can send a name. So it
 * never pushes out a profile that is stored, and makes at most one new file a minute. Until it
 * has one it plays as a guest: what its knobs do is kept in memory only.
 *
 * Nobody but this file knows about more than one profile. midi.cpp, sound.cpp and settings.cpp
 * hold what is in use, and it is copied from there when something has changed.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "profiles.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "app.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "midi.h"
#include "nvs.h"
#include "profile.h"
#include "settings.h"
#include "sound.h"
#include "storage.h"
#include "usb_midi.h"

namespace profiles {
namespace {

using profile::Profile;

const char *TAG = "profiles";
const char *kFolder = "/fs/k";
const char *kNonsense = "That request makes no sense";
const char *kFull = "There is room for 32 profiles. Delete one first";
constexpr int kMaxProfiles = 32;
constexpr int64_t kQuietUs = 2000000;
constexpr int64_t kLatestUs = 60000000;  // saved by then even if somebody keeps playing
constexpr int64_t kAgainUs = 10000000;   // after it did not work
constexpr int64_t kFarEvery = 60000000;  // between two new profiles of keyboards that came by radio
constexpr int kGuest = kMaxProfiles;     // the place in g_list that is never stored

struct Device {
    uint16_t vendor, product;
    char name[profile::kDeviceLen];
};

Lock g_lock;
Profile *g_list = nullptr;  // in PSRAM, 3 KB each. One more than there are, for the guest
bool g_dirty[kMaxProfiles];
int g_count = 0;
int g_active = 0;
bool g_connected = false;
Device g_device = {};  // the keyboard, if one is connected
bool g_far_plays = false;
Device g_far = {};  // the one at the main board of the band
int64_t g_far_next = 0;  // when one that came by radio may be stored again
int64_t g_changed_at = 0;
int64_t g_dirty_since = 0;
int64_t g_not_before = 0;
uint32_t g_unsaved = 0;  // the profile that could not be written, 0 for none

// All of these are called with the lock held ------------------------------------------

std::string path_of(uint32_t id) { return std::string(kFolder) + "/p" + std::to_string(id); }

int find(int id)
{
    for (int i = 0; i < g_count; i++) {
        if (id > 0 && g_list[i].id == static_cast<uint32_t>(id)) {
            return i;
        }
    }
    return -1;
}

Device device_of(const Profile &p)
{
    Device d = {p.vendor, p.product, {}};
    strlcpy(d.name, p.device, sizeof d.name);
    return d;
}

bool is_for(const Profile &p, const Device &d) { return profile::same_device(p, d.vendor, d.product, d.name); }

void mark(int i)
{
    if (i == kGuest) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    g_dirty[i] = true;
    g_changed_at = now;
    if (!g_dirty_since) {
        g_dirty_since = now;
    }
}

// The profile in use takes up what is set now, without what a button sets only while it is held
void keep()
{
    Profile &p = g_list[g_active];
    memset(p.maps, 0, sizeof p.maps);
    p.count = midi::snapshot(p.maps);
    p.channel = settings::get(Set::MidiChannel);
    sound::snapshot(p.play);
    p.transpose = midi::without_held(&p.play);
}

void activate(int i)
{
    uint32_t last = 0;
    for (int k = 0; k < g_count; k++) {
        last = std::max(last, g_list[k].used);
    }
    Profile &p = g_list[i];
    const bool again = p.used == last && last != 0;
    g_active = i;
    for (int k = 0; k < p.count; k++) {
        sound::refer(p.maps[k]);  // the list of built-in sounds may have changed
    }
    settings::set(Set::MidiChannel, p.channel);
    settings::set(Set::Transpose, p.transpose);
    midi::use(p.maps, p.count, true);
    sound::use(p.play);
    if (!again) {
        p.used = last + 1;
        mark(i);
    }
    ESP_LOGI(TAG, "profile \"%s\", %d controls", p.name, p.count);
}

// The one of this keyboard that was used last, -1 if it has none
int newest_for(const Device &d, int without = -1)
{
    int best = -1;
    for (int i = 0; i < g_count; i++) {
        if (i != without && is_for(g_list[i], d) && (best < 0 || g_list[i].used > g_list[best].used)) {
            best = i;
        }
    }
    return best;
}

// A name this keyboard does not have yet
std::string own_name(const char *wanted, const Device &d)
{
    const std::string plain = clean_utf8(wanted, profile::kNameLen - 1);
    std::string name = plain;
    for (int n = 2;; n++) {
        bool taken = false;
        for (int i = 0; i < g_count; i++) {
            taken = taken || (device_of(g_list[i]).vendor == d.vendor && g_list[i].product == d.product &&
                              strcmp(g_list[i].device, d.name) == 0 && name == g_list[i].name);
        }
        if (!taken) {
            return name;
        }
        name = clean_utf8(plain.c_str(), profile::kNameLen - 5) + " " + std::to_string(n);
    }
}

void set_device(Profile &p, const Device &d)
{
    p.vendor = d.vendor;
    p.product = d.product;
    memset(p.device, 0, sizeof p.device);
    strlcpy(p.device, d.name, sizeof p.device);
}

// Puts a copy at the end of the list, with a number of its own. -1 if there is no room.
int append(const Profile &from, const Device &d, const char *name)
{
    if (g_count >= kMaxProfiles) {
        return -1;
    }
    uint32_t id = 0;
    for (int i = 0; i < g_count; i++) {
        id = std::max(id, g_list[i].id);
    }
    const std::string own = own_name(name, d);
    Profile &p = g_list[g_count];
    p = from;
    p.version = profile::kVersion;
    p.id = id + 1;
    p.used = 0;
    set_device(p, d);
    memset(p.name, 0, sizeof p.name);
    strlcpy(p.name, own.c_str(), sizeof p.name);
    mark(g_count);
    return g_count++;
}

bool may_store_far() { return g_count < kMaxProfiles && esp_timer_get_time() >= g_far_next; }

// A keyboard nobody has seen yet plays what was playing, with the controls every keyboard
// starts with. What was tied before any keyboard was known goes along.
void plugged(const Device &d, bool far)
{
    const bool goes_on = is_for(g_list[g_active], d);
    if (goes_on && g_active != kGuest) {
        midi::list_changed();
        return;
    }
    int i = newest_for(d);
    if (i < 0) {
        const bool mine = goes_on || !g_list[g_active].device[0];
        if (far && !may_store_far()) {
            Profile &p = g_list[kGuest];
            p = g_list[g_active];
            if (!mine) {
                profile::default_controls(p);
            }
            set_device(p, d);
            p.id = 0;
            memset(p.name, 0, sizeof p.name);
            strlcpy(p.name, clean_utf8(d.name, sizeof p.name - 1).c_str(), sizeof p.name);
            activate(kGuest);
            return;
        }
        g_far_next = far ? esp_timer_get_time() + kFarEvery : g_far_next;
        if (g_count >= kMaxProfiles) {  // the one nobody has used for the longest time makes room
            int oldest = g_active == 0 ? 1 : 0;
            for (int k = 0; k < g_count; k++) {
                oldest = k != g_active && g_list[k].used < g_list[oldest].used ? k : oldest;
            }
            ESP_LOGW(TAG, "no room, profile \"%s\" goes", g_list[oldest].name);
            storage::drop(path_of(g_list[oldest].id).c_str());
            g_list[oldest] = g_list[g_count - 1];
            g_dirty[oldest] = g_dirty[g_count - 1];
            g_active = g_active == g_count - 1 ? oldest : g_active;
            g_count--;
        }
        i = append(g_list[g_active], d, d.name);
        if (!mine) {
            profile::default_controls(g_list[i]);
        }
    }
    activate(i);
}

void look_for_keyboard()
{
    const usb_midi::Info now = usb_midi::info();
    if (now.state == usb_midi::State::Retrying) {
        return;  // it is still there
    }
    const bool here = now.state == usb_midi::State::Ready;
    const bool connected = here || g_far_plays;  // the one here goes first
    Device d = g_far;
    if (here) {
        d = {now.vid, now.pid, {}};
        strlcpy(d.name, clean_utf8(now.name, sizeof d.name - 1).c_str(), sizeof d.name);
    }
    if (connected && (!g_connected || d.vendor != g_device.vendor || d.product != g_device.product ||
                      strcmp(d.name, g_device.name) != 0)) {
        g_device = d;
        g_connected = true;
        plugged(d, !here);
    } else if (connected && g_active == kGuest && (here || may_store_far())) {
        plugged(d, !here);
    } else if (!connected && g_connected) {
        g_connected = false;
        midi::list_changed();
    }
}

// True if something was written. Flash is written without the lock: it takes a while, and
// the web server must not wait for it.
bool save_one()
{
    const std::unique_ptr<Profile> copy(new Profile);
    int i = 0;
    {
        Guard g(g_lock);
        while (i < g_count && !g_dirty[i]) {
            i++;
        }
        if (i == g_count) {
            return false;  // a storage that does not open is found out below, and told
        }
        g_dirty[i] = false;
        *copy = g_list[i];
    }
    const bool ok = storage::save(path_of(copy->id).c_str(), copy.get(), sizeof(Profile));
    Guard g(g_lock);
    const int now = find(copy->id);
    const uint32_t unsaved = ok || now < 0 ? 0 : copy->id;
    if (g_unsaved != unsaved) {
        g_unsaved = unsaved;
        midi::list_changed();
    }
    if (now < 0) {
        storage::drop(path_of(copy->id).c_str());  // deleted in the meantime
    } else if (!ok) {
        ESP_LOGE(TAG, "profile \"%s\" was not saved", copy->name);
        g_dirty[now] = true;
        g_not_before = esp_timer_get_time() + kAgainUs;
        return false;
    }
    return true;
}

bool notice_changes()
{
    const Profile &p = g_list[g_active];
    const bool controls = midi::take_dirty();
    const bool sounds = sound::take_dirty();
    if (controls || sounds || p.channel != settings::get(Set::MidiChannel) ||
        p.transpose != midi::without_held(nullptr)) {
        keep();
        mark(g_active);
        return true;
    }
    return false;
}

void load_files()
{
    DIR *d = storage::ok() ? opendir(kFolder) : nullptr;
    if (!d) {
        return;
    }
    // The numbers are put in order and not the profiles: 3 KB each, sorting those takes
    // most of the stack of the main task
    std::vector<uint32_t> ids;
    while (const dirent *e = readdir(d)) {
        char *end = nullptr;
        const unsigned long id = e->d_name[0] == 'p' ? strtoul(e->d_name + 1, &end, 10) : 0;
        if (id > 0 && id <= INT32_MAX && !*end) {
            ids.push_back(id);
        }
    }
    closedir(d);
    std::sort(ids.begin(), ids.end());
    for (const uint32_t id : ids) {
        std::string data;
        if (g_count >= kMaxProfiles || !read_file(path_of(id).c_str(), data, sizeof(Profile)) ||
            data.size() != sizeof(Profile)) {
            continue;
        }
        Profile &p = g_list[g_count];
        memcpy(&p, data.data(), sizeof p);
        if (!profile::clean(p)) {
            ESP_LOGW(TAG, "p%u could not be read", unsigned(id));
            continue;
        }
        p.id = id;
        g_count++;
    }
}

// Requests ------------------------------------------------------------------------------

const char *text(const cJSON *body, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

int wanted(const cJSON *body, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    return cJSON_IsNumber(v) ? find(v->valueint) : -1;
}

const char *clone(int i, const Device &d, bool and_use)
{
    const int made = append(g_list[i], d, g_list[i].name);
    if (made < 0) {
        return kFull;
    }
    if (and_use) {
        activate(made);
    }
    return nullptr;
}

const char *take_file(const cJSON *json)
{
    const std::unique_ptr<Profile> file(new Profile(g_list[g_active]));  // large for the stack
    Profile &p = *file;
    p.channel = 0;
    p.transpose = 0;
    if (const char *problem = profile::profile_from_json(json, p)) {
        return problem;
    }
    for (int i = 0; i < p.count; i++) {
        sound::refer(p.maps[i], true);
    }
    const Device d = g_connected ? g_device : p.device[0] ? device_of(p) : device_of(g_list[g_active]);
    const int made = append(p, d, p.name[0] ? p.name : "Imported");
    if (made < 0) {
        return kFull;
    }
    activate(made);
    return nullptr;
}

const char *remove(int i)
{
    if (i == g_active) {
        const int other = newest_for(device_of(g_list[i]), i);
        if (other < 0) {
            return "A keyboard keeps its last profile. Reset it instead";
        }
        activate(other);
    }
    storage::drop(path_of(g_list[i].id).c_str());
    for (int k = i; k + 1 < g_count; k++) {
        g_list[k] = g_list[k + 1];
        g_dirty[k] = g_dirty[k + 1];
    }
    g_count--;
    g_dirty[g_count] = false;
    g_active -= g_active != kGuest && i < g_active;
    return nullptr;
}

void reset()
{
    Profile &p = g_list[g_active];
    profile::default_controls(p);
    settings::set(Set::MidiChannel, 0);
    settings::set(Set::Transpose, 0);
    midi::use(p.maps, p.count);
    mark(g_active);
}

}  // namespace

void start()
{
    // From before there were profiles
    nvs_handle_t h;
    if (nvs_open("midi", NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_erase_key(h, "controls") == ESP_OK) {
            nvs_commit(h);
        }
        nvs_close(h);
    }
    Guard g(g_lock);
    g_list = static_cast<Profile *>(heap_caps_calloc(kMaxProfiles + 1, sizeof(Profile), MALLOC_CAP_SPIRAM));
    ESP_ERROR_CHECK(g_list ? ESP_OK : ESP_ERR_NO_MEM);
    load_files();
    if (g_count == 0) {
        const std::unique_ptr<Profile> standard(new Profile);
        profile::set_defaults(*standard);
        append(*standard, Device{}, "Standard");
    }
    int last = 0;
    for (int i = 0; i < g_count; i++) {
        last = g_list[i].used > g_list[last].used ? i : last;
    }
    activate(last);
}

void tick()
{
    bool due;
    {
        Guard g(g_lock);
        if (!g_list) {
            return;
        }
        notice_changes();  // before another keyboard brings its own
        look_for_keyboard();
        const int64_t now = esp_timer_get_time();
        // A write does not stop the keyboard, see the README. It still waits for a pause, so
        // that nothing depends on that.
        due = g_dirty_since && now >= g_not_before &&
              ((now - g_changed_at > kQuietUs && midi::quiet()) || now - g_dirty_since > kLatestUs);
    }
    if (due && !save_one()) {
        Guard g(g_lock);
        if (std::none_of(g_dirty, g_dirty + g_count, [](bool d) { return d; })) {
            g_dirty_since = 0;
        }
    }
}

void far_keyboard(bool plugged, uint16_t vendor, uint16_t product, const char *name)
{
    Guard g(g_lock);
    g_far_plays = plugged;
    g_far = {vendor, product, {}};
    strlcpy(g_far.name, clean_utf8(name, sizeof g_far.name - 1).c_str(), sizeof g_far.name);
}

void save_all()
{
    Guard g(g_lock);
    for (int i = 0; i < g_count; i++) {
        mark(i);
    }
}

void save_at_once()
{
    {
        Guard g(g_lock);
        if (!g_list) {
            return;
        }
        notice_changes();
    }
    while (save_one()) {
    }
}

const char *action(const cJSON *body)
{
    const char *what = text(body, "do");
    const auto is = [&](const char *s) { return strcmp(what, s) == 0; };
    Guard g(g_lock);
    if (!g_list) {
        return "The board is still starting. Try again in a moment";
    }
    notice_changes();
    const int i = wanted(body, "id");
    const char *problem = nullptr;
    if (is("reset")) {
        reset();
    } else if (is("import")) {
        problem = take_file(cJSON_GetObjectItemCaseSensitive(body, "profile"));
    } else if (i < 0) {
        problem = kNonsense;
    } else if (is("use")) {
        // One of another keyboard stays with that one, and this one gets a copy
        if (g_connected && !is_for(g_list[i], g_device)) {
            problem = clone(i, g_device, true);
        } else {
            activate(i);
        }
    } else if (is("rename")) {
        const std::string name = clean_utf8(text(body, "name"), profile::kNameLen - 1);
        if (name.empty()) {
            problem = "Give the profile a name";
        } else {
            memset(g_list[i].name, 0, sizeof g_list[i].name);
            strlcpy(g_list[i].name, name.c_str(), sizeof g_list[i].name);
            mark(i);
        }
    } else if (is("duplicate")) {
        problem = clone(i, device_of(g_list[i]), true);
    } else if (is("copy")) {
        const int to = wanted(body, "to");
        problem = to < 0 ? kNonsense : clone(i, device_of(g_list[to]), false);
    } else if (is("delete")) {
        problem = remove(i);
    } else {
        problem = kNonsense;
    }
    if (!problem) {
        midi::list_changed();
    }
    return problem;
}

void to_json(Json &j)
{
    struct List {
        mapping::Map at[mapping::kMaxMaps];
    };
    static auto &maps = in_psram<List>().at;  // web server task only
    j.obj().num("serial", midi::serial()).num("limit", mapping::kMaxMaps);
    {
        Guard g(g_lock);
        const int unsaved = find(g_unsaved);
        std::string problem;
        if (g_active == kGuest) {
            problem = std::string(g_list[kGuest].name) + " plays from the main board and has no profile here. What its knobs do is "
                      "forgotten with the next keyboard. " +
                      (g_count < kMaxProfiles ? "It gets one within a minute" : "There is room for 32 profiles. Delete one to keep it");
        } else if (unsaved >= 0) {
            problem = std::string(g_list[unsaved].name) + " could not be saved. The storage is full or does not work. "
                      "Delete a few tunes, it tries again by itself";
        }
        j.flag("connected", g_connected).str("problem", problem).arr("profiles");
        // The guest has the number 0, which no request takes
        for (int i = 0; i <= g_count; i++) {
            if (i == g_count && g_active != kGuest) {
                break;
            }
            const Profile &p = g_list[i == g_count ? kGuest : i];
            j.obj().num("id", p.id).str("name", p.name).str("device", p.device);
            j.num("vendor", p.vendor).num("product", p.product).flag("active", &p == &g_list[g_active]);
            j.flag("here", &p == &g_list[g_active] || is_for(p, device_of(g_list[g_active]))).end_obj();
        }
    }
    j.end_arr().num("channel", settings::get(Set::MidiChannel)).num("transpose", settings::get(Set::Transpose));
    const int n = midi::snapshot(maps);
    j.arr("maps");
    for (int i = 0; i < n; i++) {
        profile::map_to_json(j, maps[i]);
    }
    j.end_arr().end_obj();
}

}  // namespace profiles
