/*
 * midi.cpp
 * Description: takes MIDI from the keyboard and the web pages, applies channel, transpose and
 *              what the controls are tied to, and passes it to the module
 * Status: complete, tested on a PC by tests/midi_test.cpp, not yet run against a module
 * Required: mapping.h, link.h, sound.h, player.h, cJSON, ESP-IDF 5.4 (FreeRTOS)
 *
 * input() runs inside the USB transfer callback. It must not wait for the module, the web
 * server or flash. A key that is tied to nothing goes to the UART without taking a lock:
 * listens() reads two atomic words, and only a message the Mapper wants takes its lock.
 * Whoever else holds that lock copies, compares or leaves messages in a buffer, and neither
 * waits nor allocates.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "midi.h"

#include <string.h>

#include <atomic>

#include "app.h"
#include "cJSON.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "link.h"
#include "player.h"
#include "profile.h"
#include "settings.h"
#include "sound.h"

namespace midi {
namespace {

using mapping::Added;
using mapping::Target;
using modlink::Hurry;

constexpr uint8_t kNone = 0xff;
constexpr int64_t kLearnTimeoutUs = 60LL * 1000000;
constexpr int64_t kQuietUs = 1000000;

const char *kNonsense = "That request makes no sense";
const char *kStale = "The list has changed meanwhile. Try again";
const char *kNotThere = "One of the controls in there does not exist";

QueueHandle_t g_monitor = nullptr;

// Held keys ---------------------------------------------------------------------

// What was sent for each key the keyboard holds, so that the end of a note always matches
// even if transpose changed in between.
enum Side { kOwn, kFar, kSides };  // the keyboard at this board, and the one at the main board
uint8_t g_held[kSides][16][128];
uint8_t g_page_held[kMaxPages][16][16];  // one bit for each note
// How many of those sound each note. Two keys can be the same note after a change of
// transpose, or on two pages. The module gets the end with the last one.
std::atomic<uint8_t> g_sounding[16][128];

int g_only[kSides] = {};  // channel heard when the last message came, only its own task uses it
std::atomic<int64_t> g_last_at{0};
std::atomic<uint16_t> g_notes{0};
std::atomic<int64_t> g_played_at[3];  // keyboard, page, band

bool has_keyboard(int who) { return who == kKeyboard || who == kBand; }
Side side_of(int who) { return who == kBand ? kFar : kOwn; }

void begin(uint8_t channel, uint8_t note) { g_sounding[channel][note]++; }

void end(uint8_t channel, uint8_t note, uint8_t velocity, int64_t t0, Hurry hurry)
{
    uint8_t n = g_sounding[channel][note];
    while (n > 0 && !g_sounding[channel][note].compare_exchange_weak(n, n - 1)) {
    }
    if (n <= 1) {
        modlink::midi(0x80 | channel, note, velocity, t0, hurry);
    }
}

void forget_channel(uint8_t channel)
{
    for (auto &side : g_held) {
        memset(side[channel], kNone, sizeof side[channel]);
    }
    for (auto &page : g_page_held) {
        memset(page[channel], 0, sizeof page[channel]);
    }
    for (auto &n : g_sounding[channel]) {
        n = 0;
    }
}

// Controls ------------------------------------------------------------------------

Lock g_lock;  // the Mapper and everything about learning
mapping::Mapper g_mapper;
int64_t g_learn_until = 0;
int g_learner = kNobody;  // the page that asked for it
std::atomic<uint32_t> g_serial{1};
std::atomic<bool> g_dirty{false};

void octave(int by)
{
    settings::set(Set::Transpose, settings::get(Set::Transpose) + by);  // refuses what is out of range
}

struct : mapping::Out {
    static Set setting(Target t)
    {
        return t == Target::Volume ? Set::Volume
               : t == Target::Chip ? Set::Chip
               : t == Target::Curve ? Set::Curve
                                    : Set::Transpose;
    }
    Hurry hurry = Hurry::Key;  // only changed while g_lock is held
    void module(uint8_t status, uint8_t d1, uint8_t d2) override { modlink::midi(status, d1, d2, 0, hurry); }
    void volume(int value) override { sound::demo_volume(value, hurry); }
    int get(Target t) override { return settings::get(setting(t)); }
    void set(Target t, int value) override { settings::set(setting(t), value); }
    void lifted(Target t, int part, int total) override
    {
        if (t == Target::Volume) {
            settings::lift_volume(total);
        } else {
            sound::lifted(part);
        }
    }
    void later() override { sound::wake(); }
    void press(const mapping::Map &m) override
    {
        using player::Cmd;
        switch (m.target) {
        case Target::OctaveUp: octave(12); break;
        case Target::OctaveDown: octave(-12); break;
        case Target::NextSound: sound::control_step(m.part, 1); break;
        case Target::PreviousSound: sound::control_step(m.part, -1); break;
        case Target::Sound: sound::control_preset(m.part, m.sound); break;
        case Target::Panic: panic(); break;
        case Target::PlayPause: player::send(Cmd::PlayPause); break;
        case Target::Stop: player::send(Cmd::Stop); break;
        case Target::NextTune: player::send(Cmd::Next); break;
        case Target::PreviousTune: player::send(Cmd::Previous); break;
        case Target::NextSong: player::send(Cmd::NextSong); break;
        default: break;
        }
    }
} g_out;

// What must not be lost: the module would stay silent, or at full volume
template <typename Change>
void surely(Change change)
{
    g_out.hurry = Hurry::Must;
    change();
    g_out.hurry = Hurry::Key;
}

// After a keyboard was unplugged the volume goes back to normal with the next note. Else this
// is one atomic read.
void before_note()
{
    if (g_mapper.owes()) {
        Guard g(g_lock);
        surely([] { g_mapper.pay(g_out); });
    }
}

void maps_changed()
{
    g_dirty = true;
    list_changed();
}

// Ends every note `who` holds, and for the keyboard whatever it has raised
void let_go(int who, bool unplugged = false)
{
    const int64_t t0 = 0;  // not a key, so it does not count for the latency figure
    for (uint8_t channel = 0; channel < 16; channel++) {
        for (int n = 0; n < 128; n++) {
            if (has_keyboard(who)) {
                uint8_t &held = g_held[side_of(who)][channel][n];
                if (held != kNone) {
                    end(channel, held, 0, t0, Hurry::CanWait);
                    held = kNone;
                }
            } else if (who <= kMaxPages && (g_page_held[who - 1][channel][n / 8] >> n % 8 & 1)) {
                g_page_held[who - 1][channel][n / 8] &= ~(1 << n % 8);
                end(channel, n, 0, t0, Hurry::CanWait);
            }
        }
    }
    if (has_keyboard(who)) {
        Guard g(g_lock);
        if (unplugged) {
            surely([] { g_mapper.unplugged(g_out); });
        } else {
            g_mapper.rest(g_out);
        }
    }
    if (unplugged && g_mapper.owes()) {
        sound::stop_demo();  // the volume cannot come back while it sounds
    }
}

bool feed(uint8_t status, uint8_t d1, uint8_t d2, bool heard)
{
    Guard g(g_lock);
    const uint32_t learned = g_mapper.learned();
    const int key = g_mapper.learning_key();
    const uint64_t waiting = g_mapper.waiting();
    const bool used = g_mapper.feed(status, d1, d2, heard, g_out);
    if (g_mapper.learned() != learned) {
        maps_changed();
    } else if (g_mapper.learning_key() != key || g_mapper.waiting() != waiting) {
        app::changed();
    }
    return used;
}

void from_keyboard(int who, uint8_t status, uint8_t d1, uint8_t d2, int64_t t0)
{
    const Side side = side_of(who);
    const uint8_t kind = status & 0xf0;
    const uint8_t channel = status & 0x0f;
    const bool key_up = kind == 0x80 || (kind == 0x90 && d2 == 0);

    // What was pressed on a channel that is no longer listened to could never end
    const int only = settings::get(Set::MidiChannel);
    if (only != g_only[side]) {
        g_only[side] = only;
        let_go(who);
    }
    const bool heard = !only || channel + 1 == only;
    const bool used = g_mapper.listens(status, d1) && feed(status, d1, d2, heard);

    if (key_up) {
        uint8_t &held = g_held[side][channel][d1];
        if (held != kNone) {
            end(channel, held, kind == 0x80 ? d2 : 0, t0, Hurry::Key);
            held = kNone;
        }
        if (g_mapper.listens(0xd0, 0)) {  // the note is out, this can take its time
            bool last = true;
            for (int n = 0; n < 128 && last; n++) {
                last = g_held[side][channel][n] == kNone;
            }
            Guard g(g_lock);
            g_mapper.key_up(channel, d1, last, heard, g_out);
        }
        return;
    }
    if (used || !heard) {
        return;
    }
    if (kind == 0x90) {
        const int note = d1 + settings::get(Set::Transpose);
        if (note < 0 || note > 127) {
            return;
        }
        uint8_t &held = g_held[side][channel][d1];
        if (held != note) {
            if (held != kNone) {
                end(channel, held, 0, t0, Hurry::Key);
            }
            begin(channel, note);
            held = note;
        }
        if (!sound::key_waits(channel, note, d2)) {
            before_note();
            modlink::midi(status, note, d2, t0);
        }
    } else if (kind == 0xb0 && (d1 == 120 || d1 == 123)) {  // sound off, notes off
        forget_channel(channel);
        modlink::midi(status, d1, d2, t0);
    } else if (kind == 0xc0) {
        // The list of sounds lives on this board, so the module never sees this one
        sound::control_program(channel + 1, d1);
    }
}

void from_page(int page, uint8_t status, uint8_t note, uint8_t velocity, int64_t t0)
{
    const uint8_t kind = status & 0xf0;
    const uint8_t channel = status & 0x0f;
    uint8_t &bits = g_page_held[page][channel][note / 8];
    const uint8_t bit = 1 << note % 8;
    if (kind == 0x90 && velocity) {
        if (!(bits & bit)) {
            bits |= bit;
            begin(channel, note);
        }
        if (!sound::key_waits(channel, note, velocity)) {
            before_note();
            modlink::midi(status, note, velocity, t0, Hurry::CanWait);
        }
    } else if ((kind == 0x80 || kind == 0x90) && (bits & bit)) {
        bits &= ~bit;
        end(channel, note, velocity, t0, Hurry::CanWait);
    }
}

// Requests --------------------------------------------------------------------------

const char *words(Added result)
{
    switch (result) {
    case Added::Ok: return "";
    case Added::Full: return "There is room for 64 controls. Remove one first";
    case Added::TooMany: return "This knob already moves 8 things. Remove one of them first";
    default: return "That does not go together";
    }
}

const char *null_if_empty(const char *s) { return *s ? s : nullptr; }

bool whole(const cJSON *body, const char *key, int min, int max, int &out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max)) {
        return false;
    }
    out = v->valueint;
    return true;
}

const char *start_learning(const cJSON *body, int page)
{
    const cJSON *target = cJSON_GetObjectItemCaseSensitive(body, "target");
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(body, "name");
    mapping::Map m = {};
    int part = 0, id = -1;
    if (!cJSON_IsString(target) || !mapping::from_name(target->valuestring, m.target)) {
        return kNonsense;
    }
    whole(body, "part", 0, mapping::kParts - 1, part);
    whole(body, "sound", 0, INT16_MAX, id);
    m.part = part;
    m.sound = id;
    if (cJSON_IsString(name)) {
        memcpy(m.name, name->valuestring, strnlen(name->valuestring, sizeof m.name - 1));
    }
    mapping::set_defaults(m);
    if (!mapping::clean(m)) {
        return kNonsense;
    }
    sound::refer(m);
    Guard g(g_lock);
    g_mapper.learn(m);
    g_learner = page;
    g_learn_until = esp_timer_get_time() + kLearnTimeoutUs;
    return nullptr;
}

}  // namespace

void start()
{
    memset(g_held, kNone, sizeof g_held);
    g_monitor = xQueueCreate(64, sizeof(Event));
    mapping::Map maps[mapping::kMaxMaps];
    const int n = mapping::standard(maps);
    use(maps, n);
}

void tick()
{
    Guard g(g_lock);
    if (g_mapper.learning() && esp_timer_get_time() > g_learn_until) {
        g_mapper.stop_learning();
        app::changed();
    }
}

void input(int who, const uint8_t *msg, int len, int64_t t0)
{
    const uint8_t status = msg[0];
    if (status < 0x80 || status >= 0xf0 || who < 0 || who > kBand) {
        return;  // clock, active sensing and other system messages
    }
    const uint8_t d1 = len > 1 ? msg[1] & 0x7f : 0;
    const uint8_t d2 = len > 2 ? msg[2] & 0x7f : 0;
    const int kind = who == kKeyboard ? 0 : who == kBand ? 2 : 1;
    if ((status & 0xf0) == 0x90 && d2) {
        g_notes++;
        g_played_at[kind] = t0;
    }
    if (has_keyboard(who)) {
        from_keyboard(who, status, d1, d2, t0);
        g_last_at = t0;
    } else {
        from_page(who - 1, status, d1, d2, t0);
    }
    const Event ev = {static_cast<uint8_t>(kind), status, d1, d2};
    xQueueSend(g_monitor, &ev, 0);  // a full monitor loses lines, never notes
}

void release(int who)
{
    let_go(who, true);
    // Nobody sees any more what the next key would be tied to
    Guard g(g_lock);
    if (g_mapper.learning() && (who == kKeyboard || who == g_learner || g_learner == kNobody)) {
        g_mapper.stop_learning();
        app::changed();
    }
}

void stalled() { let_go(kKeyboard); }
void band_quiet() { let_go(kBand); }

Played played() { return {g_notes, g_played_at[0], g_played_at[1], g_played_at[2]}; }

bool owes_volume() { return g_mapper.owes(); }

void pay_volume(uint8_t channel)
{
    Guard g(g_lock);
    surely([&] { g_mapper.pay_on(channel, g_out); });
}

void play_late(uint8_t channel, uint8_t note, uint8_t velocity)
{
    if (g_sounding[channel][note] == 0) {
        return;  // it was let go meanwhile
    }
    before_note();
    modlink::midi(0x90 | channel, note, velocity, 0, Hurry::CanWait);
    if (g_sounding[channel][note] == 0) {  // just now, and its end may have gone out first
        modlink::midi(0x80 | channel, note, 0, 0, Hurry::Must);
    }
}

void panic()
{
    sound::stop_demo();
    for (uint8_t channel = 0; channel < 16; channel++) {
        forget_channel(channel);
    }
    // It puts the module's volume to full, so the right one follows at once
    Guard g(g_lock);
    modlink::panic();
    surely([] { g_mapper.silenced(settings::get(Set::MidiChannel), g_out); });
}

bool quiet()
{
    for (const auto &side : g_held) {
        for (const auto &channel : side) {
            for (const uint8_t note : channel) {
                if (note != kNone) {
                    return false;
                }
            }
        }
    }
    return esp_timer_get_time() - g_last_at > kQuietUs;
}

bool resting()
{
    for (const auto &channel : g_sounding) {
        for (const auto &n : channel) {
            if (n != 0) {
                return false;
            }
        }
    }
    return quiet();
}

size_t drain(Event *out, size_t max)
{
    size_t n = 0;
    while (n < max && xQueueReceive(g_monitor, &out[n], 0) == pdTRUE) {
        n++;
    }
    return n;
}

void use(const mapping::Map *maps, int count, bool parts_follow)
{
    {
        Guard g(g_lock);
        g_mapper.load(maps, count, g_out, !parts_follow);
    }
    g_dirty = false;
    list_changed();
}

int snapshot(mapping::Map out[mapping::kMaxMaps])
{
    Guard g(g_lock);
    for (int i = 0; i < g_mapper.count(); i++) {
        out[i] = g_mapper.at(i);
    }
    return g_mapper.count();
}

bool take_dirty() { return g_dirty.exchange(false); }
uint32_t serial() { return g_serial; }

void list_changed()
{
    g_serial++;
    app::changed();
}

bool takes(const char *what)
{
    for (const char *mine : {"learn", "cancel", "panic", "add", "edit", "remove", "only"}) {
        if (strcmp(what, mine) == 0) {
            return true;
        }
    }
    return false;
}

const char *action(const cJSON *body, int page)
{
    const cJSON *what = cJSON_GetObjectItemCaseSensitive(body, "do");
    if (!cJSON_IsString(what)) {
        return kNonsense;
    }
    const auto is = [&](const char *s) { return strcmp(what->valuestring, s) == 0; };
    if (is("learn")) {
        const char *problem = start_learning(body, page);
        app::changed();
        return problem;
    }
    if (is("cancel")) {
        Guard g(g_lock);
        if (page != kNobody && g_learner != kNobody && page != g_learner) {
            return nullptr;  // another page has asked for a knob since
        }
        g_mapper.stop_learning();
        app::changed();
        return nullptr;
    }
    if (is("panic")) {
        panic();
        return nullptr;
    }
    mapping::Map m;
    if (is("add") || is("edit")) {
        const cJSON *map = cJSON_GetObjectItemCaseSensitive(body, "map");
        if (!map || profile::map_from_json(map, m)) {
            return kNotThere;
        }
        sound::refer(m);
    }
    Guard g(g_lock);
    const char *problem = nullptr;
    if (is("add")) {
        problem = null_if_empty(words(g_mapper.add(m, false, g_out)));
    } else if (is("edit") || is("remove") || is("only")) {
        const cJSON *serial = cJSON_GetObjectItemCaseSensitive(body, "serial");
        int index;
        if (!cJSON_IsNumber(serial) || serial->valuedouble != g_serial.load()) {
            return kStale;
        }
        if (!whole(body, "index", 0, g_mapper.count() - 1, index)) {
            return kNonsense;
        }
        if (is("edit")) {
            problem = null_if_empty(words(g_mapper.replace(index, m, g_out)));
        } else if (is("remove")) {
            g_mapper.remove(index, g_out);
        } else {
            g_mapper.only(index, g_out);
        }
    } else {
        return kNonsense;
    }
    if (!problem) {
        maps_changed();
    }
    return problem;
}

void to_json(Json &j, const char *key)
{
    struct {
        uint32_t serial, learned;
        bool learning;
        mapping::Map what;
        int key, index;
        Added result;
        uint64_t waiting;
    } now;
    {
        Guard g(g_lock);
        now = {g_serial, g_mapper.learned(), g_mapper.learning(), g_mapper.learning_what(),
               g_mapper.learning_key(), g_mapper.learned_index(), g_mapper.learned_result(), g_mapper.waiting()};
    }
    j.obj(key).num("serial", now.serial);
    if (now.learning) {
        const mapping::Map &m = now.what;
        j.obj("learning").str("target", mapping::name_of(m.target)).num("part", m.part);
        j.str("name", clean_utf8(m.name, sizeof m.name)).num("sound", m.sound).end_obj();
    } else {
        j.null("learning");
    }
    j.num("key", now.key).num("learned", now.learned);
    j.num("index", now.index).str("problem", words(now.result));
    j.arr("waiting");
    for (int i = 0; i < mapping::kMaxMaps; i++) {
        if (now.waiting >> i & 1) {
            j.num(i);
        }
    }
    j.end_arr().end_obj();
}

int take(mapping::Job *out, int max)
{
    Guard g(g_lock);
    return g_mapper.take(out, max);
}

void settle(const mapping::Job *jobs, int count)
{
    Guard g(g_lock);
    const uint64_t waiting = g_mapper.waiting();
    for (int i = 0; i < count; i++) {
        g_mapper.settle(jobs[i]);
    }
    if (g_mapper.waiting() != waiting) {
        app::changed();
    }
}

void lift(int part, bool single, qsid::Instrument &instrument)
{
    Guard g(g_lock);
    g_mapper.lift(part, single, instrument);
}

void parts(uint16_t channels, uint16_t on, uint16_t came)
{
    Guard g(g_lock);
    surely([&] { g_mapper.parts(channels, on, came, g_out); });  // a module that starts again had a PANIC
}

}  // namespace midi
