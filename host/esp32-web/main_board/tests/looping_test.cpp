/*
 * looping_test.cpp
 * Description: the loops in the band: the real conductor, the real looper and the code of a real
 *              unit, over a radio that loses, repeats and delays. And how loops are kept
 * Status: complete for loops
 * Required: both.h, looping.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#include <map>
#include <memory>
#include <set>

#include "band_json.h"
#include "band_midi_file.h"
#include "both.h"
#include "looping.h"
#include "qsid_crc.h"

using knobs::Target;

namespace {

constexpr int64_t kBar = 2000000;  // four beats at 120

struct Gates {
    bool band = false, loops = false;
    struct Band : Looping::Gate {
        explicit Band(Gates &g) : all(g) {}
        void take() override { CHECK(!all.band), all.band = true; }
        void give(bool) override { all.band = false; }
        Gates &all;
    } of_band{*this};
    struct Loops : Looping::Gate {
        explicit Loops(Gates &g) : all(g) {}
        void take() override { CHECK(!all.band && !all.loops), all.loops = true; }  // never the other way round
        void give(bool) override
        {
            all.loops = false;
            if (then) {  // once, as if another task took its turn just now
                const std::function<void()> f = std::move(then);
                then = nullptr;
                f();
            }
        }
        std::function<void()> then;
        Gates &all;
    } of_loops{*this};
};

struct Disk : Looping::Files {
    explicit Disk(Gates &g) : gates(&g) {}
    Gates *gates;
    std::map<Bytes, Bytes> file;
    std::set<Bytes> later;  // files that are not there yet, while the others are
    bool ready = true, broken = false;
    int writes = 0;
    std::function<void(const uint8_t *id)> wrote;  // before it is stored
    Is read(const uint8_t id[6], uint8_t *to, size_t room, size_t &size) override
    {
        CHECK(!gates->band && !gates->loops);  // it takes long, and a note must not wait for it
        const auto f = file.find(Bytes(id, id + 6));
        const bool wait = !ready || later.count(Bytes(id, id + 6));
        if (wait || broken || f == file.end() || f->second.size() > room) {
            return wait ? Is::NotYet : broken ? Is::Broken : Is::None;
        }
        size = f->second.size();
        std::copy(f->second.begin(), f->second.end(), to);
        return Is::There;
    }
    bool write(const uint8_t id[6], const uint8_t *data, size_t size) override
    {
        CHECK(!gates->band && !gates->loops);
        writes++;
        if (wrote) {
            wrote(id);
        }
        if (!broken) {
            file[Bytes(id, id + 6)] = Bytes(data, data + size);
        }
        return !broken;
    }
};

// The songs kept on the board, in memory. With the gates checked, as the disk does it
struct Shelf : song_list::Store {
    explicit Shelf(Gates &g) : gates(&g) {}
    Gates *gates;
    std::map<std::string, Bytes> file;
    int saves = 0;
    size_t free = 8 << 20;
    bool broken = false;  // it says there is room, and can not store
    std::function<void()> saving;   // once, before a song is stored
    std::function<void()> reading;  // once, while a song is read
    Is read(const char *path, uint8_t *to, size_t room, size_t &size) override
    {
        CHECK(!gates->band && !gates->loops);
        const auto f = file.find(path);
        if (f == file.end()) {
            return Is::None;
        }
        size = std::min(room, f->second.size());
        std::copy(f->second.begin(), f->second.begin() + static_cast<long>(size), to);
        if (reading && strstr(path, ".mid")) {
            const std::function<void()> then = std::move(reading);
            reading = nullptr;
            then();
        }
        return Is::There;
    }
    bool save(const char *path, const void *data, size_t size) override
    {
        CHECK(!gates->band && !gates->loops);
        saves++;
        if (saving) {
            const std::function<void()> f = std::move(saving);
            saving = nullptr;
            f();
        }
        if (broken) {
            return false;
        }
        file[path] = Bytes(static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + size);
        return true;
    }
    bool drop(const char *path) override { return file.erase(path) == 1; }
    size_t free_bytes() override { return free; }
};

std::string hex(const uint8_t id[6])
{
    char text[13];
    snprintf(text, sizeof text, "%02X%02X%02X%02X%02X%02X", id[0], id[1], id[2], id[3], id[4], id[5]);
    return text;
}

struct Stage : Both {
    Gates gates;
    Disk disk{gates};
    Shelf shelf{gates};
    std::unique_ptr<Looping::Room> room;
    std::unique_ptr<Inbox> inbox;
    std::unique_ptr<Looping> loops;
    int64_t due = 0, keep_at = 0;
    bool woken = false;

    explicit Stage(bool two = false) : Both(two)
    {
        begin();
        each = [this] { step(); };
    }
    void begin()
    {
        loops.reset();
        room.reset(new Looping::Room());
        inbox.reset(new Inbox());
        main->listen(inbox.get());
        loops.reset(new Looping(*room, *main, *inbox, gates.of_loops, gates.of_band));
        loops->use_shelf(shelf);
        due = 0;
    }
    // As the task of the loops and the one that has time do it
    void step()
    {
        if (woken || now >= due) {
            woken = false;
            due = loops->run(now);
        }
        if (now >= keep_at) {
            keep_at = now + 100000;
            loops->keep(disk, now);
            loops->keep_copy(now);
        }
    }
    void key(uint8_t status, uint8_t d1, uint8_t d2)
    {
        play(status, d1, d2);
        woken = true;
    }
    void tap(uint8_t note, int ms, uint8_t velocity = 100)
    {
        key(0x90, note, velocity);
        pass(ms);
        key(0x80, note, 0);
    }
    // To that time in the bars of the band
    void until(double bar) { pass(static_cast<int>((zero + static_cast<int64_t>(bar * kBar) - now + 999) / 1000)); }
    int64_t zero = 0;  // when bar 0 is
    void begun(int first = 0)  // the bar the clock starts with, and a recording after the count-in
    {
        const band::Beat b = main->clock().message(now, 0);
        CHECK(b.running && b.number == 0);
        zero = static_cast<int64_t>(b.clock) - first * kBar;
    }

    // As the page does it, see loops.js
    uint32_t changed = 0;
    const char *ask(const std::string &what, const Unit *u = nullptr, int track = 0, const std::string &more = "", int slot = -1)
    {
        const uint32_t as_of = slot >= 0 ? changed_of(track, slot) : track >= 0 && track < band::kTracks ? shown(track).changed : 0;
        const std::string past = what == "undo" || what == "redo" ? ",\"past\":" + std::to_string((shown(), seen.past.changes)) : "";
        const std::string text = "{\"do\":\"" + what + "\"" + past + ",\"track\":" + std::to_string(track) + ",\"unit\":\"" + hex(u ? u->id : unit.id) +
                                 "\",\"changed\":" + std::to_string(as_of) + (slot >= 0 ? ",\"slot\":" + std::to_string(slot) : "") + more + "}";
        cJSON *const body = cJSON_Parse(text.c_str());
        CHECK(body != nullptr);
        const char *const wrong = loops->change(body, now, changed);
        cJSON_Delete(body);
        woken = true;
        return wrong;
    }
    const char *set(const std::string &options)
    {
        cJSON *const body = cJSON_Parse(("{\"do\":\"options\"," + options + "}").c_str());
        const char *const wrong = loops->change(body, now, changed);
        cJSON_Delete(body);
        return wrong;
    }
    const char *edit(const Unit &u, int track, const band::Edit &e, uint32_t as_of, int slot = 0, bool more = false, uint8_t song = 0)
    {
        uint8_t raw[loop_json::kEditHead + loop_json::kEditSize] = {static_cast<uint8_t>(track), static_cast<uint8_t>(slot), 1, 0};
        for (int i = 0; i < 4; i++) {
            raw[4 + i] = static_cast<uint8_t>(as_of >> (8 * i));
        }
        memcpy(raw + loop_json::kEditUnit, u.id, 6);
        raw[loop_json::kEditUnit + 6] = more;
        raw[loop_json::kEditSong] = song;
        raw[loop_json::kEditHead] = static_cast<uint8_t>(e.takes | e.puts << 1);
        band::put_event(e.out, raw + loop_json::kEditHead + 1);
        band::put_event(e.in, raw + loop_json::kEditHead + 9);
        woken = true;
        return loops->edit(raw, sizeof raw, now, changed);
    }
    uint32_t changed_of(int track, int slot)  // as the page has it with the pattern
    {
        static uint8_t raw[loop_json::kMostBytes];
        CHECK(loops->pattern(track, slot, raw, sizeof raw) >= 4);
        return raw[0] | raw[1] << 8 | raw[2] << 16 | static_cast<uint32_t>(raw[3]) << 24;
    }
    loop_json::View seen;
    const loop_json::View::Track &shown(int track = 0)
    {
        loops->look(seen, now);
        return seen.track[track];
    }
    const char *is(int track = 0)
    {
        static const char *const kStates[] = {"empty", "stopped", "waiting", "playing", "armed", "recording", "over", "taken"};
        return kStates[static_cast<int>(shown(track).state)];
    }
    std::vector<band::Event> notes(int track = 0, int slot = 0)
    {
        static uint8_t raw[loop_json::kMostBytes];
        const size_t size = loops->pattern(track, slot, raw, sizeof raw);
        std::vector<band::Event> all;
        for (size_t i = loop_json::kHead; i < size; i += band::kEventSize) {
            band::Event e;
            CHECK(band::get_event(raw + i, e));
            all.push_back(e);
        }
        return all;
    }
    band::Event first(int track = 0)
    {
        const std::vector<band::Event> all = notes(track);
        return all.empty() ? band::Event() : all[0];
    }
    void restart()  // the main board
    {
        Conductor::Kept kept;
        Conductor::More more;
        main->keep(kept, more);
        loops.reset();
        main_starts(static_cast<uint32_t>(now), &kept, more);
        begin();
    }
};

// What it heard last, nothing if it heard nothing, so that a bug that sends nothing fails by name
Bytes last(const Unit &u) { return u.all.empty() ? Bytes() : u.all.back(); }

int starts(const Unit &u, uint8_t note)
{
    return static_cast<int>(std::count_if(u.all.begin(), u.all.end(), [&](const Bytes &m) { return (m[0] & 0xf0) == 0x90 && m[1] == note && m[2]; }));
}
#define SAME(text, wanted) CHECK(strcmp(text, wanted) == 0)
#define SAYS(text, part) CHECK((text) && strstr(text, part))

// A held note of four bars on that unit, which plays from now on
void pad(Stage &s, const Unit &u, int track, uint8_t note)
{
    CHECK(!s.ask("length", &u, track, ",\"bars\":4"));
    const band::Edit e = {false, true, {}, band::make_note(0, 4 * 3840, note, 90)};
    CHECK(!s.edit(u, track, e, s.shown(track).changed));
    CHECK(!s.ask("play", &u, track));
}

// A second keyboard at the main board, as device d
void plug(Stage &s, int d)
{
    band::Keyboard k = {true, 0x0123, static_cast<uint16_t>(0x100 + d), {}};
    snprintf(k.name, sizeof k.name, "Example Keys %d", d);
    s.main->device(d, k, s.now);
}

void on(Stage &s, int d, uint8_t status, uint8_t d1, uint8_t d2)  // a key of device d
{
    const uint8_t msg[3] = {status, d1, d2};
    s.main->key(d, msg, sizeof msg, s.now);
    s.woken = true;
}

// Record is pressed for that track, four bars, and the clock is counted in
void recording(Stage &s, const Unit &u, int track)
{
    CHECK(!s.set("\"newBars\":4"));
    CHECK(!s.ask("record", &u, track, ",\"on\":true"));
    s.begun(1);
    s.until(1);
    s.pass(2);
    SAME(s.is(track), "recording");
}

void port_keys(Unit &u)
{
    u.abilities |= band::CAN_PORT;
    u.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(u.on_port.name, "Example Keys");
}

int64_t ticks(int ms) { return static_cast<int64_t>(ms) * 3840 * 1000 / kBar; }

void run_clock(Stage &s)
{
    s.main->clock().run(s.now);
    s.woken = true;
    s.begun();
}

}  // namespace

// Choose the SID, press Record, play four bars, it loops. Play over it, take that back, change a
// note on the page, mute it, play it yourself, stop it
TEST(somebody_plays_with_a_loop)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    SAME(s.is(), "empty");
    CHECK(!s.set("\"newBars\":4"));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    SAME(s.is(), "armed");
    s.begun(1);
    s.until(1);  // counted in
    s.pass(2);
    SAME(s.is(), "recording");
    for (int i = 0; i < 16; i++) {
        s.until(1 + i / 4.0 + 0.001);
        s.tap(static_cast<uint8_t>(60 + i), 100);
    }
    s.until(4.99);
    CHECK_EQ(s.unit.started, 16);
    CHECK_EQ(s.notes().size(), 16u);
    s.unit.all.clear();
    for (int i = 0; i < 16; i++) {  // and now by itself, the same at the same time
        s.until(5 + i / 4.0);
        s.pass(5);  // at once, not with the next tick of the band
        CHECK(s.unit.down[0][60 + i]);
        CHECK_EQ(s.unit.sounds(), 1);
        s.pass(150);
        CHECK_EQ(s.unit.sounds(), 0);
    }
    SAME(s.is(), "over");
    s.until(9.5);
    s.tap(40, 100);  // over what is there
    s.until(12.9);
    CHECK_EQ(s.notes().size(), 17u);
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":false"));
    s.until(13.55);
    CHECK_EQ(starts(s.unit, 40), 2);
    CHECK(!s.ask("undo"));
    CHECK_EQ(s.notes().size(), 16u);
    // A note of the page: an octave higher, on the number that undo gave for the loop it names
    band::Edit e = {true, true, s.first(), s.first()};
    e.in.a = 84;
    CHECK(!s.edit(s.unit, 0, e, s.changed));
    s.until(16.9);
    s.unit.all.clear();
    s.until(18);
    CHECK_EQ(starts(s.unit, 60), 0);
    CHECK_EQ(starts(s.unit, 84), 1);
    CHECK_EQ(starts(s.unit, 40), 0);
    CHECK(!s.ask("mute", nullptr, 0, ",\"on\":true"));
    s.pass(5);
    s.unit.all.clear();
    s.until(19);
    CHECK_EQ(s.unit.sounds(), 0);
    CHECK(s.unit.all.empty());
    CHECK(!s.ask("mute", nullptr, 0, ",\"on\":false"));
    s.until(19.9);
    CHECK(!s.unit.all.empty());
    CHECK(!s.ask("take", nullptr, 0, ",\"on\":true"));
    SAME(s.is(), "taken");
    s.pass(5);
    s.unit.all.clear();
    s.tap(90, 50);
    s.until(21);
    CHECK_EQ(s.unit.all.size(), 2u);  // only what he plays
    CHECK(!s.ask("take", nullptr, 0, ",\"on\":false"));
    s.until(22.5);
    CHECK(s.unit.all.size() > 5u);
    CHECK(!s.ask("stop"));
    s.until(23.1);
    s.unit.all.clear();
    s.until(26);
    CHECK(s.unit.all.empty());
    SAME(s.is(), "stopped");
    CHECK_EQ(s.unit.sounds(), 0);
}

// The review of c233895: a loop on the SID records what is played on the keyboard plugged into it,
// which the SID plays itself and which never comes back to it while that is played
TEST(a_loop_records_the_keyboard_on_its_instrument)
{
    Stage s;
    s.unit.abilities |= band::CAN_PORT;
    s.unit.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(s.unit.on_port.name, "Example Keys");
    if (!s.join()) {
        return;
    }
    s.pass(500);
    CHECK_EQ(s.unit.port_use, band::PORT_COPY);
    CHECK(!s.set("\"newBars\":4"));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    s.begun(1);
    s.until(1);  // counted in
    s.pass(2);
    SAME(s.is(), "recording");
    s.unit.all.clear();
    for (int i = 0; i < 4; i++) {
        s.until(1 + i + 0.001);
        s.unit.press(s.now, 0x90, static_cast<uint8_t>(60 + i), 100);
        s.woken = true;
        s.pass(100);
        s.unit.press(s.now, 0x80, static_cast<uint8_t>(60 + i), 0);
        s.woken = true;
    }
    s.until(4.99);
    CHECK_EQ(s.notes().size(), 4u);
    CHECK_EQ(starts(s.unit, 60), 0);  // it played them itself
    CHECK(s.unit.own[0][60] == false);
    s.until(5.5);
    CHECK_EQ(starts(s.unit, 60), 1);  // and now the loop
}

// The review of 4b29af8: a loop records a second keyboard at the main board just as the first
TEST(a_loop_records_a_second_device)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    plug(s, 1);
    recording(s, s.unit, 0);
    for (int i = 0; i < 4; i++) {
        s.until(1 + i + 0.001);
        on(s, 1, 0x90, static_cast<uint8_t>(60 + i), 100);
        s.pass(100);
        on(s, 1, 0x80, static_cast<uint8_t>(60 + i), 0);
    }
    s.until(4.99);
    const std::vector<band::Event> all = s.notes();
    CHECK_EQ(all.size(), 4u);
    for (size_t i = 0; i < all.size(); i++) {
        CHECK_EQ(all[i].a, 60 + i);
        CHECK(all[i].length < ticks(200));
    }
}

// The review of 4b29af8: the loop is on the one that is not chosen, and a split and a layer play it
TEST(a_loop_on_the_one_not_chosen_records_a_split_and_a_layer)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    recording(s, s.unit, 0);
    CHECK(s.main->choose(2, s.now) == Result::Ok);
    devices::Setup split = {};
    split.parts = 2;
    split.part[0] = {0, 59, 1, {}};
    memcpy(split.part[0].target[0].id, s.unit.id, 6);
    split.part[1] = {60, 127, 2, {}};
    split.part[1].target[0].chosen = 1;
    memcpy(split.part[1].target[1].id, s.unit.id, 6);
    split.part[1].target[1].transpose = 12;
    CHECK(s.main->plays(0, split, s.now) == Result::Ok);
    s.pass(50);
    SAME(s.is(0), "recording");
    s.until(1.001);
    s.tap(48, 100);  // the lower part, to the loop's instrument alone
    s.until(2.001);
    s.tap(64, 100);  // the upper part: the chosen one, and the loop's an octave up
    s.until(4.99);
    const std::vector<band::Event> all = s.notes();
    CHECK_EQ(all.size(), 2u);
    CHECK(all.size() == 2 && all[0].a == 48 && all[1].a == 76);
    CHECK(s.notes(1).empty());
    CHECK_EQ(starts(s.other, 64), 1);
}

// The review of 4b29af8: the pedal and the wheel of the keyboard on the instrument's own port go
// into its loop, and so does the end of a key when that keyboard is pulled out
TEST(a_loop_records_the_wheels_and_the_pulled_out_keyboard_of_its_instrument)
{
    Stage s;
    port_keys(s.unit);
    if (!s.join()) {
        return;
    }
    s.pass(500);
    CHECK_EQ(s.unit.port_use, band::PORT_COPY);
    recording(s, s.unit, 0);
    s.until(1.001);
    s.unit.press(s.now, 0xb0, 64, 127);
    s.unit.press(s.now, 0xe0, 0, 80);
    s.unit.press(s.now, 0x90, 60, 100);
    s.woken = true;
    s.pass(300);
    s.unit.on_port = {};  // pulled out with the key down
    s.woken = true;
    s.pass(400);
    s.until(4.99);
    bool pedal = false, bend = false;
    int keys = 0;
    for (const band::Event &e : s.notes()) {
        pedal |= e.kind == band::EVENT_CONTROL && e.a == 64 && e.b == 127;
        bend |= e.kind == band::EVENT_BEND && e.b == 80;
        if (e.kind == band::EVENT_NOTE && e.a == 60) {
            keys++;
            CHECK(e.length < ticks(1000));  // not until the end of the recording
        }
    }
    CHECK(pedal);
    CHECK(bend);
    CHECK_EQ(keys, 1);
}

// The review of 4b29af8: two keyboards on one note are two starts and one end, the end of the
// last key, as the instrument hears them. Also when one of them is on the instrument's own port,
// and whichever lets go first
TEST(two_keys_on_one_note_end_in_the_loop_with_the_last)
{
    for (int round = 0; round < 4; round++) {
        const bool own = round & 1, second_first = round & 2;
        Stage s;
        if (own) {
            port_keys(s.unit);
        }
        if (!s.join()) {
            return;
        }
        s.pass(500);
        if (!own) {
            plug(s, 1);
        }
        recording(s, s.unit, 0);
        s.until(1.001);
        const auto second = [&](uint8_t status, uint8_t velocity) {
            if (own) {
                s.unit.press(s.now, status, 60, velocity);
                s.woken = true;
            } else {
                on(s, 1, status, 60, velocity);
            }
        };
        second(0x90, 100);
        s.pass(50);
        s.key(0x90, 60, 100);
        s.pass(100);
        // One lets go, the other key holds it
        if (second_first) {
            second(0x80, 0);
        } else {
            s.key(0x80, 60, 0);
        }
        s.pass(300);
        if (second_first) {
            s.key(0x80, 60, 0);
        } else {
            second(0x80, 0);
        }
        s.until(4.99);
        const std::vector<band::Event> all = s.notes();
        CHECK_EQ(all.size(), 2u);
        if (all.size() == 2) {
            const int64_t from = all[0].at, to = all[1].at + all[1].length;
            CHECK(to - from >= ticks(420) && to - from <= ticks(480));
        }
    }
}

// The first key is beat 1, and starts the clock. It was pressed before the task of the loops heard
// of it, and that does not show
TEST(the_first_key_starts_the_band)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    CHECK(!s.set("\"firstKey\":true,\"newBars\":1"));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    s.pass(3000);
    SAME(s.is(), "armed");
    CHECK(!s.main->clock().running());
    const uint8_t down[3] = {0x95, 60, 100}, up[3] = {0x85, 60, 0};
    const int64_t pressed = s.now;
    s.main->key(down, 3, s.now, pressed);
    s.due = s.now + 7000;  // the task of the loops is late
    s.pass(100);
    s.main->key(up, 3, s.now, s.now);
    s.woken = true;
    s.pass(2);
    s.begun();
    CHECK_EQ(s.zero, pressed);
    s.until(1.02);
    CHECK_EQ(s.notes().size(), 1u);
    CHECK_EQ(s.first().at, 0);
    CHECK(s.unit.down[5][60]);  // on the channel it was played on
    CHECK_EQ(s.unit.sounds(), 1);
    s.until(1.2);
    CHECK_EQ(s.unit.sounds(), 0);
    CHECK_EQ(s.unit.started, 2);
}

// A finger and a loop on the same key, the same pedal and the same wheel
TEST(what_one_holds_the_other_does_not_end)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    const uint8_t *const id = s.unit.id;
    const auto loop = [&](uint8_t a, uint8_t b, uint8_t c) {
        const uint8_t msg[3] = {a, b, c};
        s.main->loop(1, id, msg, s.now);
        s.main->send_loops(s.now);
        s.pass(20);
    };
    const auto finger = [&](uint8_t a, uint8_t b, uint8_t c) {
        s.play(a, b, c);
        s.pass(20);
    };
    loop(0x90, 60, 90);
    finger(0x90, 60, 100);
    CHECK_EQ(s.unit.started, 2);
    loop(0x80, 60, 0);
    CHECK(s.unit.down[0][60]);
    finger(0x80, 60, 0);
    CHECK_EQ(s.unit.sounds(), 0);
    finger(0x90, 60, 100);
    loop(0x90, 60, 90);
    finger(0x80, 60, 0);
    CHECK(s.unit.down[0][60]);
    finger(0x90, 61, 100);
    loop(0x80, 60, 0);
    CHECK(!s.unit.down[0][60] && s.unit.down[0][61]);
    finger(0x80, 61, 0);

    finger(0xb0, 64, 127);
    loop(0xb0, 64, 127);
    finger(0xb0, 64, 0);
    CHECK_EQ(s.unit.controller[0][64], 127);
    loop(0xb0, 64, 0);
    CHECK_EQ(s.unit.controller[0][64], 0);
    loop(0xb0, 64, 127);
    finger(0xb0, 64, 100);
    loop(0xb0, 64, 0);
    CHECK(s.unit.controller[0][64] >= 64);
    finger(0xb0, 64, 0);
    CHECK_EQ(s.unit.controller[0][64], 0);

    loop(0xb0, 1, 33);
    finger(0xb0, 1, 99);
    CHECK_EQ(s.unit.controller[0][1], 99);
    finger(0xb0, 1, 0);
    CHECK_EQ(s.unit.controller[0][1], 33);
    finger(0xb0, 1, 50);
    loop(0xb0, 1, 0);
    CHECK_EQ(s.unit.controller[0][1], 50);
    loop(0xe0, 5, 70);
    finger(0xe0, 0, 100);
    finger(0xe0, 0, 64);
    CHECK(last(s.unit) == (Bytes{0xe0, 5, 70}));
    loop(0xd0, 44, 0);
    finger(0xd0, 99, 0);
    finger(0xd0, 0, 0);
    const Bytes pressure = last(s.unit);
    CHECK(pressure.size() >= 2 && pressure[0] == 0xd0 && pressure[1] == 44);
    // Away from the keyboard: the finger lets go of everything, the loop does not
    finger(0x90, 70, 100);
    loop(0x90, 72, 90);
    const int gones = s.unit.gones, rests = s.unit.rests;
    s.main->let_go(s.now);
    s.pass(50);
    CHECK_EQ(s.unit.sounds(), 1);
    CHECK(s.unit.down[0][72]);
    CHECK_EQ(s.unit.controller[0][1], 0);
    CHECK(s.unit.gones == gones && s.unit.rests == rests);
    CHECK(!s.main->keys_held());
    CHECK(s.main->playing(s.now));
    s.main->panic(s.now);
    s.pass(50);
    CHECK_EQ(s.unit.sounds(), 0);
}

// The keyboard goes to the other instrument in the middle of a loop, with keys down
TEST(a_loop_plays_on_when_another_is_chosen)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    pad(s, s.unit, 0, 50);
    run_clock(s);
    s.until(0.5);
    CHECK(s.unit.down[0][50]);
    const int rests = s.unit.rests;
    s.key(0x90, 60, 100);
    s.key(0x90, 50, 100);  // the one the loop holds
    s.key(0xb0, 64, 127);
    s.pass(100);
    CHECK_EQ(s.unit.sounds(), 2);
    CHECK(s.main->choose(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(100);
    CHECK_EQ(s.unit.sounds(), 1);
    CHECK(s.unit.down[0][50]);
    CHECK_EQ(s.unit.controller[0][64], 0);
    s.key(0x80, 60, 0);
    s.key(0x90, 64, 100);
    s.pass(100);
    CHECK_EQ(s.other.sounds(), 1);
    CHECK_EQ(s.unit.sounds(), 1);
    s.until(3.9);
    CHECK_EQ(s.unit.rests, rests);
    CHECK(s.unit.down[0][50]);
    s.until(4.1);
    CHECK_EQ(starts(s.unit, 50), 3);  // loop, finger, loop
    s.main->clock().stop();
    s.woken = true;
    s.pass(50);
    CHECK_EQ(s.unit.sounds(), 0);
    CHECK_EQ(s.other.sounds(), 1);
}

// What is held when the keyboard goes elsewhere ends there in the recording too
TEST(a_recording_ends_what_the_fingers_held)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    CHECK(!s.set("\"newBars\":2"));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    s.begun(1);
    s.until(1.25);
    s.key(0x90, 60, 100);
    s.key(0xb0, 64, 127);
    s.until(1.5);
    CHECK(s.main->choose(2, s.now) == Result::Ok);
    s.woken = true;
    s.until(2.9);
    const std::vector<band::Event> is = s.notes();
    CHECK_EQ(is.size(), 3u);
    for (const band::Event &e : is) {
        CHECK(e.at >= 950 && e.at < 2000);
        CHECK(e.kind != band::EVENT_NOTE || (e.length > 900 && e.length < 1000));
    }
    CHECK_EQ(std::count_if(is.begin(), is.end(), [](const band::Event &e) { return e.kind == band::EVENT_CONTROL && e.b == 0; }), 1);
}

// The review of e638b75: a key held on the port of the instrument that records sounds there
// itself. Choosing another instrument does not take it away, so its end still reaches the take
TEST(a_key_on_the_port_ends_in_the_take_when_another_is_chosen)
{
    Stage s(true);
    s.unit.abilities |= band::CAN_PORT;
    s.unit.on_port = {true, 0x0abc, 0x0def, {}};
    strcpy(s.unit.on_port.name, "Example Keys");
    if (!s.join()) {
        return;
    }
    s.pass(500);
    CHECK_EQ(s.unit.port_use, band::PORT_COPY);
    CHECK(!s.set("\"newBars\":2"));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    s.begun(1);
    s.until(1.25);
    s.unit.press(s.now, 0x90, 60, 100);
    s.woken = true;
    s.until(1.5);
    CHECK(s.main->choose(2, s.now) == Result::Ok);
    s.woken = true;
    s.until(1.75);
    s.unit.press(s.now, 0x80, 60, 0);
    s.woken = true;
    s.until(2.9);
    const std::vector<band::Event> is = s.notes();
    const auto note = std::find_if(is.begin(), is.end(), [](const band::Event &e) { return e.kind == band::EVENT_NOTE; });
    CHECK(note != is.end());
    if (note != is.end() && !CHECK(note->length > ticks(900) && note->length < ticks(1100))) {
        printf("    length %d\n", static_cast<int>(note->length));
    }
}

// The review of e638b75: all notes off and all sound off end the keys in the take as well, as
// the looper itself does not end notes on them
TEST(all_notes_off_ends_the_keys_in_the_take)
{
    for (const uint8_t cc : {120, 123}) {
        Stage s;
        if (!s.join()) {
            return;
        }
        CHECK(!s.set("\"newBars\":2"));
        CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
        s.begun(1);
        s.until(1.25);
        s.key(0x90, 60, 100);
        s.until(1.5);
        s.key(0xb0, cc, 0);
        s.until(1.75);
        s.key(0x80, 60, 0);  // ends nothing any more
        s.until(2.9);
        const std::vector<band::Event> is = s.notes();
        const long notes = std::count_if(is.begin(), is.end(), [](const band::Event &e) { return e.kind == band::EVENT_NOTE; });
        CHECK_EQ(notes, 1);
        for (const band::Event &e : is) {
            if (e.kind == band::EVENT_NOTE && !CHECK(e.length > ticks(400) && e.length < ticks(600))) {
                printf("    cc %d: length %d\n", cc, static_cast<int>(e.length));
            }
        }
    }
}

// The same for a key on the port of the instrument that records, which it plays itself
TEST(all_notes_off_on_the_port_ends_the_keys_in_the_take)
{
    for (const uint8_t cc : {120, 123}) {
        Stage s(true);
        s.unit.abilities |= band::CAN_PORT;
        s.unit.on_port = {true, 0x0abc, 0x0def, {}};
        strcpy(s.unit.on_port.name, "Example Keys");
        if (!s.join()) {
            return;
        }
        s.pass(500);
        CHECK_EQ(s.unit.port_use, band::PORT_COPY);
        CHECK(!s.set("\"newBars\":2"));
        CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
        s.begun(1);
        s.until(1.25);
        s.unit.press(s.now, 0x90, 60, 100);
        s.woken = true;
        s.until(1.5);
        s.unit.press(s.now, 0xb0, cc, 0);
        s.woken = true;
        s.until(1.75);
        s.unit.press(s.now, 0x80, 60, 0);  // ends nothing any more
        s.woken = true;
        s.until(2.9);
        const std::vector<band::Event> is = s.notes();
        const long notes = std::count_if(is.begin(), is.end(), [](const band::Event &e) { return e.kind == band::EVENT_NOTE; });
        CHECK_EQ(notes, 1);
        for (const band::Event &e : is) {
            if (e.kind == band::EVENT_NOTE && !CHECK(e.length > ticks(400) && e.length < ticks(600))) {
                printf("    cc %d: length %d\n", cc, static_cast<int>(e.length));
            }
        }
    }
}

TEST(a_real_unit_that_drops_out_gets_its_loop_back)
{
    for (const bool off : {false, true}) {
        for (const bool chosen : {true, false}) {
            Stage s(true);
            if (!s.join()) {
                return;
            }
            CHECK(s.main->choose(chosen ? 1 : 2, s.now) == Result::Ok);
            pad(s, s.unit, 0, 50);
            run_clock(s);
            s.until(0.3);
            CHECK(s.unit.down[0][50]);
            if (off) {
                s.unit.on = false;
            } else {
                s.unit.deaf = true;
            }
            s.pass(600);
            if (off) {
                s.unit_starts(s.unit);
                s.unit.on = true;
            } else {
                CHECK(!s.unit.down[0][50]);  // it has let go by itself
                s.unit.deaf = false;
            }
            s.until(2.5);
            CHECK(s.unit.down[0][50]);
            CHECK_EQ(s.unit.sounds(), 1);
            s.until(3.9);
            CHECK(s.unit.down[0][50]);
            CHECK(!s.ask("cut"));
            s.pass(50);
            CHECK_EQ(s.unit.sounds(), 0);
        }
    }
}

// Two loops and a player, over a radio that loses a fifth. At the end nothing sounds
TEST(nothing_hangs_with_loops_over_a_bad_radio)
{
    for (int round = 0; round < 12; round++) {
        Stage s(true);
        if (!s.join()) {
            return;
        }
        s.random = test::Random(static_cast<uint32_t>(round + 1));
        run_clock(s);
        for (int track = 0; track < 2; track++) {
            const Unit &u = track ? s.other : s.unit;
            for (int i = 0; i < 24; i++) {
                const band::Edit e = {false, true, {}, band::make_note(s.random.below(3840), 60 + s.random.below(2000), static_cast<uint8_t>(48 + s.random.below(12)), 90)};
                CHECK(!s.edit(u, track, e, s.shown(track).changed));
            }
            CHECK(!s.ask("play", &u, track));
        }
        bad_radio(s);
        s.unit.started = s.other.started = 0;
        bool down[128] = {};
        for (int i = 0; i < 400; i++) {
            const uint8_t note = static_cast<uint8_t>(48 + s.random.below(12));
            down[note] = !down[note];
            s.key(down[note] ? 0x90 : 0x80, note, down[note] ? 100 : 0);
            if (s.random.below(20) == 0) {
                s.key(0xb0, 64, s.random.below(2) ? 127 : 0);
            }
            if (s.random.below(40) == 0) {
                s.main->choose(3 - s.main->chosen(), s.now);
                memset(down, 0, sizeof down);
            }
            s.pass(5 + static_cast<int>(s.random.below(60)));
        }
        CHECK(s.unit.started > 100 && s.other.started > 100);
        for (int track = 0; track < 2; track++) {
            CHECK(!s.ask("stop", track ? &s.other : &s.unit, track));
        }
        for (int n = 0; n < 128; n++) {
            if (down[n]) {
                s.key(0x80, static_cast<uint8_t>(n), 0);
            }
        }
        s.key(0xb0, 64, 0);
        s.pass(3500);
        CHECK_EQ(s.unit.sounds(), 0);
        CHECK_EQ(s.other.sounds(), 0);
        CHECK_EQ(s.unit.controller[0][64], 0);
        CHECK_EQ(s.other.controller[0][64], 0);
    }
}

// Bars dragged from the loop of one instrument to that of another: both have to be there, and
// both are stored
TEST(bars_go_to_another_instrument)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    const auto move = [&](const Unit *to_unit, int to, const std::string &id) {
        const std::string more = ",\"from\":0,\"bars\":1,\"toTrack\":" + std::to_string(to) + ",\"to\":0,\"copy\":true,\"toUnit\":\"" +
                                 (to_unit ? hex(to_unit->id) : id) + "\",\"toChanged\":" + std::to_string(s.shown(to).changed);
        return s.ask("moveBars", &s.unit, 0, more);
    };
    SAYS(move(&s.unit, 1, ""), "not at this place");  // the instrument there is another one
    SAYS(move(nullptr, 1, "0102"), "makes no sense");
    SAYS(move(nullptr, 5, "000000000000"), "not at this place");  // nobody there
    CHECK(s.notes(1).empty());
    const int writes = s.disk.writes;
    CHECK(!move(&s.other, 1, ""));
    CHECK_EQ(s.notes(1).size(), 1u);
    CHECK_EQ(s.first(1).a, 50);
    CHECK_EQ(s.first(1).at, 0);
    CHECK_EQ(s.shown(1).bars, 1);
    s.pass(3000);
    CHECK(s.disk.writes > writes);
    CHECK_EQ(s.disk.file.count(Bytes(s.other.id, s.other.id + 6)), 1u);
    CHECK(!s.ask("undo"));
    CHECK(s.notes(1).empty());
    CHECK_EQ(s.notes(0).size(), 1u);
}

// They go with the instrument, wherever it has its place, and not with the place
TEST(loops_belong_to_the_instrument)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 70);
    CHECK(!s.ask("sound", nullptr, 0, ",\"voices\":2,\"early\":-30"));
    run_clock(s);
    s.until(0.5);
    CHECK(s.unit.down[0][50]);
    CHECK(s.main->remove(1, s.now) == Result::Ok);  // a moment after the last change
    s.woken = true;
    s.pass(300);
    CHECK(s.notes(0).empty());
    CHECK_EQ(s.disk.file.count(Bytes(s.unit.id, s.unit.id + 6)), 1u);
    CHECK(s.other.down[0][70]);  // the other one notices nothing
    SAYS(s.ask("play", &s.unit, 0), "not at this place");
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    s.unit_starts(s.unit);
    s.unit_starts(s.other);
    s.pass(1500);
    // Now they come the other way round
    CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
    s.pass(1500);
    CHECK(s.main->add(s.unit.id, s.now) == Result::Ok);
    s.pass(2500);
    uint8_t id[6];
    CHECK(s.main->who(1, id) && memcmp(id, s.other.id, 6) == 0);
    CHECK(s.main->who(2, id) && memcmp(id, s.unit.id, 6) == 0);
    CHECK_EQ(s.notes(1).size(), 1u);
    CHECK_EQ(s.first(1).a, 50);
    CHECK_EQ(s.notes(0).size(), 1u);
    CHECK_EQ(s.first(0).a, 70);
    CHECK_EQ(s.shown(1).bars, 4);
    CHECK_EQ(s.shown(1).voices, 2);
    CHECK_EQ(s.shown(1).early, -30000);
    CHECK_EQ(s.seen.past.undos, 0);
    SAME(s.is(1), "stopped");
    SAYS(s.ask("clear", &s.other, 1), "not at this place");  // a page that has not noticed
    CHECK_EQ(s.notes(1).size(), 1u);
    CHECK(!s.shown(2).there && s.shown(1).there);
    s.unit.all.clear();
    CHECK(!s.ask("play", &s.unit, 1));
    s.pass(8500);
    CHECK(starts(s.unit, 50) >= 1);
}

// A lead-in of the bars picked, and a retry that throws the take away and records again at the
// same bar of the loop. The metronome is the page's, the board keeps the switch. Both are kept
TEST(a_lead_in_and_a_retry)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    CHECK(!s.set("\"leadIn\":2,\"metronome\":true,\"newBars\":1"));
    CHECK_EQ(s.shown().changed, 0u);
    CHECK(s.seen.lead_in == 2 && s.seen.metronome);
    SAYS(s.set("\"leadIn\":5"), "no sense");
    SAYS(s.set("\"leadIn\":0"), "no sense");
    SAYS(s.set("\"metronome\":1"), "no sense");
    SAYS(s.ask("record", nullptr, 0, ",\"on\":true,\"lead\":1"), "no sense");
    s.shown();
    CHECK(s.seen.lead_in == 2 && s.seen.metronome);
    SAYS(s.ask("retry"), "Nothing is recorded");  // nothing records
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true,\"lead\":true"));
    s.begun(2);  // the clock starts, and the take after two bars of it
    s.pass(5);
    SAME(s.is(), "armed");
    CHECK(s.shown().lead == 2 && !s.shown().key && s.shown().origin == 0);
    SAYS(s.ask("retry"), "Nothing is recorded");  // not during the lead-in
    s.until(2.1);
    SAME(s.is(), "recording");
    s.tap(60, 100);
    s.until(2.6);
    CHECK_EQ(s.notes().size(), 1u);
    CHECK(!s.ask("retry"));
    CHECK(s.notes().empty());  // the take is thrown away
    // Again after a lead-in of two bars from the next bar line, at the same bar of the loop
    SAME(s.is(), "armed");
    CHECK(s.shown().lead == 2 && s.shown().origin == 3 * 3840);
    s.until(5.1);
    SAME(s.is(), "recording");
    s.tap(62, 100);
    s.until(6.3);
    CHECK_EQ(s.notes().size(), 1u);
    CHECK_EQ(s.first().a, 62);
    s.shown();
    CHECK_EQ(s.seen.past.undos, 1);  // the take and its retry are one step
    CHECK(!s.ask("undo"));
    s.pass(10);
    CHECK(s.notes().empty());
    s.pass(3000);
    s.restart();
    s.pass(3000);
    s.shown();
    CHECK(s.seen.lead_in == 2 && s.seen.metronome && s.seen.new_bars == 1);
}

// One that comes to a place right after another has gone, faster than the storage
TEST(one_comes_right_after_another_has_gone)
{
    Stage s(true);
    s.pass(1500);
    CHECK(s.main->add(s.unit.id, s.now) == Result::Ok);
    s.pass(1500);
    pad(s, s.unit, 0, 50);
    s.keep_at = INT64_MAX;
    CHECK(s.main->remove(1, s.now) == Result::Ok);
    s.woken = true;
    s.pass(1);
    SAME(s.is(), "stopped");  // at once, while it is still being stored
    CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
    uint8_t id[6];
    CHECK(s.main->who(1, id) && memcmp(id, s.other.id, 6) == 0);
    s.woken = true;
    s.pass(1500);
    CHECK(s.ask("record", &s.other, 0, ",\"on\":true") != nullptr);
    s.keep_at = 0;
    s.pass(1000);
    CHECK(s.notes().empty());
    CHECK(!s.ask("clear", &s.other, 0));
    s.pass(15000);
    const Bytes &f = s.disk.file[Bytes(s.unit.id, s.unit.id + 6)];
    CHECK_EQ(f.size(), Looping::kFileHead + Looping::kPatternHead + band::kEventSize + Looping::kFileEnd);
}

TEST(loops_survive_a_restart)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    CHECK(!s.set("\"firstKey\":true,\"newBars\":8,\"leadIn\":2,\"stay\":false"));
    s.pass(200);
    const int writes = s.disk.writes;
    pad(s, s.unit, 0, 50);
    s.pass(1500);
    CHECK_EQ(s.disk.writes, writes);  // not with every change
    s.pass(1000);
    CHECK_EQ(s.disk.writes, writes + 1);
    s.pass(20000);
    CHECK_EQ(s.disk.writes, writes + 1);  // and not again
    s.restart();
    s.pass(3000);
    CHECK(s.here());
    CHECK_EQ(s.notes().size(), 1u);
    SAME(s.is(), "stopped");
    CHECK(s.seen.new_bars == 8 && s.seen.lead_in == 2 && !s.seen.stay && s.seen.first_key && s.seen.kept);
    CHECK_EQ(s.disk.writes, writes + 1);
    CHECK(!s.ask("play"));
    run_clock(s);
    s.until(0.1);
    CHECK(s.unit.down[0][50]);
    // Changed all the time it is stored too, at the latest after ten seconds
    for (int i = 0; i < 11; i++) {
        const band::Edit e = {false, true, {}, band::make_note(static_cast<uint32_t>(7 + i * 20), 10, 99, 90)};
        CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
        s.pass(1000);
    }
    CHECK_EQ(s.disk.writes, writes + 2);
    // And before a restart that was asked for, at once
    CHECK(!s.ask("clear"));
    s.loops->keep(s.disk, s.now, true);
    CHECK_EQ(s.disk.writes, writes + 3);
}

TEST(loops_without_a_place_to_keep_them)
{
    Stage s;
    s.disk.ready = false;  // the first start, when it takes a while to prepare it
    if (!s.join()) {
        return;
    }
    CHECK(!s.shown().ready);
    SAYS(s.ask("record", nullptr, 0, ",\"on\":true"), "still being read");
    s.key(0x90, 60, 100);
    s.pass(100);
    CHECK_EQ(s.unit.sounds(), 1);  // playing needs none of it
    s.key(0x80, 60, 0);
    s.disk.ready = true;
    s.disk.broken = true;
    s.pass(200);
    CHECK(s.shown().ready);
    CHECK(!s.seen.kept);
    pad(s, s.unit, 0, 50);
    s.pass(2500);
    const int tried = s.disk.writes;
    CHECK(tried > 0 && !s.disk.file.count(Bytes(s.unit.id, s.unit.id + 6)));
    s.pass(5000);
    CHECK_EQ(s.disk.writes, tried);
    s.disk.broken = false;
    s.pass(6000);
    CHECK(s.disk.file.count(Bytes(s.unit.id, s.unit.id + 6)) == 1);
    s.shown();
    CHECK(s.seen.kept);
    s.disk.ready = false;  // and after a start, before the storage is there
    s.restart();
    s.pass(3000);
    CHECK(!s.shown().ready && s.notes().empty());
    s.disk.ready = true;
    s.pass(500);
    CHECK(s.shown().ready);
    CHECK_EQ(s.notes().size(), 1u);
    s.pass(3000);
    const Bytes name(s.unit.id, s.unit.id + 6);
    CHECK_EQ(s.disk.file[name].size(), Looping::kFileHead + Looping::kPatternHead + band::kEventSize + Looping::kFileEnd);
    s.disk.later.insert(name);  // only that of the instrument is late
    s.restart();
    s.pass(3000);
    CHECK(!s.shown().ready && s.notes().empty());
    s.disk.later.clear();
    s.pass(500);
    CHECK_EQ(s.notes().size(), 1u);
}

// Whatever is in the file, it is safe, and what is stored next can be read
TEST(any_file_can_be_read)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    for (int i = 0; i < 40; i++) {
        const band::Edit e = {false, true, {}, band::make_note(static_cast<uint32_t>(i * 300), 100, static_cast<uint8_t>(40 + i), 90)};
        CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    }
    s.pass(2500);
    const Bytes name(s.unit.id, s.unit.id + 6), good = s.disk.file[name];
    const auto load = [&](Bytes f, bool right_sum) {
        if (right_sum && f.size() >= 4) {
            const uint32_t sum = qsid::crc32(f.data(), f.size() - 4);
            for (size_t i = 0; i < 4; i++) {
                f[f.size() - 4 + i] = static_cast<uint8_t>(sum >> (8 * i));
            }
        }
        s.disk.file[name] = f;
        s.begin();
        s.loops->run(s.now);
        s.loops->keep(s.disk, s.now);
        const loop_json::View::Track &is = s.shown();
        CHECK(is.ready);
        CHECK(is.bars >= 1 && is.bars <= band::kMaxPatternBars);
        CHECK(is.early >= -500000 && is.early <= 500000);
        CHECK(is.voices <= band::Part::kSounding);
        const std::vector<band::Event> all = s.notes();
        for (const band::Event &e : all) {
            CHECK(band::is_good(e));
        }
        return static_cast<int>(all.size());
    };
    CHECK_EQ(load(good, false), 41);
    Bytes bad = good;
    bad[60] ^= 1;
    CHECK_EQ(load(bad, false), 0);  // the sum is wrong
    bad = good;
    bad[5] ^= 1;
    CHECK_EQ(load(bad, true), 0);  // of another instrument
    bad = good;
    bad[Looping::kFileHead + 1] = 0;
    CHECK_EQ(load(bad, true), 0);  // a loop of no bars
    bad[Looping::kFileHead + 1] = band::kMaxPatternBars + 1;
    CHECK_EQ(load(bad, true), 0);
    bad = good;
    bad[Looping::kFileHead + Looping::kPatternHead + 7] |= 0x80;  // a bit that means nothing yet
    CHECK_EQ(load(bad, true), 40);
    test::Random random(5);
    for (int i = 0; i < 1500; i++) {
        bad = good;
        for (uint32_t n = 1 + random.below(4); n; n--) {
            bad[random.below(2) ? random.below(static_cast<uint32_t>(bad.size())) : 10 + random.below(14)] = random.byte();
        }
        if (random.below(3) == 0) {
            bad.resize(random.below(static_cast<uint32_t>(bad.size() + 1)));
        }
        load(bad, true);
    }
    s.disk.file[Bytes(6)] = {'Q', 'L', 'O', '1', 200, 200, 1, 1, 0, 0, 0, 0};
    const uint32_t sum = qsid::crc32(s.disk.file[Bytes(6)].data(), 8);
    for (size_t i = 0; i < 4; i++) {
        s.disk.file[Bytes(6)][8 + i] = static_cast<uint8_t>(sum >> (8 * i));
    }
    CHECK_EQ(load(good, true), 41);
    CHECK(s.seen.lead_in >= 1 && s.seen.lead_in <= 4 && s.seen.new_bars <= band::kMaxPatternBars && !s.seen.metronome);
    s.disk.file[Bytes(6)] = {'Q', 'L', 'O', '2', 2, 8, 1, 1, 200, 0, 0, 0, 0};  // and those of now
    const uint32_t now = qsid::crc32(s.disk.file[Bytes(6)].data(), 9);
    for (size_t i = 0; i < 4; i++) {
        s.disk.file[Bytes(6)][9 + i] = static_cast<uint8_t>(now >> (8 * i));
    }
    CHECK_EQ(load(good, true), 41);
    CHECK_EQ(s.seen.lead_in, 1);  // none of it is taken
    s.disk.file[Bytes(6)][8] = 3;
    const uint32_t right = qsid::crc32(s.disk.file[Bytes(6)].data(), 9);
    for (size_t i = 0; i < 4; i++) {
        s.disk.file[Bytes(6)][9 + i] = static_cast<uint8_t>(right >> (8 * i));
    }
    CHECK_EQ(load(good, true), 41);
    CHECK(s.seen.lead_in == 2 && s.seen.new_bars == 8 && !s.seen.metronome);  // the count-in of before is the lead-in
    s.disk.file[Bytes(6)][3] = '3';  // and those of now, with the metronome in place of the click
    for (const uint8_t on : {1, 2}) {
        s.disk.file[Bytes(6)][8] = on;
        const uint32_t three = qsid::crc32(s.disk.file[Bytes(6)].data(), 9);
        for (size_t i = 0; i < 4; i++) {
            s.disk.file[Bytes(6)][9 + i] = static_cast<uint8_t>(three >> (8 * i));
        }
        CHECK_EQ(load(good, true), 41);
        CHECK(on == 1 ? s.seen.metronome && s.seen.lead_in == 2 : !s.seen.metronome && s.seen.lead_in == 1);  // 2 is not taken
    }
    s.disk.file[Bytes(6)][8] = 1;
    for (const uint8_t lead : {5, 0}) {  // a lead-in of 1 to 4 bars only, or nothing of the file is taken
        s.disk.file[Bytes(6)][4] = lead;
        const uint32_t three = qsid::crc32(s.disk.file[Bytes(6)].data(), 9);
        for (size_t i = 0; i < 4; i++) {
            s.disk.file[Bytes(6)][9 + i] = static_cast<uint8_t>(three >> (8 * i));
        }
        CHECK_EQ(load(good, true), 41);
        CHECK(!s.seen.metronome && s.seen.lead_in == 1 && s.seen.new_bars == 4);
    }
}

// A lot of keys, while the task of the loops does not get to look at them
TEST(a_full_inbox_never_loses_an_end)
{
    test::Random random(9);
    std::unique_ptr<Inbox> box(new Inbox());
    std::vector<Inbox::Item> got(Inbox::kRoom);
    bool down[128] = {}, pedal = false, heard[128] = {}, heard_pedal = false;
    int full = 0;
    for (int round = 0; round < 2000; round++) {
        for (uint32_t i = random.below(300); i; i--) {
            const int note = static_cast<int>(random.below(128));
            const uint32_t what = random.below(10);
            uint8_t msg[3] = {0xb0, 74, static_cast<uint8_t>(random.byte() & 127)};
            if (what < 6) {
                down[note] = !down[note];
                msg[0] = down[note] ? 0x90 : 0x80;
                msg[1] = static_cast<uint8_t>(note);
                msg[2] = down[note] ? 100 : 0;
            } else if (what == 6) {
                pedal = !pedal;
                msg[1] = 64;
                msg[2] = pedal ? 127 : 0;
            }
            box->key(1, msg, 5);
        }
        for (int n = 0; n < 128; n++) {  // all let go
            if (down[n]) {
                const uint8_t msg[3] = {0x80, static_cast<uint8_t>(n), 0};
                box->key(1, msg, 5);
                down[n] = false;
            }
        }
        const int n = box->take(got.data());
        CHECK(n <= Inbox::kRoom);
        full += n > Inbox::kRoom - Inbox::kSpare;
        for (int i = 0; i < n; i++) {
            const uint8_t *const m = got[static_cast<size_t>(i)].msg;
            if (m[0] == 0x90) {
                heard[m[1]] = true;
            } else if (m[0] == 0x80) {
                CHECK(heard[m[1]]);
                heard[m[1]] = false;
            } else if (m[1] == 64) {
                heard_pedal = m[2];
            }
        }
        CHECK(std::none_of(std::begin(heard), std::end(heard), [](bool h) { return h; }));
    }
    CHECK(full > 100 && box->dropped() > 100);
    const uint8_t up[3] = {0xb0, 64, 0};
    box->key(1, up, 5);
    const int n = box->take(got.data());
    heard_pedal = !(n == 1 && got[0].msg[2] == 0);
    CHECK(!heard_pedal);
}

TEST(pads_work_the_loops)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    const auto map = [&](Target t, uint8_t cc, const Unit *u) {
        knobs::Knob k = {};
        k.source = mapping::Source::Controller;
        k.number = cc;
        k.target = t;
        if (u) {
            memcpy(k.unit, u->id, 6);
        }
        CHECK(s.main->knobs().add(k, false) == knobs::Added::Ok);
    };
    const auto press = [&](uint8_t cc) {
        s.key(0xb0, cc, 127);
        s.key(0xb0, cc, 0);
        s.pass(20);
    };
    map(Target::LoopRecord, 20, nullptr);
    map(Target::LoopStop, 21, nullptr);
    map(Target::LoopMute, 22, nullptr);
    map(Target::LoopTake, 23, nullptr);
    map(Target::LoopUndo, 24, nullptr);
    map(Target::LoopRecord, 30, &s.other);
    map(Target::LoopMute, 31, &s.other);
    map(Target::LoopTake, 32, &s.other);
    CHECK(!s.set("\"newBars\":1"));
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    press(20);
    SAME(s.is(0), "armed");
    s.begun(1);
    s.until(1.2);
    s.tap(60, 100);
    s.until(2.1);
    SAME(s.is(0), "over");
    press(20);
    SAME(s.is(0), "playing");
    CHECK_EQ(s.notes(0).size(), 1u);  // the pads are not in it
    press(22);
    CHECK(s.shown(0).mute);
    press(22);
    CHECK(!s.shown(0).mute);
    press(23);
    SAME(s.is(0), "taken");
    press(23);
    SAME(s.is(0), "playing");
    press(21);
    s.until(3.1);
    SAME(s.is(0), "stopped");
    press(21);
    s.until(4.1);
    SAME(s.is(0), "playing");
    press(24);  // undo is of the whole song: the newest step was the mute that was taken off
    CHECK(s.shown(0).mute);
    press(24);
    CHECK(!s.shown(0).mute);
    press(24);
    CHECK(s.notes(0).empty());
    // One that names an instrument works whoever is played. To record it you have to play it
    press(31);
    CHECK(s.shown(1).mute && !s.shown(0).mute);
    press(31);
    CHECK_EQ(s.main->chosen(), 1);
    press(30);
    CHECK_EQ(s.main->chosen(), 2);
    s.until(5.2);
    s.tap(64, 100);
    s.until(6.1);
    press(30);
    CHECK_EQ(s.notes(1).size(), 1u);
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    press(32);
    CHECK_EQ(s.main->chosen(), 2);
    SAME(s.is(1), "taken");
    s.main->panic(s.now);
    s.woken = true;
    s.pass(20);
    SAME(s.is(1), "stopped");
}

// On the page the row that is recorded need not be the one that is played
TEST(recording_chooses_the_instrument)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    CHECK(!s.set("\"newBars\":1"));
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    CHECK(!s.ask("record", &s.other, 1, ",\"on\":true"));
    CHECK_EQ(s.main->chosen(), 2);
    s.begun(1);
    s.until(1.2);
    s.tap(60, 100);
    s.until(2.1);
    CHECK_EQ(s.notes(1).size(), 1u);
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    CHECK(!s.ask("record", &s.other, 1, ",\"on\":false"));
    CHECK(!s.ask("mute", &s.other, 1, ",\"on\":true"));
    CHECK_EQ(s.main->chosen(), 1);
    CHECK(!s.ask("take", &s.other, 1, ",\"on\":true"));
    CHECK_EQ(s.main->chosen(), 2);
    SAYS(s.ask("mute", &s.unit, 1, ",\"on\":true"), "not at this place");
    SAYS(s.ask("mute", &s.unit, 9, ",\"on\":true"), "not at this place");
    SAYS(s.ask("mute", &s.unit, -1, ",\"on\":true"), "not at this place");
}

// Twice as fast, and what the page hears of it
TEST(loops_follow_the_clock_of_the_band)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    const band::Edit e = {false, true, {}, band::make_note(960, 100, 60, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    CHECK(!s.ask("play"));
    run_clock(s);
    s.until(10);
    CHECK_EQ(starts(s.unit, 60), 10);
    s.main->clock().set_tempo(24000, s.now);
    s.woken = true;
    s.unit.all.clear();
    s.pass(10000);
    CHECK_EQ(starts(s.unit, 60), 10);
    CHECK(s.loops->latest_us() <= 1000);
}

// A state shows at once. Notes that come in while it records are told four times a second
// The keys of the chosen one end in the loops too when it is removed, so that the inbox does not
// keep room for ends that never come
TEST(the_keys_of_one_that_is_removed_end_in_the_loops)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    for (uint8_t n = 40; n < 60; n++) {
        s.key(0x90, n, 100);
    }
    s.pass(20);
    CHECK(s.main->remove(1, s.now) == Result::Ok);
    for (uint8_t n = 40; n < 60; n++) {
        s.key(0x80, n, 0);
    }
    s.pass(20);
    CHECK(s.main->choose(2, s.now) == Result::Ok);
    s.pass(20);
    const uint32_t before = s.inbox->dropped();
    for (uint8_t n = 60; n < 124; n++) {  // before the task of the loops takes any
        s.play(0x90, n, 100);
    }
    CHECK_EQ(s.inbox->dropped() - before, 64u - (Inbox::kRoom - Inbox::kSpare) / 2);
}

// A unit comes back after a silence and the message that gives it its loop back gets lost. Meanwhile
// the keyboard goes to another one. It must still get it again
TEST(a_loop_comes_back_also_when_another_is_chosen_meanwhile)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.delay = 1;
    int midi = -1;  // counts the MIDI to the unit from 0 on
    bool choose = false;
    s.loses = [&](const Unit &u, const Bytes &frame) {
        if (midi >= 0 && &u == &s.unit && frame.size() > 3 && frame[3] == band::MSG_MIDI && ++midi == 2) {
            choose = true;
            return 100;  // the first gets there, and this one, which it causes, not
        }
        return s.lost;
    };
    s.each = [&] {
        s.step();
        if (choose) {  // before it is known that the message got lost
            choose = false;
            CHECK(s.main->choose(2, s.now) == Result::Ok);
        }
    };
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    pad(s, s.unit, 0, 50);
    run_clock(s);
    s.until(0.3);
    CHECK(s.unit.down[0][50]);
    s.unit.deaf = true;
    s.pass(600);
    CHECK(!s.unit.down[0][50]);  // it has let go by itself
    s.unit.deaf = false;
    midi = 0;
    s.until(1.5);
    CHECK(midi >= 2);
    CHECK(s.unit.down[0][50]);
    CHECK_EQ(s.unit.sounds(), 1);
}

// The player holds a key that a loop holds too. When the unit comes back it gets it once
TEST(a_key_of_the_player_and_a_loop_comes_back_once)
{
    for (const bool off : {false, true}) {
        Stage s(true);
        if (!s.join()) {
            return;
        }
        CHECK(s.main->choose(1, s.now) == Result::Ok);
        pad(s, s.unit, 0, 50);
        run_clock(s);
        s.until(0.3);
        s.key(0x90, 50, 100);
        s.pass(50);
        CHECK(s.unit.down[0][50]);
        if (off) {
            s.unit.on = false;
        } else {
            s.unit.deaf = true;
        }
        s.pass(600);
        s.unit.all.clear();
        if (off) {
            s.unit_starts(s.unit);
            s.unit.on = true;
        } else {
            s.unit.deaf = false;
        }
        s.until(2.5);
        CHECK(s.unit.down[0][50]);
        CHECK_EQ(starts(s.unit, 50), 1);
        s.key(0x80, 50, 0);
        s.until(3.9);
        CHECK(s.unit.down[0][50]);  // the loop holds it on
    }
}

TEST(the_page_is_told_at_a_measured_pace)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    CHECK(s.loops->news(s.now));
    CHECK(!s.loops->news(s.now));
    CHECK(!s.ask("mute", nullptr, 0, ",\"on\":true"));
    CHECK(s.loops->news(s.now));
    CHECK(!s.loops->news(s.now));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    s.begun(1);
    s.until(1.05);
    s.loops->news(s.now);
    int told = 0;
    for (int i = 0; i < 100; i++) {  // two seconds
        s.tap(static_cast<uint8_t>(40 + i % 40), 10);
        s.pass(10);
        told += s.loops->news(s.now);
    }
    CHECK(told >= 6 && told <= 9);
    s.pass(300);
    s.loops->news(s.now);
    s.pass(300);
    CHECK(!s.loops->news(s.now));
}

// The twin of a_key_pressed_as_a_drop_ends_is_struck_once for the loops: a note of a loop that
// starts just before the instrument is back is struck once
TEST(a_loop_note_as_a_drop_ends_is_struck_once)
{
    for (const int drop : {400, 1000}) {
        for (int before = 0; before <= 120; before += 20) {
            Stage s;
            if (!s.join()) {
                return;
            }
            CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":4"));
            band::Edit e = {false, true, {}, band::make_note(0, 4 * 3840, 50, 90)};  // so that it has missed some
            CHECK(!s.edit(s.unit, 0, e, s.shown(0).changed));
            e.in = band::make_note(3840, 3 * 3840 - 100, 55, 90);
            CHECK(!s.edit(s.unit, 0, e, s.shown(0).changed));
            CHECK(!s.ask("play", &s.unit, 0));
            run_clock(s);
            s.until(1 - (drop - before) / 2000.0);
            s.unit.deaf = true;
            s.until(1 + before / 2000.0);
            s.unit.deaf = false;
            s.until(2.5);
            CHECK(s.unit.down[0][55]);
            CHECK(s.unit.down[0][50]);
            CHECK_EQ(starts(s.unit, 55), 1);
            CHECK(!s.ask("stop", &s.unit, 0));
            s.until(4.2);
            CHECK_EQ(s.unit.sounds(), 0);
        }
    }
}

// All sound off from the player ends the notes of the loops there too, so none comes back after
// a drop. The loop strikes them again when it starts over
TEST(all_sound_off_ends_the_notes_of_the_loops_for_good)
{
    for (const uint8_t cc : {120, 123}) {
        Stage s;
        if (!s.join()) {
            return;
        }
        pad(s, s.unit, 0, 50);
        run_clock(s);
        s.until(0.3);
        CHECK(s.unit.down[0][50]);
        s.key(0xb0, cc, 0);
        s.pass(50);
        CHECK(!s.unit.down[0][50]);
        s.unit.deaf = true;
        s.pass(100);
        s.key(0x90, 60, 100);  // lost, so it is given again, with what else is held
        s.pass(500);
        s.unit.deaf = false;
        s.until(3.9);
        CHECK(s.unit.down[0][60]);
        s.key(0x80, 60, 0);
        CHECK(!s.unit.down[0][50]);
        CHECK_EQ(starts(s.unit, 50), 1);
        s.until(4.2);
        CHECK(s.unit.down[0][50]);
    }
}

// An instrument comes at another place while its loops are still being stored from where it was:
// they are read there only once they are stored, with all that changed at the end
TEST(loops_that_move_are_read_once_they_are_stored)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    s.pass(3000);
    CHECK(s.main->remove(2, s.now) == Result::Ok);  // the other place is free
    s.woken = true;
    s.pass(3000);
    band::Edit e = {false, true, {}, band::make_note(100, 200, 55, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.shown(0).changed));
    bool once = false;
    s.disk.wrote = [&](const uint8_t *id) {
        if (once || memcmp(id, s.unit.id, 6) != 0) {
            return;
        }
        once = true;
        // As if writing took long. Meanwhile one more note, and the instrument goes and comes back
        // at the other place, while the one that was not there takes its own
        s.keep_at = INT64_MAX;
        band::Edit last = {false, true, {}, band::make_note(300, 200, 57, 90)};
        CHECK(!s.edit(s.unit, 0, last, s.shown(0).changed));
        CHECK(s.main->remove(1, s.now) == Result::Ok);
        s.woken = true;
        s.pass(12000);
        s.unit_starts(s.unit);
        s.unit_starts(s.other);
        s.pass(1500);
        CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
        s.pass(1500);
        CHECK(s.main->add(s.unit.id, s.now) == Result::Ok);
        s.pass(2500);
        uint8_t at_2[6];
        CHECK(s.main->who(2, at_2) && memcmp(at_2, s.unit.id, 6) == 0);
        s.keep_at = s.now;
    };
    s.pass(5000);
    CHECK(once);
    s.pass(3000);
    std::set<int> keys;
    for (const band::Event &n : s.notes(1)) {
        keys.insert(n.a);
    }
    CHECK(keys == std::set<int>({50, 55, 57}));
}

// A song as a MIDI file ------------------------------------------------------------------

namespace {

double number_in(const std::string &json, const char *path0, int index = -1, const char *path1 = nullptr);
int g_serial = -1;  // of the last offer, for a load that names none

// As the web server does it, see web_band.inc
Bytes save_song(Stage &s, int64_t date)
{
    const size_t size = s.loops->write_song(date, s.now);
    s.woken = true;
    return Bytes(s.loops->song_written(), s.loops->song_written() + size);
}
const char *open_song(Stage &s, const Bytes &file, std::string &offer)
{
    std::copy(file.begin(), file.end(), s.loops->song_file());
    Json j;
    const char *const problem = s.loops->open_song(file.size(), s.now, j);
    offer = j.text();
    if (!problem) {
        g_serial = static_cast<int>(number_in(offer, "serial"));
    }
    return problem;
}
const char *load_song(Stage &s, std::string text, std::string &left)
{
    if (text.find("serial") == std::string::npos && text.size() > 1 && text[0] == '{') {
        text.insert(1, "\"serial\":" + std::to_string(g_serial) + (text == "{}" ? "" : ","));
    }
    cJSON *const body = cJSON_Parse(text.c_str());
    CHECK(body != nullptr);
    Json j;
    const char *const problem = s.loops->load_song(body, s.now, j);
    cJSON_Delete(body);
    left = j.text();
    s.woken = true;
    return problem;
}
const char *song(Stage &s, const std::string &more)
{
    cJSON *const body = cJSON_Parse(("{\"do\":\"song\"" + more + "}").c_str());
    CHECK(body != nullptr);
    uint32_t changed = 7;
    const char *const problem = s.loops->change(body, s.now, changed);
    cJSON_Delete(body);
    CHECK_EQ(changed, 0u);
    s.woken = true;
    return problem;
}
bool has(const Bytes &b, const char *text)
{
    return std::search(b.begin(), b.end(), text, text + strlen(text)) != b.end();
}
double number_in(const std::string &json, const char *path0, int index, const char *path1)
{
    cJSON *const all = cJSON_Parse(json.c_str());
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(all, path0);
    if (index >= 0) {
        v = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(v, index), path1);
    }
    const double n = cJSON_IsNumber(v) ? v->valuedouble : cJSON_IsBool(v) ? cJSON_IsTrue(v) : -999;
    cJSON_Delete(all);
    return n;
}

// A type 1 file as another program writes it: 480 in a beat, a bass on channel 1 and a kit on 10
Bytes foreign_song(int bars)
{
    Bytes f = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1, 0, 3, 0x01, 0xE0};
    const auto chunk = [&](const Bytes &events) {
        const Bytes head = {'M', 'T', 'r', 'k', 0, 0, static_cast<uint8_t>((events.size() + 4) >> 8), static_cast<uint8_t>(events.size() + 4)};
        f.insert(f.end(), head.begin(), head.end());
        f.insert(f.end(), events.begin(), events.end());
        f.insert(f.end(), {0, 0xFF, 0x2F, 0});
    };
    chunk({0, 0xFF, 0x03, 4, 'J', 'a', 'm', '!', 0, 0xFF, 0x51, 3, 0x07, 0xA1, 0x20});
    Bytes bass = {0, 0xFF, 0x03, 4, 'B', 'a', 's', 's'}, kit = {0, 0xFF, 0x03, 3, 'K', 'i', 't'};
    for (int beat = 0; beat < bars * 4; beat++) {  // a quarter note on each beat, 480 ticks
        if (beat) {
            bass.push_back(0x78);  // the rest of the beat before
            kit.insert(kit.end(), {0x83, 0x00});
        } else {
            bass.push_back(0);
            kit.push_back(0);
        }
        bass.insert(bass.end(), {0x90, 40, 90, 0x82, 0x68, 0x80, 40, 0});  // 360 ticks long
        kit.insert(kit.end(), {0x99, 36, 100, 0x60, 0x89, 36, 0});
    }
    chunk(bass);
    chunk(kit);
    return f;
}

}  // namespace

// Saved as a MIDI file, with the names of the instruments, and loaded again as it was. The loops
// stop when it is loaded, and are stored for each instrument as usual
TEST(a_song_goes_out_and_comes_back_as_a_midi_file)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 70);
    run_clock(s);
    s.until(0.5);
    CHECK(s.unit.down[0][50] && s.other.down[0][70]);
    const Bytes file = save_song(s, 1767225600);
    CHECK(file.size() > 14 && memcmp(file.data(), "MThd", 4) == 0);
    CHECK(has(file, "SID") && has(file, "SID 2"));  // as the main board calls them
    s.until(1.5);
    CHECK(s.unit.down[0][50]);  // nothing stopped for it
    CHECK(!s.ask("clear", &s.unit, 0));
    CHECK(!s.ask("clear", &s.other, 1));
    s.pass(100);
    CHECK(s.notes(0).empty() && s.notes(1).empty());
    std::string offer, left;
    CHECK(!open_song(s, file, offer));
    CHECK_EQ(number_in(offer, "ours"), 1);
    CHECK_EQ(number_in(offer, "changed"), 0);
    CHECK(!load_song(s, "{}", left));
    CHECK_EQ(number_in(left, "notes"), 0);
    CHECK_EQ(s.notes(0).size(), 1u);
    CHECK_EQ(s.first(0).a, 50);
    CHECK_EQ(s.notes(1).size(), 1u);
    CHECK_EQ(s.first(1).a, 70);
    SAYS(load_song(s, "{}", left), "Send the file first");  // once
    s.pass(3000);
    CHECK(s.disk.file.count(Bytes(s.unit.id, s.unit.id + 6)) == 1);
    CHECK(s.disk.file.count(Bytes(s.other.id, s.other.id + 6)) == 1);
    // The same file again is the same file, but for the date that was not given
    s.pass(5000);
    const Bytes again = save_song(s, 0);
    CHECK(again == file);
    SAYS(song(s, ",\"play\":0"), "no order of scenes");
    s.loops->look(s.seen, s.now);
    CHECK(!s.seen.song.playing && s.seen.song.entries == 0);
}

// Fetching the file changes nothing on the board: not the song, and not a file that was sent
// and is not loaded yet. Another site can make a browser fetch it, without the header of the page
TEST(a_download_changes_nothing)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    s.pass(100);
    const Bytes first = save_song(s, 1767225600);
    const Bytes second = save_song(s, 0);
    CHECK(first != second);  // the date was only for the first one
    CHECK(save_song(s, 0) == second);
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(4), offer));
    save_song(s, 1767225600);
    CHECK(!load_song(s, "{\"to\":[1,0]}", left));  // the file that was sent, not the one fetched
    s.loops->look(s.seen, s.now);
    CHECK(strcmp(s.seen.song.title, "Jam!") == 0);
    CHECK(s.seen.song.entries > 0);
}

// Two people send a file each. Neither loads the file of the other
TEST(a_song_is_loaded_by_its_serial)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    std::string mine, theirs, left;
    CHECK(!open_song(s, foreign_song(4), mine));
    CHECK(!open_song(s, foreign_song(8), theirs));
    const int a = static_cast<int>(number_in(mine, "serial")), b = static_cast<int>(number_in(theirs, "serial"));
    CHECK(a != b);
    SAYS(load_song(s, "{\"serial\":" + std::to_string(a) + ",\"to\":[1,0]}", left), "another file");
    SAYS(load_song(s, "{\"serial\":\"1\",\"to\":[1,0]}", left), "makes no sense");
    CHECK(!load_song(s, "{\"serial\":" + std::to_string(b) + ",\"to\":[1,0]}", left));
    s.loops->look(s.seen, s.now);
    CHECK_EQ(s.seen.song.bars, 8);
}

// A part goes only to an instrument that is in the band now
TEST(a_song_goes_only_to_instruments_that_are_there)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(4), offer));
    for (const char *nowhere : {"{\"to\":[5,0]}", "{\"to\":[1,7]}", "{\"to\":[11]}"}) {
        SAYS(load_song(s, nowhere, left), "not in the band");
    }
    CHECK_EQ(s.notes(0).size(), 1u);  // nothing was taken
    CHECK(!load_song(s, "{\"to\":[1,-1]}", left));
    CHECK_EQ(number_in(left, "parts"), 1);
}

// The page hears of a song that is renamed, or that moves on to its next entry
const char *shelf(Stage &s, const std::string &body, std::string *name);  // below, with the shelf

TEST(the_page_hears_what_the_song_does)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.loops->news(s.now);
    CHECK(!s.loops->news(s.now));
    CHECK(!song(s, ",\"title\":\"Other\""));
    CHECK(s.loops->news(s.now));
    CHECK(!s.loops->news(s.now));
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})", nullptr));
    s.loops->news(s.now);
    CHECK(!s.loops->news(s.now));
    CHECK(!shelf(s, R"({"do":"rename","name":"Jam","to":"Blues"})", nullptr));  // no step of undo, only the title tells
    CHECK(s.loops->news(s.now));
    CHECK(!s.loops->news(s.now));
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(8), offer));
    CHECK(!load_song(s, "{\"to\":[-1,-1]}", left));  // silent, so that only the entry tells
    CHECK(s.loops->news(s.now));
    CHECK(!song(s, ",\"play\":0"));
    CHECK(s.loops->news(s.now));
    run_clock(s);
    int entry = -1, told = 0;
    for (int i = 0; i < 1000 && entry < 1; i++) {  // 4 bars of 2 s
        s.pass(20);
        s.loops->look(s.seen, s.now);
        const bool news = s.loops->news(s.now);
        if (s.seen.song.entry != entry) {
            told += news;
            entry = s.seen.song.entry;
        }
    }
    CHECK_EQ(entry, 1);
    CHECK_EQ(told, 2);  // when it began, and when it moved on
}

// A file from another program: what is in it, which part goes where, and it plays as a song
TEST(a_midi_file_from_elsewhere_plays_on_the_instruments)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(8), offer));
    CHECK_EQ(number_in(offer, "ours"), 0);
    CHECK_EQ(number_in(offer, "tempo"), 12000);
    CHECK_EQ(number_in(offer, "bars"), 8);
    CHECK_EQ(number_in(offer, "parts", 0, "channel"), 1);
    CHECK_EQ(number_in(offer, "parts", 0, "notes"), 32);
    CHECK_EQ(number_in(offer, "parts", 1, "channel"), 10);
    CHECK(number_in(offer, "parts", 0, "to") >= 0);  // there are instruments, so it goes somewhere
    CHECK(!load_song(s, "{\"to\":[1,0]}", left));
    CHECK_EQ(number_in(left, "notes"), 0);
    s.pass(100);
    CHECK(!s.unit.down[0][50]);  // what played has stopped
    s.loops->look(s.seen, s.now);
    CHECK(s.seen.song.entries > 0 && !s.seen.song.playing);
    CHECK(strcmp(s.seen.song.title, "Jam!") == 0);
    SAYS(song(s, ",\"play\":" + std::to_string(s.seen.song.entries)), "makes no sense");
    CHECK(!song(s, ",\"play\":0"));
    run_clock(s);
    s.unit.all.clear();
    s.other.all.clear();
    s.until(2);
    CHECK_EQ(starts(s.other, 40), 8);  // the bass on the second
    CHECK_EQ(starts(s.unit, 36), 8);   // the kit on the first
    CHECK_EQ(starts(s.unit, 50), 0);
    s.loops->look(s.seen, s.now);
    CHECK(s.seen.song.playing && s.seen.song.entry >= 0);
    CHECK(!song(s, ",\"stop\":true"));
    s.until(2.99);
    s.unit.all.clear();
    s.other.all.clear();
    s.until(5);
    CHECK(s.unit.all.empty() && s.other.all.empty());
    CHECK_EQ(s.unit.sounds() + s.other.sounds(), 0);
    s.loops->look(s.seen, s.now);
    CHECK(!s.seen.song.playing && s.seen.song.entry == -1);
    CHECK(!song(s, ",\"title\":\"Another\""));
    s.loops->look(s.seen, s.now);
    CHECK(strcmp(s.seen.song.title, "Another") == 0);
}

// Whatever comes in, nothing breaks, and what is wrong is said before anything is stopped
TEST(a_hostile_midi_file_changes_nothing)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    run_clock(s);
    std::string offer, left;
    CHECK(open_song(s, Bytes(), offer) != nullptr);
    Json ignored;
    CHECK(s.loops->open_song(band::kMostFile + 1, s.now, ignored) != nullptr);
    test::Random random(5);
    const Bytes good = foreign_song(4);
    for (int i = 0; i < 300; i++) {
        Bytes bad = good;
        if (i % 3 == 0) {
            bad.resize(random.below(static_cast<uint32_t>(good.size())));
        }
        for (int k = 0; k < 1 + i % 8; k++) {
            if (!bad.empty()) {
                bad[random.below(static_cast<uint32_t>(bad.size()))] ^= static_cast<uint8_t>(1 + random.below(255));
            }
        }
        if (bad.empty() || open_song(s, bad, offer)) {
            SAYS(load_song(s, "{\"to\":[0]}", left), "Send the file first");
        }
    }
    CHECK(open_song(s, Bytes(good.begin(), good.begin() + 30), offer) != nullptr);
    SAYS(load_song(s, "{\"to\":[0]}", left), "Send the file first");
    CHECK(!open_song(s, good, offer));
    for (const char *wrong : {"{}", "{\"to\":5}", "{\"to\":[0,0,0]}", "{\"to\":[12]}", "{\"to\":[-2]}", "{\"to\":[0.5]}",
                              "{\"to\":[\"0\"]}", "{\"to\":[0],\"programs\":1}"}) {
        SAYS(load_song(s, wrong, left), "makes no sense");
    }
    s.until(4.5);
    CHECK(s.unit.down[0][50]);  // still playing, nothing was taken
    CHECK_EQ(s.notes(0).size(), 1u);
    s.loops->song_file();  // a new file is on its way
    SAYS(load_song(s, "{\"to\":[0,1]}", left), "Send the file first");
    for (const char *wrong : {"", ",\"play\":-1", ",\"play\":\"0\"", ",\"stop\":false", ",\"title\":5"}) {
        CHECK(song(s, wrong) != nullptr);
    }
    CHECK(s.unit.down[0][50]);
}

// A song that is loaded takes the place of all loops: what sounds ends, the song before is left,
// and slots that the file does not use are empty
TEST(a_song_takes_the_place_of_all_loops)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 60);
    const Bytes file = save_song(s, 0);  // that loop in slot 0 and nothing else
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(8), offer));
    CHECK(!load_song(s, "{\"to\":[-1,-1]}", left));  // only its order of scenes
    CHECK(!song(s, ",\"play\":0"));
    CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":4", 3));
    const band::Edit e = {false, true, {}, band::make_note(0, 4 * 3840, 50, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.changed_of(0, 3), 3));
    run_clock(s);
    s.until(0.25);
    CHECK(!s.ask("play", &s.unit, 0, "", 3));
    s.until(1.5);
    s.loops->look(s.seen, s.now);
    CHECK(s.unit.down[0][50] && s.seen.song.playing);
    CHECK_EQ(s.notes(0, 3).size(), 1u);
    CHECK(!open_song(s, file, offer));
    CHECK(!load_song(s, "{}", left));
    s.pass(100);
    CHECK(!s.unit.down[0][50]);
    s.loops->look(s.seen, s.now);
    CHECK(!s.seen.song.playing && s.seen.song.entry == -1);
    CHECK(s.notes(0, 3).empty());
    CHECK_EQ(s.notes(0).size(), 1u);
    CHECK_EQ(s.first(0).a, 60);
}

// An instrument that leaves while the file is read: its loops are stored as they were, and not
// emptied by the song. One that leaves for good, or comes, changes where the parts can go
TEST(a_song_waits_for_the_loops_of_one_that_leaves)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 70);
    s.loops->keep(s.disk, s.now, true);
    const Bytes id(s.unit.id, s.unit.id + 6);
    CHECK(s.disk.file.count(id) == 1);
    const Bytes kept = s.disk.file[id];
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(4), offer));
    s.keep_at = INT64_MAX;
    s.gates.of_loops.then = [&] {
        CHECK(s.main->remove(1, s.now) == Result::Ok);
        s.woken = true;
        s.pass(3000);
    };
    SAYS(load_song(s, "{\"to\":[1,0]}", left), "still being stored");
    s.keep_at = s.now;
    s.pass(3000);
    CHECK(s.disk.file[id] == kept);
    CHECK(s.notes(1).size() == 1u && s.first(1).a == 70);  // and the other was left as it was
    CHECK(!s.gates.of_loops.then);
    const Bytes other(s.other.id, s.other.id + 6);
    const Bytes kept_other = s.disk.file[other];
    s.gates.of_loops.then = [&] {
        CHECK(s.main->remove(2, s.now) == Result::Ok);
        s.woken = true;
        s.pass(3000);
    };
    const char *const said = load_song(s, "{\"to\":[-1,1]}", left);
    SAYS(said, "came or went");
    s.pass(3000);
    CHECK(!kept_other.empty() && s.disk.file[other] == kept_other);
}

// Not while the loops of an instrument are still being read: they would come over the song
TEST(a_song_waits_for_the_loops_being_read)
{
    Stage s(true);
    s.disk.ready = false;
    if (!s.join()) {
        return;
    }
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(4), offer));
    CHECK_EQ(number_in(offer, "parts", 0, "to"), -1);  // nobody to give it to yet
    SAYS(load_song(s, "{\"to\":[0,1]}", left), "still being read");
    s.disk.ready = true;
    s.pass(500);
    CHECK(!load_song(s, "{\"to\":[0,1]}", left));
    CHECK(!s.notes(0).empty() && !s.notes(1).empty());
    // And one that goes and comes back while the file is read
    CHECK(!open_song(s, foreign_song(4), offer));
    s.gates.of_loops.then = [&] {
        s.disk.ready = false;
        CHECK(s.main->remove(1, s.now) == Result::Ok);
        s.woken = true;
        s.pass(12000);
        s.unit_starts(s.unit);
        s.pass(1500);
        CHECK(s.main->add(s.unit.id, s.now) == Result::Ok);
        s.pass(2500);
    };
    SAYS(load_song(s, "{\"to\":[0,1]}", left), "still being read");
    CHECK(!s.gates.of_loops.then);
}

// Undo takes back the tempo, the beats in a bar and the name of the song, as steps of the song.
// A knob that turns the tempo is no step, and undo waits while the loops of an instrument are read
const char *turn_clock(Stage &s, const std::string &text)
{
    cJSON *const body = cJSON_Parse(text.c_str());
    CHECK(body != nullptr);
    const int tempo = s.main->clock().tempo(), beats = s.main->clock().beats();  // as stage.cpp does it
    const char *const problem = band_json::change_clock(*s.main, body, s.now);
    if (!problem) {
        s.loops->keep_clock(body, s.now, tempo, beats);
    }
    cJSON_Delete(body);
    s.woken = true;
    s.pass(10);
    return problem;
}

TEST(undo_takes_back_the_tempo_and_the_name)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    const int tempo = s.main->clock().tempo(), beats = s.main->clock().beats();
    CHECK(tempo != 18000 && beats != 3);
    s.loops->look(s.seen, s.now);
    const std::string title = s.seen.song.title;
    CHECK(!turn_clock(s, "{\"do\":\"tempo\",\"tempo\":18000}"));
    CHECK(!turn_clock(s, "{\"do\":\"tempo\",\"tempo\":18000}"));  // the same again is no step
    CHECK(turn_clock(s, "{\"do\":\"tempo\",\"tempo\":18000.5}"));  // nor one that is refused
    CHECK(!turn_clock(s, "{\"do\":\"beats\",\"beats\":3}"));
    s.main->clock().run(s.now);
    SAYS(turn_clock(s, "{\"do\":\"beats\",\"beats\":5}"), "Stop the clock");
    s.main->clock().stop();
    CHECK(s.main->clock().tempo() == 18000 && s.main->clock().beats() == 3);
    s.main->clock().set_tempo(20000, s.now);  // a knob
    s.pass(10);
    CHECK(!song(s, ",\"title\":\"Other\""));
    s.loops->look(s.seen, s.now);
    CHECK_EQ(s.seen.past.undos, 3);
    CHECK(strcmp(s.seen.song.title, "Other") == 0);
    CHECK(!s.ask("undo"));
    s.pass(10);
    s.loops->look(s.seen, s.now);
    CHECK(title == s.seen.song.title);
    CHECK_EQ(s.main->clock().tempo(), 20000);  // as the knob left it: only the name goes back
    CHECK(!s.ask("undo"));
    s.pass(10);
    CHECK_EQ(s.main->clock().beats(), beats);
    CHECK_EQ(s.main->clock().tempo(), 20000);
    CHECK(!s.ask("undo"));
    s.pass(10);
    CHECK_EQ(s.main->clock().tempo(), tempo);
    CHECK_EQ(s.main->clock().beats(), beats);
    SAYS(s.ask("undo"), "nothing to take back");
    CHECK(!s.ask("redo"));
    s.pass(10);
    CHECK_EQ(s.main->clock().tempo(), 20000);  // redo brings back what undo found
    CHECK(!s.ask("redo"));
    CHECK(!s.ask("redo"));
    s.pass(10);
    s.loops->look(s.seen, s.now);
    CHECK(strcmp(s.seen.song.title, "Other") == 0);
    CHECK_EQ(s.main->clock().beats(), 3);
    CHECK_EQ(s.seen.past.redos, 0);
}

TEST(undo_waits_while_loops_are_read)
{
    Stage s(true);
    s.disk.ready = false;
    if (!s.join()) {
        return;
    }
    CHECK(!turn_clock(s, "{\"do\":\"tempo\",\"tempo\":18000}"));
    SAYS(s.ask("undo"), "still being read or stored");
    CHECK_EQ(s.main->clock().tempo(), 18000);
    s.disk.ready = true;
    s.pass(500);
    CHECK(!s.ask("undo"));
    s.pass(10);
    CHECK(s.main->clock().tempo() != 18000);
}


// Songs kept on the board, as the page asks for them: the web server holds the file meanwhile
const char *shelf(Stage &s, const std::string &body, std::string *name = nullptr)
{
    cJSON *const b = cJSON_Parse(body.c_str());
    CHECK(b != nullptr);
    while (!s.loops->take_file()) {
        s.pass(1);  // a recovery copy is being written
    }
    Json j;
    j.obj();
    const char *const problem = s.loops->shelf(b, s.now, j);
    j.end_obj();
    s.loops->give_file();
    cJSON_Delete(b);
    if (name && !problem) {
        cJSON *const out = cJSON_Parse(j.text().c_str());
        const cJSON *const n = cJSON_GetObjectItemCaseSensitive(out, "name");
        *name = cJSON_IsString(n) ? n->valuestring : "";
        cJSON_Delete(out);
    }
    s.woken = true;
    return problem;
}

const loop_json::View::Song &song_now(Stage &s)
{
    s.loops->look(s.seen, s.now);
    return s.seen.song;
}

// The page was a moment late: what it asks for is for the song before
TEST(what_was_meant_for_another_song_is_refused)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    const band::Edit e = {false, true, {}, band::make_note(0, 480, 60, 90)}, more = {false, true, {}, band::make_note(960, 480, 64, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    CHECK(!shelf(s, R"({"do":"save","name":"Jam","date":1700000000})"));
    const uint32_t before = (s.shown(), s.seen.song.opened);
    const std::string mine = ",\"opened\":" + std::to_string(before);
    CHECK(!s.edit(s.unit, 0, more, s.shown().changed, 0, false, loop_json::song_byte(before)));  // its own song takes it
    CHECK(!s.ask("transpose", nullptr, 0, ",\"by\":1" + mine));
    CHECK_EQ(s.notes(0).size(), 2u);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    CHECK((s.shown(), s.seen.song.opened) != before);
    CHECK_EQ(s.notes(0).size(), 1u);
    // With the right number of the loop, as a late page has it
    SAYS(s.edit(s.unit, 0, more, s.shown().changed, 0, false, loop_json::song_byte(before)), "Another song");
    SAYS(s.ask("clear", nullptr, 0, mine), "Another song");
    SAYS(s.ask("undo", nullptr, 0, mine), "Another song");
    SAYS(s.ask("clear", nullptr, 0, ",\"opened\":\"1\""), "no sense");
    CHECK_EQ(s.notes(0).size(), 1u);
    CHECK(!s.ask("clear", nullptr, 0, ",\"opened\":" + std::to_string(s.seen.song.opened)));
    CHECK(s.notes(0).empty());
}

TEST(songs_are_saved_opened_and_new)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);  // the list is read
    const band::Edit e = {false, true, {}, band::make_note(0, 480, 60, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    CHECK(song_now(s).unsaved && !song_now(s).name[0]);
    SAYS(shelf(s, R"({"do":"save"})"), "needs a name");
    std::string name;
    CHECK(!shelf(s, R"({"do":"save","name":"Jam","date":1700000000})", &name));
    CHECK(name == "Jam");
    CHECK(!song_now(s).unsaved && strcmp(song_now(s).name, "Jam") == 0 && strcmp(song_now(s).title, "Jam") == 0);
    SAYS(shelf(s, R"({"do":"saveAs","name":"jam"})"), "already");
    const band::Edit more = {false, true, {}, band::make_note(960, 480, 64, 90)};
    CHECK(!s.edit(s.unit, 0, more, s.shown().changed));
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam two"})"));
    CHECK_EQ(s.notes(0).size(), 2u);
    CHECK(!shelf(s, R"({"do":"open","name":"JAM"})", &name));
    CHECK(name == "Jam");
    CHECK_EQ(s.notes(0).size(), 1u);  // as it was saved
    CHECK(!song_now(s).unsaved && strcmp(song_now(s).name, "Jam") == 0);
    CHECK(!shelf(s, R"({"do":"save"})"));  // into its own place
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(s.notes(0).empty() && !song_now(s).unsaved && !song_now(s).name[0] && !song_now(s).title[0]);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam two"})"));
    CHECK_EQ(s.notes(0).size(), 2u);
    SAYS(shelf(s, R"({"do":"open","name":"Nothing"})"), "no song");
    std::string offer, left;  // a file from elsewhere is a new song that is not saved
    CHECK(!open_song(s, foreign_song(4), offer));
    CHECK(!load_song(s, "{\"to\":[0,1]}", left));
    CHECK(song_now(s).unsaved && !song_now(s).name[0]);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam two"})"));
    SAYS(shelf(s, R"({"do":"dance"})"), "no sense");
    // Rename and delete the open one
    CHECK(!shelf(s, R"({"do":"rename","name":"jam TWO","to":"Blues"})"));
    CHECK(strcmp(song_now(s).name, "Blues") == 0 && strcmp(song_now(s).title, "Blues") == 0 && !song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"duplicate","name":"Blues"})", &name));
    CHECK(name == "Blues 2");
    CHECK(!shelf(s, R"({"do":"delete","name":"blues"})"));
    CHECK(song_now(s).unsaved && !song_now(s).name[0] && !song_now(s).title[0]);
    CHECK_EQ(s.notes(0).size(), 2u);  // what plays stays
    Json j;
    j.obj();
    s.loops->shelf_list(j);
    j.end_obj();
    CHECK(j.text().find(R"("songs":[{"name":"Blues 2",)") != std::string::npos && j.text().find("\"Jam\"") != std::string::npos);
}

// Not saved is all that the MIDI file of the song would hold and not only the steps of undo: the
// notes of a round after its first, the sound of a track, a tempo turned by a knob. The loops an
// instrument brings along after a restart are none of it
TEST(every_change_the_file_holds_makes_the_song_unsaved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    CHECK(!song_now(s).unsaved);  // a board that starts has nothing to save
    recording(s, s.unit, 0);
    s.until(1.1);
    s.tap(62, 100);
    s.pass(10);
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK(!song_now(s).unsaved);
    const uint32_t past = s.seen.past.changes;
    s.until(1.6);
    s.tap(64, 100);
    s.pass(10);
    CHECK_EQ(s.notes().size(), 2u);
    CHECK(song_now(s).unsaved);
    CHECK_EQ(s.seen.past.changes, past);  // the same round, no step of its own
    CHECK(!s.ask("record", &s.unit, 0, ",\"on\":false"));
    s.until(6);
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!song_now(s).unsaved);
    // The sound of a track
    CHECK(!s.ask("sound", &s.unit, 0, ",\"voices\":2,\"early\":10"));
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!s.ask("sound", &s.unit, 0, ",\"voices\":2,\"early\":10"));  // the same again changes nothing
    CHECK(!song_now(s).unsaved);
    // A tempo turned by a knob is no step, but the file has it, and a recovery copy is made
    const int undos = s.seen.past.undos;
    s.main->clock().set_tempo(15000, s.now);
    s.pass(100);
    CHECK(song_now(s).unsaved);
    CHECK_EQ(s.seen.past.undos, undos);
    s.pass(31000);
    CHECK(s.shelf.file.count(song_list::List::kCopy));
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!song_now(s).unsaved);
    s.main->clock().set_tempo(16000, s.now);  // and saved at once, before a recovery copy is made
    s.pass(100);
    CHECK(!shelf(s, R"({"do":"save"})"));
    std::string offer;
    CHECK(s.shelf.file.count("/fs/s/0.mid"));
    CHECK(!open_song(s, s.shelf.file["/fs/s/0.mid"], offer));
    CHECK_EQ(number_in(offer, "tempo"), 16000);  // the tempo of the band, not the one of the song before
    CHECK(!song_now(s).unsaved);
    // One that is removed and added again takes its loops along and brings them back
    CHECK(s.main->remove(1, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    CHECK(s.notes().empty());
    s.unit_starts(s.unit);
    s.pass(1500);
    CHECK(s.main->add(s.unit.id, s.now) == Result::Ok);
    s.pass(2500);
    CHECK(s.here());
    CHECK_EQ(s.notes().size(), 2u);
    CHECK(!song_now(s).unsaved);
    // The names of the instruments are in the file
    CHECK(s.main->rename(1, "Bass") == Result::Ok);
    s.pass(100);
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Bass jam"})"));
    CHECK(!song_now(s).unsaved);
}

// A key that is down in a take is not in the loop yet. If it is thrown away before, nothing of the
// song has changed, though the past had a step for it for a while
TEST(a_take_that_is_called_off_leaves_the_song_saved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    CHECK(!s.set("\"newBars\":1,\"leadIn\":1,\"stay\":true"));
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    run_clock(s);
    s.until(1.1);
    // In the lead-in, over a loop
    CHECK(!s.ask("record", &s.unit, 0, ",\"on\":true,\"lead\":true"));
    SAME(s.is(), "armed");
    s.key(0x90, 62, 100);
    s.pass(10);
    s.key(0x80, 62, 0);
    CHECK(!s.ask("record", &s.unit, 0, ",\"on\":false"));
    s.pass(10);
    CHECK(s.notes().size() == 1 && !song_now(s).unsaved);
    // A new loop, saved while it is recorded, and cleared with a key down
    CHECK(!s.ask("record", &s.other, 1, ",\"on\":true"));
    s.pass(4000);
    SAME(s.is(1), "over");  // past its first round
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!song_now(s).unsaved);
    const int undos = s.seen.past.undos;
    const uint32_t past = s.seen.past.changes;
    s.key(0x90, 62, 100);
    s.pass(100);
    CHECK(!song_now(s).unsaved);  // it is in no loop yet
    CHECK_EQ(s.seen.past.undos, undos + 1);
    CHECK(!s.ask("clear", &s.other, 1));
    s.pass(10);
    CHECK(s.notes(1).empty() && !song_now(s).unsaved);
    CHECK(s.seen.past.undos == undos && s.seen.past.changes != past);  // a page hears of both
    s.key(0x80, 62, 0);
    // One that goes in does change it
    CHECK(!s.ask("record", &s.other, 1, ",\"on\":true"));
    s.pass(4000);
    CHECK(!shelf(s, R"({"do":"save"})"));
    s.key(0x90, 62, 100);
    s.pass(100);
    s.key(0x80, 62, 0);
    s.pass(4000);
    CHECK(!s.notes(1).empty() && song_now(s).unsaved);
}

namespace {
const char *edit_song(Stage &s, const std::string &request, long long number);  // below, with the edits
}
// The recovery copies that wait for an answer, the newest first, as "Jam, - " for one without a name.
// < after the one that goes for the next copy
std::string waiting(Stage &s);
uint32_t copy_id(Stage &s, int i = 0);
bool plays(Stage &s, int key);  // in the first pattern. The note of a pad comes to those that are there

// A 2026-12-22 loss of the owner: the loops that came back after a restart counted as saved, though
// they were in no song, and New threw them away without a question. They are not saved, unless they
// are those of the song that was open, and Save, Don't save and Cancel do what they say
TEST(loops_that_are_back_after_a_restart_are_not_saved)
{
    for (const bool named : {false, true}) {
        Stage s(true);
        if (!s.join()) {
            return;
        }
        s.pass(100);
        s.restart();
        s.pass(3000);
        CHECK(!song_now(s).unsaved);  // with nothing in it there is nothing to save
        s.main->clock().set_tempo(15000, s.now);
        s.pass(100);
        CHECK(!song_now(s).unsaved);
        pad(s, s.unit, 0, 50);
        CHECK(song_now(s).unsaved);
        if (named) {
            CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
            CHECK(!song_now(s).unsaved);
            pad(s, s.unit, 0, 51);
        }
        s.pass(3000);
        while (s.loops->news(s.now)) {
            s.pass(300);
        }
        s.restart();
        s.pass(3000);
        CHECK_EQ(s.notes(0).size(), named ? 2u : 1u);
        CHECK(song_now(s).unsaved && !song_now(s).name[0]);
        CHECK(!shelf(s, R"({"do":"forget"})"));  // a copy of the first round, from before the restart
        // Cancel: the page asks for nothing. Save: it is in a song, and New leaves nothing behind
        s.pass(31000);
        CHECK_EQ(s.notes(0).size(), named ? 2u : 1u);
        CHECK(!s.shelf.file.count(song_list::List::kCopy) && !s.shelf.file.count(song_list::List::kCopy2));  // they are kept with the instrument, and nothing has changed
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Kept"})"));
        CHECK(!song_now(s).unsaved);
        CHECK(!shelf(s, R"({"do":"new"})"));
        CHECK(s.notes(0).empty() && !song_now(s).copies[0].id && !song_now(s).unsaved);
        CHECK(!shelf(s, R"({"do":"open","name":"Kept"})"));
        CHECK_EQ(s.notes(0).size(), named ? 2u : 1u);
        // Don't save: they go, and the copy brings them back
        pad(s, s.unit, 0, 52);
        s.pass(3000);
        s.restart();
        s.pass(3000);
        CHECK(song_now(s).unsaved && !shelf(s, R"({"do":"forget"})"));
        CHECK(!shelf(s, R"({"do":"new"})"));
        CHECK(s.notes(0).empty() && !song_now(s).unsaved);
        CHECK(!shelf(s, R"({"do":"recover"})"));
        CHECK_EQ(s.notes(0).size(), named ? 3u : 2u);
        CHECK(song_now(s).unsaved);
    }
}

// The song that was open is open again after a restart, once the loops of its file are all back with
// their instruments. Until then they count as saved
TEST(a_restart_opens_the_song_again_that_was_open)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    const auto is = [&](const char *name, bool unsaved) { return strcmp(song_now(s).name, name) == 0 && song_now(s).unsaved == unsaved; };
    CHECK(!s.shelf.file.count(song_list::List::kOpen));
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 60);
    s.main->clock().set_tempo(9000, s.now);
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Intro"})", -1));
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Verse"})", -1));
    CHECK(!edit_song(s, R"({"do":"addEntry","scene":1,"bars":4})", -1));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    s.pass(5000);  // the loops are stored with the instruments
    const Bytes unit_kept = s.disk.file[Bytes(s.unit.id, s.unit.id + 6)];
    s.restart();
    s.pass(6000);
    CHECK(is("Jam", false) && waiting(s).empty());
    CHECK(song_now(s).scenes == 2 && song_now(s).entries == 1 && strcmp(song_now(s).title, "Jam") == 0);
    CHECK_EQ(s.main->clock().tempo(), 9000);
    CHECK(s.disk.file[Bytes(s.unit.id, s.unit.id + 6)] == unit_kept);
    // It is that song: Save goes into it, and nothing is asked before New
    pad(s, s.unit, 0, 51);
    CHECK(is("Jam", true));
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!shelf(s, R"({"do":"new","unsaved":false})"));
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})") && plays(s, 51));
    s.pass(5000);

    // The loops of one can not be read yet. What is back is in the song, and nothing is lost by New
    const Bytes other(s.other.id, s.other.id + 6);
    s.disk.later.insert(other);
    s.restart();
    s.pass(6000);
    CHECK(is("", false) && plays(s, 51) && s.notes(1).empty());
    s.pass(40000);
    CHECK(is("", false) && waiting(s).empty());
    s.disk.later.clear();
    s.pass(3000);
    CHECK(is("Jam", false) && !s.notes(1).empty() && song_now(s).scenes == 2);
    // Somebody begins something else meanwhile, and it stays that
    s.pass(5000);
    s.disk.later.insert(other);
    s.restart();
    s.pass(6000);
    CHECK(is("", false));
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Else"})", -1));
    CHECK(is("", true));
    s.disk.later.clear();
    s.pass(3000);
    CHECK(is("", true) && !s.notes(1).empty() && song_now(s).scenes == 1);

    // The one that comes later has other loops than the song
    CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
    pad(s, s.other, 1, 62);
    s.pass(9000);
    s.disk.later.insert(other);
    s.restart();
    s.pass(6000);
    CHECK(is("", false));
    s.disk.later.clear();
    s.pass(3000);
    CHECK(is("", true) && !s.notes(1).empty() && !song_now(s).scenes);

    // The clock runs: the loops are saved ones, and the song comes when it stops, as it brings a tempo
    CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
    s.pass(5000);
    s.restart();
    s.main->clock().set_tempo(12000, s.now);
    run_clock(s);
    s.pass(6000);
    CHECK(is("", false) && s.main->clock().tempo() == 12000);
    s.main->clock().stop();
    s.pass(1000);
    CHECK(is("Jam", false) && s.main->clock().tempo() == 9000);

    // Changed after it was saved, and the power went before a copy was made
    pad(s, s.unit, 0, 53);
    s.pass(8000);
    s.restart();
    s.pass(6000);
    CHECK(is("", true) && plays(s, 53));
    // Not one that is gone since, or another one of that name
    CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
    CHECK(!shelf(s, R"({"do":"rename","name":"Jam","to":"Tail"})"));
    s.pass(5000);
    s.restart();
    s.pass(6000);
    CHECK(is("Tail", false) && strcmp(song_now(s).title, "Tail") == 0);
    CHECK(!shelf(s, R"({"do":"delete","name":"Tail"})"));
    s.pass(5000);
    s.restart();
    s.pass(6000);
    CHECK(is("", true));
    // And New is no song to go back to
    CHECK(!shelf(s, R"({"do":"new","unsaved":"lose"})"));
    s.pass(5000);
    s.restart();
    s.pass(6000);
    CHECK(is("", false) && s.notes(0).empty());
}

namespace {
// Other has 70 on the first. Jam has a loop on each of the two and a scene, it was open when the
// power went, and the loops of the second can not be read yet
bool jam_waits(Stage &s)
{
    s.other.settings = true;
    s.other.abilities |= band::CAN_SETTINGS;
    if (!s.join()) {
        return false;
    }
    s.pass(2000);
    pad(s, s.unit, 0, 70);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Other"})"));
    CHECK(!shelf(s, R"({"do":"new"})"));
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 60);
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Intro"})", -1));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK(song_now(s).sounds > 0);
    s.pass(9000);
    s.disk.later.insert(Bytes(s.other.id, s.other.id + 6));
    s.restart();
    s.pass(6000);
    CHECK(!song_now(s).unsaved && !song_now(s).name[0] && plays(s, 50) && s.notes(1).empty());
    return true;
}
void second_is_back(Stage &s)
{
    s.disk.later.clear();
    s.pass(3000);
    CHECK(!s.notes(1).empty());
}
}  // namespace

// The song that is waited for is deleted: its loops are in no song now. Nor is another one taken for
// it, whose entry of the list is where it was
TEST(a_song_deleted_while_it_is_waited_for_is_gone)
{
    for (const bool another : {false, true}) {
        Stage s(true);
        if (!jam_waits(s)) {
            return;
        }
        CHECK(!shelf(s, R"({"do":"delete","name":"jam"})"));
        CHECK(song_now(s).unsaved);
        if (another) {
            CHECK(!shelf(s, R"({"do":"duplicate","name":"Other"})"));
            second_is_back(s);
            CHECK(song_now(s).unsaved && !song_now(s).name[0] && !song_now(s).scenes);
            CHECK(!shelf(s, R"({"do":"open","name":"Other 2","unsaved":"lose"})") && plays(s, 70));
        } else {
            SAYS(shelf(s, R"({"do":"new","unsaved":false})"), "not saved");
            CHECK(!shelf(s, R"({"do":"new","unsaved":"copy"})") && waiting(s) == "-");
        }
    }
}

// What is done with other songs meanwhile changes nothing, also if the power goes once more. A new
// name of its own goes along, and a song that gets its old one is another
TEST(a_song_is_waited_for_whatever_is_done_with_the_others)
{
    for (const char *const what : {R"({"do":"read","name":"Other"})", R"({"do":"duplicate","name":"Other"})", R"({"do":"duplicate","name":"Jam"})",
                                   R"({"do":"rename","name":"Other","to":"Else"})", R"({"do":"delete","name":"Other"})", R"({"do":"forget"})"}) {
        for (const bool again : {false, true}) {
            Stage s(true);
            if (!jam_waits(s)) {
                return;
            }
            const Bytes kept = s.shelf.file[song_list::List::kOpen];
            CHECK(!shelf(s, what));
            CHECK(s.shelf.file[song_list::List::kOpen] == kept && !song_now(s).unsaved);
            if (again) {
                s.restart();
                s.pass(6000);
            }
            second_is_back(s);
            CHECK(strcmp(song_now(s).name, "Jam") == 0 && !song_now(s).unsaved && song_now(s).scenes == 1);
        }
    }
    for (const bool again : {false, true}) {
        Stage s(true);
        if (!jam_waits(s)) {
            return;
        }
        CHECK(!shelf(s, R"({"do":"rename","name":"Jam","to":"Tail"})"));
        CHECK(!shelf(s, R"({"do":"rename","name":"Other","to":"Jam"})"));
        CHECK(!song_now(s).unsaved);
        if (again) {
            s.restart();
            s.pass(6000);
        }
        second_is_back(s);
        CHECK(strcmp(song_now(s).name, "Tail") == 0 && strcmp(song_now(s).title, "Tail") == 0 && !song_now(s).unsaved && song_now(s).scenes == 1);
    }
    // A file from elsewhere is another song, and the one before is no longer open
    Stage s(true);
    if (!jam_waits(s)) {
        return;
    }
    std::string offer, left;
    second_is_back(s);
    CHECK(strcmp(song_now(s).name, "Jam") == 0);
    CHECK(!open_song(s, save_song(s, 0), offer));
    CHECK(!load_song(s, "{}", left));
    s.pass(9000);
    s.restart();
    s.pass(6000);
    CHECK(song_now(s).unsaved && !song_now(s).name[0]);
}

// How many notes a loop plays at once and how early it gets them go into the file too
TEST(a_loop_that_sounds_otherwise_is_not_the_one_of_the_song)
{
    for (const char *const sound : {",\"voices\":2,\"early\":10", ",\"voices\":1,\"early\":10", ",\"voices\":2,\"early\":-10"}) {
        Stage s(true);
        if (!s.join()) {
            return;
        }
        s.pass(200);
        pad(s, s.unit, 0, 50);
        CHECK(!s.ask("sound", &s.unit, 0, ",\"voices\":2,\"early\":10"));
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        CHECK(!s.ask("sound", &s.unit, 0, sound));
        const bool same = !song_now(s).unsaved;
        s.pass(9000);
        s.restart();
        s.pass(6000);
        CHECK(song_now(s).unsaved == !same && (strcmp(song_now(s).name, "Jam") == 0) == same);
    }
}

// Open leaves how the loops sound as it is at the instruments, so after a restart that is what counts and
// not what the file has. The song is open again each time, and nothing is written for it
TEST(a_song_whose_file_sounds_otherwise_is_open_again_too)
{
    for (const bool late : {false, true}) {  // the second one was away when the song was opened
        Stage s(true);
        if (!s.join()) {
            return;
        }
        const auto is = [&](const char *name, bool unsaved) { return strcmp(song_now(s).name, name) == 0 && song_now(s).unsaved == unsaved; };
        const auto restarts = [&] {
            s.pass(9000);
            s.restart();
            s.pass(6000);
        };
        s.pass(200);
        pad(s, s.unit, 0, 50);
        pad(s, s.other, 1, 60);
        CHECK(!edit_song(s, R"({"do":"addScene","name":"Intro"})", -1));
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        CHECK(!s.ask("sound", &s.unit, 0, ",\"voices\":2,\"early\":20"));
        CHECK(!s.ask("sound", &s.other, 1, ",\"voices\":3,\"early\":-7"));
        CHECK(is("Jam", true));
        if (late) {
            CHECK(s.main->remove(2, s.now) == Result::Ok);
            s.woken = true;
            s.pass(12000);
        }
        CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
        if (late) {
            CHECK(song_now(s).missings == 1);
            s.unit_starts(s.other);
            s.pass(1500);
            CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
            s.pass(2500);
            CHECK(!s.notes(1).empty() && !song_now(s).missings);
        }
        CHECK(is("Jam", false));
        CHECK(s.shown(0).voices == 2 && s.shown(0).early == 20000 && s.shown(1).early == -7000);
        restarts();
        CHECK(is("Jam", false) && song_now(s).scenes == 1 && s.shown(0).early == 20000 && s.shown(1).voices == 3);
        const Bytes kept = s.shelf.file[song_list::List::kOpen];
        const int saves = s.shelf.saves;
        restarts();
        CHECK(is("Jam", false) && s.shelf.saves == saves && s.shelf.file[song_list::List::kOpen] == kept);
        // A new name takes it along, and what is changed after Open is not saved
        CHECK(!shelf(s, R"({"do":"rename","name":"Jam","to":"Tail"})"));
        restarts();
        CHECK(is("Tail", false));
        CHECK(!s.ask("sound", &s.other, 1, ",\"voices\":3,\"early\":-8"));
        CHECK(is("Tail", true));
        CHECK(!shelf(s, R"({"do":"rename","name":"Tail","to":"Jam"})"));
        CHECK(is("Jam", true));
        restarts();
        CHECK(is("", true));
        // Until it is saved
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Else"})"));
        restarts();
        CHECK(is("Else", false) && s.shown(1).early == -8000);
    }
}

// One comes back while another is away, and then the power goes. How that other one sounded is still known
TEST(how_an_instrument_sounded_that_is_away_is_not_forgotten)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    const auto leaves = [&](int place) {
        CHECK(s.main->remove(place, s.now) == Result::Ok);
        s.woken = true;
        s.pass(12000);
    };
    const auto joins = [&](Unit &u) {
        s.unit_starts(u);
        s.pass(1500);
        CHECK(s.main->add(u.id, s.now) == Result::Ok);
        s.pass(2500);
    };
    s.pass(200);
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 60);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK(!s.ask("sound", &s.other, 1, ",\"voices\":2,\"early\":20"));
    CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
    leaves(2);
    leaves(1);
    joins(s.unit);
    CHECK(!song_now(s).unsaved && !s.notes(0).empty() && s.notes(1).empty());
    s.restart();
    s.pass(6000);
    joins(s.other);
    CHECK(strcmp(song_now(s).name, "Jam") == 0 && !song_now(s).unsaved);
}

// How they sounded is written with the name only when there is something new in it. As the firmware
// before wrote it, without that, it says nothing: the loops are in no saved song then
TEST(what_is_known_of_the_open_song_is_checked)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    s.pass(9000);
    const Bytes now = s.shelf.file[song_list::List::kOpen];
    const int saves = s.shelf.saves;
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(9000);
    CHECK_EQ(s.shelf.saves, saves);
    CHECK(!s.ask("sound", &s.unit, 0, ",\"voices\":2,\"early\":20"));
    s.pass(9000);
    CHECK(s.shelf.file[song_list::List::kOpen] == now);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
    CHECK(s.shelf.file[song_list::List::kOpen] != now);
    s.pass(9000);
    Bytes before(now.begin(), now.begin() + 12 + static_cast<long>(song_list::kName));
    memcpy(before.data(), "QSO1", 4);
    const uint32_t sum = qsid::crc32(before.data(), before.size());
    for (int i = 0; i < 4; i++) {
        before.push_back(static_cast<uint8_t>(sum >> (8 * i)));
    }
    s.shelf.file[song_list::List::kOpen] = before;
    s.restart();
    s.pass(6000);
    CHECK(song_now(s).unsaved && !song_now(s).name[0] && plays(s, 50));
}

// How an instrument sounds that came back while the song was not saved is not taken for what was saved.
// Nor is how it sounds with a recovery copy
TEST(a_sound_that_was_not_saved_is_not_the_one_of_the_song)
{
    for (const bool copy : {false, true}) {
        Stage s(true);
        if (!s.join()) {
            return;
        }
        s.pass(200);
        pad(s, s.unit, 0, 50);
        pad(s, s.other, 1, 60);
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        CHECK(!s.ask("sound", &s.other, 1, ",\"voices\":2,\"early\":20"));
        if (copy) {
            CHECK(!shelf(s, R"({"do":"new"})") && waiting(s) == "Jam");
            CHECK(!shelf(s, R"({"do":"recover"})"));
        } else {
            CHECK(s.main->remove(2, s.now) == Result::Ok);
            s.woken = true;
            s.pass(12000);
            s.unit_starts(s.other);
            s.pass(1500);
            CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
            s.pass(2500);
        }
        CHECK(!s.notes(1).empty() && s.shown(1).early == 20000 && song_now(s).unsaved && strcmp(song_now(s).name, "Jam") == 0);
        s.pass(9000);
        s.restart();
        s.pass(6000);
        CHECK(!s.notes(1).empty() && song_now(s).unsaved && !song_now(s).name[0]);
    }
}

// Somebody plays with a loop while the file is read once more, which takes long. That stays
TEST(what_is_done_while_the_song_is_read_again_stays)
{
    Stage s(true);
    if (!jam_waits(s)) {
        return;
    }
    s.shelf.reading = [&] { pad(s, s.unit, 0, 53); };
    second_is_back(s);
    CHECK(!s.shelf.reading);
    CHECK(song_now(s).unsaved && !song_now(s).name[0] && !song_now(s).scenes && plays(s, 53));
}

// A loop with the notes of the file and another length is another loop
TEST(a_loop_of_another_length_is_not_the_one_of_the_song)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":6"));
    CHECK(song_now(s).unsaved);
    s.pass(9000);
    s.restart();
    s.pass(6000);
    CHECK(song_now(s).unsaved && !song_now(s).name[0] && s.shown(0).bars == 6);
}

// The room that its file was read into is used for others while it waits, and it comes from its file.
// Not into a take that has begun, also if nothing was played yet
TEST(a_song_that_comes_late_is_read_again_and_waits_for_a_take)
{
    Stage s(true);
    if (!jam_waits(s)) {
        return;
    }
    std::string offer;
    CHECK(!open_song(s, foreign_song(4), offer));
    CHECK(!s.set("\"firstKey\":true"));  // so the clock stands still until a key comes
    CHECK(!s.ask("record", &s.unit, 0, ",\"on\":true"));
    second_is_back(s);
    CHECK(!song_now(s).name[0] && !s.main->clock().running());
    CHECK(!s.ask("record", &s.unit, 0, ",\"on\":false"));
    s.pass(1000);
    CHECK(strcmp(song_now(s).name, "Jam") == 0 && !song_now(s).unsaved && song_now(s).scenes == 1);
    CHECK(song_now(s).sounds > 0);
}

// Comparing the loops holds up a note for no longer than one pattern takes: the looper is let go
// after each. Somebody who changes a loop in between ends the waiting
TEST(loops_are_compared_a_pattern_at_a_time)
{
    for (const bool changed : {false, true}) {
        Stage s(true);
        if (!jam_waits(s)) {
            return;
        }
        int gives = 0;
        const std::function<void()> next = [&] {
            gives++;
            if (changed && gives == 100) {
                pad(s, s.unit, 0, 53);  // its track has been looked at
            }
            s.gates.of_loops.then = next;
        };
        s.disk.later.clear();
        while (s.now < s.keep_at) {
            s.pass(1);
        }
        s.gates.of_loops.then = next;
        s.loops->keep(s.disk, s.now);
        const int loaded = gives;
        gives = 0;
        s.loops->keep_copy(s.now);
        s.gates.of_loops.then = nullptr;
        CHECK(loaded < 100 && gives >= band::kTracks * band::kSlots);
        s.pass(1000);
        CHECK(song_now(s).unsaved == changed && (strcmp(song_now(s).name, "Jam") == 0) == !changed);
    }
}

// What an instrument brings along when it joins: the same as when it left is no change of the song,
// anything else is not in it
TEST(loops_that_an_instrument_brings_are_not_saved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    const auto leaves = [&] {
        CHECK(s.main->remove(2, s.now) == Result::Ok);
        s.woken = true;
        s.pass(12000);
        CHECK(s.notes(1).empty());
    };
    const auto joins = [&] {
        s.unit_starts(s.other);
        s.pass(1500);
        CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
        s.pass(2500);
        CHECK(!s.notes(1).empty());
    };
    pad(s, s.other, 1, 60);
    leaves();
    CHECK(!song_now(s).unsaved);  // they are kept with the instrument, and nothing is left here
    joins();
    CHECK(song_now(s).unsaved);
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 61);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Both"})"));
    leaves();
    CHECK(!song_now(s).unsaved);
    joins();
    CHECK(!song_now(s).unsaved);
    leaves();
    joins();
    CHECK(!song_now(s).unsaved);  // as often as it likes
    // Saved while it was away, so the file is without them now
    leaves();
    CHECK(!shelf(s, R"({"do":"save","without":true})"));
    joins();
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!song_now(s).unsaved);
    // Another song was opened meanwhile
    leaves();
    CHECK(!shelf(s, R"({"do":"open","name":"Both"})"));
    joins();
    CHECK(!song_now(s).unsaved);  // with the loops that the file has
    CHECK(!shelf(s, R"({"do":"save"})"));
    leaves();
    CHECK(!shelf(s, R"({"do":"new"})"));
    joins();
    CHECK(song_now(s).unsaved);
    pad(s, s.other, 1, 62);
    leaves();
    CHECK(!shelf(s, R"({"do":"open","name":"Both"})"));
    joins();
    CHECK(song_now(s).unsaved);  // and with others
    CHECK(!shelf(s, R"({"do":"save","without":true})"));
    // Its last loops could not be stored, so it comes back with those from before
    const band::Edit more = {false, true, {}, band::make_note(960, 480, 64, 90)};
    CHECK(!s.edit(s.other, 1, more, s.shown(1).changed));
    CHECK(!shelf(s, R"({"do":"save"})"));
    s.disk.broken = true;
    leaves();
    s.disk.broken = false;
    joins();
    CHECK(song_now(s).unsaved);
    // It comes while the song is being written
    CHECK(!shelf(s, R"({"do":"save","without":true})"));
    leaves();
    s.disk.later.insert(Bytes(s.other.id, s.other.id + 6));
    s.unit_starts(s.other);
    s.pass(1500);
    CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
    s.pass(2500);
    CHECK(s.notes(1).empty());
    s.shelf.saving = [&] {
        s.disk.later.clear();
        s.pass(500);
        CHECK(!s.notes(1).empty());
    };
    CHECK(!shelf(s, R"({"do":"save","without":true})"));
    CHECK(song_now(s).unsaved);
}

std::string waiting(Stage &s)
{
    std::string all;
    const loop_json::View::Song &v = song_now(s);
    for (const auto &c : v.copies) {
        if (c.id) {
            all += (all.empty() ? "" : ", ") + std::string(c.name[0] ? c.name : "-") + (c.id == v.over ? "<" : "");
        }
    }
    return all;
}
uint32_t copy_id(Stage &s, int i) { return song_now(s).copies[i].id; }
std::string with_id(const std::string &body, const char *key, uint32_t id)
{
    return body.substr(0, body.size() - 1) + ",\"" + key + "\":" + std::to_string(id) + "}";
}
bool plays(Stage &s, int key)
{
    const std::vector<band::Event> n = s.notes(0);
    return std::any_of(n.begin(), n.end(), [&](const band::Event &e) { return e.a == key; });
}

// A song has loops of an instrument that is not here: Open says so, and Save under the same name
// would drop them from the file, so it asks first
TEST(save_does_not_drop_the_loops_of_an_instrument_that_is_away)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    const auto leaves = [&] {
        CHECK(s.main->remove(2, s.now) == Result::Ok);
        s.woken = true;
        s.pass(12000);
        CHECK(s.notes(1).empty());
    };
    const auto joins = [&] {
        s.unit_starts(s.other);
        s.pass(1500);
        CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
        s.pass(2500);
        CHECK(!s.notes(1).empty());
    };
    const auto away = [&] {
        std::string all;
        const loop_json::View::Song &v = song_now(s);
        for (int i = 0; i < v.missings; i++) {
            all += (i ? "," : "") + std::string(v.missing[i]);
        }
        return all;
    };
    CHECK(s.main->rename(2, "Piano") == Result::Ok);
    s.pass(100);
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 60);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})") && away().empty());
    const std::string file = "/fs/s/0.mid";
    CHECK(s.shelf.file.count(file) == 1);
    const Bytes both = s.shelf.file[file];
    // It leaves while the song is open
    leaves();
    CHECK(away() == "Piano" && !song_now(s).unsaved);
    pad(s, s.unit, 0, 51);
    SAYS(shelf(s, R"({"do":"save"})"), "not here");
    SAYS(shelf(s, R"({"do":"save","without":1})"), "not here");
    CHECK(s.shelf.file[file] == both && song_now(s).unsaved);
    // Back with them, there is nothing to ask
    joins();
    CHECK(s.main->rename(2, "Piano") == Result::Ok);  // Remove has made the board forget it
    s.pass(100);
    CHECK(away().empty());
    CHECK(!shelf(s, R"({"do":"save"})"));
    const Bytes again = s.shelf.file[file];
    // Opened without it. A song under another name has only what is here, and nothing is missing then
    leaves();
    CHECK(!shelf(s, R"({"do":"new"})") && away().empty());
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    CHECK(away() == "Piano" && plays(s, 51) && !song_now(s).unsaved);
    SAYS(shelf(s, R"({"do":"save"})"), "not here");
    CHECK(!shelf(s, R"({"do":"new"})") && away().empty());
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})") && away() == "Piano");
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam 2"})") && away().empty());
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(s.shelf.file[file] == again);
    // It comes with others than the file has: those of the file are not here still
    CHECK(!shelf(s, R"({"do":"new"})"));
    joins();
    pad(s, s.other, 1, 65);
    leaves();
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    joins();
    CHECK(away() == "Piano" && song_now(s).unsaved);
    SAYS(shelf(s, R"({"do":"save"})"), "not here");
    // Told so, it saves
    CHECK(!shelf(s, R"({"do":"save","without":true})"));
    CHECK(away().empty() && !song_now(s).unsaved && s.shelf.file[file] != again);
    // One without loops is missed by nobody
    CHECK(!shelf(s, R"({"do":"new"})"));
    pad(s, s.unit, 0, 52);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Alone"})"));
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    CHECK(away().empty() && !shelf(s, R"({"do":"save"})"));
}

// Whatever takes the place of a song that is not saved, the board keeps it as a recovery copy, also
// when the player has said not to save it
TEST(what_was_not_saved_can_be_brought_back)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    std::string offer, left;
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    const Bytes ours = save_song(s, 0);
    pad(s, s.unit, 0, 51);  // Jam has other changes now, and New comes
    CHECK(song_now(s).unsaved && song_now(s).keeps && waiting(s).empty());
    uint32_t opened = song_now(s).opened;
    const auto another = [&] {
        const uint32_t was = opened;
        opened = song_now(s).opened;
        return opened != was;
    };
    CHECK(!another());
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(another() && s.notes(0).empty() && waiting(s) == "Jam" && song_now(s).copies[0].dropped);
    // It waits for an answer, and the new song has a copy of its own beside it
    pad(s, s.unit, 0, 52);
    s.pass(31000);
    CHECK(waiting(s) == "Jam" && s.shelf.file.size() == 5);  // the list, Jam, which one is open, and two copies
    // Back with it. What was there waits now
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK(another() && plays(s, 51) && song_now(s).unsaved && strcmp(song_now(s).name, "Jam") == 0 && waiting(s) == "-");
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK(plays(s, 52) && waiting(s) == "Jam");
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    CHECK(another() && plays(s, 50) && !plays(s, 51) && !song_now(s).unsaved && waiting(s) == "-, Jam<");
    // Nothing is lost by New now, so the copies stay as they are
    CHECK(!shelf(s, R"({"do":"new"})") && waiting(s) == "-, Jam<");
    // Either can be opened, by its number, and one that is not there can not
    const uint32_t jam = copy_id(s, 1);
    SAYS(shelf(s, with_id(R"({"do":"recover"})", "copy", 999)), "no copy");
    SAYS(shelf(s, R"({"do":"recover","copy":"1"})"), "no copy");
    CHECK(!shelf(s, with_id(R"({"do":"recover"})", "copy", jam)));
    CHECK(plays(s, 51) && waiting(s) == "-");
    CHECK(!shelf(s, with_id(R"({"do":"forget"})", "copy", 999)) && waiting(s) == "-");
    CHECK(!shelf(s, with_id(R"({"do":"forget"})", "copy", copy_id(s))) && waiting(s).empty());
    // A file from elsewhere, and one of ours
    CHECK(!open_song(s, foreign_song(4), offer));
    CHECK(!load_song(s, "{\"to\":[0,1]}", left));
    CHECK(another() && waiting(s) == "Jam" && s.notes(0).size() > 1 && song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"forget"})") && waiting(s).empty());
    pad(s, s.unit, 0, 53);
    CHECK(!open_song(s, ours, offer));
    CHECK(!load_song(s, "{}", left));
    CHECK(plays(s, 50) && !plays(s, 53) && waiting(s) == "-");
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK(plays(s, 53));
}

// Both places are taken: which copy goes for the next one is said before it goes, and without that
// nothing is done
TEST(no_copy_goes_without_a_word)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"new"})"));
    pad(s, s.unit, 0, 51);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    pad(s, s.unit, 0, 52);
    CHECK(!shelf(s, R"({"do":"new"})"));
    pad(s, s.unit, 0, 53);
    CHECK(waiting(s) == "Jam, -<");
    // New, for a page that did not say which one may go
    const uint32_t jam = copy_id(s, 0), first = copy_id(s, 1);
    SAYS(shelf(s, R"({"do":"new"})"), "Both places");
    SAYS(shelf(s, with_id(R"({"do":"new"})", "over", jam)), "Both places");
    CHECK(plays(s, 53) && waiting(s) == "Jam, -<");
    // And the copy that is opened is not the one that goes
    SAYS(shelf(s, with_id(with_id(R"({"do":"recover"})", "copy", first), "over", first)), "Both places");
    // By itself only once a page has shown it for 30 s. The board alone looks all the time
    const int saves = s.shelf.saves;
    s.pass(120000);
    CHECK(s.shelf.saves == saves && waiting(s) == "Jam, -<");
    s.loops->look(s.seen, s.now, true);
    s.pass(29000);
    CHECK_EQ(s.shelf.saves, saves);
    s.pass(2000);
    CHECK(s.shelf.saves == saves + 1 && waiting(s) == "Jam");
    // One from before a restart stays longer than what was dropped
    s.restart();
    s.pass(6000);
    CHECK(waiting(s) == "-, Jam<" && !song_now(s).copies[0].dropped);
    CHECK(!shelf(s, R"({"do":"forget"})") && waiting(s) == "Jam");
    pad(s, s.unit, 0, 54);
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(waiting(s) == "-<, Jam");
    pad(s, s.unit, 0, 55);
    CHECK(!shelf(s, with_id(R"({"do":"new","unsaved":"copy"})", "over", copy_id(s, 0))));
    CHECK(waiting(s) == "-<, Jam");
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK(plays(s, 55) && waiting(s) == "Jam");
}

// The page says what it knows of the open song, and the board does what was promised or nothing
TEST(nothing_is_done_when_the_copy_can_not_be_kept)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    std::string offer, left;
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    const Bytes ours = save_song(s, 0);
    pad(s, s.unit, 0, 51);  // another page, or a pad
    for (const char *const what : {R"({"do":"new","unsaved":false})", R"({"do":"open","name":"Jam","unsaved":false})"}) {
        SAYS(shelf(s, what), "changed just now");
        CHECK(plays(s, 51) && waiting(s).empty());
    }
    SAYS(shelf(s, R"({"do":"new","unsaved":"no"})"), "no sense");
    SAYS(shelf(s, R"({"do":"new","unsaved":true})"), "no sense");
    s.shelf.free = 0;
    CHECK(song_now(s).keeps);  // it was not asked yet
    for (int i = 0; i < 2; i++) {
        SAYS(shelf(s, R"({"do":"new","unsaved":"copy"})"), "The board is full");
        CHECK(plays(s, 51) && song_now(s).unsaved && waiting(s).empty());
        CHECK(!song_now(s).keeps);  // and the next question can say so
    }
    SAYS(shelf(s, R"({"do":"open","name":"Jam"})"), "The board is full");
    CHECK(!open_song(s, ours, offer));
    SAYS(load_song(s, R"({"unsaved":"copy"})", left), "The board is full");
    CHECK(plays(s, 51));
    CHECK(!shelf(s, R"({"do":"new","unsaved":"lose"})"));
    CHECK(s.notes(0).empty() && waiting(s).empty());
    CHECK(!shelf(s, R"({"do":"new","unsaved":"copy"})"));  // with nothing to lose
    s.shelf.free = 8 << 20;
    // Not for the room that it says there is, but for what has just failed
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    pad(s, s.unit, 0, 52);
    s.pass(31000);
    s.shelf.broken = true;
    CHECK(song_now(s).keeps);
    SAYS(shelf(s, R"({"do":"new","unsaved":"copy"})"), "The board is full");
    CHECK(plays(s, 52) && !song_now(s).keeps);
    s.shelf.broken = false;
    pad(s, s.unit, 0, 57);
    s.pass(31000);  // the next one works, and the page hears it
    CHECK(song_now(s).keeps && waiting(s).empty());
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(!shelf(s, R"({"do":"forget"})"));
    // The copy of 30 s ago is what there is then
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    pad(s, s.unit, 0, 52);
    s.pass(31000);
    CHECK(song_now(s).keeps);
    pad(s, s.unit, 0, 53);
    s.shelf.free = 0;
    CHECK(!shelf(s, R"({"do":"new","unsaved":"lose"})"));
    CHECK(waiting(s) == "Jam");
    s.shelf.free = 8 << 20;
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK(plays(s, 52) && !plays(s, 53));
}

// The board has a copy of what is open every 30 s, whatever else waits, and what waits stays
TEST(a_copy_of_the_open_song_beside_one_that_waits)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    pad(s, s.unit, 0, 51);
    s.pass(31000);
    s.restart();
    s.pass(6000);
    CHECK(waiting(s) == "Jam");
    CHECK(!shelf(s, R"({"do":"forget"})"));
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));  // the loops of before are dropped
    CHECK(waiting(s) == "-");
    const Bytes before = s.shelf.file[song_list::List::kCopy];
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Intro"})", -1));
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Verse"})", -1));
    s.main->clock().set_tempo(9000, s.now);
    s.pass(31000);
    int saves = s.shelf.saves;
    for (int i = 0; i < 300; i++) {  // a knob that never rests
        s.main->clock().set_tempo(12000 + i % 100, s.now);
        s.pass(1000);
    }
    CHECK(s.shelf.saves > saves + 8 && s.shelf.saves <= saves + 11);  // one write in 30 s
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == before);
    s.restart();  // power gone
    s.pass(6000);
    CHECK(waiting(s) == "Jam, -<");
    CHECK(!shelf(s, R"({"do":"recover","unsaved":"lose"})"));
    CHECK(song_now(s).scenes == 2 && strcmp(song_now(s).name, "Jam") == 0 && song_now(s).unsaved);
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == before);
    // And saved, it needs none
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(waiting(s) == "-" && !s.shelf.file.count(song_list::List::kCopy2));
    // A copy that was put by goes before one from before the restart, which nobody has answered
    pad(s, s.unit, 0, 55);
    CHECK(!shelf(s, R"({"do":"new"})"));
    pad(s, s.unit, 0, 56);
    CHECK(waiting(s) == "Jam<, -");
}

// Any pattern of a loop makes a song something to save, and not only the first
TEST(notes_in_another_pattern_than_the_first_are_not_saved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    CHECK(!song_now(s).unsaved);
    CHECK(!s.edit(s.unit, 0, {false, true, {}, band::make_note(0, 480, 60, 90)}, s.changed_of(0, 9), 9));
    CHECK(song_now(s).unsaved && s.notes(0).empty());
    CHECK(!s.loops->playing(s.now));
    pad(s, s.unit, 0, 50);
    s.main->start_clock(s.now + 50000);
    s.pass(5000);
    CHECK(s.loops->playing(s.now));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK(!song_now(s).unsaved);
}

// All that was in the song is taken back after its copy was written. New drops nothing then, so that
// copy is not offered as if it were something that waits, also not after a restart
TEST(new_leaves_no_copy_when_nothing_is_unsaved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    CHECK(!s.edit(s.unit, 0, {false, true, {}, band::make_note(0, 480, 60, 90)}, s.shown().changed));
    s.pass(31000);
    CHECK(s.shelf.file.count(song_list::List::kCopy) && waiting(s).empty());  // it is of what is open
    CHECK(!s.ask("undo"));
    CHECK(s.notes(0).empty() && !song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(!s.shelf.file.count(song_list::List::kCopy) && waiting(s).empty());
    s.pass(3000);
    while (s.loops->news(s.now)) {
        s.pass(300);
    }
    s.restart();
    s.pass(6000);
    CHECK(waiting(s).empty() && !song_now(s).unsaved);
}

// The copy has loops of an instrument that is not there: opened, it is not given up
TEST(a_copy_with_an_instrument_away_stays)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    pad(s, s.unit, 0, 53);
    pad(s, s.other, 1, 60);
    CHECK(!shelf(s, R"({"do":"new"})") && waiting(s) == "-");
    s.pass(6000);
    const Bytes both = s.shelf.file[song_list::List::kCopy];
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK(plays(s, 53) && waiting(s) == "-");
    pad(s, s.unit, 0, 54);
    s.pass(40000);
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == both && s.shelf.file.count(song_list::List::kCopy2));
}

// A song brings its tempo to the band, and its bar while the clock stands still
TEST(a_song_brings_its_tempo_and_bar)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.unit, 0, 50);
    s.main->clock().set_tempo(9000, s.now);
    CHECK(s.main->clock().set_beats(3));
    s.pass(100);
    const Bytes file = save_song(s, 1767225600);
    s.main->clock().set_tempo(15000, s.now);
    CHECK(s.main->clock().set_beats(4));
    s.pass(100);
    std::string offer, left;
    CHECK(!open_song(s, file, offer));
    CHECK(!load_song(s, "{}", left));
    s.pass(10);
    CHECK_EQ(s.main->clock().tempo(), 9000);
    CHECK_EQ(s.main->clock().beats(), 3);
    CHECK(s.main->clock().set_beats(4));
    s.main->clock().set_tempo(15000, s.now);
    run_clock(s);
    s.pass(100);
    CHECK(!open_song(s, file, offer));
    CHECK(!load_song(s, "{}", left));
    s.pass(10);
    CHECK_EQ(s.main->clock().tempo(), 9000);
    CHECK_EQ(s.main->clock().beats(), 4);  // not under loops that play
}

TEST(a_recovery_copy_of_a_song_that_was_not_saved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    SAYS(shelf(s, R"({"do":"saveAs","name":"Jam"})"), "no notes yet");
    const band::Edit one = {false, true, {}, band::make_note(2880, 480, 50, 90)};
    CHECK(!s.edit(s.unit, 0, one, s.shown().changed));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    s.pass(40000);
    CHECK(!s.shelf.file.count(song_list::List::kCopy));  // saved, nothing to copy
    const band::Edit e = {false, true, {}, band::make_note(0, 480, 60, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    s.pass(1000);
    CHECK(s.shelf.file.count(song_list::List::kCopy));
    CHECK(waiting(s).empty());  // only one from before a restart is offered
    const int saves = s.shelf.saves;
    const band::Edit more = {false, true, {}, band::make_note(960, 480, 64, 90)};
    CHECK(!s.edit(s.unit, 0, more, s.shown().changed));
    s.pass(1000);
    CHECK_EQ(s.shelf.saves, saves);  // not before 30 s
    s.pass(30000);
    CHECK(s.shelf.saves > saves);
    const int copied = s.shelf.saves;
    s.pass(40000);
    CHECK_EQ(s.shelf.saves, copied);  // nothing changed since
    // The web server has the file: the copy waits
    CHECK(s.loops->take_file());
    const band::Edit third = {false, true, {}, band::make_note(1920, 480, 67, 90)};
    CHECK(!s.edit(s.unit, 0, third, s.shown().changed));
    const int before = s.shelf.saves;
    s.pass(31000);
    CHECK_EQ(s.shelf.saves, before);
    s.loops->give_file();
    s.pass(1000);
    CHECK(s.shelf.saves > before);
    // After a restart it is offered, and opens as a song that is not saved
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!s.shelf.file.count(song_list::List::kCopy));  // save drops it
    CHECK(!s.edit(s.unit, 0, {false, true, {}, band::make_note(3360, 480, 55, 90)}, s.shown().changed));
    s.pass(31000);
    CHECK(s.shelf.file.count(song_list::List::kCopy));
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(!s.shelf.file.count(song_list::List::kCopy));
    CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    s.pass(31000);
    CHECK(s.shelf.file.count(song_list::List::kCopy));
    s.begin();
    s.pass(6000);
    CHECK(waiting(s) == "-");
    const Bytes old = s.shelf.file[song_list::List::kCopy];
    CHECK(!s.edit(s.unit, 0, more, s.shown().changed));  // it is not written over until it is answered
    s.pass(31000);
    CHECK(s.shelf.file[song_list::List::kCopy] == old && waiting(s) == "-" && s.shelf.file.count(song_list::List::kCopy2));
    // New, save and open leave it: only Open or Throw away of the copy answer it
    CHECK(!shelf(s, R"({"do":"new","unsaved":"copy"})"));
    CHECK(waiting(s) == "-<, -");  // that one is dropped, and goes before it
    CHECK(!shelf(s, R"({"do":"forget"})"));
    CHECK(!s.edit(s.unit, 0, one, s.shown().changed));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Other"})"));
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == old);
    CHECK(!s.edit(s.unit, 0, more, s.shown().changed));
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == old);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == old);
    CHECK(!s.edit(s.unit, 0, third, s.shown().changed));
    s.pass(31000);
    CHECK(waiting(s) == "-" && s.shelf.file[song_list::List::kCopy] == old);  // not written over either
    CHECK(!shelf(s, R"({"do":"forget"})"));
    CHECK(!s.shelf.file.count(song_list::List::kCopy) && waiting(s).empty());
    SAYS(shelf(s, R"({"do":"recover"})"), "no copy");
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!shelf(s, R"({"do":"new"})") && s.notes(0).empty());
    CHECK(!s.edit(s.unit, 0, e, s.shown().changed));
    s.pass(31000);
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(!shelf(s, R"({"do":"recover"})"));  // with nothing open that would be lost
    CHECK_EQ(s.notes(0).size(), 1u);
    CHECK(song_now(s).unsaved && !song_now(s).name[0] && waiting(s).empty());
    CHECK(s.shelf.file.count(song_list::List::kCopy));  // until it is saved
    // After a restart: opened, it is no longer offered, and copies are made of it again
    CHECK(!s.edit(s.unit, 0, more, s.shown().changed));
    s.pass(31000);
    s.begin();
    s.pass(6000);
    CHECK(waiting(s) == "-");
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Before"})"));
    CHECK(!shelf(s, R"({"do":"recover"})"));
    CHECK_EQ(s.notes(0).size(), 2u);
    CHECK(waiting(s).empty() && song_now(s).unsaved);
    const int last = s.shelf.saves;
    CHECK(!s.edit(s.unit, 0, third, s.shown().changed));
    s.pass(31000);
    CHECK(s.shelf.saves > last);
}

// The settings of the instruments in a song ----------------------------------------------------

namespace {

const uint16_t kField = 0x1000;  // the first setting of the first sound of a SID, which starts at -64

// The record of the settings of a track in one of our files, from its letter on. Null if there is none
uint8_t *set_record(Bytes &file, int track)
{
    for (size_t at = 14; at + 8 <= file.size();) {
        const size_t n = static_cast<size_t>(file[at + 4]) << 24 | file[at + 5] << 16 | file[at + 6] << 8 | file[at + 7];
        if (memcmp(&file[at], "QBnd", 4) == 0) {
            for (size_t r = at + 9; r + 4 < at + 8 + n;) {
                const size_t size = static_cast<size_t>(file[r]) << 24 | file[r + 1] << 16 | file[r + 2] << 8 | file[r + 3];
                if (file[r + 4] == 'S' && file[r + 5] == track) {
                    return &file[r + 4];
                }
                r += 4 + size;
            }
        }
        at += 8 + n;
    }
    return nullptr;
}

void put_value(uint8_t *record, int i, int number, int low, int value)  // the i-th of the record
{
    uint8_t *const p = record + 5 + 6 * i;
    const int v[3] = {number, low, value};
    for (int k = 0; k < 3; k++) {
        p[2 * k] = static_cast<uint8_t>(v[k]);
        p[2 * k + 1] = static_cast<uint8_t>(v[k] >> 8);
    }
}

// The SID's sounds and what goes with them, set on the SID itself. Each in its range, as the SID
// keeps them: field up to 127, since the first setting of a sound goes from -64 to 63
void sounds_on(Unit &u, int transpose, int sound, int field)
{
    std::map<uint16_t, uint16_t> &v = u.sid_value;
    v[1] = static_cast<uint16_t>(sound + 100);  // volume
    v[16] = static_cast<uint16_t>(sound % 3);   // chip model
    v[18] = static_cast<uint16_t>(transpose + 36);
    v[22] = static_cast<uint16_t>(sound);
    v[kField] = static_cast<uint16_t>(field);
    v[kField + 3] = static_cast<uint16_t>(field + 1);
    v[0x1200 + 76] = static_cast<uint16_t>(field + 2);
}
bool sounds_are(const Unit &u, int transpose, int sound, int field)
{
    return u.sid(1) == sound + 100 && u.sid(16) == sound % 3 && u.sid(18) == transpose + 36 && u.sid(22) == sound && u.sid(kField) == field &&
           u.sid(kField + 3) == field + 1 && u.sid(0x1200 + 76) == field + 2;
}

}  // namespace

// What the instruments are set to goes into the song when it is saved, and back to them when it
// is opened: the sounds and what makes them sound as they did, not what belongs to the instrument.
// As SETTINGs of 56 values, with a key still on time, and never again by themselves
TEST(a_song_keeps_the_sounds_of_its_instruments)
{
    Stage s(true);
    s.unit.sid_list = s.other.settings = true;
    s.unit.abilities |= band::CAN_SETTINGS;
    s.other.abilities |= band::CAN_SETTINGS;
    if (!s.join()) {
        return;
    }
    CHECK(s.main->choose(1, s.now) == Result::Ok);
    sounds_on(s.unit, 12, 40, 30);
    s.unit.sid_value[2] = 1;  // silent, and its switch: of the instrument
    s.unit.sid_value[band::SET_SHARES_PORT] = 1;
    s.other.value[0] = 77;
    s.other.value[2] = 1234;
    s.pass(2000);
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK_EQ(song_now(s).sounds, 3);
    {  // what the file keeps: of the SID only what belongs to the song
        const Bytes file = save_song(s, 0);
        std::unique_ptr<band::MidiReader> reader(new band::MidiReader);
        std::unique_ptr<band::Sets> kept(new band::Sets);
        CHECK(reader->open(file.data(), file.size()) == nullptr);
        CHECK(reader->sets(*kept));
        CHECK_EQ(kept->track[0].count, 241);
        CHECK_EQ(kept->track[0].kind, band::UNIT_SID);
        for (int i = 0; i < kept->track[0].count; i++) {
            CHECK(kept->track[0].at[i].number == 1 || kept->track[0].at[i].number >= band::SET_OWN);
            CHECK(kept->track[0].at[i].number != 2 && kept->track[0].at[i].number != band::SET_SHARES_PORT);
        }
    }
    // The player changes them on the instruments
    sounds_on(s.unit, 0, 3, 100);
    s.unit.sid_value[2] = 0;
    s.unit.sid_value[band::SET_SHARES_PORT] = 0;
    s.other.value[0] = 5;
    s.other.value[1] = 1;
    s.other.value[2] = 6;
    s.pass(1000);
    s.unit.sets.clear();
    const int settings = s.unit.to_type[band::MSG_SETTING], others = s.other.to_type[band::MSG_SETTING];
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.key(0x90, 60, 100);
    int key_ms = 0;
    for (; key_ms < 200 && !s.unit.down[0][60]; key_ms++) {
        s.pass(1);
    }
    s.key(0x80, 60, 0);
    const int set_ms = s.Both::until(2000, [&] { return sounds_are(s.unit, 12, 40, 30); }) + key_ms;
    s.pass(1000);
    printf("  a SID: %d values in %d SETTINGs, all there after %d ms, a key after %d ms\n", static_cast<int>(s.unit.sets.size()),
           s.unit.to_type[band::MSG_SETTING] - settings, set_ms, key_ms);
    CHECK(key_ms <= 20);
    CHECK(set_ms >= key_ms);
    CHECK(sounds_are(s.unit, 12, 40, 30));
    CHECK(s.unit.sid(2) == 0 && s.unit.sid(band::SET_SHARES_PORT) == 0);
    CHECK_EQ(s.unit.sets.size(), size_t{241});
    CHECK_EQ(s.unit.to_type[band::MSG_SETTING] - settings, 5);  // 241 in 56 at most
    std::set<uint16_t> numbers;
    int sound_at = -1, field_at = -1;
    for (size_t i = 0; i < s.unit.sets.size(); i++) {
        const uint16_t n = s.unit.sets[i].first;
        numbers.insert(n);
        CHECK(n == 1 || n >= band::SET_OWN);
        CHECK(n < 25 || n > 32);  // no press
        sound_at = n == 22 && sound_at < 0 ? static_cast<int>(i) : sound_at;
        field_at = n == kField && field_at < 0 ? static_cast<int>(i) : field_at;
    }
    CHECK_EQ(numbers.size(), size_t{241});
    CHECK(sound_at >= 0 && sound_at < field_at);  // a sound before its settings, which it would bring
    CHECK(s.other.value[0] == 77 && s.other.value[2] == 1234 && s.other.value[1] == 1);
    CHECK_EQ(s.other.to_type[band::MSG_SETTING] - others, 1);
    // What the player changes after that is his
    s.unit.sets.clear();
    s.unit.sid_value[18] = 30;
    s.pass(5000);
    CHECK(s.unit.sets.empty() && s.unit.sid(18) == 30);
}

// Played from its start, a song sets its sounds again, from another entry not. One from another
// program has none. An instrument that is away when the song is opened gets them once it is back
TEST(a_song_sets_its_sounds_again_from_its_start)
{
    Stage s(true);
    s.unit.sid_list = s.other.settings = true;
    s.unit.abilities |= band::CAN_SETTINGS;
    s.other.abilities |= band::CAN_SETTINGS;
    if (!s.join()) {
        return;
    }
    s.pass(2000);
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(8), offer));
    const int before = s.unit.to_type[band::MSG_SETTING] + s.other.to_type[band::MSG_SETTING];
    CHECK(!load_song(s, "{\"to\":[0,1]}", left));
    CHECK(!song(s, ",\"play\":0"));
    s.pass(500);
    CHECK_EQ(s.unit.to_type[band::MSG_SETTING] + s.other.to_type[band::MSG_SETTING], before);
    CHECK_EQ(song_now(s).sounds, 0);
    CHECK(!song(s, ",\"stop\":true"));
    sounds_on(s.unit, -5, 7, 9);
    s.other.value[2] = 500;
    s.pass(1000);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Tune"})"));
    CHECK(song_now(s).entries > 1);
    sounds_on(s.unit, 1, 2, 3);
    s.other.value[2] = 2;
    s.pass(1000);
    CHECK(!song(s, ",\"play\":1"));
    s.pass(1000);
    CHECK(sounds_are(s.unit, 1, 2, 3) && s.other.value[2] == 2);
    CHECK(!song(s, ",\"stop\":true"));
    CHECK(!song(s, ",\"play\":0"));
    s.pass(1000);
    CHECK(sounds_are(s.unit, -5, 7, 9) && s.other.value[2] == 500);
    // Away while it is opened
    sounds_on(s.unit, 1, 2, 3);
    s.pass(1000);
    s.unit.mute = true;
    s.pass(6000);
    CHECK(!s.here());
    CHECK(!shelf(s, R"({"do":"open","name":"Tune"})"));
    s.pass(1000);
    CHECK(sounds_are(s.unit, 1, 2, 3));
    s.unit.mute = false;
    s.pass(4000);
    CHECK(s.here());
    CHECK(sounds_are(s.unit, -5, 7, 9));
    // A new song forgets what was still due
    sounds_on(s.unit, 1, 2, 3);
    s.pass(1000);
    s.unit.mute = true;
    s.pass(6000);
    CHECK(!shelf(s, R"({"do":"open","name":"Tune"})"));
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK_EQ(song_now(s).sounds, 0);
    s.unit.mute = false;
    s.pass(4000);
    CHECK(s.here() && sounds_are(s.unit, 1, 2, 3));
}

// A file from outside: only numbers that the instrument offers and a song keeps, each in its range,
// and only for the kind of instrument it was made with
TEST(a_hostile_song_sets_nothing_it_should_not)
{
    Stage s;
    s.unit.sid_list = true;
    s.unit.takes_skin = true;
    s.unit.abilities |= band::CAN_SKIN | band::CAN_SETTINGS;
    if (!s.join()) {
        return;
    }
    sounds_on(s.unit, 12, 40, 30);
    s.pass(2000);
    pad(s, s.unit, 0, 50);
    const Bytes good = save_song(s, 0);
    Bytes file = good;
    uint8_t *const r = set_record(file, 0);
    if (!CHECK(r != nullptr) || !CHECK_EQ(r[5 + 6 * 10], kField & 255)) {
        return;
    }
    put_value(r, 0, band::SET_MUTE, 0, 1);      // in place of the volume
    put_value(r, 1, band::SET_SKIN, 0, 5);      // of the chip model
    put_value(r, 2, 25, 0, 1);                  // of the 6581 curve: a press, stop all sound
    put_value(r, 3, 18, -36, band::kFullValue);  // transpose out of its range
    put_value(r, 10, kField, -100, 0);          // below its lowest
    put_value(r, 11, 0x1F00, 0, 1);             // a number it does not offer
    put_value(r, 12, band::SET_SHARES_PORT, 0, 1);
    sounds_on(s.unit, 0, 3, 100);
    s.unit.sid_value[17] = 4;
    s.pass(1000);
    s.unit.sets.clear();
    std::string offer, left;
    CHECK(!open_song(s, file, offer));
    CHECK_EQ(number_in(offer, "ours"), 1);
    CHECK(!load_song(s, "{}", left));
    s.pass(1000);
    CHECK_EQ(s.unit.sid(2), 0);
    CHECK_EQ(s.unit.skin_is, 0);
    CHECK_EQ(s.unit.sid(band::SET_SHARES_PORT), 0);
    CHECK(s.unit.sid(1) == 103 && s.unit.sid(16) == 0 && s.unit.sid(17) == 4 && s.unit.sid(18) == 36 && s.unit.sid(kField) == 100);
    CHECK(s.unit.sid(22) == 40 && s.unit.sid(kField + 3) == 31);  // the rest is taken
    CHECK_EQ(s.unit.sets.size(), size_t{241 - 7});
    // Made with a synth: nothing for a SID
    file = good;
    set_record(file, 0)[2] = band::UNIT_SYNTH;
    sounds_on(s.unit, 0, 3, 100);
    s.pass(1000);
    s.unit.sets.clear();
    CHECK(!open_song(s, file, offer));
    CHECK(!load_song(s, "{}", left));
    s.pass(1000);
    CHECK(s.unit.sets.empty() && sounds_are(s.unit, 0, 3, 100));
}

namespace {

// Up to ms, 10 at a time, until it holds. The ms it took, or -1
template <typename F> int within(Stage &s, int ms, F holds)
{
    for (int at = 0; at <= ms; at += 10) {
        if (holds()) {
            return at;
        }
        s.pass(10);
    }
    return -1;
}

bool sid_band(Stage &s, bool two)
{
    s.unit.sid_list = s.other.sid_list = true;
    s.unit.abilities |= band::CAN_SETTINGS;
    s.other.abilities |= band::CAN_SETTINGS;
    (void)two;  // join() adds the second one if the stage has it
    return s.join();
}

}  // namespace

// What the song sends an instrument arrives, also when it starts again while they are on their
// way. Once they have arrived they are not sent again
TEST(a_song_reaches_an_instrument_that_starts_again_meanwhile)
{
    Stage s;
    if (!sid_band(s, false)) {
        return;
    }
    sounds_on(s.unit, 12, 40, 30);
    s.pass(2000);
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    sounds_on(s.unit, 0, 3, 100);
    s.pass(1000);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(12);
    CHECK(!sounds_are(s.unit, 12, 40, 30));  // half of them are there
    s.unit_starts(s.unit);
    const int again = within(s, 30000, [&] { return s.here() && sounds_are(s.unit, 12, 40, 30); });
    printf("  started again while they were sent: all there %d ms later\n", again);
    CHECK(again >= 0);
    s.pass(4000);  // past kSettledUs of Looping
    // Arrived: nothing goes again, also not after the next start
    s.pass(4000);  // past kSettledUs of Looping
    s.unit.sets.clear();
    sounds_on(s.unit, 0, 3, 100);
    s.unit_starts(s.unit);
    CHECK(within(s, 30000, [&] { return s.here(); }) >= 0);
    s.pass(5000);
    CHECK(s.unit.sets.empty() && sounds_are(s.unit, 0, 3, 100));
}

// One that is switched off just before Open, while the board still counts it as here, gets them
// once it is back. With a list of one page and with the SID's full list of 254, several of whose
// values have changed since Save: the main board has to have the whole list again first
TEST(a_song_reaches_an_instrument_that_was_off_at_open)
{
    for (const bool full : {false, true}) {
        Stage s;
        s.unit.settings = !full;
        s.unit.sid_list = full;
        s.unit.abilities |= band::CAN_SETTINGS;
        if (!s.join()) {
            return;
        }
        const auto saved = [&] { return full ? sounds_are(s.unit, 12, 40, 30) : s.unit.value[0] == 77 && s.unit.value[2] == 1234; };
        const auto played = [&] { return full ? sounds_are(s.unit, 0, 3, 100) : s.unit.value[0] == 5 && s.unit.value[2] == 6; };
        if (full) {
            sounds_on(s.unit, 12, 40, 30);
        } else {
            s.unit.value[0] = 77;
            s.unit.value[2] = 1234;
        }
        s.pass(2000);
        pad(s, s.unit, 0, 50);
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        if (full) {
            sounds_on(s.unit, 0, 3, 100);
        } else {
            s.unit.value[0] = 5;
            s.unit.value[2] = 6;
        }
        s.pass(4000);
        s.unit.on = false;
        CHECK(s.here());
        CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
        s.pass(9000);
        CHECK(!s.here() && played());
        s.unit.on = true;
        s.unit_starts(s.unit);
        const int back = within(s, 30000, [&] { return s.here() && saved(); });
        int count = 0;
        uint32_t list = 0;
        CHECK(s.main->settings(1, count, list) && count == (full ? Unit::kSidRows : 3));
        printf("  off at Open, a list of %d: all there %d ms after it was on again\n", count, back);
        CHECK(back >= 0);
    }
}

// The sounds of a track are for the instrument that had it: not for another that takes its place.
// With lists of one page and with the SID's full list, as in a_song_reaches_an_instrument_that_was_off_at_open
TEST(a_song_gives_no_sounds_to_another_instrument_at_that_place)
{
    for (const bool full : {false, true}) {
        Stage s(true);
        s.unit.settings = s.other.settings = !full;
        s.unit.sid_list = s.other.sid_list = full;
        s.unit.abilities |= band::CAN_SETTINGS;
        s.other.abilities |= band::CAN_SETTINGS;
        if (!s.join()) {
            return;
        }
        if (full) {
            sounds_on(s.unit, 12, 40, 30);
            sounds_on(s.other, 0, 3, 100);
        } else {
            s.unit.value[0] = 77;
            s.unit.value[2] = 1234;
            s.other.value[0] = 5;
            s.other.value[2] = 6;
        }
        s.pass(2000);
        pad(s, s.unit, 0, 50);
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        CHECK(s.main->remove(2, s.now) == Result::Ok);
        s.woken = true;
        s.pass(12000);
        s.unit_starts(s.other);
        s.pass(1500);
        s.unit.mute = true;  // away when the song is opened, so its sounds wait for it
        s.pass(6000);
        CHECK(!s.here());
        CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
        s.pass(1000);
        CHECK(s.main->remove(1, s.now) == Result::Ok);  // and in the same moment another one takes its place
        CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
        uint8_t id[6];
        CHECK(s.main->who(1, id) && memcmp(id, s.other.id, 6) == 0);
        s.woken = true;
        s.pass(5000);
        int count = 0;
        uint32_t list = 0;
        // Its list is there, so it could have been set
        CHECK(s.main->settings(1, count, list) && count == (full ? Unit::kSidRows : 3));
        CHECK(full ? sounds_are(s.other, 0, 3, 100) : s.other.value[0] == 5 && s.other.value[2] == 6);
    }
}

// Played from its start, a song sets sounds only on the instruments that have its loops now: not
// on one whose loops of its own are still being stored or read at that place
TEST(a_song_sets_no_sounds_on_an_instrument_that_left)
{
    Stage s;
    s.unit.settings = true;
    s.unit.abilities |= band::CAN_SETTINGS;
    if (!s.join()) {
        return;
    }
    s.pass(2000);
    std::string offer, left;
    CHECK(!open_song(s, foreign_song(8), offer));
    CHECK(!load_song(s, "{\"to\":[0]}", left));
    s.unit.value[0] = 77;
    s.unit.value[2] = 1234;
    s.pass(1000);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Tune"})"));
    CHECK(song_now(s).entries > 1 && song_now(s).sounds == 1);
    s.unit.value[0] = 5;
    s.unit.value[2] = 6;
    s.pass(1000);
    s.keep_at = INT64_MAX;  // its loops are not stored yet, so it has not left the track
    CHECK(s.main->remove(1, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    s.unit_starts(s.unit);
    s.pass(1500);
    CHECK(s.main->add(s.unit.id, s.now) == Result::Ok);
    s.pass(2500);
    uint8_t id[6];
    CHECK(s.main->who(1, id) && memcmp(id, s.unit.id, 6) == 0);
    s.unit.sets.clear();
    CHECK(!song(s, ",\"play\":0"));
    s.pass(2000);
    int count = 0;
    uint32_t list = 0;
    CHECK(s.main->settings(1, count, list) && count == 3);  // its list is there, so it could have been set
    CHECK(s.unit.sets.empty() && s.unit.value[0] == 5 && s.unit.value[2] == 6);
    s.keep_at = 0;
}

// The sounds of a track whose loops went nowhere at Open are not counted, and Save drops them
TEST(a_song_forgets_the_sounds_of_a_track_that_went_nowhere)
{
    Stage s(true);
    if (!sid_band(s, true)) {
        return;
    }
    sounds_on(s.unit, 12, 40, 30);
    sounds_on(s.other, 0, 3, 100);
    s.pass(2000);
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 60);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK_EQ(song_now(s).sounds, 3);  // a bit for each track
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(500);
    CHECK_EQ(song_now(s).sounds, 1);
    const Bytes file = save_song(s, 0);
    std::unique_ptr<band::MidiReader> reader(new band::MidiReader);
    std::unique_ptr<band::Sets> kept(new band::Sets);
    CHECK(reader->open(file.data(), file.size()) == nullptr);
    CHECK(reader->sets(*kept));
    CHECK(kept->track[0].count == 241 && kept->track[1].count == 0);
}

// The scenes and the order of the song as the page changes them, loops/song_edit.h ---------------

namespace {

// With the number of the song that the page has seen, or the one there is
const char *edit_song(Stage &s, const std::string &request, long long number = -1)
{
    cJSON *const body = cJSON_Parse(request.c_str());
    CHECK(body != nullptr);
    cJSON_AddNumberToObject(body, "changed", static_cast<double>(number >= 0 ? number : song_now(s).changed));
    uint32_t changed = 0;
    const char *const problem = s.loops->change(body, s.now, changed);
    cJSON_Delete(body);
    CHECK_EQ(changed, song_now(s).changed);
    s.woken = true;
    return problem;
}

TEST(why_a_song_can_not_be_saved)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(100);
    s.main->clock().set_tempo(15000, s.now);  // a tempo alone is no song
    s.pass(100);
    SAYS(shelf(s, R"({"do":"saveAs","name":"Jam"})"), "This song has no notes yet");
    CHECK(save_song(s, 0).empty());
    SAYS(s.loops->why_not_written(), "no notes yet");
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Intro"})"));
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));  // scenes are
    CHECK(!song_now(s).unsaved);
}

std::string scenes(Stage &s)  // without the number
{
    Json j;
    CHECK(s.loops->song(j));
    const std::string text = j.take(), number = "{\"changed\":" + std::to_string(song_now(s).changed) + ",";
    CHECK(text.compare(0, number.size(), number) == 0);
    return text.substr(number.size());
}

const char *past(Stage &s, const char *what)
{
    const std::string text = std::string("{\"do\":\"") + what + "\",\"past\":" + std::to_string((s.shown(), s.seen.past.changes)) + "}";
    cJSON *const body = cJSON_Parse(text.c_str());
    uint32_t changed = 0;
    const char *const problem = s.loops->change(body, s.now, changed);
    cJSON_Delete(body);
    s.woken = true;
    return problem;
}

}  // namespace

TEST(the_page_edits_the_song_and_takes_it_back)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    pad(s, s.unit, 0, 50);
    pad(s, s.other, 1, 60);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    while (s.loops->news(s.now)) {
        s.pass(300);
    }
    CHECK(!edit_song(s, R"({"do":"addScene","name":"Intro"})"));
    CHECK(s.loops->news(s.now));  // the page hears of it
    CHECK(song_now(s).unsaved && song_now(s).scenes == 1 && !song_now(s).repeat);
    CHECK(!edit_song(s, R"({"do":"setCell","scene":0,"track":0,"play":0})"));
    CHECK(!edit_song(s, R"({"do":"copyScene","scene":0,"name":"Verse"})"));
    CHECK(!edit_song(s, R"({"do":"setCell","scene":1,"track":1,"play":0})"));
    CHECK(!edit_song(s, R"({"do":"addEntry","scene":0,"bars":2})"));
    CHECK(!edit_song(s, R"({"do":"addEntry","scene":1,"bars":4})"));
    CHECK(!edit_song(s, R"({"do":"repeatSong","on":true})"));
    CHECK(song_now(s).repeat && song_now(s).entries == 2 && song_now(s).bars == 6);
    const std::string all = scenes(s);
    CHECK(all == R"("repeat":true,"scenes":[{"name":"Intro","cells":[0,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]},{"name":"Verse","cells":[0,0,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1]}],"order":[[0,2],[1,4]]})");
    SAYS(edit_song(s, R"({"do":"deleteScene","scene":0})", song_now(s).changed - 1), "changed meanwhile");
    // A step of the name or the tempo in between leaves the scenes as they are, and the other way round
    CHECK(!song(s, R"(,"title":"Other")"));
    CHECK(!edit_song(s, R"({"do":"deleteScene","scene":0})"));
    CHECK(song_now(s).entries == 1 && s.seen.past.undo.what == band::Looper::What::SceneDelete && s.seen.past.undo.track == -1);
    CHECK(!turn_clock(s, R"({"do":"tempo","tempo":13000})"));
    const int tempo = s.main->clock().tempo();
    CHECK(!past(s, "undo"));
    CHECK(s.main->clock().tempo() != tempo && song_now(s).entries == 1);
    CHECK(!past(s, "undo"));
    CHECK(scenes(s) == all && strcmp(song_now(s).title, "Other") == 0);
    CHECK(!past(s, "undo"));
    CHECK(scenes(s) == all && strcmp(song_now(s).title, "Jam") == 0);
    CHECK(!past(s, "redo") && !past(s, "redo"));
    CHECK(song_now(s).entries == 1 && strcmp(song_now(s).title, "Other") == 0);
    CHECK(!past(s, "undo"));
    // It plays, and an edit does not stop it
    s.changed = 0;
    CHECK(!song(s, ",\"play\":0"));
    CHECK(!s.ask("record", &s.other, 1, ",\"on\":true"));  // starts the clock
    s.pass(3500);
    CHECK_EQ(song_now(s).entry, 0);
    CHECK(!edit_song(s, R"({"do":"moveEntry","entry":0,"to":1})"));
    CHECK_EQ(song_now(s).entry, 1);
    CHECK(!edit_song(s, R"({"do":"deleteScene","scene":0})"));
    CHECK(song_now(s).playing && song_now(s).entry == -1);  // on the next bar line
    s.pass(2100);
    CHECK(song_now(s).playing && song_now(s).entry == 0);
    CHECK(!edit_song(s, R"({"do":"deleteEntry","entry":0})"));
    CHECK(!song_now(s).playing && strcmp(s.is(1), "stopped") != 0);
    CHECK(!s.ask("record", &s.other, 1, ",\"on\":false"));
    // Saved and opened again it has its names, and nothing to take back
    CHECK(!past(s, "undo") && !past(s, "undo") && !past(s, "undo"));
    CHECK(scenes(s) == all);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Two"})"));
    const uint32_t number = song_now(s).changed;
    CHECK(!shelf(s, R"({"do":"new"})"));
    CHECK(song_now(s).changed != number && song_now(s).scenes == 0 && !song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"open","name":"Two"})"));
    CHECK(scenes(s) == all && s.seen.past.undos == 0 && !song_now(s).unsaved);
}

TEST(the_page_hears_which_patterns_have_notes)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    pad(s, s.other, 1, 60);
    const band::Edit e = {false, true, {}, band::make_note(0, 480, 60, 90)};
    CHECK(!s.edit(s.unit, 0, e, s.changed_of(0, 9), 9));  // one that is not open
    s.pass(300);
    CHECK(s.loops->news(s.now));
    s.shown();
    Json j;
    s.loops->patterns(j);
    const std::string wanted = "{\"changed\":" + std::to_string(s.seen.patterns) + ",\"beats\":4,\"tracks\":[[[9,1,1," + std::to_string(s.changed_of(0, 9)) + "]],[[0," +
                               std::to_string(s.shown(1).bars) + "," + std::to_string(s.notes(1).size()) + "," + std::to_string(s.changed_of(1, 0)) + "]],[],[],[],[],[],[],[],[],[],[]]}";
    CHECK(j.text() == wanted);
    CHECK_EQ(s.notes(0, 9).size(), size_t{1});
    // An edit that goes on with the last one, as a key that is held down: no new step, but the notes
    while (s.loops->news(s.now)) {
        s.pass(300);
    }
    const band::Edit on = {true, true, e.in, band::make_note(0, 480, 61, 90)};
    const uint32_t steps = s.seen.past.changes;
    CHECK(!s.edit(s.unit, 0, on, s.changed_of(0, 9), 9, true));
    s.pass(300);
    CHECK((s.shown(), s.seen.past.changes) == steps);
    CHECK(s.loops->news(s.now));
    // Another pattern to record into, for the instrument that is there
    CHECK(!s.ask("openPattern", &s.unit, 0, ",\"was\":0", 9));
    CHECK_EQ(s.shown().slot, 9);
    CHECK(song_now(s).unsaved);
    SAYS(s.ask("openPattern", &s.other, 0, ",\"was\":9", 3), "not at this place");
    CHECK(!past(s, "undo"));
    CHECK_EQ(s.shown().slot, 0);
}

TEST(a_song_edit_is_for_the_instruments_the_page_showed)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    s.pass(200);
    CHECK(!edit_song(s, R"({"do":"addScene"})"));
    uint32_t seen = song_now(s).changed;
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    SAYS(edit_song(s, R"({"do":"setCell","scene":0,"track":1,"play":2})", seen), "changed meanwhile");
    seen = song_now(s).changed;
    s.unit_starts(s.other);
    s.pass(1500);
    CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
    s.pass(2500);
    SAYS(edit_song(s, R"({"do":"setCell","scene":0,"track":1,"play":2})", seen), "changed meanwhile");
    CHECK(!edit_song(s, R"({"do":"setCell","scene":0,"track":1,"play":2})"));
}

// A sound or a setting that the song keeps, changed at the instrument or here, makes it not saved
TEST(a_changed_sound_makes_the_song_unsaved)
{
    Stage s(true);
    if (!sid_band(s, true)) {
        return;
    }
    sounds_on(s.unit, 12, 40, 30);
    s.pass(2000);
    CHECK(!song_now(s).unsaved);  // no loops and nothing kept: it is in no song yet
    pad(s, s.unit, 0, 50);
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    s.unit_starts(s.other);
    s.pass(1500);
    CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
    s.pass(6000);
    CHECK(!song_now(s).unsaved);
    // One that has no part in the song. Once the song was saved with its sounds, it has
    CHECK(s.main->change(2, 18, 3, s.now) == Result::Ok);
    s.other.sid_value[20] = 1;
    s.pass(1500);
    CHECK(!song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(s.main->change(2, 18, 4, s.now) == Result::Ok);
    s.pass(50);
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"save"})"));
    s.pass(1500);
    CHECK(!song_now(s).unsaved);
    // At the instrument
    while (s.loops->news(s.now)) {
        s.pass(300);
    }
    s.unit.sid_value[18] = 30;
    s.pass(500);
    CHECK(song_now(s).unsaved);
    CHECK(s.loops->news(s.now));  // the page hears of it
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(!song_now(s).unsaved);
    // From here, by the page as by a knob. The same value is no change
    CHECK(s.main->change(1, 18, 31, s.now) == Result::Ok);
    s.pass(50);
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"save"})"));
    CHECK(s.main->change(1, 18, 31, s.now) == Result::Ok);
    s.pass(1500);
    CHECK(!song_now(s).unsaved);
    // What belongs to the instrument is none of it
    s.unit.sid_value[2] = 1;
    s.unit.sid_value[band::SET_SHARES_PORT] = 1;
    s.pass(1500);
    CHECK(s.main->change(1, 2, 0, s.now) == Result::Ok);
    s.pass(1500);
    CHECK(!song_now(s).unsaved);
    // One that has loops in the song has a part in it by them, though it keeps no sounds of it
    pad(s, s.other, 1, 60);
    s.pass(1000);
    CHECK(s.main->remove(2, s.now) == Result::Ok);
    s.woken = true;
    s.pass(12000);
    CHECK(!shelf(s, R"({"do":"new"})"));
    pad(s, s.unit, 0, 50);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Third"})"));
    s.unit_starts(s.other);
    s.pass(1500);
    CHECK(s.main->add(s.other.id, s.now) == Result::Ok);
    s.pass(6000);
    CHECK(!s.notes(1).empty() && song_now(s).sounds == 1 && song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Fourth"})"));
    for (auto &f : s.shelf.file) {
        uint8_t *const of_it = set_record(f.second, 1);
        if (of_it) {
            *of_it = 'x';  // a record that nobody knows is skipped
        }
    }
    CHECK(!shelf(s, R"({"do":"open","name":"Fourth"})"));
    s.pass(6000);
    CHECK(!s.notes(1).empty() && song_now(s).sounds == 1 && !song_now(s).unsaved);
    CHECK(s.main->change(2, 18, 9, s.now) == Result::Ok);
    s.pass(50);
    CHECK(song_now(s).unsaved);
}

TEST(a_song_that_sets_its_sounds_is_still_saved)
{
    Stage s(true);
    if (!sid_band(s, true)) {
        return;
    }
    sounds_on(s.unit, 12, 40, 30);
    sounds_on(s.other, 3, 41, 50);
    s.pass(2000);
    pad(s, s.unit, 0, 50);
    CHECK(!edit_song(s, R"({"do":"addScene"})") && !edit_song(s, R"({"do":"addEntry","scene":0,"bars":2})"));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    const auto stays = [&](int ms) { return within(s, ms, [&] { return song_now(s).unsaved; }) < 0; };
    // Opened, with sounds changed just before, so that both instruments still tell that while the
    // song sets them, and one of them answers late
    sounds_on(s.unit, 0, 3, 100);
    sounds_on(s.other, 0, 3, 100);
    s.pass(1000);
    s.unit.sid_value[18] = 5;
    s.unit.sid_value[19] = 1;
    s.other.sid_value[18] = 5;
    s.pass(3);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(20);
    s.other.mute = true;
    s.pass(700);
    s.other.mute = false;
    CHECK(stays(9000));
    CHECK(sounds_are(s.unit, 12, 40, 30) && sounds_are(s.other, 3, 41, 50));
    // Played from its start, which sets them again
    sounds_on(s.other, 0, 3, 100);
    s.pass(1000);
    CHECK(song_now(s).unsaved);
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    CHECK(!song(s, ",\"play\":0"));
    CHECK(stays(9000));
    // One that starts again tells its list anew, a page at a time, and other sounds in it
    s.unit_starts(s.unit);
    sounds_on(s.unit, 1, 2, 3);
    CHECK(stays(12000));
    CHECK(s.here());

    // One that is away at Open gets them once it is back
    s.unit.on = false;
    s.pass(9000);
    CHECK(!s.here());
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(1000);
    s.unit.on = true;
    s.unit_starts(s.unit);
    CHECK(stays(20000));
    CHECK(s.here() && sounds_are(s.unit, 12, 40, 30));
    // Turned and turned back while they are still settling, it is what the song says
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(1000);
    s.unit.sid_value[18] = 5;
    s.pass(500);
    s.main->view(s.Both::view, s.now);
    const auto &now_is = s.Both::view.unit[0];
    CHECK(std::any_of(now_is.change, now_is.change + now_is.changed, [](const auto &c) { return c.number == 18 && c.value == 5; }));
    s.unit.sid_value[18] = 48;
    CHECK(stays(6000));
    // Changed and left like that, it is not
    CHECK(!shelf(s, R"({"do":"open","name":"Jam"})"));
    s.pass(1500);
    s.unit.sid_value[18] = 5;
    CHECK(within(s, 5000, [&] { return song_now(s).unsaved; }) >= 0);
    // And after that at once
    CHECK(!shelf(s, R"({"do":"open","name":"Jam","unsaved":"lose"})"));
    CHECK(stays(5000));
    s.unit.sid_value[18] = 5;
    s.pass(300);
    CHECK(song_now(s).unsaved);
}

TEST(a_knob_that_a_loop_turns_leaves_the_song_saved)
{
    Stage s;
    if (!sid_band(s, false)) {
        return;
    }
    s.pass(2000);
    band::Event turned;
    const uint8_t msg[3] = {0xB0, 74, 99};
    CHECK(band::make_event(msg, 960, turned));
    CHECK(!s.edit(s.unit, 0, {false, true, {}, turned}, s.shown().changed));
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    CHECK(!s.ask("play", &s.unit, 0));
    s.main->start_clock(s.now + 50000);
    s.woken = true;
    size_t heard = s.unit.all.size();
    int turns = 0;
    for (int ms = 0; ms < 9000; ms += 10) {
        s.pass(10);
        for (; heard < s.unit.all.size(); heard++) {
            const Bytes &m = s.unit.all[heard];
            if (m.size() == 3 && (m[0] & 0xF0) == 0xB0 && m[1] == 74) {
                s.unit.sid_value[18] = static_cast<uint16_t>(10 + ++turns % 2);  // as its map of knobs does
            }
        }
        CHECK(!song_now(s).unsaved);
    }
    CHECK(turns >= 3);
    CHECK(!s.ask("cut", &s.unit, 0));
    s.pass(1500);
    CHECK(!song_now(s).unsaved);
    s.unit.sid_value[18] = 50;
    s.pass(500);
    CHECK(song_now(s).unsaved);
}

namespace {

// What the map of knobs of an instrument does with a controller that comes in, 10 ms at a time
struct Turned {
    Stage &s;
    size_t heard;
    int times = 0;
    int controller = 74;
    int late_ms = 0;  // and only after this time
    std::vector<std::pair<int64_t, int>> waits = {};
    explicit Turned(Stage &stage) : s(stage), heard(stage.unit.all.size()) {}
    // That controller moves the setting `row` to what `to` says about its value
    template <typename To>
    bool pass(int ms, int row, To to, bool may_mark = false)
    {
        bool marked = false;
        for (int i = 0; i < ms; i += 10) {
            s.pass(10);
            for (; heard < s.unit.all.size(); heard++) {
                const Bytes &m = s.unit.all[heard];
                if (m.size() != 3 || (m[0] & 0xF0) != 0xB0 || m[1] != controller) {
                    continue;
                }
                times++;
                waits.push_back({s.now + late_ms * 1000, to(m[2])});
            }
            while (!waits.empty() && s.now >= waits.front().first) {
                s.unit.sid_value[row] = static_cast<uint16_t>(waits.front().second);
                waits.erase(waits.begin());
            }
            marked = marked || song_now(s).unsaved;
        }
        return CHECK(may_mark || !marked) && marked;
    }
};

bool put_control(Stage &s, uint32_t at, uint8_t number, uint8_t value)
{
    const uint8_t msg[3] = {0xB0, number, value};
    band::Event e;
    return band::make_event(msg, at, e) && !s.edit(s.unit, 0, {false, true, {}, e}, s.shown().changed);
}

}  // namespace

// A loop with a pedal sends one all the time. A sound that somebody changes at the instrument is
// still seen, in the first round too if the loop has not moved it, or at once after that
TEST(a_loop_with_a_pedal_does_not_hide_a_changed_sound)
{
    for (int wait : {5000, 9000}) {
        Stage s;
        if (!sid_band(s, false)) {
            return;
        }
        s.pass(2000);
        CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":1"));
        for (int i = 0; i < 4; i++) {
            CHECK(put_control(s, static_cast<uint32_t>(i * 960), 64, i % 2 ? 0 : 127));
        }
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        CHECK(!s.ask("play", &s.unit, 0));
        s.main->start_clock(s.now + 50000);
        s.woken = true;
        s.pass(wait);
        CHECK(!song_now(s).unsaved);
        for (int i = 0; i < 3; i++) {
            s.unit.sid_value[18] = static_cast<uint16_t>(20 + i);
            s.pass(500);
            CHECK(song_now(s).unsaved);
            CHECK(!shelf(s, R"({"do":"save"})"));
            CHECK(!song_now(s).unsaved);
            s.pass(3000);
            CHECK(!song_now(s).unsaved);
        }
        // A fader that is moved on and on, saved in the middle of it
        bool seen = true;
        for (int i = 0; i < 40; i++) {
            s.unit.sid_value[18] = static_cast<uint16_t>(30 + i % 15);
            s.pass(300);
            seen = seen && song_now(s).unsaved;
            CHECK(!shelf(s, R"({"do":"save"})"));
        }
        CHECK(seen);
        // It stops, and lets the pedal go
        s.pass(3000);
        CHECK(!s.ask("cut", &s.unit, 0));
        s.pass(1200);
        s.unit.sid_value[18] = 5;
        s.pass(3000);
        CHECK(song_now(s).unsaved);
    }
}

// Whatever a controller in a loop does to a setting that the song keeps, the song stays saved: in
// its first round, when it is set to the same each round, on and back within one, by two patterns that
// take turns in a song, or at the very end of a round, so that it is told in the next one,
// or by a pedal that is let go because the pattern is cut off, long after it went down
TEST(a_loop_that_turns_a_kept_setting_never_marks_the_song)
{
    for (int kind = 0; kind < 6; kind++) {
        Stage s;
        if (!sid_band(s, false)) {
            return;
        }
        s.pass(2000);
        CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":2"));
        CHECK(put_control(s, kind == 4 ? 7600 : 960, 74, 40));
        if (kind == 3) {
            CHECK(put_control(s, 2880, 74, 90));
        }
        CHECK(put_control(s, kind == 5 ? 100 : 5000, 64, 127));
        CHECK(put_control(s, kind == 5 ? 7000 : 6000, 64, 0));
        if (kind == 2) {
            const uint8_t msg[3] = {0xB0, 74, 80};
            band::Event e;
            CHECK(band::make_event(msg, 100, e) && !s.edit(s.unit, 0, {false, true, {}, e}, 0, 1));
            for (const char *const edit : {R"({"do":"addScene"})", R"({"do":"copyScene","scene":0})", R"({"do":"setCell","scene":0,"track":0,"play":0})",
                                           R"({"do":"setCell","scene":1,"track":0,"play":1})", R"({"do":"addEntry","scene":0,"bars":3})",
                                           R"({"do":"addEntry","scene":1,"bars":2})", R"({"do":"repeatSong","on":true})"}) {
                CHECK(!edit_song(s, edit));
            }
        }
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        Turned turned(s);
        turned.late_ms = kind == 4 ? 300 : 0;
        turned.controller = kind == 5 ? 64 : 74;
        int n = 0;
        const auto to = [&](int value) {
            n++;
            return kind == 0 || kind == 4 ? 33 : kind == 1 ? 10 + n % 2 : value / 2;
        };
        CHECK(!(kind == 2 ? song(s, ",\"play\":0") : s.ask("play", &s.unit, 0)));
        s.main->start_clock(s.now + 50000);
        s.woken = true;
        for (int i = 0; i < 4; i++) {
            turned.pass(7300, 18, to);
            CHECK(!shelf(s, R"({"do":"save"})"));
        }
        CHECK(turned.times >= 6);
        // Cut off in the middle of a round, then from its start again
        CHECK(!s.ask("cut", &s.unit, 0));
        turned.pass(3000, 18, to);
        CHECK(!(kind == 2 ? song(s, ",\"play\":1") : s.ask("play", &s.unit, 0)));
        turned.pass(9000, 18, to);
        s.main->clock().stop();
        s.woken = true;
        turned.pass(3000, 18, to);
        s.main->start_clock(s.now + 50000);
        s.woken = true;
        turned.pass(9000, 18, to);
        // Another setting is moved by somebody all the same, and this one once the loop is quiet
        s.unit.sid_value[20] = static_cast<uint16_t>(s.unit.sid_value[20] ? 0 : 1);
        CHECK(turned.pass(500, 18, to, true) || (kind != 0 && kind != 4));
        s.main->clock().stop();
        s.woken = true;
        turned.pass(3000, 18, to, true);
        CHECK(!shelf(s, R"({"do":"save"})"));
        s.unit.sid_value[18] = 60;
        s.pass(500);
        CHECK(song_now(s).unsaved);
    }
}

namespace {
// A song with the patterns 0 and 1 of the instrument, each in an entry of its own, or only the first
bool in_a_song(Stage &s, int bars, int more)
{
    for (const std::string &edit : {std::string(R"({"do":"addScene"})"), std::string(R"({"do":"copyScene","scene":0})"),
                                    std::string(R"({"do":"setCell","scene":0,"track":0,"play":0})"), std::string(R"({"do":"setCell","scene":1,"track":0,"play":1})"),
                                    R"({"do":"addEntry","scene":0,"bars":)" + std::to_string(bars) + "}", std::string(R"({"do":"repeatSong","on":true})")}) {
        if (!CHECK(!edit_song(s, edit.c_str()))) {
            return false;
        }
    }
    return !more || CHECK(!edit_song(s, (R"({"do":"addEntry","scene":1,"bars":)" + std::to_string(more) + "}").c_str()));
}

void start(Stage &s)
{
    CHECK(!song(s, ",\"play\":0"));
    s.main->start_clock(s.now + 50000);
    s.woken = true;
}
}  // namespace

// A pattern that the song cuts off before its end each time, or now and then, hides nothing either
TEST(a_song_that_cuts_a_pattern_short_does_not_hide_a_changed_sound)
{
    for (int entry : {2, 6}) {
        Stage s;
        if (!sid_band(s, false)) {
            return;
        }
        s.pass(2000);
        CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":4"));
        for (uint32_t bar = 0; bar < 4; bar++) {
            CHECK(put_control(s, bar * 3840 + 100, 64, 127));
            CHECK(put_control(s, bar * 3840 + 2000, 64, 0));
        }
        CHECK(in_a_song(s, entry, 0));
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        start(s);
        s.pass(40000);
        CHECK(!song_now(s).unsaved);
        for (int i = 0; i < 12; i++) {
            s.unit.sid_value[18] = static_cast<uint16_t>(20 + i);
            s.pass(500);
            CHECK(song_now(s).unsaved);
            CHECK(!shelf(s, R"({"do":"save"})"));
            s.pass(2200);
            CHECK(!song_now(s).unsaved);
        }
    }
}

// The last bar of a pattern, which turns a setting, is played only once in 14. What is known of the
// others says nothing about it, and what is known of it is not forgotten over them
TEST(a_bar_that_the_song_seldom_plays_is_known_apart_from_the_others)
{
    Stage s;
    if (!sid_band(s, false)) {
        return;
    }
    s.pass(2000);
    CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":4"));
    for (uint32_t bar = 0; bar < 4; bar++) {
        CHECK(put_control(s, bar * 3840 + 100, 64, 127));
        CHECK(put_control(s, bar * 3840 + 2000, 64, 0));
    }
    CHECK(put_control(s, 3 * 3840 + 1000, 74, 90));
    CHECK(in_a_song(s, 2, 0));
    for (int bars : {2, 2, 2, 2, 4}) {
        CHECK(!edit_song(s, (R"({"do":"addEntry","scene":0,"bars":)" + std::to_string(bars) + "}").c_str()));
    }
    CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
    Turned turned(s);
    const auto to = [](int) { return 33; };
    const auto turns = [&](int row, int value) {
        s.unit.sid_value[row] = static_cast<uint16_t>(value);
        CHECK(turned.pass(200, 18, to, true));
        CHECK(!shelf(s, R"({"do":"save"})"));
    };
    start(s);
    for (int i = 0; i < 3; i++) {  // 28 s each: 5 times 2 bars, then 4
        turned.pass(10000, 18, to);
        turns(18, 50 + i);
        turned.pass(17000, 18, to);  // the loop has turned it back
        CHECK_EQ(s.unit.sid_value[18], 33);
        if (i == 1) {  // while the last bar plays, for the second time since this one has moved
            turns(20, s.unit.sid_value[20] ? 0 : 1);
        } else {
            turned.pass(200, 18, to);
        }
        turned.pass(600, 18, to);
    }
}

// Two patterns that turn a setting, in entries that cut them off or not, muted, started from another
// place, and somebody who turns that setting and another one in between. After each save the loop
// alone must not mark the song, whatever it puts back
TEST(a_loop_that_is_cut_off_never_marks_the_song)
{
    int seen = 0, tries = 0;
    for (uint32_t seed = 1; seed <= 16; seed++) {
        test::Random random(seed * 977);
        const auto r = [&](int most) { return static_cast<int>(random.below(static_cast<uint32_t>(most))); };
        Stage s;
        if (!sid_band(s, false)) {
            return;
        }
        s.pass(2000);
        const int bars = 1 + r(4);
        CHECK(!s.ask("length", &s.unit, 0, ",\"bars\":" + std::to_string(bars)));
        for (int i = 0; i < 4; i++) {
            CHECK(put_control(s, static_cast<uint32_t>(r(bars * 3840 - 40)), 74, static_cast<uint8_t>(20 + r(80))));
        }
        for (int i = 0; i < 2; i++) {
            const uint8_t msg[3] = {0xB0, 74, static_cast<uint8_t>(20 + r(80))};
            band::Event e;
            CHECK(band::make_event(msg, static_cast<uint32_t>(r(3800)), e) && !s.edit(s.unit, 0, {false, true, {}, e}, s.changed_of(0, 1), 1));
        }
        CHECK(in_a_song(s, 1 + r(5), 1 + r(5)));
        CHECK(!shelf(s, R"({"do":"saveAs","name":"Jam"})"));
        Turned turned(s);
        turned.late_ms = r(3) * 100;
        const auto to = [](int value) { return value / 3; };
        start(s);
        turned.pass(4000, 18, to);  // the sounds of the song are set first, and looked at once
        for (int i = 0; i < 12; i++) {
            const int what = r(5);
            if (what == 0) {
                s.unit.sid_value[18] = static_cast<uint16_t>(50 + i);
            } else if (what == 1) {
                s.unit.sid_value[20] = static_cast<uint16_t>(s.unit.sid_value[20] ? 0 : 1);
            } else if (what == 2) {
                CHECK(!s.ask("mute", &s.unit, 0, ",\"on\":true"));
            } else if (what == 3) {
                CHECK(!song(s, ",\"play\":" + std::to_string(r(2))));
                turned.pass(4000, 18, to, true);
            }
            turned.pass(300, 18, to, true);
            tries += what == 1;
            seen += what == 1 && song_now(s).unsaved;
            CHECK(!s.ask("mute", &s.unit, 0, ",\"on\":false"));
            CHECK(!shelf(s, R"({"do":"save"})"));
            turned.pass(r(16000), 18, to);
            CHECK(!shelf(s, R"({"do":"save"})"));
        }
    }
    CHECK(tries > 20 && seen * 2 > tries);
}

// Undo and redo may change the song or a loop or both, so the page gets the number of the song with
// each answer, and needs no state to know which one to send next
TEST(every_answer_has_the_number_of_the_song)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    s.pass(200);
    pad(s, s.unit, 0, 50);
    const auto ask = [&](const std::string &text) {
        cJSON *const body = cJSON_Parse(text.c_str());
        uint32_t changed = 0, song = 0;
        CHECK(!s.loops->change(body, s.now, changed, &song));
        cJSON_Delete(body);
        s.woken = true;
        CHECK_EQ(song, song_now(s).changed);
        return song;
    };
    const uint32_t first = ask(R"({"do":"options","metronome":false})");
    CHECK(ask(R"({"do":"addScene","changed":)" + std::to_string(first) + "}") != first);
    const uint32_t edited = ask(R"({"do":"song","title":"Jam"})");
    ask(R"({"do":"undo","past":)" + std::to_string((s.shown(), s.seen.past.changes)) + "}");
    const uint32_t back = ask(R"({"do":"undo","past":)" + std::to_string((s.shown(), s.seen.past.changes)) + "}");
    CHECK(back != edited && song_now(s).scenes == 0);
    CHECK(ask(R"({"do":"redo","past":)" + std::to_string((s.shown(), s.seen.past.changes)) + "}") != back);
    CHECK_EQ(song_now(s).scenes, 1);
}

// The page of the Arranger edits patterns that are not open
TEST(the_answer_is_of_the_pattern_that_was_edited)
{
    Stage s;
    if (!s.join()) {
        return;
    }
    s.pass(200);
    pad(s, s.unit, 0, 50);  // so that the open one has another number than the rest
    const std::string who = R"("track":0,"unit":")" + hex(s.unit.id) + "\"";
    const auto ask = [&](const std::string &text, uint32_t &changed) {
        cJSON *const body = cJSON_Parse(text.c_str());
        uint32_t song = 0;
        const char *const wrong = s.loops->change(body, s.now, changed, &song);
        cJSON_Delete(body);
        return wrong;
    };
    uint32_t one = 0, two = 0, open = 0;
    CHECK(!ask(R"({"do":"mute","on":false,"slot":3,)" + who + "}", one));
    CHECK(!ask(R"({"do":"mute","on":false,)" + who + "}", open));
    CHECK(!ask(R"({"do":"length","slot":3,"bars":2,"changed":)" + std::to_string(one) + "," + who + "}", two));
    CHECK(two != one && one != open);
    CHECK(!ask(R"({"do":"length","slot":3,"bars":3,"changed":)" + std::to_string(two) + "," + who + "}", one));
}

// What a page knows from before a restart is not taken for what is there after it
TEST(the_numbers_begin_where_the_start_says)
{
    Stage s;
    s.loops->count_from(Looping::kMostStart);
    s.shown();
    CHECK_EQ(s.seen.song.changed, Looping::kMostStart);
    CHECK_EQ(s.seen.track[3].changed, Looping::kMostStart);
    CHECK_EQ(s.seen.patterns, Looping::kMostStart);
    CHECK_EQ(s.seen.past.changes, Looping::kMostStart);
    if (!s.join()) {
        return;
    }
    s.pass(500);
    CHECK(!song_now(s).unsaved);  // and it is no change by itself
    pad(s, s.unit, 0, 50);
    CHECK(song_now(s).unsaved && s.shown().changed > Looping::kMostStart);
}

// A page wants to hear the note at the cursor. It sounds on its instrument and nowhere else, and the board
// ends it, whatever becomes of the page. It is no part of the song
TEST(a_page_hears_a_note_that_never_hangs)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    const auto hear = [&](int key, int track = 0) { return s.ask("hear", track ? &s.other : &s.unit, track, ",\"velocity\":90,\"key\":" + std::to_string(key)); };
    s.unit.all.clear();
    s.other.all.clear();
    CHECK(!hear(60));
    s.pass(20);
    CHECK(s.unit.down[0][60] && s.unit.sounds() == 1);
    s.pass(250);
    CHECK_EQ(s.unit.sounds(), 1);
    s.pass(60);  // and no request ends it
    CHECK_EQ(s.unit.sounds(), 0);
    CHECK_EQ(s.unit.all.size(), 2u);
    CHECK(s.other.all.empty());
    // The next one ends the one before, on another instrument too
    CHECK(!hear(61));
    s.pass(20);
    CHECK(!hear(62));
    s.pass(20);
    CHECK(!s.unit.down[0][61] && s.unit.down[0][62]);
    CHECK(!hear(63, 1));
    s.pass(20);
    CHECK_EQ(s.unit.sounds(), 0);
    CHECK_EQ(s.other.sounds(), 1);
    s.pass(330);
    CHECK_EQ(s.other.sounds(), 0);
    // Nothing of it is in the song
    CHECK(s.notes(0).empty() && s.notes(1).empty() && !song_now(s).unsaved);
    CHECK_EQ(s.seen.past.undos, 0);
    // One that sounds when the clock starts ends before that, and none starts while it runs
    CHECK(!hear(64));
    s.pass(20);
    run_clock(s);
    s.pass(20);
    CHECK_EQ(s.unit.sounds(), 0);
    SAYS(hear(65), "only while the band stands still");
    s.pass(20);
    CHECK_EQ(s.unit.sounds(), 0);
    s.main->clock().stop();
    s.woken = true;
    s.pass(50);
    // Nor while a take waits for its first key, or the note would be in the way of it
    CHECK(!s.set("\"firstKey\":true"));
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":true"));
    SAME(s.is(), "armed");
    SAYS(hear(65, 1), "only while the band stands still");
    CHECK(!s.ask("record", nullptr, 0, ",\"on\":false"));
    // Another instrument, or another song
    SAYS(s.ask("hear", &s.other, 0, ",\"key\":60,\"velocity\":90"), "not at this place");
    CHECK(s.ask("hear", nullptr, 0, ",\"key\":60,\"velocity\":90,\"opened\":" + std::to_string(song_now(s).opened + 1)) != nullptr);
    s.pass(20);
    CHECK_EQ(s.unit.sounds(), 0);
    // The instrument goes with the note on its way
    CHECK(!hear(66));
    CHECK(s.main->remove(1, s.now) == Result::Ok);
    s.woken = true;
    s.pass(500);
    CHECK_EQ(s.unit.sounds(), 0);
}

// The first key of a take starts the clock, and with it a loop that begins with the note that a page hears.
// That ends before it, or it would cut off the one of the loop. What is recorded is the key alone
TEST(a_first_key_ends_the_note_that_a_page_hears)
{
    Stage s(true);
    if (!s.join()) {
        return;
    }
    pad(s, s.other, 1, 60);
    CHECK(!s.set("\"firstKey\":true,\"newBars\":1"));
    s.pass(20);
    CHECK(!s.other.down[0][60]);
    CHECK(!s.ask("hear", &s.other, 1, ",\"key\":60,\"velocity\":90"));
    CHECK(!s.ask("record", &s.unit, 0, ",\"on\":true"));
    s.pass(20);
    CHECK(s.other.down[0][60]);
    s.key(0x90, 72, 100);
    s.pass(400);
    CHECK(s.other.down[0][60]);
    s.key(0x80, 72, 0);
    s.pass(500);
    CHECK_EQ(s.notes().size(), 1u);
    CHECK_EQ(s.first().a, 72);
}
