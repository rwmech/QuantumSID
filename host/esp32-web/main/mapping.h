/*
 * mapping.h
 * Description: what each knob, pad, wheel and the aftertouch of a keyboard does: matching,
 *              ranges, learning, soft takeover, and additions that go back to nothing
 * Status: complete, tested on a PC by tests/mapping_test.cpp
 * Required: common/ instrument tables. No ESP-IDF, so that the PC can test it
 *
 * Nothing in here waits, locks or allocates. midi.cpp owns the one Mapper and its lock.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <atomic>

#include "qsid_instrument.h"

namespace mapping {

constexpr int kMaxMaps = 64;
constexpr int kMaxPerSource = 8;  // targets one knob can have
constexpr int kParts = qsid::kPartCount;
constexpr int kNameLen = 20;

enum class Source : uint8_t {
    Controller,  // knob, fader, button or pedal. Number 1 is the modulation wheel
    Key,         // key or pad
    Pressure,    // aftertouch, of the whole keyboard or of the hardest pressed key
    Bend,        // pitch bend wheel
    Count
};

enum class Target : uint8_t {
    // A value that is kept
    Field,  // a setting of the sound of one part
    Part,   // part on or off
    Volume,
    Chip,
    Curve,
    Transpose,
    // Passed on to the module as it comes, kept nowhere
    Vibrato,
    Bend,
    Sustain,
    KeyVolume,
    Brightness,
    Resonance,
    // A press does it once
    OctaveUp,
    OctaveDown,
    NextSound,
    PreviousSound,
    Sound,
    Panic,
    PlayPause,
    Stop,
    NextTune,
    PreviousTune,
    NextSong,
    Count
};

enum class Kind : uint8_t { Value, Direct, Press };

enum class Mode : uint8_t {
    Knob,    // follows the position
    Toggle,  // each press changes between lowest and highest
    Hold,    // highest while pressed, lowest after
    Count
};

enum Flag : uint8_t {
    kReversed = 1,
    kJump = 2,      // no soft takeover
    kStandard = 4,  // came with the standard profile. Learning the same knob replaces it
};

// Stored in profile files as it is
struct Map {
    Source source;
    uint8_t number;   // controller or key, 0 for the other two
    uint8_t channel;  // 1 to 16, 0 for any
    Target target;
    uint8_t part;  // 0 to 2
    Mode mode;
    uint8_t flags;
    uint8_t reserved;
    int16_t low, high;  // in the units of the target. If the map adds, high is the most it adds
    int16_t sound;      // Target::Sound: number as in sound.h
    int16_t reserved2;
    uint32_t print;       // Target::Sound: fingerprint of a built-in sound, 0 for a saved one
    char name[kNameLen];  // Target::Field: key from the field table. Target::Sound: its name
};
static_assert(sizeof(Map) == 40, "profile files depend on this");

struct Range {
    int low, high;
};

Kind kind(Target t);
bool has_part(Target t);
bool addable(Target t);  // aftertouch and wheels can add to it
// The target, of the kind Direct, that the module hears with this message. Count if it is none
Target direct_of(uint8_t status, uint8_t number);
bool range_of(const Map &m, Range &r);  // false if the target has no value or the field is gone

// Aftertouch, the modulation wheel and pitch bend have a rest position. They add to a value
// and take it back, so they can never change what is saved.
bool adds(const Map &m);

// Makes a map fit to use, whatever it came from. False if there is nothing to save.
bool clean(Map &m);

// Full range, or half of it if the map adds. Source and mode have to be set.
void set_defaults(Map &m);

bool same_source(const Map &a, const Map &b);
bool same_target(const Map &a, const Map &b);

const char *name_of(Source s);
const char *name_of(Target t);
const char *name_of(Mode m);
bool from_name(const char *name, Source &s);
bool from_name(const char *name, Target &t);
bool from_name(const char *name, Mode &m);

// The controls every keyboard starts with. Returns how many.
int standard(Map out[kMaxMaps]);

constexpr int kFull = 16383;   // positions run from 0 to this
constexpr int kCentre = 8192;  // pitch bend at rest

int scale(const Map &m, int pos);   // a position as a value
int amount(const Map &m, int pos);  // a position as an addition

// Soft takeover: a knob moves a value only after it has reached or passed it once.
class Pickup {
public:
    // `value` is what the knob stands for, `current` what is set now. True if it may be set.
    bool turn(int value, int current, bool jump);
    bool waiting() const { return known_ && !taken_; }

private:
    bool known_ = false;
    bool taken_ = false;
    int16_t at_ = 0;
    int16_t wrote_ = 0;
};

// Hardest pressed key, for keyboards that send a pressure for each one
class Touch {
public:
    void clear();
    // New pressure. True if the result for this channel (0 to 15) changed.
    bool key(uint8_t channel, uint8_t note, uint8_t value);
    bool whole(uint8_t channel, uint8_t value);
    // A key went up. Some keyboards never send the last 0.
    bool key_up(uint8_t channel, uint8_t note, bool last);
    uint8_t value(uint8_t channel) const { return top_[channel] > whole_[channel] ? top_[channel] : whole_[channel]; }
    bool active(uint8_t channel) const { return value(channel) != 0; }

private:
    uint8_t key_[16][128] = {};
    uint8_t top_[16] = {};
    uint8_t whole_[16] = {};
};

// What a Mapper makes happen. Called from feed() and the calls that change maps.
class Out {
public:
    virtual ~Out() = default;
    virtual void volume(int) {}  // what module() has just sent a part, it is one for all of them
    virtual void module(uint8_t status, uint8_t data1, uint8_t data2) = 0;
    virtual int get(Target t) = 0;                           // Volume, Chip, Curve, Transpose
    virtual void set(Target t, int value) = 0;               // the same four
    virtual void lifted(Target t, int part, int total) = 0;  // Field or Volume has a new addition
    virtual void press(const Map &m) = 0;
    virtual void later() = 0;  // take() has something
    // Whether a button in Hold mode of another player is held for the same thing, and what it has set
    virtual bool held(const Map &, int &) { return false; }
};

// A turn or press for Field or Part. What is set now is known to the sound task only, so
// the rest is done there.
struct Job {
    uint16_t uid;
    Map map;
    Pickup pickup;
    int16_t pos;
    uint8_t presses;
    // Nobody has let go of this button, its keyboard or its map is gone. If what is set is still
    // `from`, which it has set, `to` takes its place. If not, somebody else has set it since
    bool alone;
    int16_t from, to;
};

// What to set, given what is set now. False for nothing.
bool decide(const Map &m, Pickup &p, int pos, uint8_t presses, int current, int &value);
bool decide(Job &job, int current, int &value);

enum class Added : uint8_t { Ok, Full, TooMany, Useless };

class Mapper {
public:
    Mapper();

    // Every change below, of the list or of the parts, sends each part a controller once, and
    // only if it has to have another value now. None of them makes the volume louder than it
    // was, except back up to where the player left the volume of a part: see keep_volume().

    // All of the maps at once, and everything they had raised back to rest. send: false if
    // parts() follows and sends all of it anyway.
    void load(const Map *maps, int count, Out &out, bool send = true);
    int count() const { return count_; }
    const Map &at(int i) const { return slot_[i].map; }
    uint64_t waiting() const;  // a bit for each knob that has not reached its value yet

    // learned: takes the place of the standard job of this knob, and of the knob that had
    // this target before
    Added add(const Map &m, bool learned, Out &out, int *where = nullptr);
    Added replace(int i, const Map &m, Out &out);
    bool remove(int i, Out &out);
    void only(int i, Out &out);  // removes all others with the same knob

    // Safe without a lock: whether feed() would use this message at all
    bool listens(uint8_t status, uint8_t number) const;

    // One channel message. heard: its channel is one the player listens to. Maps made for one
    // channel work on any, because pads often have their own. True if the message is used up.
    bool feed(uint8_t status, uint8_t data1, uint8_t data2, bool heard, Out &out);
    void key_up(uint8_t channel, uint8_t note, bool last, bool heard, Out &out);
    // The keyboard is silent for a moment: every wheel, pedal and addition back to rest, and what
    // a button in Hold mode has set as if it was let go. The volume stays.
    // only: as for silenced(). A button on another channel is not heard any more when it is let go.
    void rest(Out &out, int only = 0);
    // It is gone, and its notes have ended. The same, but the volume goes back to normal. If it
    // was turned down, this cuts off what still fades, and the module gets the normal volume
    // with the next note. See owes().
    void unplugged(Out &out);
    // The module has just had a PANIC, which puts all of its controllers to rest. The volume goes
    // back to normal. But if a control for it that the player has moved still has a map, then to
    // the value of that control, of the newest if there are several.
    // only: the one channel the player listens to, 1 to 16, or 0 for all.
    void silenced(int only, Out &out);

    // Safe without a lock: whether pay() has to come before the next note. It sends the volume.
    bool owes() const { return owed_; }
    void pay(Out &out);
    void pay_on(uint8_t channel, Out &out);  // for a part that is not one of ours

    // For two players with a Mapper each, see midi.cpp. What this one wants a part on the channel
    // to have, whether it says so, and which channels its pedal holds, a bit for each.
    int wants(Target t, uint8_t channel) const { return value(t, at(t, channel)); }
    void say(Target t, uint8_t channel, Out &out) { message(t, at(t, channel), wants(t, channel), out); }
    uint16_t pedal() const;
    void owe(bool due) { owed_ = due; }

    // The channels the parts play on, a bit for each, or 0 if they hear all of them, and those
    // of them with a part that is on. A pad often has a channel of its own that no part plays
    // on. What is tied to it then goes to all of the parts.
    // came: the channels of parts the module has just been given, anything but 0 if they hear
    // all of them. It did not listen for a part that was off, so these get everything again.
    void parts(uint16_t channels, uint16_t on, uint16_t came, Out &out);

    // Learning. The next knob, button, pad or wheel gets `what`. A key counts once it is let
    // go, because pressing it harder may mean aftertouch.
    void learn(const Map &what);
    void stop_learning() { learning_ = false; }
    bool learning() const { return learning_; }
    const Map &learning_what() const { return what_; }
    int learning_key() const { return learning_ ? candidate_ : -1; }  // key held right now
    uint32_t learned() const { return learned_; }  // goes up each time learning came to an end
    int learned_index() const { return learned_index_; }
    Added learned_result() const { return learned_result_; }

    // Whether a button in Hold mode is held for the same thing as this map, and what it has set.
    // except: not this one
    bool held(const Map &m, int &value, int except = -1) const;
    // Calls what() with the job of each button in Hold mode that is held and has set something that
    // is kept, as if it was let go by itself
    template <typename What>
    void each_held(What what) const
    {
        for (int i = 0; i < count_; i++) {
            if (holds(i) && kind(slot_[i].map.target) == Kind::Value) {
                Job job = job_of(slot_[i]);
                job.alone = true;
                job.from = slot_[i].pressed;
                job.to = static_cast<int16_t>(scale(job.map, 0));
                what(job);
            }
        }
    }
    // The same for each that was let go, and the sound task has not heard of it yet
    template <typename What>
    void each_ending(What what) const
    {
        std::for_each(ended_, ended_ + ended_count_, what);
        for (int i = 0; i < count_; i++) {
            if (ends(slot_[i])) {
                what(job_of(slot_[i]));
            }
        }
    }

    // For the sound task
    int take(Job *out, int max);
    void settle(const Job &job);
    void lift(int part, bool single, qsid::Instrument &i) const;

private:
    struct Slot {
        Map map;
        Pickup pickup;
        uint16_t uid;
        int16_t pos;
        int16_t amount;   // added right now
        int16_t pressed;  // what a button in Hold mode has set, for as long as it is down
        int16_t to;       // see Job
        uint8_t channel;  // 1 to 16 the last message came on, 0 for none yet
        uint8_t presses;
        bool down;
        bool fresh;
        bool alone;
    };

    // Where the player left a control for the volume, whatever happens to its map
    struct Left {
        Source source;
        uint8_t number, channel, value;
    };

    static constexpr int kMaxLeft = 8;
    static constexpr int kDirects = 6;
    static constexpr int kVolume = static_cast<int>(Target::KeyVolume) - static_cast<int>(Target::Vibrato);
    static constexpr int kLoudest = 127;
    static constexpr int16_t kUnknown = INT16_MIN;

    // How things were before a change
    struct Was {
        int16_t has[kDirects][16];  // what the parts on each channel had, kUnknown if nobody can say
        int level, volume;
        bool knob;
        int added[kParts + 1];
    };

    void index();
    void reset_direct();
    int put(const Map &m);
    void drop(int i);
    Was now() const;
    Added place(const Map &m, bool learned, const Was &was, int &at, Out &out);
    void keep_volume(const Was &was);
    void tell(const Was &was, Out &out);
    void end_additions(bool there, int only);
    bool holds(int i) const;
    static bool ends(const Slot &s) { return s.fresh && s.map.mode == Mode::Hold && s.pos == 0; }
    static Job job_of(const Slot &s) { return {s.uid, s.map, s.pickup, s.pos, s.presses, s.alone, s.pressed, s.to}; }
    void let_go(int i, Out &out, bool all = false);
    void let_go(Out &out);
    void give_way(int i, const Map &m, Slot &stays, Out &out);
    static void take_over(Slot &s, const Slot &stays);
    void normal_volume();
    void remember(const Map &m, uint8_t channel, int value);
    int added(int part) const;
    bool plays(uint8_t channel) const { return !parts_ || parts_ >> channel & 1; }
    bool heard(uint8_t channel) const { return !parts_ || on_ >> channel & 1; }
    bool knob() const;
    int level(Target t, uint8_t channel) const;
    uint8_t at(Target t, uint8_t channel) const  // where it counts, see now()
    {
        return parts_ && t != Target::KeyVolume ? channel : last_[static_cast<int>(t) - static_cast<int>(Target::Vibrato)];
    }
    int volume() const { return value(Target::KeyVolume, last_[kVolume]); }  // what the module has
    void run(int i, uint8_t channel, int pos, Out &out);
    bool strays(Target t, uint8_t channel) const;
    int value(Target t, uint8_t channel) const;
    void message(Target t, uint8_t channel, int value, Out &out);
    void emit(Target t, uint8_t channel, Out &out);
    int total(Target t) const;
    bool hear(Source s, uint8_t number, uint8_t channel, int pos, Out &out);
    void finish(Source s, uint8_t number, uint8_t channel, int pos, Out &out);
    bool spread(Source s, uint8_t number, uint8_t channel, int pos, bool heard, Out &out);

    Slot slot_[kMaxMaps] = {};
    int count_ = 0;
    Job ended_[kMaxMaps];  // of maps that are gone, for the sound task: a held button was let go
    int ended_count_ = 0;
    uint16_t next_uid_ = 1;
    int16_t base_[kDirects][16];
    uint8_t last_[kDirects] = {};  // channel a part of the module heard last
    uint16_t parts_ = 0;
    uint16_t on_ = 0;
    bool quiet_ = false;  // run() sends nothing, because tell() follows

    // The volume is loudest at rest, so nothing may simply put it there. keep_volume() lowers
    // these. The player moving a control for the volume lifts them, and normal_volume() does
    // once nothing sounds any more. silenced() may then hold it where a control was left.
    int hold_ = kLoudest;  // where it rests without additions, at most
    int top_ = kLoudest;   // and with them
    int most_added_ = INT16_MAX;  // to the output volume, which has its own slider on the page
    int slider_ = -1;      // where the player left the volume of a part, -1 for nowhere yet
    uint8_t slider_channel_ = 0;
    Left left_[kMaxLeft] = {};  // the newest first
    int left_count_ = 0;
    std::atomic<bool> owed_{false};  // the module has a lower volume than it should
    Touch touch_;

    std::atomic<uint32_t> keys_[4];
    std::atomic<uint32_t> controllers_[4];
    std::atomic<bool> others_[2];
    std::atomic<bool> learning_{false};

    Map what_ = {};
    int candidate_ = -1;
    uint8_t candidate_channel_ = 0;
    uint32_t learned_ = 0;
    int learned_index_ = -1;
    Added learned_result_ = Added::Ok;
};

}  // namespace mapping
