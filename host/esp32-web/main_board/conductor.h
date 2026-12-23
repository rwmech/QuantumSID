/*
 * conductor.h
 * Description: the main board's side of the band: who is in it, who has the keyboard, what is
 *              sent to whom and again, and what the units have told about themselves
 * Status: complete. What the loops play comes from looping.h. Tested on a PC by main_board/tests
 * Required: common/band_protocol.h, knobs.h, clock.h, hands.h, devices.h. No ESP-IDF, so that the PC can test it
 *
 * Nothing in here waits, locks or allocates. stage.cpp owns the one Conductor, its lock and the
 * radio. Times are in microseconds of this board's own timer.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_protocol.h"
#include "band_song.h"
#include "clock.h"
#include "devices.h"
#include "hands.h"
#include "knobs.h"
#include "shelf.h"

class Conductor : private knobs::Out {
public:
    static constexpr int kPlaces = band::kMaxUnits;
    static constexpr int kMostRows = 512;  // settings of one unit that are kept. The SID unit has about 255
    static constexpr int kMostFound = 16;  // units nearby that are not in the band
    static constexpr int kMostChanged = 128;  // values in one View, see there
    static constexpr int kMostRemoved = 8;    // taken out of the band and not heard since
    static constexpr int kDevices = devices::kDevices;  // MIDI devices at the main board. 0 is the one on its USB port

    class Radio {
    public:
        virtual ~Radio() = default;
        // False if it could not even be tried. If true, sent() has to follow once the other
        // side has confirmed it or not, in the order of sending.
        virtual bool send(const uint8_t to[6], const uint8_t *frame, size_t len) = 0;
        virtual void send_all(const uint8_t *frame, size_t len) = 0;
        // What still waits for that unit is not sent: how many. One that waits nowhere gives 0
        virtual int forget(const uint8_t to[6])
        {
            (void)to;
            return 0;
        }
    };

    // Hears what is played on the keyboards, for the loops. Called inside every lock, so it must not
    // wait for anything
    class Ear {
    public:
        virtual ~Ear() = default;
        // On its way to the instrument at that place, also to the one that a device is plugged into
        // and that plays it itself. at: when it was pressed. Also the end of what is held when the
        // keyboard goes to another instrument or is unplugged
        virtual void key(int place, const uint8_t msg[3], int64_t at) = 0;
        virtual void order(knobs::Target what, int place) = 0;  // by a knob or pad: one for loops
        virtual void panic() = 0;                               // all notes off
    };

    // A setting of a unit. They need a lot of room, so whoever owns the Conductor finds it. That is
    // slow memory on the board, so nothing that happens often goes through all of them.
    struct Row {
        uint16_t number;
        uint8_t kind;  // band::SettingKind
        int16_t low;
        uint16_t steps;  // above low
        uint16_t value;
        uint16_t told;       // by the unit, while ours is still on its way
        int64_t held_until;  // it is, up to then
        int64_t changed_at;
        bool has_told, dirty;
        uint8_t presses;
        char name[band::kSettingNameSize];
    };
    // Bars of a pattern that were played in one go, and when that began. See loop_turns.h
    struct Span {
        uint32_t from = 0;  // in steps of 4 ms, rounded down. 0 for none
        uint8_t first = 0, end = 0;
        static uint32_t time(int64_t us) { return static_cast<uint32_t>(std::clamp<int64_t>(us >> 12, 0, UINT32_MAX)); }
        // What has not moved since that time, these bars leave alone
        bool proves(int64_t still) const { return still >> 12 < from; }
    };
    // What the loop of a place sends of knobs, pedals and wheels, and which bars were played
    struct Turns {
        static constexpr int kMost = 8;  // a bar takes 200 ms at least, and what is here a second
        struct Bar {
            uint8_t slot, bar;
        } live[kMost];  // those that have just sent something
        struct Learnt {
            uint8_t slot;
            Span span;
        } learnt[kMost];  // since the last one of these
        uint8_t lives = 0, learns = 0;
        bool unsure = false;  // it has sent something else too
        uint16_t forget = 0;  // a bit for each pattern that is not what it was, before `learnt`
    };
    struct Rows {
        Row row[kPlaces][kMostRows];
        struct Hand {
            static constexpr int kSpans = 4;  // of each pattern: a song may cut it off at several places
            Span span[band::kSlots][kSpans];
            Turns::Bar live[Turns::kMost] = {};
            uint8_t lives = 0;
            bool unsure = false;
            int64_t still_from = 0;  // no row is known to have been still for longer than since then
            // The last setting that somebody has turned while a loop sent something, and the value
            // that these bars of its patterns leave alone. So they can put it back to that one and to
            // no other
            bool known = false;
            uint16_t number = 0, was = 0;
            uint64_t bars[band::kSlots] = {};
            static_assert(band::kMaxPatternBars <= 64, "a bit for each");
        } hand[kPlaces];
    };

    // What is kept over a restart, in two parts. Kept stays as it is for good: so a board that goes
    // back to older firmware still has its band
    struct Kept {
        static constexpr uint32_t kMagic = 0x31424d51;  // "QMB1"
        uint32_t magic;
        uint32_t band;
        uint16_t tempo;
        uint8_t beats;
        uint8_t chosen;
        struct {
            uint8_t used;  // 1 if it is in the band
            uint8_t kind;
            uint8_t id[6];
            uint16_t abilities;
            char name[band::kNameSize];
        } unit[kPlaces];
    };
    static_assert(sizeof(Kept) == 284, "older firmware takes no other length");
    struct More {
        static constexpr uint32_t kMagic = 0x31524d51;  // "QMR1"
        uint32_t magic;
        struct {
            uint8_t id[6];  // as in Kept, or this is about one that has gone since
            uint8_t as;     // KeptAs bits
            char called[band::kNameSize];
        } unit[kPlaces];
        uint8_t removed[kMostRemoved][6];  // all 0 for none
    };

    // What the keys of each device play, for the last devices that were plugged in
    struct Plays {
        static constexpr uint32_t kMagic = 0x31504d51;  // "QMP1"
        static constexpr int kKnown = 8;
        uint32_t magic;
        struct {
            uint32_t id;  // Shelf::id_of, 0 for none
            devices::Setup setup;
        } known[kKnown];  // the newest first
    };

    // A unit that has a place. One that is in no band keeps its place too, but is shown with
    // the free ones, or not at all while it is off
    enum class Is : uint8_t {
        Away,      // it comes back by itself
        Here,
        Joining,   // it was invited and has not come yet
        Late,      // and did not come in time
        Elsewhere  // another band has taken it
    };

    // A copy for the page
    struct View {
        struct Unit {
            uint8_t place;  // 0 for a place that is free
            bool here;
            Is is;
            bool always;  // it comes back by itself after a restart, of either side
            uint8_t id[6];
            uint8_t kind;
            uint8_t fw[3];
            uint32_t ip;
            char name[band::kNameSize];    // what it calls itself
            char called[band::kNameSize];  // and what it is called here
            uint8_t played;  // band::Player bits of the last second
            uint32_t list;   // another number for every new list of settings. 0: none
            struct {
                bool known;
                int16_t low;
                uint16_t steps, value;
            } fixed[7];  // volume, mute, the three voices and the switch of its port, by number. 0 is none
            bool knows_tune;
            band::TuneState tune;  // the position is the one of this moment
            int changed;
            struct {
                uint16_t number, value;
            } change[kMostChanged];  // of the last seconds. With more than fit, list is another one
        } unit[kPlaces];
        struct Found {
            bool free;  // in no band. Else it has chosen this one by itself
            uint8_t id[6];
            uint8_t kind;
            uint8_t fw[3];
            char name[band::kNameSize];
            char called[band::kNameSize];  // empty for one that was never here
        } found[kMostFound + kPlaces];
        int found_count;
        struct {
            uint8_t id[6];
            char called[band::kNameSize];
        } known[kPlaces];  // they have a place and are not in the band
        int known_count;
        uint8_t chosen;
        struct Device {
            bool plugged;
            uint16_t vendor, product;
            char name[band::kKeyboardNameSize];
            devices::Setup plays;
            uint8_t home;  // the place of the unit it is plugged into, 0 for the USB of this board
        } device[devices::kDevices];
        bool full;
        bool running;
        int tempo, beats;
        uint32_t beat;
        int32_t beat_us;  // since it started, negative before beat 0
    };

    struct Figures {
        uint8_t place;
        uint32_t sent, lost, missed, repeated;
        uint32_t delay_us, worst_us;
        uint32_t drops, longest_ms;  // times it was not heard for a second or longer, and the longest one
    };

    // For the light on the board
    struct Shown {
        bool running, started;  // started: beat 0 has been
        uint32_t beat;
        int beats;  // in a bar
    };
    Shown shown(int64_t now) const;

    enum class Result : uint8_t { Ok, NoUnit, Gone, Full, Refused, Elsewhere };

    Conductor(Radio &radio, Rows &rows) : radio_(radio), rows_(rows), unit_(), found_()
    {
        for (devices::Setup &s : plays_) {
            s = devices::start();
        }
    }

    // band and run are random, run another one with every start
    // address: the one of the hotspot, which the radio sends from
    void begin(uint32_t band, uint32_t run, const uint8_t address[6], const char *name, const char *hotspot, uint8_t channel);
    void channel(uint8_t channel);
    // The hotspot is about to go to another channel, so everybody is told. True once they have been.
    // To be called until then, and again for another channel
    bool move_to(uint8_t channel, int64_t now);
    void restore(const Kept &kept, const More &more);  // more: all 0 if there is none
    void keep(Kept &kept, More &more) const;
    void keep(Plays &plays) const { plays = plays_known_; }
    void restore(const Plays &plays);  // takes what is fit of it
    uint32_t changes() const { return changes_; }  // goes up when keep() has something new
    uint32_t urgent() const { return urgent_; }    // and this one too if somebody changed who is in the band
    uint32_t news() const { return news_; }        // the same for view(), so that the page hears of it at once

    // From the radio task
    void received(const uint8_t from[6], const uint8_t *frame, size_t len, int64_t now);
    void sent(const uint8_t to[6], uint16_t number, bool arrived, int64_t now);  // number: of the frame, see number_of()
    static uint16_t number_of(const uint8_t *frame, size_t len)  // as band::Frame has it
    {
        return len >= band::kHeaderSize ? static_cast<uint16_t>(frame[8] | frame[9] << 8) : 0;
    }
    void tick(int64_t now);  // every 10 ms or more often
    void radio_lost(int64_t now);  // nothing on its way will be told about. See outgoing.h
    int flying(const uint8_t id[6] = nullptr) const;  // words the radio owes on messages to units, or to that one. For tests
    // How far the clock of the hotspot, which all units share, is ahead of our timer
    void shared_clock(int64_t ahead) { shared_ = ahead; }

    // The keyboard and other MIDI devices. Device 0 is the keyboard on the USB port of the main board,
    // and the chosen instrument loads its knobs for that one. at: when it was pressed, for the loops
    void keyboard(const band::Keyboard &k, int64_t now) { device(0, k, now); }  // from its USB port
    void key(const uint8_t *msg, size_t len, int64_t now) { key(0, msg, len, now, now); }
    void key(const uint8_t *msg, size_t len, int64_t now, int64_t at) { key(0, msg, len, now, at); }
    void let_go(int64_t now) { let_go(0, now); }
    void device(int d, const band::Keyboard &k, int64_t now);  // plugged in, unplugged or another one
    void key(int d, const uint8_t *msg, size_t len, int64_t now) { key(d, msg, len, now, now); }
    void key(int d, const uint8_t *msg, size_t len, int64_t now, int64_t at);
    void let_go(int d, int64_t now);  // it went silent or was unplugged: nothing is held any more
    // What its keys play. Refused for one that is not fit, see devices::clean()
    Result plays(int d, const devices::Setup &s, int64_t now);
    const devices::Setup &plays(int d) const { return plays_[d >= 0 && d < kDevices ? d : 0]; }

    // The loops
    void listen(Ear *ear) { ear_ = ear; }
    // What they play on an instrument, if it still is at that place. It leaves with send_loops(), so
    // that the notes of a chord go together
    void loop(int place, const uint8_t id[6], const uint8_t msg[3], int64_t now);
    void send_loops(int64_t now);
    bool who(int place, uint8_t id[6]) const;  // false if nobody of the band is there
    const char *called(int place) const { return in_band(place) ? unit_[place - 1].called : ""; }  // its name here
    void start_clock(int64_t beat_0)
    {
        clock_.start(beat_0);
        news_++;
    }

    // From the page
    Result choose(int place, int64_t now);
    void step(int by, int64_t now);
    // One that is free gets a place at once and is invited. One that had a place gets that. Again
    // for one that was invited and did not come
    Result add(const uint8_t id[6], int64_t now);
    Result remove(int place, int64_t now);
    Result rename(int place, const char *name);  // empty: by its kind
    Result always(int place, bool on, int64_t now);
    void scan(int64_t now);  // calls the free units now, and not only every few seconds
    Result change(int place, uint16_t setting, int value, int64_t now);  // in steps above the lowest
    enum class TuneAction : uint8_t { Toggle, Stop };
    Result tune(int place, TuneAction what, int64_t now);
    // id: as the unit counts them. song: from 1, 0 for the first one of the file
    Result play(int place, uint32_t id, int song, int64_t now);
    void panic(int64_t now);
    // The band's skin, setting band::SET_SKIN, by its number in web/skin.js: 0 for none, one that
    // is out of range counts as 0. Goes to every unit with CAN_SKIN after each WELCOME and whenever
    // it changes, again until its CHANGED says it, kSkinTries times at most
    void skin(int number, int64_t now);
    int skin() const { return skin_; }

    Clock &clock() { return clock_; }
    void clock_kept() { changes_++; }  // its tempo or bar was changed, so keep() has something new
    knobs::Knobs &knobs() { return knobs_; }
    // For a change of that list: what a pad holds down that loses its knob goes back first
    knobs::Out &hands(int64_t now)
    {
        now_ = now;
        return *this;
    }

    void view(View &out, int64_t now) const;
    // Device d is still the one the view has: plugged or not, maker, product, name and the unit
    // it is plugged into. For what was worked out from a view outside the lock
    bool still(int d, const View::Device &v) const;
    int figures(Figures out[kPlaces], int64_t now) const;
    uint32_t bad_frames() const { return bad_; }
    // The settings of one unit. Null while it has told nothing. list: as in View
    const Row *settings(int place, int &count, uint32_t &list, uint8_t *id = nullptr) const;
    // The settings of a song, see band::in_song(), as this board has them now: of the unit with that
    // id at that place, -1 while it is not there or its list is not all in. kind: of the unit
    int song_values(int place, const uint8_t id[6], uint8_t &kind, band::SetValue *out, int most) const;
    // And back to it, all in one go and paced as a knob is: only the numbers it offers now and that
    // a song keeps, each in its range, counted from the lowest that was kept with it. Gone while it
    // is away or its list is not all in, Refused for another kind of unit, NoUnit if another one is
    // at that place. sent: how many values are on their way. era: see values_landed()
    Result take_values(int place, const uint8_t id[6], uint8_t kind, const band::SetValue *in, int count, int64_t now, int &sent,
                       uint32_t &era);
    // Whether what take_values() sent in that era has arrived: Ok once nothing is left to send or
    // in the air, Full while some is, Gone if it went away, started again or told another list
    // since, so that what was not sent yet is lost, NoUnit if another one is at that place
    Result values_landed(int place, const uint8_t id[6], uint32_t era) const;
    // Whether the unit is set to what take_values() would send it. True too if it is not there or
    // has not told its list
    bool has_values(int place, const uint8_t id[6], const band::SetValue *in, int count) const;
    // How often a setting that a song keeps has got another value: here by a page or a knob, and
    // there, as the unit told. Not by take_values(), nor by a list of settings that comes in, nor
    // by the loop of that place, as far as loop_turns() can tell
    struct Touched {
        uint32_t here = 0, there = 0;
    };
    Touched touched(int place) const { return place >= 1 && place <= kPlaces ? unit_[place - 1].touched : Touched(); }
    void loop_turns(int place, const Turns &t);
    uint8_t take_notes();  // a bit for each place that has started a note since
    bool keys_held() const;
    int chosen() const { return chosen_; }
    bool chosen_here() const { return chosen_ && unit_[chosen_ - 1].here; }
    bool anybody_here() const;  // or on the way, so the radio has to stay on its channel
    bool playing(int64_t now) const;  // something sounds, or did a moment ago
    bool is(int place, const uint8_t id[6]) const;  // that unit is at that place
    uint32_t address(int place) const { return in_band(place) && unit_[place - 1].here ? unit_[place - 1].ip : 0; }  // as it said
    bool knows(const uint8_t id[6]) { return find(id) != nullptr; }  // it is in the band, here or away
    uint8_t chosen_kind() const { return chosen_ ? unit_[chosen_ - 1].kind : uint8_t{band::UNIT_OTHER}; }

private:
    static constexpr int kFlights = 4;  // sent to one unit and not confirmed yet
    static constexpr int64_t kFlightUs = 250000;  // longer than that and nobody will tell any more
    static constexpr int64_t kValuesEvery = 10000;  // between two SETTINGs to one unit
    static constexpr int64_t kHoldUs = 300000;  // how long what we set goes before what the unit tells
    static constexpr int64_t kPressUs = 200000;  // a press that comes later than that is none
    static constexpr int64_t kAskUs = 300000;   // for a page of settings that did not come
    static constexpr int kMostAsks = 8;         // in a row, then a longer rest
    static constexpr int64_t kRestUs = 5000000;
    static constexpr int64_t kRetryUs = 30000;
    static constexpr int64_t kTuneUs = 2000000;  // an order for a tune is tried that long
    static constexpr int64_t kShowUs = 3000000;  // how long a changed value is in View
    static constexpr int kPlayers = 5;
    static constexpr int64_t kPlayingUs = 5000000;  // between two notes of the same song
    static constexpr int64_t kAwayEvery = 200000;  // between two answers to a unit that counts as away
    // Strangers get so many answers a second in all. Anybody can send us something, from any address
    static constexpr int kMostAnswers = 5;
    static constexpr int64_t kAnswerEvery = 200000;
    // The same for those that are new to found_, which has room for more than come between two CALLs
    static constexpr int kMostNew = kPlaces;
    static constexpr int64_t kNewEvery = 500000;
    static constexpr int kMostCalls = 4;  // of one scan(), and the time between them
    static constexpr int64_t kCallAgain = 250000;
    static constexpr int64_t kFreeUs = 10000000;       // without an answer, and it is not shown any more
    static constexpr int64_t kInviteUs = 10000000;     // an INVITE is tried that long
    // Between two tries, twice as long each time. One that fails can keep a key waiting
    static constexpr int64_t kInviteFirst = 250000, kInviteMost = 2000000;
    static constexpr int64_t kComeUs = 30000000;       // from the first INVITE to the HELLO
    static constexpr int64_t kInviteRest = 60000000;   // after one that nobody has pressed for
    static constexpr int64_t kReallyFree = 1000000;    // silent that long before it can be free again
    static constexpr int64_t kDropUs = 1000000;  // not heard for that long is a drop. Each answers a PING every 250 ms
    // After so many messages in a row that did not arrive it gets one at a time, with a pause. Each
    // of them keeps the radio busy for longest, and the keys of all the others wait for that
    static constexpr int kBad = 3;
    static constexpr int64_t kBadPause = 250000, kBadPauseChosen = 50000;
    static constexpr int kContinues = 200;  // numbers that a HELLO may be ahead, else the unit has started again
    static constexpr int64_t kMoveUs = 300000, kMoveEvery = 40000;  // HERE with the new channel, in a row
    static constexpr int64_t kMovedUs = 5000000;                    // and after that long it has not moved
    static constexpr int64_t kTellUs = 2000000;  // a removed unit is told so that long, then when it speaks
    // SETTING of the skin without its CHANGED: again after so long, and so many times at most, then
    // not until the next WELCOME or change. So a unit that never answers is not asked for ever
    static constexpr int64_t kSkinAgainUs = 300000;
    static constexpr int kSkinTries = 8;

    enum KeptAs : uint8_t { kUsed = 1, kOut = 2, kElsewhere = 4, kNew = 8, kOnce = 16 };

    struct Unit {
        bool used, here;
        bool out;        // it is in no band, or in another one, and comes back only when somebody adds it
        bool elsewhere;  // out, and another band has it
        bool been;       // in the band since it got its place
        bool late;       // the last invitation came to nothing
        bool always;     // in the band also after a restart
        bool invited;    // the INVITE has arrived
        bool tell_welcome;
        bool fresh;  // it knows of no keys until the WELCOME has arrived
        int64_t welcome_at;
        int64_t come_until;  // it is expected, up to then. 0: it is not
        int64_t invite_at, invite_until, invite_gap;
        int64_t free_at;  // it last said that it is in no band
        int64_t asks_at;  // or that it wants to be in this one, while it is out
        char called[band::kNameSize];
        uint8_t id[6];  // its hardware address, which is also where it sends from
        uint8_t kind;
        uint8_t fw[3];
        uint16_t abilities;
        uint32_t ip;
        char name[band::kNameSize];
        // Its own USB port, with CAN_PORT: what it has been told to do with it, see band::PortUse
        uint8_t port_told, port_flying;
        int64_t port_at;  // not sent again before then
        uint8_t port_device;  // the device here that is plugged into it, 0 for none
        // Its switch, setting 6, is off: what is plugged into its port plays only there, and the band
        // has none of it. Known from its list of settings. Kept while that is asked for again
        bool keeps_port;
        // The skin of the band is still to be told, with CAN_SKIN
        bool skin_due;
        // A CHANGED with another skin has started the tries once more since the last WELCOME or change
        bool skin_again;
        uint8_t skin_tries;
        int64_t skin_at;
        int64_t heard;
        int64_t answered;  // when it was last told that we count it as away
        band::Numbers numbers;
        band::Arrivals arrivals;
        band::KeySender keys;  // of the player and of the loops
        Held loop;             // what the loops hold
        bool looped;           // they have something in keys that was not tried yet
        int64_t keys_at;  // when the MIDI that is under way was made
        int64_t sure_at;  // it has them all since then
        bool given;       // the next MIDI, or the one under way, gives back what is held
        int64_t given_before;  // what was pressed until then
        int64_t failed_at;     // when the last MIDI that was not confirmed was made. Its starts of notes are gone
        uint16_t last_number;  // of its last HELLO or other message
        bool knows_last;
        int failures;  // in a row, since failing_since
        int64_t failing_since;
        int64_t pause_until;
        uint32_t drops;
        int64_t longest;

        uint8_t flight[2 * kFlights];  // types, the oldest first
        uint16_t flight_number[2 * kFlights];
        int flights;
        int64_t flight_at;
        int dead;  // the oldest flights were given up while in the air: their words come, and are for nothing
        uint32_t sent, lost;

        bool tell_keyboard;
        int64_t tell_at;

        // The list of settings, a page at a time
        uint16_t total, have;
        uint16_t skipped;  // rows of the list that nobody can use. The next page starts at have + skipped
        uint16_t number[kMostRows];  // of each row, to find one fast
        int16_t fixed[7];            // the rows of volume, mute, the three voices and the switch, or -1
        uint16_t flying[band::kMaxValues];  // rows in the SETTING that is under way
        int flyers;
        uint16_t first_dirty, last_dirty;  // all that are dirty are from here to there
        int64_t changed_at;                // when the newest change of any row was
        bool asking;
        int asks;
        int64_t ask_at;
        uint32_t list;
        uint32_t era;  // another number whenever values still to be sent are dropped, while it is here
        bool dirty, holding;  // some row is
        int64_t values_at, pressed_at;
        Touched touched;

        bool knows_tune;
        band::TuneState tune;
        int64_t tune_at;
        bool order;  // for the tune, not confirmed yet
        band::Tune order_is;
        int64_t order_at, order_until;

        uint16_t ping;
        int64_t ping_at;
        uint32_t delay_us, worst_us;
        bool knows_notes;
        uint16_t notes;
        int64_t played_at[kPlayers];
    };
    struct Found {
        bool used;
        bool free;
        band::Hello hello;
        int64_t heard;
        band::Numbers numbers;
    };
    struct Few {  // so many at once, and then one more each time
        int left;
        int64_t at;
        bool take(int64_t now, int most, int64_t every);
    };
    struct Removed {
        bool used;
        uint8_t id[6];
        int64_t tell_at, tell_until;
    };

    // knobs::Out
    void press(const knobs::Knob &k) override;
    bool about(const uint8_t unit[6], uint16_t setting, Setting &s) override;
    void set(const uint8_t unit[6], uint16_t setting, uint16_t value) override;
    int tempo() override { return (clock_.tempo() + 50) / 100; }
    void set_tempo(int tempo) override;

    uint16_t random();
    // It has a place and is not in the band. The page shows it as free or not at all
    static bool ghost(const Unit &u) { return u.used && u.out && !u.elsewhere; }
    Unit *at(int place) { return in_band(place) ? &unit_[place - 1] : nullptr; }
    bool in_band(int place) const { return place >= 1 && place <= kPlaces && unit_[place - 1].used && !ghost(unit_[place - 1]); }
    int place_of(const Unit &u) const { return static_cast<int>(&u - unit_) + 1; }
    Unit *find(const uint8_t id[6]);
    int free_place(int wanted) const;
    Row *row(Unit &u, uint16_t number);

    void hello(const uint8_t from[6], const band::Frame &f, int64_t now);
    void free_unit(const band::Hello &h, int64_t now);
    void found(const band::Hello &h, bool free, int64_t now);
    void call_by_kind(Unit &u);
    void choose_the_only_one(int64_t now);
    void invite(Unit &u, int64_t now);
    void expect(Unit &u, int64_t now);  // what comes of the invitation
    Removed *removed(const uint8_t id[6]);
    void tell_removed(Removed &r, int64_t now);
    bool may_answer(int64_t now) { return answers_.take(now, kMostAnswers, kAnswerEvery); }  // a stranger
    size_t not_now(int64_t now);  // a WELCOME without a place, in content()
    void welcome(Unit &u, int64_t now);
    void arrives(Unit &u, int64_t now);
    void leaves(Unit &u);
    void settings_page(Unit &u, const band::SettingsPage &page, int64_t now);
    void values(Unit &u, const band::Values &v, int64_t now);
    void pong(Unit &u, const band::Ping &p, int64_t now);

    uint8_t *content() { return frame_ + band::kHeaderSize; }
    bool post(Unit &u, uint8_t type, size_t len, int64_t now);
    void post_all(uint8_t type, size_t len);
    bool flies(const Unit &u, uint8_t type) const;
    bool room(const Unit &u, int64_t now) const  // to send it something
    {
        const int live = u.flights - u.dead;
        return u.failures < kBad ? live < kFlights : !live && now >= u.pause_until;
    }
    void heard(Unit &u, int64_t now);
    void lose_flights(Unit &u, int64_t now);  // none of them will be told about
    void give_up(Unit &u, bool land, int64_t now);  // on all flights. land: each is said to be lost
    void drop_oldest(Unit &u, int n);
    void missed_some(Unit &u, int64_t now);
    void give_keyboard(int place);  // the hands are empty there until a key is pressed
    // Where a key of a device goes now, with the key it is there. Returns how many
    int targets(int d, uint8_t note, Hands::To (&out)[devices::kTargets]) const;
    // A bit for each place that a device plays now. own: also the unit it is plugged into, which
    // plays it itself
    uint32_t places_of(int d, bool own = false) const;
    int own_note(int d, uint8_t note) const;  // that key on the unit it is plugged into, or -1
    // For the loops. An end that another key still holds there is not heard: the instrument plays
    // on, so the loop waits for the last one. Two devices on one note are two starts and one end,
    // the end of the last key, as the instrument hears them. A key on the port that the instrument
    // plays itself stays held here until its note off comes from there, and while it does no take
    // there hears an end of that pitch from another device. A lost note off is not left alone: the
    // unit's KeySender sends it again, the KeyReceiver of the port repairs what got lost and calls
    // rest() when the port goes quiet, which lets go of all its keys (PortOut, let_go)
    void hear(int place, const uint8_t msg[3], int64_t at) const
    {
        if (!ear_ || place < 1 || place > kPlaces) {
            return;
        }
        const uint8_t kind = msg[0] & 0xf0;
        if ((kind == 0x80 || (kind == 0x90 && !msg[2])) &&
            hands_.plays(static_cast<uint8_t>(place), msg[0] & 15, msg[1])) {
            return;
        }
        ear_->key(place, msg, at);
    }
    uint32_t devices_of(int place) const;  // a bit for each device that plays that place now
    int place_by_id(const uint8_t id[6]) const;
    int free_device() const;  // a place for a device on the port of a unit, 0 if none
    bool send_key(int place, const uint8_t *msg, size_t len, int64_t now);  // false if it cannot take it now
    // What is held there, by the players and the loops, see Hands::give() and Held::give()
    void give(Unit &u, int64_t now, int64_t before)
    {
        const uint8_t place = static_cast<uint8_t>(place_of(u));
        int room = Hands::kMost;
        u.loop.give(u.keys, now, before, room, [&](uint8_t channel, uint8_t note) { return hands_.sounds(place, channel, note); });
        hands_.give(place, devices_of(place), u.keys, now, before, room);
    }
    bool played(const Unit &u) const  // by a player or a loop
    {
        const int place = place_of(u);
        return devices_of(place) || hands_.holds(static_cast<uint8_t>(place)) || u.loop.any();
    }
    // What puts back the pedal, wheels and pressure of some devices
    struct Rest {
        static constexpr int kMost = 64;  // more are left out. Alone there they go anyway with let_go()
        uint8_t msg[kMost][3];
        int count = 0;
        void of(const Hands &hands, uint32_t devices);
    };
    // The keys that went to a place end there, and what rest has. alone: nobody plays there any
    // more, so it may let go of everything at once
    void end_there(int place, const uint8_t (*notes)[2], int count, const Rest &rest, bool alone, int64_t now);
    void landed(Unit &u, uint8_t type, bool arrived, int64_t now);
    void pump(Unit &u, int64_t now);
    void send_values(Unit &u, int64_t now);
    Result order(int place, int64_t now, Unit *&u);  // whether it takes one for a tune
    void order(Unit &u, const band::Tune &t, int64_t now);
    void settle(Unit &u, int64_t now);
    void told(Unit &u, Row &r, uint16_t value, int64_t now);  // it has another value now, says the unit
    bool by_loop(const Unit &u, const Row &r, uint16_t value);  // the loop may have done that
    // The row a value of a song is for and its steps there. next: where the last one was found
    int row_for(const Unit &u, const band::SetValue &v, int &next, uint16_t &steps) const;
    void soil(Unit &u, int row);  // it has something to send

    Radio &radio_;
    Rows &rows_;
    Ear *ear_ = nullptr;
    Unit unit_[kPlaces];
    Found found_[kMostFound];
    Removed removed_[kMostRemoved] = {};
    Clock clock_;
    knobs::Knobs knobs_;
    band::Here here_ = {};
    uint8_t address_[6] = {};
    uint32_t band_ = band::kNoBand;
    uint32_t seed_ = 1;
    band::Numbers to_all_;
    int64_t here_at_ = 0;
    uint8_t moving_ = 0;  // to that channel
    int64_t moving_at_ = 0;
    int64_t call_at_ = 0;
    int calls_ = 0;  // still to come soon
    int64_t shared_ = 0;
    int64_t now_ = 0;  // of the call that is being worked on, for what knobs_ makes happen
    int64_t at_ = 0;   // when the key that is being worked on was pressed, 0 if none is
    int chosen_ = 0;
    band::Keyboard device_[devices::kDevices] = {};
    devices::Setup plays_[devices::kDevices];
    // Devices 1 and up are on the port of a unit: which one, and what comes from there
    uint8_t home_[devices::kDevices][6] = {};
    bool homed_[devices::kDevices] = {};
    band::KeyReceiver port_keys_[devices::kDevices];
    static constexpr uint8_t kPortUnknown = 0xff;
    int home_of(int d) const;              // the place, 0 for none or one not in the band
    uint8_t port_use(const Unit &u) const;  // band::PortUse, as worked out from what its device plays
    uint8_t asked(const Unit &u) const;
    void port_keyboard(Unit &u, const band::Keyboard &k, int64_t now);
    void port_keys(Unit &u, const band::Midi &m, int64_t now);
    void unplug_port(Unit &u, int64_t now);
    void switched(Unit &u, int64_t now);  // after anything that may have moved its switch
    uint32_t device_id(int d) const;  // what it plays is remembered by this
    Plays plays_known_ = {Plays::kMagic, {}};
    void remember(int d);  // what that device plays, for the next time it is plugged in
    Hands hands_;  // what is held, where it went, and what an instrument needs to know of it when it was away
    // The keys that end at each place, for let_go(), which has no room on the stack for them. Only
    // for the time of that call: it can not run inside itself after it has begun to fill this, as
    // the radio and the loops only put what they get into a list, nor from two tasks, as each call
    // of the Conductor holds the lock of stage.cpp
    uint8_t ending_[kPlaces][Hands::kNotes][2] = {};
    uint8_t lights_ = 0;
    uint8_t skin_ = 0;  // of the band
    void tell_skin(Unit &u, int64_t now);  // once more from the start
    uint32_t lists_ = 0;
    uint32_t eras_ = 0;
    uint32_t urgent_ = 0;
    uint32_t changes_ = 0;
    uint32_t news_ = 0;
    uint32_t bad_ = 0;
    Few answers_ = {kMostAnswers, 0}, new_ = {kMostNew, 0};
    uint8_t frame_[band::kMaxFrame] = {};
};
