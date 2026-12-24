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
 * In a band there are two keyboards. Each has a Mapper of its own, both with the same list, and
 * g_out lets through what the one that moved something last has to say.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "midi.h"

#include <string.h>

#include <algorithm>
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
struct Keys {
    uint8_t held[kSides][16][128];
    uint8_t page_held[kMaxPages][16][16];  // one bit for each note
    // How many of those sound each note. Two keys can be the same note after a change of
    // transpose, or on two pages. The module gets the end with the last one.
    std::atomic<uint8_t> sounding[16][128];
    // Notes whose key is up and that the pedal of that side holds, with shared() only. Any task
    // may end them, so a bit belongs to whoever has taken it out.
    std::atomic<uint32_t> rings[kSides][16][4];
    // When each note was pressed last, counted in notes. With kSilent another one has taken its
    // voice since. Only kept with shared().
    std::atomic<uint16_t> pressed[16][128];
};
constexpr uint16_t kSilent = 0x8000;
Keys &g_keys = in_psram<Keys>();
auto &g_held = g_keys.held;
auto &g_page_held = g_keys.page_held;
auto &g_sounding = g_keys.sounding;
auto &g_rings = g_keys.rings;
auto &g_pressed = g_keys.pressed;
std::atomic<uint16_t> g_presses{0};
std::atomic<uint32_t> g_room[mapping::kParts];  // of Room, a byte for each
std::atomic<uint16_t> g_pedal[kSides];  // channels on which it is down
uint8_t g_latest[kSides][16];           // the newest note
std::atomic<bool> g_shared{false};
// The keys that the keyboard here holds are its own task's, see shared() and keyboard_round()
std::atomic<bool> g_own_keys_go{false};
// Stop all sound goes up by one. Each task that holds keys forgets its own once it sees that, in
// its next round: the USB task for the keyboard here, the radio task for the one at the main
// board, the web task for the pages. See panic()
std::atomic<uint32_t> g_panics{0};
std::atomic<uint32_t> g_seen[kSides];
std::atomic<uint32_t> g_pages_seen{0};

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
    // A pedal can end more notes at once than the line takes. One that stays on is worse than a
    // few milliseconds of waiting
    if (n <= 1 && !modlink::midi(0x80 | channel, note, velocity, t0, hurry)) {
        modlink::midi(0x80 | channel, note, velocity, 0, Hurry::CanWait);
    }
}

bool take_ring(Side side, uint8_t channel, uint8_t note)
{
    const uint32_t bit = 1u << note % 32;
    return g_rings[side][channel][note / 32].fetch_and(~bit) & bit;
}

bool only_rings(uint8_t channel, uint8_t note)
{
    int rings = 0;
    for (const auto &side : g_rings) {
        rings += side[channel][note / 32] >> note % 32 & 1;
    }
    return rings > 0 && rings == g_sounding[channel][note];
}

void end_ring(uint8_t channel, uint8_t note)
{
    for (const Side side : {kOwn, kFar}) {
        if (take_ring(side, channel, note)) {
            end(channel, note, 0, 0, Hurry::Key);
        }
    }
}

// Before a note starts. The module gives it a free voice, else that of the oldest note. On Solo
// the notes that only its pedal holds go before all others, see Synth::allocate(). Here it takes
// them for held keys, so they end first. To know whether a voice is free this follows which
// notes have lost theirs.
void make_room(uint8_t channel, uint8_t note)
{
    if (!g_shared) {
        return;
    }
    for (const auto &room : g_room) {
        const uint32_t r = room;
        const Room part = {uint8_t(r >> 24), uint8_t(r >> 16), uint8_t(r >> 8), uint8_t(r)};
        if (!part.notes || (part.channel && part.channel != channel + 1) || note < part.low || note > part.high) {
            continue;
        }
        // Each round ends a note or makes one silent, and the last finds nothing left to do
        for (int round = 0; round < 8; round++) {
            int sound = 0, oldest[2] = {-1, -1}, age[2] = {};  // of the keys, of the rings
            for (uint8_t c = 0; c < 16; c++) {
                for (int n = part.low; (!part.channel || part.channel == c + 1) && n <= part.high; n++) {
                    if (!g_sounding[c][n] || n == note) {  // that one gets the voice it has
                        continue;
                    }
                    const uint16_t pressed = g_pressed[c][n];
                    const bool ring = only_rings(c, n);
                    if (!(pressed & kSilent)) {
                        sound++;
                        const int old = (g_presses - pressed) & (kSilent - 1);
                        if (oldest[ring] < 0 || old > age[ring]) {
                            oldest[ring] = c << 8 | n;
                            age[ring] = old;
                        }
                    } else if (ring) {
                        end_ring(c, n);  // a sound that plays one note would go back to it
                    }
                }
            }
            if (sound < part.notes) {
                break;
            }
            const bool ring = oldest[1] >= 0;
            const uint8_t c = oldest[ring] >> 8, n = oldest[ring] & 127;
            if (ring) {
                end_ring(c, n);
            } else {
                g_pressed[c][n] |= kSilent;
            }
        }
    }
    g_pressed[channel][note] = ++g_presses & (kSilent - 1);
}

// The newest goes last: a sound that plays one note goes back to another key for as long as that
// one still counts as held
void end_rings(Side side, uint16_t channels)
{
    for (uint8_t c = 0; c < 16; c++) {
        const uint8_t latest = g_latest[side][c];
        for (int n = 0; n < 128 && channels >> c & 1; n++) {
            if (n != latest && take_ring(side, c, n)) {
                end(c, n, 0, 0, Hurry::Key);
            }
        }
        if (channels >> c & 1 && take_ring(side, c, latest)) {
            end(c, latest, 0, 0, Hurry::Key);
        }
    }
}

// A key is up. With shared() the pedal of its own side may hold the note.
void key_ends(Side side, uint8_t channel, uint8_t note, uint8_t velocity, int64_t t0)
{
    const uint16_t bit = 1 << channel;
    if (g_pedal[side] & bit) {
        g_rings[side][channel][note / 32] |= 1u << note % 32;
        if ((g_pedal[side] & bit) || !take_ring(side, channel, note)) {
            return;  // or the pedal went up just now, and its notes have ended
        }
    }
    end(channel, note, velocity, t0, Hurry::Key);
}

// Nothing sounds on the channel any more, after sound off or notes off. From any task, so only
// what all tasks share is changed: the keys held stay held, and their ends go to notes that are
// silent already.
void silence(uint8_t channel)
{
    for (auto &side : g_rings) {
        for (auto &notes : side[channel]) {
            notes = 0;
        }
    }
    for (auto &pressed : g_pressed[channel]) {
        pressed = 0;
    }
    for (auto &n : g_sounding[channel]) {
        n = 0;
    }
}

// Sound off or notes off from a keyboard. It forgets the keys it holds there, in its own task.
// What the other keyboard and the pages hold is theirs. Accepted: a key that the other one still
// holds on that channel sends its end later all the same, and that can cut a new note of the
// same pitch that somebody started in between (docs/band.md, "Solo and Band").
void forget_channel(Side side, uint8_t channel)
{
    memset(g_held[side][channel], kNone, sizeof g_held[side][channel]);
    silence(channel);
}

// After Stop all sound, from the task of that side only. The module had its PANIC, so nothing
// sounds and nothing needs an end: the keys are forgotten
void panic_round(Side side)
{
    const uint32_t panics = g_panics;
    if (g_seen[side].exchange(panics) != panics) {
        memset(g_held[side], kNone, sizeof g_held[side]);
    }
}

// The web task. Returns the count it has seen, for stopped_meanwhile()
uint32_t pages_round()
{
    const uint32_t panics = g_panics;
    if (g_pages_seen.exchange(panics) != panics) {
        memset(g_page_held, 0, sizeof g_page_held);
    }
    return panics;
}

// A key that began while Stop all sound came from another task may have reached the module after
// its PANIC. Then it ends here, before the round would forget it. `panics` is the count that the
// round of its task saw, g_seen[side] or what pages_round() gave, and never g_panics read later:
// a PANIC between the round and that read would be missed, and the key ring until the next one
bool stopped_meanwhile(uint32_t panics, uint8_t channel, uint8_t note)
{
    if (g_panics == panics) {
        return false;  // or the PANIC goes out after it, and silences it
    }
    end(channel, note, 0, 0, Hurry::Must);
    return true;
}

// Controls ------------------------------------------------------------------------

Lock g_lock;  // the Mappers, who moved what last, and everything about learning
struct Both {
    mapping::Mapper at[kSides];
};
auto &g_mapper = in_psram<Both>().at;  // the same list in both
uint16_t g_channels = 0;           // what the parts play on, 0 if they hear all
struct {
    uint32_t count;
    int index;
    Added result;
} g_learned = {};
int64_t g_learn_until = 0;
int g_learner = kNobody;  // the page that asked for it
std::atomic<uint32_t> g_serial{1};
std::atomic<bool> g_dirty{false};

void octave(int by)
{
    settings::set(Set::Transpose, settings::get(Set::Transpose) + by);  // refuses what is out of range
}

// Why a Mapper says something
enum class Why : uint8_t {
    Moved,    // the player did that, so it counts from now on
    Follows,  // it only counts from who moved this last
    Nothing,  // it does not go out
};
Why g_why = Why::Follows;         // these three only change while g_lock is held
uint8_t g_from = 0;               // the channel of what was moved
Hurry g_hurry = Hurry::Key;
constexpr int kDirects = 6;
Side g_mover[kDirects][16] = {};  // who moved what the module hears, on each channel
int g_lift[kSides] = {};

constexpr int kFirstRow = static_cast<int>(Target::Vibrato);
constexpr int row_of(Target t) { return static_cast<int>(t) - kFirstRow; }
// The volume is one for the whole SID, and if the parts hear every channel so is all the rest
bool one_for_all(Target t) { return !g_channels || t == Target::KeyVolume; }

struct Merge : mapping::Out {
    explicit Merge(Side s) : side(s) {}
    const Side side;
    bool passed = false;

    static Set setting(Target t)
    {
        return t == Target::Volume ? Set::Volume
               : t == Target::Chip ? Set::Chip
               : t == Target::Curve ? Set::Curve
                                    : Set::Transpose;
    }
    bool passes(uint8_t status, uint8_t d1)
    {
        if (!g_shared) {
            return side == kOwn;
        }
        const Target t = mapping::direct_of(status, d1);
        if (g_why == Why::Nothing || t == Target::Count || t == Target::Sustain) {
            return false;  // see update_pedals()
        }
        Side *mover = g_mover[row_of(t)];
        // A wheel that goes on on another channel comes to rest on the one before. That is no move
        // there. On a channel without a part it moves them all.
        if (g_why == Why::Moved && (!g_channels || (status & 15) == g_from || !(g_channels >> g_from & 1))) {
            for (int c = 0; c < 16; c++) {
                mover[c] = one_for_all(t) || c == (status & 15) ? side : mover[c];
            }
        }
        return mover[status & 15] == side;
    }
    void module(uint8_t status, uint8_t d1, uint8_t d2) override
    {
        passed = passes(status, d1);
        if (passed) {
            modlink::midi(status, d1, d2, 0, g_hurry);
        }
    }
    void volume(int value) override
    {
        if (passed) {
            sound::demo_volume(value, g_hurry);
        }
    }
    int get(Target t) override { return settings::get(setting(t)); }
    void set(Target t, int value) override { settings::set(setting(t), value); }
    void lifted(Target t, int part, int total) override
    {
        if (t == Target::Volume) {
            g_lift[side] = total;
            settings::lift_volume(g_lift[kOwn] + g_lift[kFar]);
        } else {
            sound::lifted(part);
        }
    }
    void later() override { sound::wake(); }
    mapping::Mapper *other() override { return &g_mapper[side == kOwn ? kFar : kOwn]; }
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
} g_out[kSides] = {Merge(kOwn), Merge(kFar)};

// What must not be lost: the module would stay silent, or at full volume
template <typename Change>
void surely(Change change)
{
    g_hurry = Hurry::Must;
    change();
    g_hurry = Hurry::Key;
}

template <typename Change>
void because(Why why, Change change)
{
    const Why before = g_why;  // a button for Stop all sound is a change within one
    g_why = why;
    change();
    g_why = before;
}

// For the list and the parts, which are the same for both keyboards
template <typename Change>
void both(Change change)
{
    change(g_mapper[kOwn], g_out[kOwn]);
    change(g_mapper[kFar], g_out[kFar]);
}

// The pedals, after anything that may have moved one. Not with g_lock held.
void update_pedals()
{
    uint16_t up[kSides];
    {
        Guard g(g_lock);
        for (const Side side : {kOwn, kFar}) {
            const uint16_t down = g_shared ? g_mapper[side].pedal() : 0;
            up[side] = g_pedal[side].exchange(down) & ~down;
        }
    }
    for (const Side side : {kOwn, kFar}) {
        if (up[side]) {
            end_rings(side, up[side]);
        }
    }
}

// After a keyboard was unplugged the volume goes back to normal with the next note. Else this
// is one atomic read.
void before_note()
{
    if (owes_volume()) {
        Guard g(g_lock);
        surely([] { both([](mapping::Mapper &m, Merge &out) { m.pay(out); }); });
    }
}

// One of two keyboards lets go of everything. What it moved last goes to where the other one
// has it. Louder only with the next note, or what still fades would swell.
void leave(Side side, bool unplugged)
{
    const Side other = side == kOwn ? kFar : kOwn;
    mapping::Mapper &m = g_mapper[side];
    int had[kDirects][16];
    const auto each = [](auto what) {
        for (int d = 0; d < kDirects; d++) {
            for (uint8_t c = 0; c < 16; c++) {
                what(static_cast<Target>(d + kFirstRow), d, c);
            }
        }
    };
    uint16_t gives[kDirects] = {};  // on which channels this was the last to move it
    each([&](Target t, int d, uint8_t c) {
        had[d][c] = m.wants(t, c);
        gives[d] |= g_mover[d][c] == side && (t != Target::KeyVolume || unplugged) ? 1 << c : 0;
    });
    because(Why::Nothing, [&] {
        if (unplugged) {
            m.unplugged(g_out[side]);
            m.owe(false);
        } else {
            m.rest(g_out[side], settings::get(Set::MidiChannel));
        }
    });
    // All of them first: the other one may play on another channel
    each([&](Target, int d, uint8_t c) { g_mover[d][c] = gives[d] >> c & 1 ? other : g_mover[d][c]; });
    each([&](Target t, int d, uint8_t c) {
        if (!(gives[d] >> c & 1)) {
            return;
        }
        const int now = g_mapper[other].wants(t, c);
        if (now == had[d][c] || (one_for_all(t) ? c != 0 : !(g_channels >> c & 1))) {
            return;
        }
        if (t == Target::KeyVolume && now > had[d][c]) {
            g_mapper[other].owe(true);
        } else {
            g_mapper[other].say(t, c, g_out[other]);
        }
    });
}

void maps_changed()
{
    g_dirty = true;
    list_changed();
}

// The keys a keyboard holds. Only from the task that plays it
void end_keys(Side side)
{
    for (uint8_t channel = 0; channel < 16; channel++) {
        for (uint8_t &held : g_held[side][channel]) {
            if (held != kNone) {
                end(channel, held, 0, 0, Hurry::CanWait);  // not a key, so no latency figure
                held = kNone;
            }
        }
    }
}

// Ends every note `who` holds, and for the keyboard whatever it has raised. keys false leaves
// the held keys of a keyboard to the task that plays it
void let_go(int who, bool unplugged = false, bool keys = true)
{
    const int64_t t0 = 0;  // not a key, so it does not count for the latency figure
    if (has_keyboard(who) && keys) {
        panic_round(side_of(who));  // it is that side's task
        end_keys(side_of(who));
    }
    if (!has_keyboard(who)) {
        pages_round();
    }
    for (uint8_t channel = 0; channel < 16 && !has_keyboard(who) && who <= kMaxPages; channel++) {
        for (int n = 0; n < 128; n++) {
            if (g_page_held[who - 1][channel][n / 8] >> n % 8 & 1) {
                g_page_held[who - 1][channel][n / 8] &= ~(1 << n % 8);
                end(channel, n, 0, t0, Hurry::CanWait);
            }
        }
    }
    if (has_keyboard(who)) {
        const Side side = side_of(who);
        g_pedal[side] = 0;
        end_rings(side, 0xffff);
        Guard g(g_lock);
        if (g_shared) {
            surely([&] { leave(side, unplugged); });
        } else if (unplugged) {
            surely([&] { g_mapper[side].unplugged(g_out[side]); });
        } else {
            g_mapper[side].rest(g_out[side], settings::get(Set::MidiChannel));
        }
    }
    if (has_keyboard(who) && g_shared) {
        update_pedals();  // the other keyboard may have put the pedal back before it came to rest
    }
    if (unplugged && owes_volume()) {
        sound::stop_demo();  // the volume cannot come back while it sounds
    }
}

uint64_t waiting() { return g_mapper[kOwn].waiting() | g_mapper[kFar].waiting(); }
int learning_key() { return std::max(g_mapper[kOwn].learning_key(), g_mapper[kFar].learning_key()); }

void stop_learning()
{
    for (mapping::Mapper &m : g_mapper) {
        m.stop_learning();
    }
}

// The one has learned something, and the other gets the same
void learned(Side side)
{
    mapping::Mapper &from = g_mapper[side], &to = g_mapper[side == kOwn ? kFar : kOwn];
    Merge &out = g_out[side == kOwn ? kFar : kOwn];
    stop_learning();
    g_learned = {g_learned.count + 1, from.learned_index(), from.learned_result()};
    if (g_learned.result == Added::Ok) {
        because(Why::Follows, [&] { to.add(from.at(g_learned.index), true, out); });
    }
}

bool feed(Side side, uint8_t status, uint8_t d1, uint8_t d2, bool heard)
{
    bool used;
    {
        Guard g(g_lock);
        mapping::Mapper &m = g_mapper[side];
        const uint32_t before = m.learned();
        const int key = learning_key();
        const uint64_t waits = waiting();
        g_from = status & 15;
        because(Why::Moved, [&] { used = m.feed(status, d1, d2, heard, g_out[side]); });
        if (m.learned() != before) {
            learned(side);
            maps_changed();
        } else if (learning_key() != key || waiting() != waits) {
            app::changed();
        }
    }
    if (g_shared) {
        update_pedals();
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
    const bool used = g_mapper[side].listens(status, d1) && feed(side, status, d1, d2, heard);

    if (key_up) {
        uint8_t &held = g_held[side][channel][d1];
        if (held != kNone) {
            key_ends(side, channel, held, kind == 0x80 ? d2 : 0, t0);
            held = kNone;
        }
        if (g_mapper[side].listens(0xd0, 0)) {  // the note is out, this can take its time
            bool last = true;
            for (int n = 0; n < 128 && last; n++) {
                last = g_held[side][channel][n] == kNone;
            }
            Guard g(g_lock);
            g_mapper[side].key_up(channel, d1, last, heard, g_out[side]);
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
        const uint32_t panics = g_seen[side];  // what the round saw, see stopped_meanwhile()
        uint8_t &held = g_held[side][channel][d1];
        if (held != note && held != kNone) {
            end(channel, held, 0, t0, Hurry::Key);
            held = kNone;
        }
        make_room(channel, note);
        if (held != note) {
            if (!take_ring(side, channel, note)) {  // or it counts already
                begin(channel, note);
            }
            held = note;
            g_latest[side][channel] = note;
        }
        if (!sound::key_waits(channel, note, d2)) {
            before_note();
            modlink::midi(status, note, d2, t0);
        }
        if (stopped_meanwhile(panics, channel, note)) {
            held = kNone;
        }
    } else if (kind == 0xb0 && d1 == 123 && g_shared) {  // the notes of this keyboard
        for (uint8_t &held : g_held[side][channel]) {
            if (held != kNone) {
                end(channel, held, 0, t0, Hurry::Key);
                held = kNone;
            }
        }
        end_rings(side, 1 << channel);
    } else if (kind == 0xb0 && (d1 == 120 || d1 == 123)) {  // sound off, notes off
        forget_channel(side, channel);
        modlink::midi(status, d1, d2, t0);
    } else if (kind == 0xc0) {
        // The list of sounds lives on this board, so the module never sees this one
        sound::control_program(channel + 1, d1);
    }
}

void from_page(int page, uint8_t status, uint8_t note, uint8_t velocity, int64_t t0)
{
    const uint32_t panics = pages_round();
    const uint8_t kind = status & 0xf0;
    const uint8_t channel = status & 0x0f;
    uint8_t &bits = g_page_held[page][channel][note / 8];
    const uint8_t bit = 1 << note % 8;
    if (kind == 0x90 && velocity) {
        make_room(channel, note);
        if (!(bits & bit)) {
            bits |= bit;
            begin(channel, note);
        }
        if (!sound::key_waits(channel, note, velocity)) {
            before_note();
            modlink::midi(status, note, velocity, t0, Hurry::CanWait);
        }
        if (stopped_meanwhile(panics, channel, note)) {
            bits &= ~bit;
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
    for (mapping::Mapper &mapper : g_mapper) {
        mapper.learn(m);
    }
    g_learner = page;
    g_learn_until = esp_timer_get_time() + kLearnTimeoutUs;
    return nullptr;
}

// What both keyboards get. They have the same list, so it goes well with both or with none.
template <typename Change>
const char *change_both(Change change)
{
    Added result = Added::Ok;
    both([&](mapping::Mapper &m, Merge &out) { result = change(m, out); });
    return null_if_empty(words(result));
}

const char *change_list(const cJSON *body, const char *what, const mapping::Map &m)
{
    const auto is = [&](const char *s) { return strcmp(what, s) == 0; };
    Guard g(g_lock);
    const char *problem = nullptr;
    if (is("add")) {
        problem = change_both([&](mapping::Mapper &to, Merge &out) { return to.add(m, false, out); });
    } else if (is("edit") || is("remove") || is("only")) {
        const cJSON *serial = cJSON_GetObjectItemCaseSensitive(body, "serial");
        int index;
        if (!cJSON_IsNumber(serial) || serial->valuedouble != g_serial.load()) {
            return kStale;
        }
        if (!whole(body, "index", 0, g_mapper[kOwn].count() - 1, index)) {
            return kNonsense;
        }
        if (is("edit")) {
            problem = change_both([&](mapping::Mapper &to, Merge &out) { return to.replace(index, m, out); });
        } else if (is("remove")) {
            both([&](mapping::Mapper &to, Merge &out) { to.remove(index, out); });
        } else {
            both([&](mapping::Mapper &to, Merge &out) { to.only(index, out); });
        }
    } else {
        return kNonsense;
    }
    if (!problem) {
        maps_changed();
    }
    return problem;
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
    if (g_mapper[kOwn].learning() && esp_timer_get_time() > g_learn_until) {
        stop_learning();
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
    if (who == kKeyboard) {
        keyboard_round();  // its task
    } else if (who == kBand) {
        panic_round(kFar);  // the radio task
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
    if (g_mapper[kOwn].learning() && who != kBand &&
        (who == kKeyboard || who == g_learner || g_learner == kNobody)) {
        stop_learning();
        app::changed();
    }
}

void shared(bool two)
{
    if (two == g_shared) {
        return;
    }
    // Whoever worked out the pedals forgets them. The volume is the one of this keyboard again.
    // This is the task of the radio: the keys of the keyboard here go in its own task, which
    // keyboard_round() does there
    let_go(kBand, !two);
    let_go(kKeyboard, false, false);
    g_own_keys_go = true;
    Guard g(g_lock);
    for (auto &row : g_mover) {
        std::fill_n(row, 16, kOwn);
    }
    g_shared = two;
}

void stalled() { let_go(kKeyboard); }

void keyboard_round()
{
    panic_round(kOwn);
    if (g_own_keys_go.exchange(false)) {
        end_keys(kOwn);
    }
}
void band_quiet() { let_go(kBand); }

bool learning()
{
    Guard g(g_lock);
    return g_mapper[kOwn].learning();
}

Played played() { return {g_notes, g_played_at[0], g_played_at[1], g_played_at[2]}; }

bool owes_volume() { return g_mapper[kOwn].owes() || g_mapper[kFar].owes(); }

void pay_volume(uint8_t channel)
{
    Guard g(g_lock);
    surely([&] { both([&](mapping::Mapper &m, Merge &out) { m.pay_on(channel, out); }); });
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
    // From any task. The held keys belong to the tasks that play them, and each forgets its own
    // in its next round (panic_round(), pages_round()). Until then quiet() leaves them out. What
    // all of them share is put to rest here, so the module is silent at once. In that order: a
    // key that begins meanwhile sees the count go up before the PANIC goes out, see
    // stopped_meanwhile()
    g_panics++;
    for (uint8_t channel = 0; channel < 16; channel++) {
        silence(channel);
    }
    // It puts the module's volume to full, so the right one follows at once
    Guard g(g_lock);
    modlink::panic();
    because(Why::Follows, [] {
        surely([] { both([](mapping::Mapper &m, Merge &out) { m.silenced(settings::get(Set::MidiChannel), out); }); });
    });
    for (auto &pedal : g_pedal) {
        pedal = 0;
    }
}

bool quiet()
{
    for (const Side side : {kOwn, kFar}) {
        if (g_seen[side] != g_panics) {
            continue;  // forgotten, only its task has not done so yet
        }
        for (const auto &channel : g_held[side]) {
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
        both([&](mapping::Mapper &m, Merge &out) { m.load(maps, count, out, !parts_follow); });
    }
    update_pedals();
    g_dirty = false;
    list_changed();
}

int snapshot(mapping::Map out[mapping::kMaxMaps])
{
    Guard g(g_lock);
    const mapping::Mapper &m = g_mapper[kOwn];
    for (int i = 0; i < m.count(); i++) {
        out[i] = m.at(i);
    }
    return m.count();
}

// Whose change that the sound task has not heard of yet is the oldest, see Mapper::pending()
static int oldest_job(uint32_t after = 0, bool buttons = false)
{
    const uint32_t own = g_mapper[kOwn].pending(after, buttons), far = g_mapper[kFar].pending(after, buttons);
    return !own && !far ? -1 : far && (!own || far < own) ? kFar : kOwn;
}

int without_held(profile::Play *play)
{
    int transpose = settings::get(Set::Transpose);
    // As the sound task does it, see work_job()
    const auto let_go = [&](mapping::Job job) {
        const mapping::Map &m = job.map;
        int value;
        if (m.target == Target::Transpose && mapping::decide(job, transpose, value)) {
            transpose = value;
        }
        if (!play) {
            return;
        }
        const int part = play->setup.mode == profile::kSingle ? 0 : m.part;
        if (m.target == Target::Part && mapping::decide(job, play->setup.on >> part & 1, value)) {
            play->setup.on = (play->setup.on & ~(1 << part)) | (value ? 1 << part : 0);
        } else if (m.target == Target::Field) {
            const qsid::Field *f = qsid::find_field(qsid::instrument_fields(), m.name);
            qsid::Instrument &i = play->instrument[part];
            if (f && mapping::decide(job, qsid::field_get(*f, &i), value)) {
                qsid::field_set(*f, &i, value);
                play->edited[part] = 1;
            }
        }
    };
    Guard g(g_lock);
    mapping::Job job;
    uint32_t after = 0;
    for (int side; (side = oldest_job(after, true)) >= 0; let_go(job)) {
        after = g_mapper[side].pending(after, true, &job);
    }
    for (const mapping::Mapper &m : g_mapper) {
        m.each_held(let_go);
    }
    return transpose;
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
        stop_learning();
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
    const char *problem = change_list(body, what->valuestring, m);
    update_pedals();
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
        const mapping::Mapper &m = g_mapper[kOwn];
        now = {g_serial, g_learned.count, m.learning(), m.learning_what(), learning_key(), g_learned.index,
               g_learned.result, waiting()};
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

// Only the sound task uses these two, one after the other
static uint32_t g_far_jobs = 0;  // a bit for each

int take(mapping::Job *out, int max)
{
    Guard g(g_lock);
    g_far_jobs = 0;
    int n = 0;
    for (int side; n < std::min(max, 32) && (side = oldest_job()) >= 0; n++) {
        g_mapper[side].take(out + n, 1);
        g_far_jobs |= (side == kFar ? 1u : 0) << n;
    }
    return n;
}

void settle(const mapping::Job *jobs, int count)
{
    Guard g(g_lock);
    const uint64_t before = waiting();
    for (int i = 0; i < count; i++) {
        g_mapper[g_far_jobs >> i & 1 ? kFar : kOwn].settle(jobs[i]);
    }
    if (waiting() != before) {
        app::changed();
    }
}

// What two wheels add to one setting adds up, and each takes back its own
void lift(int part, bool single, qsid::Instrument &instrument)
{
    Guard g(g_lock);
    for (const mapping::Mapper &m : g_mapper) {
        m.lift(part, single, instrument);
    }
}

void room(int part, const Room &r) { g_room[part] = uint32_t(r.channel) << 24 | r.low << 16 | r.high << 8 | r.notes; }

void parts(uint16_t channels, uint16_t on, uint16_t came)
{
    {
        Guard g(g_lock);
        // Parts that had wheels of their own until now and hear the same ones from here on
        int had[kDirects][16];
        const uint16_t join = g_shared && !channels ? g_channels : 0;
        const auto wants = [](int d, uint8_t c) {
            return g_mapper[g_mover[d][c]].wants(static_cast<Target>(d + kFirstRow), c);
        };
        for (int d = 0; d < kDirects; d++) {
            for (uint8_t c = 0; c < 16; c++) {
                had[d][c] = wants(d, c);
            }
        }
        g_channels = channels;
        for (auto &row : g_mover) {
            for (int c = 1; c < 16 && !channels; c++) {
                row[c] = row[0];
            }
        }
        // A module that starts again had a PANIC
        surely([&] { both([&](mapping::Mapper &m, Merge &out) { m.parts(channels, on, came, out); }); });
        for (int d = 0; d < kDirects; d++) {
            const Target t = static_cast<Target>(d + kFirstRow);
            bool differs = false;
            for (uint8_t c = 0; c < 16; c++) {
                differs = differs || (join >> c & 1 && had[d][c] != wants(d, 0));
            }
            if (differs && t != Target::KeyVolume) {  // that one was the same for all before
                const Side side = g_mover[d][0];
                g_mapper[side].say(t, 0, g_out[side]);
            }
        }
    }
    update_pedals();
}

}  // namespace midi
