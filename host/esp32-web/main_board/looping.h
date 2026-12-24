/*
 * looping.h
 * Description: joins the loops to the band: hands them what is played on the keyboard, sends what
 *              they play to the instruments, and keeps the loops of every instrument
 * Status: complete for loops, one for each instrument. Scenes and songs are not in here
 * Required: conductor.h, inbox.h, common/band_looper.h, loops/loop_json.h. No ESP-IDF, so that the
 *           PC can test it
 *
 * Two locks. The one of the loops can be held for milliseconds, while a full loop is edited in
 * slow memory. The one of the Conductor never is, because a live key waits for it. So whoever
 * has that of the Conductor never asks for the other one, and here it is only taken for moments.
 *
 * The track of an instrument is its place in the band, counted from 0. The loops belong to the
 * instrument and not to the place: one that is taken out of the band gets them back when it is
 * added again, wherever that is. One that is only out of reach keeps its loops running.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <string.h>

#include "band_looper.h"
#include "cJSON.h"
#include "conductor.h"
#include "inbox.h"
#include "loop_turns.h"
#include "loops/loop_json.h"
#include "loops/song_json.h"
#include "loops/song_list.h"

class Looping : private band::Looper::Host, private band::Looper::Keeper {
public:
    static constexpr int kPlaces = Conductor::kPlaces;
    static_assert(kPlaces <= band::kTracks, "a place of the band is a track of the looper");
    static constexpr int64_t kQuietUs = 2000000;   // a loop is stored once nobody changed it for this long
    static constexpr int64_t kLatestUs = 10000000;  // and after this long in any case
    static constexpr int64_t kAgainUs = 10000000;   // a store that failed is tried again
    static constexpr int64_t kNotesUs = 250000;     // so often the page is told of new notes

    class Gate {
    public:
        virtual ~Gate() = default;
        virtual void take() = 0;
        virtual void give(bool sent) = 0;  // sent: there may be something for the radio
    };

    // Where loops are kept. Only called by keep(), without any lock
    class Files {
    public:
        enum class Is : uint8_t { There, None, NotYet, Broken };
        virtual ~Files() = default;
        // id: of an instrument, or all 0 for the options of the page
        virtual Is read(const uint8_t id[6], uint8_t *to, size_t room, size_t &size) = 0;
        virtual bool write(const uint8_t id[6], const uint8_t *data, size_t size) = 0;
    };

    // A file: "QLP1", id (6), channel, voices, microseconds early (4), how many patterns, 3 zeros.
    // For each pattern: slot, bars, events (2) and 8 for each event. CRC-32 of it all at the end
    static constexpr size_t kFileHead = 20, kPatternHead = 4, kFileEnd = 4;
    static constexpr size_t kMostFile =
        kFileHead + band::kSlots * (kPatternHead + band::kMaxEvents * band::kEventSize) + kFileEnd;

    // All of it is large, so whoever owns this finds the room
    struct Room {
        band::LoopStore store;
        band::Pattern pattern;
        uint8_t file[kMostFile];
        song_json::Room song;
        static_assert(song_json::Room::kMore >= song_list::kCopyHead, "a recovery copy has a head");
        song_list::List songs;  // kept on the board
        Conductor::View band;  // who is where, for a song
        loop_json::View seen;  // what news() saw last
        LoopTurns turns[kPlaces];  // which settings the loops turn, and which somebody does
    };

    Looping(Room &room, Conductor &band, Inbox &inbox, Gate &loops, Gate &conductor)
        : room_(room), band_(band), inbox_(inbox), loops_(loops), conductor_(conductor), looper_(room.store), songs_(room.song)
    {
        looper_.set_keeper(this);
    }

    // Before anything else: the numbers by which a page tells that something has changed begin here,
    // see Looper::count_from(). For each start of the board another one, from 1 to kMostStart
    static constexpr uint32_t kMostStart = 0x3fffffff;  // so none comes to 2^31, which is all cJSON has as a whole
    void count_from(uint32_t n)
    {
        looper_.count_from(n);
        songs_.count_from(n);
        opened_ = n;
    }

    // All that is due. To be called at the time that comes back, and whenever something was played
    // or the clock was changed
    int64_t run(int64_t now);

    // From the page. Null, or what is wrong in words. changed: the number the loop has now, see
    // loop_json.h. What comes in next is for that one
    // of_song: the number of the scenes and the order, see song_json::Songs::changed()
    const char *change(const cJSON *body, int64_t now, uint32_t &changed, uint32_t *of_song = nullptr);
    const char *edit(const uint8_t *data, size_t size, int64_t now, uint32_t &changed);
    bool playing(int64_t now);  // or recording, any of them
    void look(loop_json::View &v, int64_t now, bool page = false);  // page: it is shown to somebody
    // After a change of the clock from the page, so that undo can take it back: {"do": "tempo"} or
    // {"do": "beats"}, with the tempo and beats from before it. Only a change that the clock took is
    // a step, so one that was refused is none. Anything else is no step. Not with the lock of the
    // band, which this takes after its own
    void keep_clock(const cJSON *body, int64_t now, int tempo, int beats);

    // A song as a MIDI file. All of these only from the task of the web server, because what
    // they work in is there once. The page puts a file that comes in at song_file(), then
    // open_song() says what is in it and load_song() takes it. Null, or what is wrong in words.
    // The long part of a load is done outside the lock of the loops, and so is reading a file
    uint8_t *song_file() { return songs_.file(); }
    const char *open_song(size_t size, int64_t now, Json &offer);
    const char *load_song(const cJSON *body, int64_t now, Json &left);
    size_t write_song(int64_t date, int64_t now);  // into song_written(). 0 if it does not fit
    const uint8_t *song_written() const { return songs_.written(); }
    const char *why_not_written();  // after a 0, in words

    // Songs kept on this board, see loops/song_list.h. From the task of the web server, holding the
    // file (below) for the whole call. {"do": "save"} into the open song, or as "saveAs" with
    // "name" when it has none; "saveAs", "open", "duplicate" and "delete" with "name"; "rename"
    // with "name" and "to"; "read" with "name" puts it at song_file(); "new"; "recover" opens a recovery copy, "forget" drops it. "date":
    // seconds since 1970, as the page knows it. Null, or what is wrong in words. out: "name" of
    // the song that was made or opened. Both with "copy", its id, or the newest one without.
    // "open" and "recover" have "missing" there, the names of the instruments whose loops were left
    // out since they are not here. "save" into a song whose file has such loops is refused, unless it
    // has "without": true.
    // "new", "open", "recover" and load_song() take the place of what is open. "unsaved" says what
    // is known of that: false, it is saved, and if it is not, nothing is done. "copy": the board keeps a
    // copy, and if it can not, nothing is done. With "over", the id of the waiting copy that goes for
    // it when there is no free place. "lose": it may be lost. Without it, as "copy"
    void use_shelf(song_list::Store &store) { room_.songs.use(store); }
    const char *shelf(const cJSON *body, int64_t now, Json &out);
    void shelf_list(Json &j) { room_.songs.list(j); }
    size_t read_size() const { return read_size_; }  // of the file that "read" put at song_file()
    // The song as it is written, and the list, belong to the web server or to the recovery copy,
    // to one at a time. The web server waits for it, the copy does not
    bool take_file()
    {
        int free = 0;
        return file_user_.compare_exchange_strong(free, 1);
    }
    void give_file() { file_user_ = 0; }
    // Housekeeping, holding nothing: reads the list once the files are there, and keeps a recovery
    // copy every 30 s while the song has changes that are not saved. With no free place it goes over
    // the oldest one, once a page has said so for 30 s, see look(). And sends the settings of the
    // song to an instrument that could not take them when the song was loaded or played
    void keep_copy(int64_t now);
    static constexpr int64_t kCopyUs = 30000000;
    size_t pattern(int track, int slot, uint8_t *out, size_t room);
    // For the page. The scenes and the order, see loops/song_edit.h. False: no memory for it
    bool song(Json &j);
    // {"changed": n, "beats": 4, "tracks": [...]}, see loop_json::filled(). changed: the number that
    // the state has as "patterns". If one changes meanwhile the state has another one by then
    void patterns(Json &j);
    // The page has something new to show. To be asked many times a second. Notes that were added
    // can wait a moment, because the page gets the whole loop then, over the radio that has the keys
    bool news(int64_t now);

    // From a task that has time. at_once: before a restart
    void keep(Files &files, int64_t now, bool at_once = false);

    int latest_us() const { return latest_; }  // the longest time that run() came after it was due

private:
    static constexpr int kOut = 64;  // messages that go together
    static constexpr int64_t kBeatUs = 1000000;  // so often the clock is set by that of the band

    // What is stored is compared with this
    struct Mark {
        uint32_t changes = 0;
        band::Looper::Settings sound;
        bool operator==(const Mark &o) const
        {
            return changes == o.changes && sound.channel == o.sound.channel && sound.voices == o.sound.voices &&
                   sound.early == o.sound.early;
        }
    };
    struct Owner {  // of a track
        enum class Is : uint8_t {
            Nobody,
            Loading,  // what is kept of it is still to be read
            Ready,
            Leaving,  // it is in the band no more. Its loops are to be stored and to go
        } is = Is::Nobody;
        uint8_t id[6] = {};
        bool whole = false;         // all its loops are here, so they may be stored
        bool channel_open = false;  // the next key that is recorded says which channel it plays on
        Mark stored, seen;
        int64_t changed_at = 0, since = 0;  // the last change, and the first one that is not stored
        int64_t again_at = 0;
        char called[band::kNameSize] = {};  // which goes into the song
        bool named = false;  // since it is Ready
        uint32_t sum = 0;    // the checksum of its file
    };
    struct Gone {  // an instrument that left since the song was opened or saved, and its file
        uint8_t id[6];
        uint32_t sum;  // 0 if the file is not what it had here
        bool loops;    // it took some along that the song had, and they are not back
        char called[band::kNameSize];
    };
    struct Options {
        uint8_t lead_in, new_bars;
        bool first_key, stay, metronome;
        bool operator==(const Options &o) const
        {
            return lead_in == o.lead_in && new_bars == o.new_bars && first_key == o.first_key && stay == o.stay && metronome == o.metronome;
        }
    };
    struct Out {
        uint8_t track;
        uint8_t msg[3];
    };
    class Held {
    public:
        explicit Held(Gate &g) : gate_(g) { g.take(); }
        ~Held() { gate_.give(sent); }
        bool sent = false;

    private:
        Gate &gate_;
    };

    // band::Looper::Host
    void send(int track, const uint8_t msg[3], uint64_t clock) override;
    void run_clock(uint64_t beat_0) override;
    // band::Looper::Keeper: the tempo (4), the beats in a bar (1), the name of the song behind its
    // length (1), its scenes and its order. A step sets back only its own: a step of the name leaves
    // the tempo as a knob turned it since
    size_t keep(uint8_t *out, size_t room) override;
    void restore(const uint8_t *in, size_t size, band::Looper::What what, uint64_t now) override;
    // While the loops of an instrument are being read or stored, undo waits
    bool busy() const
    {
        for (const Owner &o : owner_) {
            if (o.is == Owner::Is::Loading || o.is == Owner::Is::Leaving) {
                return true;
            }
        }
        return false;
    }

    void catch_up(int64_t now);  // what came in, before anything else
    void follow(int track, bool there, const uint8_t id[6]);
    void hear(const Inbox::Item &i);
    void order(const Inbox::Item &i);
    void deliver();
    // The note that a page wanted to hear, see loop_json::hear(). The board ends it by itself, so that it never
    // hangs when the page is closed, and before the clock starts, or it would cut off one of a loop
    void let_go();
    int64_t heard_until_ = 0;  // 0: none sounds
    uint8_t heard_track_ = 0, heard_[3] = {};
    void choose(int track);  // whoever records a loop or takes it over plays that instrument
    const char *ready(int track, const uint8_t id[6]) const;
    // Its loops are still at another place, to be stored. Then they can be read here
    bool leaving(const uint8_t id[6]) const
    {
        for (const Owner &o : owner_) {
            if (o.is == Owner::Is::Leaving && memcmp(o.id, id, sizeof o.id) == 0) {
                return true;
            }
        }
        return false;
    }
    Mark mark(int track) const { return {looper_.changes(track), looper_.settings(track)}; }
    int instruments(band::MidiReader::Instrument *list, const char *names[band::kTracks], int64_t now);
    Options options() const;
    void set_options(const Options &o);

    bool store(int track, Files &files);
    void load(int track, Files &files);
    bool load_options(Files &files);
    static bool is_ours(const uint8_t *file, size_t size, const char *magic, size_t least);

    Room &room_;
    Conductor &band_;
    Inbox &inbox_;
    Gate &loops_;
    Gate &conductor_;
    band::Looper looper_;
    song_json::Songs songs_;
    Owner owner_[kPlaces];
    Inbox::Item item_[Inbox::kRoom];
    Out out_[kOut];
    int outs_ = 0;
    int64_t now_ = 0;  // of the call that is being worked on
    uint32_t clock_changes_ = 0;
    int tempo_ = 12000, beats_ = 4;  // of the band, as catch_up() saw them
    bool clock_known_ = false;
    int64_t beat_at_ = 0;
    int64_t due_ = 0;
    int latest_ = 0;
    uint32_t shown_ = 0, shown_notes_ = 0;
    int64_t notes_at_ = 0;
    bool kept_ = true;
    Options stored_options_ = {};
    bool knows_options_ = false;
    int64_t options_again_ = 0;
    // The song kept on the board that is open: its name, "" for a new one. It is not saved while
    // song_state() is not saved_, or when it has what never was in its file (dirty_). One without a
    // name is not saved as long as there is anything in it. With the file, and under the lock
    char name_[song_list::kName] = {};
    bool dirty_ = false;
    uint32_t saved_ = 0, copied_ = 0;
    uint32_t opened_ = 0;  // another number for each song that is opened, so that a question of the page is for this one
    uint32_t joined_ = 0;  // counts instruments that brought loops
    Gone gone_[kPlaces] = {};
    unsigned gone_at_ = 0;
    // The loops that the file of the open song has for each track and that were left out, because no
    // instrument was there: song_json::loops_sum() of them, or 0. Until they are back, or the song is
    // saved without them
    uint32_t left_[band::kTracks] = {};
    // After a restart the loops come back with their instruments, one after the other. While all that
    // are back are those of the song that was open then, they are in a saved song, and once none is
    // missing that song is open again. Only while nobody has changed anything (started_)
    uint32_t started_ = 0;  // song_state() at the start
    struct Back {
        bool on = false, known = false, same = false;  // known: sum is what its file has
        char name[song_list::kName] = {};              // of that song. Its entry of the list can be another's by now
        uint32_t joined = 0;                           // same is for that joined_
        uint32_t sum[band::kTracks] = {}, sound[band::kTracks] = {};  // 0 in sum: no loops
    } back_;
    // How the loops of each track sound now, for List::set_open(). With the file, and under the lock
    uint32_t sound_[band::kTracks] = {};
    uint32_t sound_joined_ = 0;  // the joined_ that it was looked at for
    void note_sounds();
    bool is_back() const { return back_.on && back_.same && back_.joined == joined_ && song_state() == started_; }
    void bring_back(int64_t now);  // housekeeping, with the file
    void compare();                // the loops that are here with those of its file, and how they sound
                                   // with what was so at Open or Save: Open does not take that from the file
    void keep_sounds();            // housekeeping: an instrument that came later has its loops of the song
    template <typename Each>
    void missing(Each each) const;  // for the name of each instrument whose loops are not here
    mutable uint32_t content_at_ = 0;  // has_content() looked when changes() was this
    mutable bool content_ = false;
    bool unsaved() const;
    bool has_content() const;  // any note, scene or entry
    bool has_loops(int track) const;
    int64_t copy_at_ = 0, list_at_ = 0;
    // The recovery copies: one place has that of what is open (own_, -1 for none). All others wait for
    // an answer, Open or Throw away: those from before the restart, and what New, Open, a file or a
    // copy took the place of (dropped_). If a place is needed and none is free, the oldest dropped one
    // goes, or else the oldest, but never without a word: the question names it, or a page has shown
    // for kCopyUs that it goes (warned_). With the file
    int own_ = -1;
    bool dropped_[song_list::kCopies] = {};
    bool no_room_ = false;  // the last one could not be made
    size_t copy_size_ = 0;  // of the last one
    uint32_t warned_ = 0;
    int64_t warned_at_ = 0;
    int free_copy() const;                         // the place of the next one, -1 if all others wait
    int oldest_copy(uint32_t except = 0) const;    // the one that goes then, but not that id
    int waiting_copy(uint32_t id) const;           // 0: the newest. -1 if there is none
    const char *make_way(bool &unsaved, const cJSON *body, int64_t now, uint32_t opens = 0);
    void put_by(bool unsaved);
    void settle(const char *as, bool unsaved);
    const char *load_as(const cJSON *body, const cJSON *way, int64_t now, Json &left, const char *as, uint32_t copy = 0);
    std::atomic<int> file_user_{0};
    size_t read_size_ = 0;
    const char *take_in(size_t size, const cJSON *way, int64_t now, const char *as, uint32_t copy);  // a file at song_file() onto the instruments
    void take_clock(const band::Song &s);           // its tempo and bar to the band, under the lock
    // The settings of the instruments that a song keeps, see band::in_song(), go to them when it is
    // loaded and when it is played from its start: to each instrument that has the loops of the
    // song then. One that is away or has not told its list yet gets them when it can, while the
    // song is open. One that comes later gets nothing, as it gets none of the loops either. A bit
    // for each track, with the id of the instrument they are for. Once sent they are watched until
    // they have arrived and kSettledUs more have gone by, since a unit that has just started again
    // may take a SETTING before it is in the band. If the instrument went away or started again
    // meanwhile they go again once it is back, kSetTries times at most. Under the lock of the loops
    static constexpr int kSetTries = 4;
    static constexpr int64_t kSettledUs = 3000000;
    uint16_t sets_due_ = 0, sets_sent_ = 0;
    uint8_t due_id_[kPlaces][6] = {};
    uint32_t set_era_[kPlaces] = {};
    int64_t set_landed_[kPlaces] = {};  // 0 while some are on their way
    uint8_t set_tries_[kPlaces] = {};
    // A setting that a song keeps and that got another value since marks the song as not saved, if
    // the instrument has loops or settings in it. Not while its settings go to it, or have just
    // gone: then only if it is set to something else once they have settled. And not what a loop
    // turns that plays a knob: that is in the song, and would mark it each time it is played. The
    // Conductor leaves that out, with what loop_turns.h knows
    Conductor::Touched touched_[kPlaces] = {};  // as they were last looked at
    bool in_tick_ = false;                      // the looper plays, and nobody has asked for it
    void watch(int track);                      // after each run
    uint16_t told_ = 0;                 // a bit for each: it told something while its settings went to it
    void heed(int place, const Conductor::Touched &is, bool there);
    bool in_the_song(int track) const;
    void sets_due(uint16_t tracks);  // for those that are there now, in place of what was due
    void send_sets(int64_t now);     // takes the lock of the band for each track
    void drop_own_copy();  // the recovery copy, if it is of what is open
    uint32_t song_state() const;  // another number when what a MIDI file of the song holds changes
    uint32_t settings_sum() const;  // of the sounds of all tracks, see Looper::Settings
    uint32_t settings_changes_ = 0, brought_ = 0;  // for song_state()
    uint32_t past_brought_ = 0;  // of the past, by instruments that left
    uint32_t renames_ = 0;       // of instruments in the band, whose names are in the song
};
