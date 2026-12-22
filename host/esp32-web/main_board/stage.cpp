/*
 * stage.cpp
 * Description: runs the band on the main board: the radio, the keyboard, the light and what is stored
 * Status: complete for live playing and the setups of the mapper. The loops are in loop_task.cpp
 * Required: stage.h
 *
 * Every call of the Conductor holds g_lock. What it sends goes into Outgoing first, because only
 * the task that owns the radio may give it something to send.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "stage.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <new>

#include "app.h"
#include "band_json.h"
#include "band_radio.h"
#include "board.h"
#include "conductor.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "loop_task.h"
#include "midi.h"
#include "nvs.h"
#include "outgoing.h"
#include "radio_watch.h"
#include "save_when.h"
#include "settings.h"
#include "setups.h"
#include "shelf.h"
#include "status_light.h"
#include "storage.h"
#include "usb_midi.h"
#include "util.h"
#include "wifi.h"

namespace stage {
namespace {

const char *TAG = "stage";
constexpr uint32_t kTickMs = 10;
constexpr int64_t kGlowUs = 220000;    // how long a note is seen on the light
constexpr uint32_t kKnobsMagic = 0x32424e4b;  // another one when Knob changes
constexpr uint32_t kBeforeMagic = 0x31424e4b;  // KnobBefore

Lock g_lock;
QueueHandle_t g_monitor = nullptr;
std::atomic<int> g_slowest{0};
// What can hold a key up on its way to the radio, the longest of each since the start: its wait
// for g_lock, and a round of the radio task with g_lock. Both in microseconds
std::atomic<int> g_key_wait{0};
std::atomic<int> g_radio_hold{0};
std::atomic<uint32_t> g_restarts{0};  // of the radio, because it did not send any more
std::atomic<bool> g_in_use{false};
std::atomic<int64_t> g_lit_at{0};
std::atomic<uint8_t> g_lit_kind{0};

// Handed over and not told about yet. One at a time, so that a key only waits for the one in the air
constexpr int kMostInRadio = 1;
int g_in_radio = 0;  // of the task of the radio
uint16_t g_in_air[kMostInRadio];  // the numbers of those frames, the oldest first. The word on each tells only who it went to

Outgoing *g_out = nullptr;
Conductor *g_band = nullptr;  // none of these three goes away again
band_json::Book g_book;
uint32_t g_id = 0;  // of the band

// For the web server's task. Text is made from copies, so that no key waits for it
struct Copies {
    Conductor::View view;
    knobs::Knobs knobs;
    Conductor::Row row[Conductor::kMostRows];
};
Copies *g_copy = nullptr;

// In the internal memory if `fast`, because a key passes through it
template <typename T, typename... Args>
T *make(bool fast, Args &&...args)
{
    void *room = heap_caps_calloc(1, sizeof(T), fast ? MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT : MALLOC_CAP_SPIRAM);
    if (!room) {
        ESP_LOGE(TAG, "no memory for %u bytes", unsigned(sizeof(T)));
        abort();
    }
    return new (room) T(static_cast<Args &&>(args)...);
}

int64_t now_us() { return esp_timer_get_time(); }

// Called with the lock, after everything that may have changed something for the page
void tell_page()
{
    static uint32_t seen = 0;
    if (g_band->news() != seen) {
        seen = g_band->news();
        app::changed();
    }
    if (g_book.follow(g_band->knobs(), now_us())) {
        app::changed();
    }
}

// Runs f with the band, from any task but the one of the radio
template <typename F>
auto with_band(F f)
{
    struct Wake {
        ~Wake()  // after the lock is open again
        {
            band_radio::wake();
            loops::wake();
        }
    } wake;
    Guard g(g_lock);
    const auto result = f(*g_band);
    tell_page();
    return result;
}

// For the loops, which call the Conductor from their own task
struct LoopGate : Looping::Gate {
    void take() override { g_lock.take(); }
    void give(bool sent) override
    {
        tell_page();
        g_lock.give();
        if (sent) {
            band_radio::wake();
        }
    }
} g_loop_gate;

// The light ------------------------------------------------------------------------------------

// A note shows in the colour of its unit and fades. Blue is idle, so a synth is brighter blue.
void glow(int64_t now)
{
    static bool dark = true;
    const int64_t age = now - g_lit_at;
    const int level = g_lit_at && age < kGlowUs ? static_cast<int>(255 * (kGlowUs - std::max<int64_t>(age, 0)) / kGlowUs) : 0;
    if (!level && dark) {
        return;
    }
    dark = !level;
    const uint8_t l = static_cast<uint8_t>(level);
    switch (g_lit_kind) {
    case band::UNIT_SID: status_light::levels(0, 0, l); break;
    case band::UNIT_SAMPLER: status_light::levels(l, 0, 0); break;
    case band::UNIT_SYNTH: status_light::levels(0, l, 0); break;
    default: status_light::levels(l, l, 0); break;
    }
}

void show_beat(const Conductor::Shown &s)
{
    static bool was = false;
    static uint32_t last = 0;
    if (s.running && s.started && (!was || s.beat != last)) {
        status_light::beat(s.beat % s.beats == 0);
    }
    was = s.running && s.started;
    last = s.beat;
}

// The task of the radio ----------------------------------------------------------------------------

void longest(std::atomic<int> &most, int64_t us)
{
    const int v = static_cast<int>(std::min<int64_t>(us, 1000000));
    if (v > most.load()) {
        most = v;  // always with g_lock held, so no two tasks write at once
    }
}

// The clock of the hotspot is the one all units share. Read in between two looks at our own timer,
// because a task that gets in the way there would put every beat in the wrong place. Without
// g_lock, as these are calls into the Wi-Fi: false if it was not read well
bool share_clock(int64_t &offset)
{
    const int64_t before = now_us();
    const uint64_t shared = band_radio::clock();
    const int64_t after = now_us();
    offset = static_cast<int64_t>(shared) - (before + after) / 2;
    return shared && after - before < 100;
}

void flush()
{
    static Outgoing::Item i;
    while (g_in_radio < kMostInRadio) {
        {
            Guard g(g_lock);
            if (!g_out->take(i)) {
                return;
            }
        }
        if (i.to_all) {
            band_radio::send_all(i.frame, i.len);
        } else if (!band_radio::send(i.to, i.frame, i.len)) {
            Guard g(g_lock);
            g_band->sent(i.to, Conductor::number_of(i.frame, i.len), false, now_us());
        } else {
            g_in_air[g_in_radio++] = Conductor::number_of(i.frame, i.len);
            if (i.key_at) {
                g_slowest = std::max(g_slowest.load(), static_cast<int>(std::min<int64_t>(now_us() - i.key_at, 1000000)));
            }
        }
    }
}

// Without the hotspot, whose devices notice nothing of it
void heal_radio(int64_t now, bool &up)
{
    static RadioWatch watch;
    const band_radio::Figures f = band_radio::figures();
    if (watch.sick(now, f.sent + f.to_all, f.confirmed + f.failed, f.refused + f.silent)) {
        ESP_LOGW(TAG, "the radio does not send any more, starting it again");
        band_radio::stop();
        {
            Guard g(g_lock);
            radio_gone(*g_out, *g_band, now);  // what was in the air is never told about
        }
        up = false;  // run() starts it
        g_in_radio = 0;
        g_restarts++;
    }
}

void run(void *)
{
    static band_radio::Event e;
    bool up = false;
    int64_t tick_at = 0, slow_at = 0;
    for (;;) {
        int64_t now = now_us();
        if (!up && wifi::hotspot_run()) {
            up = band_radio::start(band_radio::Role::Main);
            {
                Guard g(g_lock);
                radio_gone(*g_out, *g_band, now_us());  // what waited would go out late
            }
            if (!up) {
                status_light::error(2000);
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            ESP_LOGI(TAG, "the radio is on");
        }
        const bool came = band_radio::next(e, kTickMs);
        now = now_us();
        // The number of the frame is not in a Sent event, so it is taken from g_in_air. That is
        // right because band_radio gives exactly one Sent for each frame that send() took, in the
        // order they were sent, with one in the air at a time (kMostInRadio). A word of the radio
        // that comes late, after band_radio has landed its frame as overdue, is left out there and
        // is not taken for the next frame (Outbox::about(), on main since cb68b07). A Sent with
        // nothing in the air is dropped here. stage.cpp needs ESP-IDF, so this part has no PC
        // test; the Conductor's side is in main_board/tests.
        uint16_t number = 0;
        const bool told = came && e.kind == band_radio::Event::Sent && g_in_radio;
        if (told) {
            number = g_in_air[0];
            memmove(g_in_air, g_in_air + 1, sizeof g_in_air - sizeof g_in_air[0]);
            g_in_radio--;
        }
        Conductor::Shown shown = {};
        bool ticked = false;
        // The calls into the Wi-Fi come first, so that a key never waits for them behind g_lock
        const bool slow = now >= tick_at && now >= slow_at;
        int64_t offset = 0;
        bool clock_read = false, channel_read = false;
        uint8_t channel = 0;
        if (slow) {
            slow_at = now + 250000;
            clock_read = share_clock(offset);
            wifi_second_chan_t second;
            channel_read = esp_wifi_get_channel(&channel, &second) == ESP_OK;
        }
        {
            Guard g(g_lock);
            const int64_t held = now_us();
            if (came && e.kind == band_radio::Event::Frame) {
                g_band->received(e.peer, e.data, e.len, e.at);
            } else if (told) {
                g_band->sent(e.peer, number, e.arrived, e.at);
            }
            if (now >= tick_at) {
                tick_at = now + kTickMs * 1000;
                if (slow) {
                    if (clock_read) {
                        g_band->shared_clock(offset);
                    }
                    if (channel_read) {
                        g_band->channel(channel);  // the home network may have moved it
                    }
                    g_in_use = g_band->anybody_here();
                }
                g_band->skin(settings::get(Set::Skin), now);  // the page may have changed it
                g_band->tick(now);
                shown = g_band->shown(now);
                ticked = true;
            }
            tell_page();
            longest(g_radio_hold, now_us() - held);
        }
        flush();
        heal_radio(now, up);
        if (ticked) {
            show_beat(shown);
            glow(now);
        }
    }
}

// What is stored -------------------------------------------------------------------------------------

struct Stored {  // the knobs of one keyboard
    uint32_t magic;
    uint32_t id;
    char name[band::kKeyboardNameSize];
    uint32_t count;
    knobs::Knob knob[knobs::kMaxKnobs];
};

Shelf g_shelf;
uint32_t g_knobs_of = 0;  // whose knobs are in use, 0 for nobody's
char g_knobs_name[band::kKeyboardNameSize] = "";
band::Keyboard g_keyboard = {};
uint32_t g_kept = 0;  // Conductor::changes() as stored
SaveWhen g_save_when;

// "knobs0" to "knobs7" are from older firmware and stay for it
void place_key(int place, char (&key)[8]) { snprintf(key, sizeof key, "map%d", place); }

bool store(const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("band", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, key, data, len);
        err = err == ESP_OK ? nvs_commit(h) : err;
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "could not store %s: %s", key, esp_err_to_name(err));
    }
    return err == ESP_OK;
}

// True if it was there with just this length, or with `least` to `len` bytes
bool fetch(const char *key, void *to, size_t least, size_t len)
{
    nvs_handle_t h;
    if (nvs_open("band", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t size = 0;
    const bool ok = nvs_get_blob(h, key, nullptr, &size) == ESP_OK && size >= least && size <= len &&
                    nvs_get_blob(h, key, to, &size) == ESP_OK;
    nvs_close(h);
    return ok;
}

void save_band()
{
    static Conductor::Kept kept;
    static Conductor::More more;
    static Conductor::Plays plays;
    uint32_t as_of;
    {
        Guard g(g_lock);
        as_of = g_band->changes();
        if (as_of == g_kept) {
            return;
        }
        g_band->keep(kept, more);
        g_band->keep(plays);
    }
    if (store("kept", &kept, sizeof kept) && store("more", &more, sizeof more) && store("plays", &plays, sizeof plays)) {
        g_kept = as_of;
    }
}

Stored *workroom()
{
    static Stored *const room = make<Stored>(false);
    return room;
}

void save_knobs()
{
    Stored &s = *workroom();
    {
        Guard g(g_lock);
        if (!g_book.dirty || !g_knobs_of) {
            return;  // without a keyboard nobody has mapped any
        }
        g_book.dirty = false;
        const knobs::Knobs &k = g_band->knobs();
        s.magic = kKnobsMagic;
        s.id = g_knobs_of;
        s.count = k.count();
        for (int i = 0; i < k.count(); i++) {
            s.knob[i] = k.at(i);
        }
    }
    memcpy(s.name, g_knobs_name, sizeof s.name);
    char key[8];
    const bool known = g_shelf.find(g_knobs_of) >= 0;
    place_key(g_shelf.take(g_knobs_of), key);
    const bool ok = store(key, &s, offsetof(Stored, knob) + s.count * sizeof s.knob[0]);
    if (!ok || (!known && !store("shelf", &g_shelf, sizeof g_shelf))) {
        Guard g(g_lock);
        g_book.dirty = true;
    }
}

// Those that older firmware has stored, once. The places are still the ones they were made for
void take_over_knobs(const Conductor::Kept &kept)
{
    struct Before {
        uint32_t magic, id;
        char name[band::kKeyboardNameSize];
        uint32_t count;
        knobs::KnobBefore knob[knobs::kMaxKnobs];
    };
    static_assert(offsetof(Before, knob) == offsetof(Stored, knob), "only the knobs have changed");
    Stored &s = *workroom();
    Before *b = nullptr;
    uint8_t id[Conductor::kPlaces][6];
    for (int i = 0; i < Conductor::kPlaces; i++) {
        memcpy(id[i], kept.unit[i].id, sizeof id[i]);
    }
    for (int i = 0; i < Shelf::kPlaces; i++) {
        char key[8], old[8];
        place_key(i, key);
        snprintf(old, sizeof old, "knobs%d", i);
        if (fetch(key, &s, offsetof(Stored, knob), sizeof s)) {
            continue;
        }
        b = b ? b : static_cast<Before *>(heap_caps_malloc(sizeof *b, MALLOC_CAP_SPIRAM));
        if (!b || !fetch(old, b, offsetof(Before, knob), sizeof *b) || b->magic != kBeforeMagic ||
            b->count > static_cast<uint32_t>(knobs::kMaxKnobs)) {
            continue;
        }
        s.magic = kKnobsMagic;
        s.id = b->id;
        memcpy(s.name, b->name, sizeof s.name);
        s.count = static_cast<uint32_t>(knobs::from_before(b->knob, static_cast<int>(b->count), id, Conductor::kPlaces, s.knob));
        if (store(key, &s, offsetof(Stored, knob) + s.count * sizeof s.knob[0])) {
            ESP_LOGI(TAG, "%u of %u knobs taken over", unsigned(s.count), unsigned(b->count));
        }
    }
    heap_caps_free(b);
}

// The knobs of that keyboard, none if it was never here
void load_knobs(uint32_t id)
{
    Stored &s = *workroom();
    int count = 0;
    const int place = g_shelf.find(id);
    if (place >= 0) {
        char key[8];
        place_key(place, key);
        if (fetch(key, &s, offsetof(Stored, knob), sizeof s) && s.magic == kKnobsMagic && s.id == id &&
            s.count <= static_cast<uint32_t>(knobs::kMaxKnobs)) {
            count = static_cast<int>(s.count);
        }
    }
    Guard g(g_lock);
    g_band->knobs().load(s.knob, count);
    g_book.changed();
    g_book.dirty = false;
    g_knobs_of = id;
}

void follow_keyboard()
{
    const usb_midi::Info u = usb_midi::info();
    band::Keyboard k = {};
    k.plugged = u.state == usb_midi::State::Ready || u.state == usb_midi::State::Retrying;
    if (k.plugged) {
        k.vendor = u.vid;
        k.product = u.pid;
        strlcpy(k.name, u.name, sizeof k.name);
    }
    if (k.plugged == g_keyboard.plugged && k.vendor == g_keyboard.vendor && k.product == g_keyboard.product &&
        strcmp(k.name, g_keyboard.name) == 0) {
        return;
    }
    g_keyboard = k;
    if (k.plugged) {
        const uint32_t id = Shelf::id_of(k.vendor, k.product, k.name);
        if (id != g_knobs_of) {
            save_knobs();
            load_knobs(id);
            memcpy(g_knobs_name, k.name, sizeof g_knobs_name);
        }
        if (g_shelf.newest() != id && g_shelf.find(id) >= 0) {
            g_shelf.take(id);
            store("shelf", &g_shelf, sizeof g_shelf);
        }
    }
    with_band([&](Conductor &c) {
        c.keyboard(k, now_us());
        return 0;
    });
    app::changed();
}

// The setups of the mapper ------------------------------------------------------------------------
// Each is a file /fs/b/setups/NAME.txt, written to a new name and then renamed by storage::save().
// Which one is in use is in NVS. setups.h has checked every name before it gets here.

constexpr const char *kSetupFolder = "/fs/b/setups";

struct SetupFiles : setups::Files {
    static void path(const char *name, char (&p)[48]) { snprintf(p, sizeof p, "%s/%.24s.txt", kSetupFolder, name); }
    int list(setups::Name *names, int most) override
    {
        if (!storage::ok() || !storage::make_folder("/fs/b") || !storage::make_folder(kSetupFolder)) {
            return -1;
        }
        DIR *const dir = opendir(kSetupFolder);
        if (!dir) {
            return -1;
        }
        int n = 0;
        while (const dirent *e = readdir(dir)) {
            const size_t len = strnlen(e->d_name, sizeof e->d_name);
            if (n < most && len > 4 && len - 4 <= static_cast<size_t>(setups::kNameLen) && strcmp(e->d_name + len - 4, ".txt") == 0) {
                memcpy(names[n], e->d_name, len - 4);
                names[n][len - 4] = 0;
                n += setups::name_ok(names[n]);  // anything else in there is left alone
            }
        }
        closedir(dir);
        return n;
    }
    long read(const char *name, char *to, size_t room) override
    {
        char p[48];
        path(name, p);
        FILE *const f = fopen(p, "rb");
        if (!f) {
            return -1;
        }
        size_t got = fread(to, 1, room, f);
        char more;
        if (got == room && fread(&more, 1, 1, f) == 1) {
            got = room + 1;  // larger than it may be: not read at all
        }
        const bool bad = ferror(f);
        fclose(f);
        return bad ? -1 : static_cast<long>(got);
    }
    bool write(const char *name, const char *text, size_t len) override
    {
        char p[48];
        path(name, p);
        const bool ok = storage::make_folder("/fs/b") && storage::make_folder(kSetupFolder) && storage::save(p, text, len);
        if (!ok) {
            ESP_LOGE(TAG, "could not store %s", p);
        }
        return ok;
    }
    bool remove(const char *name) override
    {
        char p[48];
        path(name, p);
        return storage::drop(p);
    }
    bool in_use(setups::Name &name) override
    {
        if (!fetch("setup", name, 1, sizeof name)) {
            return false;
        }
        name[sizeof name - 1] = 0;
        return true;
    }
    bool keep_in_use(const char *name) override { return store("setup", name, strlen(name) + 1); }
} g_setup_files;

// Taken before g_lock and never inside it. The web server and the housekeeping task use the setups
Lock g_setup_lock;
setups::Setups *g_setups = nullptr;
Conductor::View *g_setup_view = nullptr;  // a copy, for the work outside g_lock
uint32_t g_setup_band = 0;                // what the band was when the setup was last applied

// Who is plugged in and who is in the band, for a sum that says when to apply the setup again
uint32_t band_sum(const Conductor::View &v)
{
    uint32_t sum = 2166136261u;
    const auto add = [&](const void *p, size_t n) {
        for (size_t i = 0; i < n; i++) {
            sum = (sum ^ static_cast<const uint8_t *>(p)[i]) * 16777619u;
        }
    };
    for (const auto &d : v.device) {
        add(&d.plugged, 1);
        if (d.plugged) {
            add(&d.vendor, 2);
            add(&d.product, 2);
            add(d.name, strnlen(d.name, sizeof d.name));
        }
    }
    for (const auto &u : v.unit) {
        add(&u.place, 1);
        if (u.place) {
            add(u.id, 6);
            add(&u.kind, 1);
            add(u.called, strnlen(u.called, sizeof u.called));
            add(u.name, strnlen(u.name, sizeof u.name));
        }
    }
    return sum;
}

// With g_setup_lock. What the setup in use asks of the devices, given to the band
void apply_setup(bool anyway)
{
    {
        Guard g(g_lock);
        g_band->view(*g_setup_view, now_us());
    }
    const uint32_t sum = band_sum(*g_setup_view);
    if (!anyway && sum == g_setup_band) {
        return;
    }
    g_setup_band = sum;
    devices::Setup plays[devices::kDevices];
    bool set[devices::kDevices];
    if (g_setups->apply(*g_setup_view, plays, set)) {
        with_band([&](Conductor &c) {
            for (int d = 0; d < devices::kDevices; d++) {
                // Another device in that slot meanwhile gets nothing of the one before. Its own
                // news brings the next apply
                if (set[d] && c.still(d, g_setup_view->device[d])) {
                    c.plays(d, plays[d], now_us());
                }
            }
            return 0;
        });
    }
    app::changed();
}

// Once the storage is up, and then whenever a device or an instrument comes or goes
void follow_setups()
{
    static bool started = false;
    static uint32_t news = 0;
    if (!started && storage::starting()) {
        return;
    }
    Guard g(g_setup_lock);
    if (!started) {
        started = true;
        const int64_t t = now_us();
        g_setups->start();
        ESP_LOGI(TAG, "setup in use: %s, read in %lld us", g_setups->ok() ? g_setups->in_use() : "none, the storage does not work",
                 static_cast<long long>(now_us() - t));
    }
    static int64_t store_at = 0;  // a change that could not be stored is tried again every 5 s
    if (g_setups->unstored() && now_us() >= store_at) {
        store_at = now_us() + 5000000;
        if (g_setups->store_again()) {
            app::changed();
        }
    }
    uint32_t now_news;
    {
        Guard b(g_lock);
        now_news = g_band->news();
    }
    const bool again = g_setups->changed_use();
    if (again || now_news != news) {
        news = now_news;
        static int64_t slowest = 0;
        const int64_t t = now_us();
        apply_setup(again);
        if (now_us() - t > slowest) {
            slowest = now_us() - t;
            ESP_LOGI(TAG, "setup applied in %lld us, the slowest so far", static_cast<long long>(slowest));
        }
    }
}

uint32_t fresh_number()
{
    uint32_t n = 0;
    while (n == 0) {
        n = esp_random();
    }
    return n;
}

}  // namespace

void start()
{
    g_monitor = xQueueCreate(64, sizeof(midi::Event));
    g_copy = make<Copies>(false);
    g_out = make<Outgoing>(false);
    g_setups = make<setups::Setups>(false, in_psram<setups::Setups::Room>(), g_setup_files);
    g_setup_view = make<Conductor::View>(false);
    g_band = make<Conductor>(true, *g_out, *make<Conductor::Rows>(false));

    if (!fetch("id", &g_id, sizeof g_id, sizeof g_id) || g_id == band::kNoBand) {
        g_id = fresh_number();
        store("id", &g_id, sizeof g_id);
    }
    const std::string name = wifi::hotspot_name();
    uint8_t address[6];
    ESP_ERROR_CHECK(esp_read_mac(address, ESP_MAC_WIFI_SOFTAP));
    g_band->begin(g_id, fresh_number(), address, name.c_str(), name.c_str(), 0);  // the channel follows before the first HERE
    static Conductor::Kept kept;
    static Conductor::More more;
    if (fetch("kept", &kept, sizeof kept, sizeof kept)) {
        if (!fetch("more", &more, sizeof more, sizeof more)) {
            more = {};
        }
        g_band->restore(kept, more);
    } else {
        kept = {};
    }
    static Conductor::Plays plays;
    if (fetch("plays", &plays, sizeof plays, sizeof plays)) {
        g_band->restore(plays);
    }
    g_kept = g_band->changes();
    if (!fetch("shelf", &g_shelf, sizeof g_shelf, sizeof g_shelf) || !g_shelf.good()) {
        g_shelf = Shelf();
    }
    take_over_knobs(kept);
    if (g_shelf.newest()) {  // to look at and change on the page until a keyboard is plugged in
        load_knobs(g_shelf.newest());
        memcpy(g_knobs_name, workroom()->name, sizeof g_knobs_name);
        g_knobs_name[sizeof g_knobs_name - 1] = 0;
    }
    g_save_when.start(g_band->changes() + g_book.serial, g_band->urgent());
    loops::start(*g_band, g_loop_gate);
    if (xTaskCreatePinnedToCore(run, "radio", 6144, nullptr, kPrioLinkRx, nullptr, kCoreMidi) != pdPASS) {
        ESP_LOGE(TAG, "the task of the radio did not start");
        status_light::error(INT32_MAX);
    }
}

void tick()
{
    follow_keyboard();
    follow_setups();
    loops::tick();
    bool due;
    {
        Guard g(g_lock);
        const int64_t now = now_us();
        due = g_save_when.due(now, g_band->changes() + g_book.serial, g_band->urgent(), g_band->playing(now));
    }
    if (due) {
        save_at_once();
    }
}

void save_at_once()
{
    save_band();
    save_knobs();
    loops::save_at_once();
}

bool in_use() { return g_in_use; }

bool move_to(uint8_t channel)
{
    return with_band([&](Conductor &c) { return c.move_to(channel, now_us()); });
}

bool playing()
{
    if (loops::playing()) {
        return true;  // also between two of their notes
    }
    Guard g(g_lock);
    return g_band->playing(now_us());
}

// For the page -----------------------------------------------------------------------------------------

void state_json(Json &j)
{
    static band_json::Book book;
    {
        Guard g(g_lock);
        g_band->view(g_copy->view, now_us());
        g_copy->knobs = g_band->knobs();
        book = g_book;
    }
    const wifi::Address a = wifi::hotspot_address();
    band_json::band(j, "band", g_copy->view, a.ip, a.mask);
    band_json::clock(j, "clock", g_copy->view);
    band_json::knobs_state(j, "midi", g_copy->knobs, book);
    j.obj("setups").num("serial", setups_serial()).end_obj();
    loops::state_json(j);
}

void knobs_json(Json &j)
{
    uint32_t serial;
    {
        Guard g(g_lock);
        g_copy->knobs = g_band->knobs();
        serial = g_book.serial;
    }
    band_json::knob_list(j, g_copy->knobs, serial);
}

void targets_json(Json &j) { band_json::targets(j); }

bool unit_json(Json &j, int place)
{
    int count = 0;
    uint32_t list = 0;
    uint8_t id[6];
    {
        Guard g(g_lock);
        const Conductor::Row *const rows = g_band->settings(place, count, list, id);
        if (!rows) {
            return false;
        }
        std::copy(rows, rows + count, g_copy->row);
    }
    band_json::settings(j, id, g_copy->row, count, list);
    return true;
}

uint32_t address_of(int place, const char *id)
{
    const wifi::Address a = wifi::hotspot_address();
    Guard g(g_lock);
    return band_json::address_of(*g_band, place, id, a.ip, a.mask);
}

void radio_json(Json &j)
{
    Conductor::Figures f[Conductor::kPlaces];
    int count;
    uint32_t bad;
    {
        Guard g(g_lock);
        count = g_band->figures(f, now_us());
        bad = g_band->bad_frames();
    }
    j.num("bad", bad).num("restarts", g_restarts.load());
    band_json::radio(j, "units", f, count);
}

int slowest_key_us() { return g_slowest; }
int key_wait_us() { return g_key_wait; }
int radio_hold_us() { return g_radio_hold; }

uint8_t take_notes()
{
    Guard g(g_lock);
    return g_band->take_notes();
}

const char *change_band(const cJSON *body)
{
    int d;
    devices::Setup s;
    if (!band_json::plays_of(body, d, s)) {
        return with_band([&](Conductor &c) { return band_json::change_band(c, body, now_us()); });
    }
    // What a device plays goes into the setup in use first, and is refused there if it does not fit
    Guard g(g_setup_lock);
    {
        Guard b(g_lock);
        g_band->view(*g_setup_view, now_us());
    }
    if (const char *problem = g_setups->change(*g_setup_view, d, s)) {
        return problem;
    }
    const char *const problem = with_band([&](Conductor &c) {
        return c.still(d, g_setup_view->device[d]) ? band_json::change_band(c, body, now_us())
                                                   : "Another device came in that place meanwhile. Try again";
    });
    if (problem) {
        g_setups->cancel();
        return problem;
    }
    app::changed();
    return g_setups->commit() ? nullptr : "It plays so now, but the setup could not be stored yet. The board tries again";
}

void setups_json(Json &j)
{
    Guard g(g_setup_lock);
    g_setups->json(j);
}

uint32_t setups_serial()
{
    Guard g(g_setup_lock);
    return g_setups->serial();
}

const char *change_setups(const cJSON *body)
{
    const cJSON *const what = cJSON_GetObjectItemCaseSensitive(body, "do");
    const cJSON *const name = cJSON_GetObjectItemCaseSensitive(body, "name");
    if (!cJSON_IsString(what) || !cJSON_IsString(name) || !setups::name_ok(name->valuestring)) {
        return "A name has 1 to 24 letters A to Z, digits, - and _";
    }
    Guard g(g_setup_lock);
    const char *problem = "The board does not know that";
    if (strcmp(what->valuestring, "use") == 0) {
        problem = g_setups->use(name->valuestring);
    } else if (strcmp(what->valuestring, "new") == 0) {
        problem = g_setups->make(name->valuestring);
    } else if (strcmp(what->valuestring, "delete") == 0) {
        problem = g_setups->drop(name->valuestring);
    }
    if (g_setups->changed_use()) {
        apply_setup(true);
    }
    app::changed();
    return problem;
}

const char *put_setup(const char *name, const char *text, size_t len, Json &mistakes)
{
    Guard g(g_setup_lock);
    const int64_t t = now_us();
    const char *const problem = g_setups->put(name, text, len);
    const int64_t put = now_us() - t;
    const notation::Mistakes &m = g_setups->refused();
    mistakes.arr("mistakes");
    for (int i = 0; problem && i < m.count && i < notation::kMostMistakes; i++) {
        mistakes.obj().num("line", m.list[i].line).str("what", clean_utf8(m.list[i].what, 80)).end_obj();
    }
    mistakes.end_arr().num("count", problem ? m.count : 0).num("putUs", put);
    if (g_setups->changed_use()) {
        const int64_t a = now_us();
        apply_setup(true);
        mistakes.num("applyUs", now_us() - a);
    }
    ESP_LOGI(TAG, "setup %s of %u bytes read and stored in %lld us", name ? name : "", static_cast<unsigned>(len), static_cast<long long>(put));
    app::changed();
    return problem;
}

size_t get_setup(const char *name, char *out, size_t room)
{
    Guard g(g_setup_lock);
    return g_setups->get(name, out, room);
}

const char *change_clock(const cJSON *body)
{
    int tempo = 0, beats = 0;  // as they were before
    const char *problem = with_band([&](Conductor &c) {
        tempo = c.clock().tempo();
        beats = c.clock().beats();
        return band_json::change_clock(c, body, now_us());
    });
    if (!problem) {
        loops::keep_clock(body, tempo, beats);  // after the lock of the band, which the loops take after their own
    }
    app::changed();
    return problem;
}

const char *change_knobs(const cJSON *body, int page)
{
    const char *problem = with_band([&](Conductor &c) { return band_json::change_knobs(c, g_book, body, page, now_us()); });
    app::changed();
    return problem;
}

}  // namespace stage

// What the keyboard and the web server ask for ------------------------------------------------------------

namespace midi {

using namespace stage;

void input(int who, const uint8_t *msg, int len, int64_t t0)
{
    const uint8_t status = len > 0 ? msg[0] : 0;
    if (who != kKeyboard || status < 0x80 || status >= 0xf0) {
        return;  // the page has no keys here
    }
    const bool note = (status & 0xf0) == 0x90 && len > 2 && (msg[2] & 127);
    int kind = -1;
    const int64_t asked = now_us();
    with_band([&](Conductor &c) {
        longest(g_key_wait, now_us() - asked);
        g_out->key_at = t0;
        c.key(msg, static_cast<size_t>(len), now_us(), t0);
        g_out->key_at = 0;
        kind = c.chosen_here() ? c.chosen_kind() : -1;
        return 0;
    });
    if (note && kind >= 0) {
        g_lit_kind = static_cast<uint8_t>(kind);
        g_lit_at = now_us();
    } else if (note) {
        status_light::note();  // it came in, but there is nobody to play it
    }
    const Event e = {0, status, static_cast<uint8_t>(len > 1 ? msg[1] & 127 : 0), static_cast<uint8_t>(len > 2 ? msg[2] & 127 : 0)};
    xQueueSend(g_monitor, &e, 0);  // a full monitor loses lines, never notes
}

void release(int who)
{
    const bool ended = with_band([&](Conductor &c) {
        if (who == kKeyboard) {
            c.let_go(now_us());
        }
        return g_book.gone(c.knobs(), who == kKeyboard ? kNobody : who);
    });
    if (ended) {
        app::changed();
    }
}

void stalled()
{
    with_band([](Conductor &c) {
        c.let_go(now_us());
        return 0;
    });
}

size_t drain(Event *out, size_t max)
{
    size_t n = 0;
    while (n < max && xQueueReceive(g_monitor, &out[n], 0) == pdTRUE) {
        n++;
    }
    return n;
}

}  // namespace midi
