/*
 * File: band_looper.h
 * Description: Plays patterns on the clock of the band, records what is played
 *   into them, takes changes back, and goes through a song
 * Status: complete
 * Required libraries: none, band_pattern.h, band_protocol.h and band_song.h
 *
 * Nothing in here allocates, waits or knows about a radio. Times are microseconds of the
 * clock all boards share, see BEAT in docs/band-protocol.md, and are passed in.
 *
 * Where a loop is follows from the clock each time: the tick of now, less the tick it
 * started at, modulo its length. Nothing is added up, so nothing drifts.
 *
 * When the clock was stopped and starts again, all loops begin at their own start, together.
 * That is how it is meant (decided by the owner): a loop that had begun in the middle of a longer
 * one is not put back there.
 *
 * Rules for whoever runs a Looper. They matter, because editing a full pattern in slow memory
 * takes milliseconds, and a key must never wait for that:
 *   - All calls for one Looper come from one task, or from several behind one lock.
 *   - The task that gets the live keys never takes that lock, not even to ask recording(). It
 *     puts each key, with the time it was pressed, into a queue, and the task that calls tick()
 *     hands it to key() from there. A few ms later does no harm, the time is in the message.
 *   - A key has to wake that task at once, not at the time next() says: with FirstKey it is the key
 *     that starts the clock.
 *   - Hand over all keys in the queue before record(), stop(), play(), undo() or anything else that
 *     somebody asks for. They were played before that.
 *   - If the queue is full, the end of a note is never what gets lost, or it is recorded as long as
 *     the loop. And a live key goes to its instrument in any case, recorded or not.
 *   - After a change of the clock, or of the time that all boards share, beat() comes first, before
 *     any other call.
 *   - send() and run_clock() are called inside the lock, so they must not wait for anything.
 *   - Copy what a page wants to know inside the lock, and make text of it outside.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_LOOPER_H
#define BAND_LOOPER_H

#include <stddef.h>
#include <stdint.h>

#include "band_pattern.h"
#include "band_protocol.h"
#include "band_song.h"

namespace band {

// One track: plays a pattern. An instrument that plays its own loops needs one for each,
// and nothing else from this file.
class Part {
 public:
  class Out {
   public:
    virtual ~Out() = default;
    // clock: when it is to sound. It can be in the past, then it is for now
    virtual void send(const uint8_t msg[3], uint64_t clock) = 0;
  };

  static constexpr int kSounding = 24;                  // notes at once
  static constexpr int32_t kMostEarly = 500000;         // microseconds, and as much late
  static constexpr int32_t kMostLead = 100000;
  // What one pattern can ask for at once. A hostile one has 1024 notes on the same tick
  static constexpr int kMostNotes = kSounding;  // that start on one tick. The rest is left out
  static constexpr int kMostValues = 32;        // of knobs, the same
  static constexpr int kMostMessages = 64;      // in one run(), then it goes on with the next one

  // How it is sent. Change them only after silence()
  uint8_t channel = 0;  // 0 to 15
  uint8_t voices = 0;   // notes at once, the oldest ends for a new one. 0: no limit
  int32_t early = 0;    // of the instrument: how much earlier it needs its notes, or later if negative
  int32_t lead = 0;     // how long before its time a note is handed over, for the way

  // At that tick, in place of what plays. The pattern has to stay where it is
  void play(const Pattern *pattern, int64_t at);
  void stop(int64_t at);
  // As a song goes from scene to scene. The pattern counts from `origin`. If the one before has
  // come to its end there, what still sounds rings on to its own end, as it does when a loop starts
  // over. Pedal and bend go on if the new pattern begins with them. Null: silence, the same way
  void cue(const Pattern *pattern, int64_t at, int64_t origin);
  // What one of those two has asked for and is still to come, to put it back later
  struct Later {
    const Pattern *pattern = nullptr;
    int64_t at = 0;
    bool any = false;
  };
  Later later() const { return {coming(), change_at_, changes()}; }
  void put_back(const Later &l, int64_t earliest);
  void stop_now(uint64_t now, Out &out);

  // Not heard, but it goes on counting. At once, or heard again from that tick on
  void silent(bool on, uint64_t now, Out &out);
  void wake(int64_t at);
  bool is_silent() const { return silent_; }
  bool wakes() const { return wakes_; }
  // Everything that sounds ends now, with pedal and bend
  void silence(uint64_t now, Out &out);

  // Plays nothing any more, and forgets what it did a moment ago. The clock may run on, so tick()
  // stays. After silence()
  void drop();
  // The clock was started, or jumped: goes on from this tick, whatever was before. After silence().
  // Up to `late` it catches up: a note that comes late keeps its length
  void set_tick(int64_t tick, int64_t late = INT64_MIN);
  int64_t horizon(const BarClock &clock, uint64_t now) const;  // the tick up to which it is time to send
  // The same clock, but what it should have played since that tick comes now. Not the notes that
  // are a sixteenth late or more: several of them would come as one
  void go_back(int64_t tick);
  int64_t tick() const { return done_; }  // everything before it has been sent
  void edited() { lately_.edited = done_; }  // notes have moved: one that was just heard is not played again

  void run(const BarClock &clock, uint64_t now, Out &out);
  // When run() has something to do, or `latest`. An earlier call does no harm
  uint64_t next(const BarClock &clock, uint64_t latest) const;

  const Pattern *pattern() const { return pattern_; }
  bool playing() const { return pattern_ != nullptr; }
  bool changes() const { return change_ != Change::None; }
  const Pattern *coming() const { return change_ == Change::Play ? next_ : nullptr; }
  int64_t change_at() const { return change_at_; }
  int64_t origin() const { return origin_; }  // the tick at which the pattern started
  int sounding() const { return sounding_; }
  bool holds(uint8_t key) const;  // a note of the pattern on that key has been handed out and not ended
  uint32_t jumps() const { return jumps_; }

 private:
  // Further than this the clock does not run, it jumps. A change of tempo moves the tick by
  // up to 5 beats, if the instrument needs its notes half a second early.
  static constexpr int64_t kJump = 8 * kTicks;

  enum class Change : uint8_t { None, Play, Stop };
  struct Note {
    int64_t start, end;  // ticks
    uint8_t key;
  };

  uint64_t time_of(const BarClock &clock, int64_t tick) const;
  bool window(const BarClock &clock, int64_t until, Out &out);
  bool just_heard(int key, int64_t tick) const;
  void start(const BarClock &clock, const Event &e, int64_t tick, Out &out);
  void end(int i, uint64_t when, Out &out);
  void hand_out(uint8_t status, uint8_t a, uint8_t b, uint64_t when, Out &out);
  void rest(uint64_t when, Out &out);
  void carry_on(uint64_t when, Out &out);  // as cue() says
  int first_end() const;

  const Pattern *pattern_ = nullptr;
  const Pattern *next_ = nullptr;
  int64_t origin_ = 0;
  int64_t change_at_ = 0;
  int64_t cue_origin_ = 0;
  int64_t wake_at_ = 0;
  int64_t done_ = 0;
  uint64_t sent_until_ = 0;  // the latest time that was handed out
  Change change_ = Change::None;
  bool rings_ = false;  // the change is one of cue()
  bool silent_ = false, wakes_ = false;
  bool pedal_ = false, bent_ = false;
  int sounding_ = 0;
  uint32_t jumps_ = 0;
  int messages_ = 0;  // in this run()
  uint64_t now_ = 0;  // of this run()
  static constexpr int64_t kSoon = kTicks / 8;
  // What it did a moment ago. Nothing of it is true after a restart of the clock, so all of it goes
  // at once, in set_tick(). Whatever else remembers a tick of something past belongs in here
  struct Lately {
    static constexpr int kHeard = 8;
    Note heard[kHeard] = {};  // the last ones that started
    uint8_t next = 0;
    int64_t edited = INT64_MIN;
    int64_t late = INT64_MIN;  // up to here it catches up
    bool skips = false;        // and leaves out what is too late
  } lately_;
  Note note_[kSounding] = {};
};

// What is being recorded on one track
struct Take {
  struct Finger {  // a key that is down, or an event whose time has not been played yet
    bool used, ready;
    uint8_t slot;    // the pattern it was played over. A song may open another one before it goes in
    uint32_t order;  // of the step of the past it belongs to
    int64_t start, end;
    Event event;
  };
  static constexpr int kFingers = 64;
  static constexpr int kMoving = 130;  // controllers, bend and pressure
  static constexpr int64_t kNever = INT64_MIN;

  bool on = false;
  bool armed = false;  // waits for the first key
  bool open = false;   // the length is not known yet
  bool over = false;
  bool fresh = false;  // there was nothing before it
  bool turned = false, was_fresh = false, was_open = false;  // undo has brought an older loop back under it
  bool pedal_down = false, bent = false;
  bool lost = false;        // the pattern was full
  int fingers = 0;          // how many are used
  int64_t origin = 0;
  int64_t from = 0;         // keys before it do not count, but a little earlier is fine
  int64_t until = INT64_MAX;
  int64_t starts = 0;       // the tick from which it records. Before it the player gets ready
  int64_t began = 0;        // the bar line of the band at which it began, for a retry
  uint8_t lead = 0;         // bars of lead-in before it, 0 for none
  uint8_t bars = 0;         // of a new loop as it began, 0: until it is stopped
  uint32_t first_order = 0; // the newest step of the past when it began. Its own come after
  uint32_t asked_order = 0; // and when somebody asked for it. In between is the lead-in
  bool kept = false;        // LoopStore::before has the loop as it was when the take began, after the lead-in
  uint8_t kept_slot = 0;    // of that loop
  int64_t kept_round = kNever;  // the round whose state before is in the past
  uint32_t kept_order = 0;      // and the order of that step
  Finger finger[kFingers] = {};
  int64_t moved[kMoving] = {};  // when each knob was last recorded, as a tick
  Part::Later before;           // what the track was about to do
};

// All patterns and what is being recorded, without the past: about 1.6 MB. A Looper on this
// alone has no undo, as one that only reads and writes files. Whoever owns the Looper finds the
// room. On the board that is slow memory: nothing here goes through all of it.
struct LoopRoom {
  static constexpr size_t kHeadBytes = 2048;  // of the head, see Looper::Keeper
  Pattern pattern[kTracks][kSlots];
  Take take[kTracks];
  uint8_t head[kHeadBytes];  // the head as it is, while one from the past goes in
};

// The same with what the patterns were before the last changes: about 2.7 MB
struct LoopStore : LoopRoom {
  // Copies for undo, of a loop or of the head of the song, about 1 MB. A step of the past has one
  // or more. When they are all used, the oldest step goes
  static constexpr int kPast = 127;
  Pattern past[kPast];
  // For a retry: each loop as it was when the take over it began, one for each track, as all of
  // them can record at once. Not in the past, whose oldest steps go during a long take
  Pattern before[kTracks];
};

class Looper {
 public:
  class Host {
   public:
    virtual ~Host() = default;
    // As in Part::Out. msg has the channel of the track
    virtual void send(int track, const uint8_t msg[3], uint64_t clock) = 0;
    // The clock of the band stands still and has to run, with beat 0 at this time. That can
    // be a moment ago, when the first key starts it. Calls beat() before it returns.
    virtual void run_clock(uint64_t beat_0) = 0;
  };

  enum class Start : uint8_t { NextBar, FirstKey };
  enum class State : uint8_t {
    Empty,
    Stopped,
    Waiting,  // starts on the next bar line
    Playing,
    Armed,      // records as soon as the lead-in or the bar is over, or a key comes
    Recording,  // a new loop
    Over,       // over what is there
    Taken,      // somebody plays this part by hand
  };

  struct Settings {
    uint8_t channel = 0;
    uint8_t voices = 0;
    int32_t early = 0, lead = 0;
  };

  // What a step of the past is, for the page
  enum class What : uint8_t {
    Take, Edit, Quantise, Transpose, Length, Twice, Copy, Clear, Mute, Solo, Tempo, Beats, Title, Move, Nudge,
    Slot,  // which pattern of a track is open
    // Of the scenes and the order. The looper only keeps the head for them
    Cell, SceneAdd, SceneCopy, SceneDelete, SceneName, EntryAdd, EntryCopy, EntryDelete, EntryMove, EntrySet, Repeat,
  };
  // What the owner keeps of the song for undo, beside the loops, mute and solo, such as the tempo
  // and the name. At most LoopStore::kHeadBytes - 8. restore() gets what keep() gave, and what
  // the step is about: only that goes back, so that what changed without a step since stays
  class Keeper {
   public:
    virtual ~Keeper() = default;
    virtual size_t keep(uint8_t *out, size_t room) = 0;
    virtual void restore(const uint8_t *in, size_t size, What what, uint64_t now) = 0;
  };
  struct Step {
    What what = What::Edit;
    int track = -1;  // -1: the song
  };

  explicit Looper(LoopStore &store) : store_(store), copies_(store.past), copies_n_(LoopStore::kPast), before_(store.before) {}
  // Without undo: nothing is kept for it, undo and redo do nothing
  explicit Looper(LoopRoom &store) : store_(store) {}

  // The clock ----------------------------------------------------------------------
  void beat(const Beat &beat, uint64_t now, Host &host);  // for each BEAT, and after every change
  const BarClock &clock() const { return clock_; }
  void tick(uint64_t now, Host &host);
  uint64_t next(uint64_t now) const;  // when tick() has something to do, at most 10 ms ahead

  // Recording -----------------------------------------------------------------------
  Start start = Start::NextBar;  // of record() without a lead-in
  static constexpr uint8_t kMostLeadIn = 4;
  // From Record to the first beat of a clock that it starts. A page clicks that beat only if its
  // state is there before it, over Wi-Fi: with 50 ms the PC with the mock missed it
  static constexpr uint32_t kGetReadyUs = 300000;
  uint8_t lead_in = 1;        // bars of a record() with a lead-in, 1 to kMostLeadIn
  uint8_t new_bars = 4;       // of a new loop. 0: until record() is called again
  bool stay = true;           // a new loop that is full goes on as playing over
  int32_t heard_late = 0;     // microseconds. What the player hears is this late, so his keys are too
  // Kept with these for the page, which clicks on every beat while the clock runs when it is on.
  // The looper does nothing with it. The click itself is in the browser, not on an instrument
  bool metronome = false;

  // Starts, or ends if this track records. Any number of tracks can, each for its own player.
  // Without a lead-in it starts as `start` says, over a loop that plays at once. With one it
  // starts lead_in bars after the next bar line, whatever `start` says. With the clock stopped it
  // starts the clock, and records after the lead-in, or after one bar to get ready without one,
  // which counts as a lead-in of 1
  void record(int track, uint64_t now, Host &host, bool lead = false);
  // Ends the take and throws it away: the loop is as it was before it, nothing of it is in the
  // past, and it records again from the same bar of the loop, with the lead-in again if it had
  // one. So a take and its retries are one step of the past. False if nothing is recorded yet,
  // and on a Looper without a LoopStore
  bool retry(int track, uint64_t now, Host &host);
  int64_t take_starts(int track) const { return store_.take[real(track)].starts; }
  int take_lead(int track) const { return store_.take[real(track)].lead; }
  bool waits_for_key(int track) const { return recording(track) && store_.take[track].armed; }
  void stop_recording(int track, uint64_t now);
  bool recording(int track) const { return valid(track) && store_.take[track].on; }
  // What is played on the instrument of that track, by whoever. Only counts while it records.
  // at: when the key was pressed
  void key(int track, const uint8_t msg[3], uint64_t at, Host &host);
  bool lost_some(int track) const { return store_.take[real(track)].lost; }  // the pattern was full

  // Playing --------------------------------------------------------------------------
  void play(int track, int slot, uint64_t now);  // on the next bar line
  void stop(int track, uint64_t now);            // on the next bar line
  void stop_at_once(int track, uint64_t now, Host &host);
  void take_over(int track, bool on, uint64_t now, Host &host);  // at once, and back on the bar line
  void mute(int track, bool on, uint64_t now, Host &host);
  void solo(int track, bool on, uint64_t now, Host &host);
  void set(int track, const Settings &s, uint64_t now, Host &host);
  void silence(uint64_t now, Host &host);  // all tracks

  // A song ------------------------------------------------------------------------------
  // It belongs to the caller and has to stay where it is. Starts with that entry on the next bar
  // line, or with the clock. Whoever plays, stops or records a track meanwhile has it until the
  // next entry that says something about that track, and recording keeps it until it ends.
  // bar: of that entry, from 0. Every track then begins where it would be there: a pattern that
  // started earlier, also in an entry before, comes in at its place. The notes and controllers
  // from before that place are not played late. When the clock starts again it is that bar again
  void play_song(const Song *song, int entry, uint64_t now, int bar = 0);
  void leave_song();             // every track goes on with the loop it plays
  void stop_song(uint64_t now);  // and stops, on the next bar line
  const Song *song() const { return song_; }
  struct Place {
    int entry = -1;     // -1: it has not begun, or is over
    int64_t began = 0;  // the tick of the band
  };
  Place song_place(uint64_t now) const;
  // Its scenes, its order and `repeat` can change while it plays, also so that no entry is left.
  // song_was() before that, then the change, then song_changed() with where each entry went.
  // The entry that plays goes on, at its place, and only the tracks that now have to play
  // something else change over, at once. If it is gone, or shorter than it has played already,
  // what plays goes on to the next bar line, and there the entry behind it starts. After the last
  // one that is the first, if the song repeats, or else the end. Without any entry everything
  // stops on the next bar line. What is recorded goes on in every case, and whoever has taken a
  // track from the song keeps it, as play_song() says
  struct Was {
    Place place;
    int64_t ends = 0;           // the tick at which that entry would have been over
    int8_t wants[kTracks] = {};  // the pattern each track should play, kAny if nothing says so
  };
  struct Moved {
    int count = 0;            // entries there were
    uint8_t to[kMostEntries];  // where each of them is now, kNothing if it is gone
  };
  Was song_was(uint64_t now) const;
  void song_changed(const Was &was, const Moved &moved, uint64_t now);

  // Editing, each can be taken back ----------------------------------------------------
  // more: the last edit or transpose() of this loop goes on, as while a key is held down. If
  // nothing else has changed the loop since, all of them together are one step to take back
  // All of it or nothing. False: an event is not there any more, or there is no room
  bool edit(int track, int slot, const Edit *list, int count, bool more = false);
  int quantise(int track, int slot, uint32_t step);
  int transpose(int track, int slot, int by, bool more = false);
  bool set_length(int track, int slot, int bars);
  bool twice(int track, int slot);
  int copy_bars(int track, int slot, int from, int to, int bars);
  void clear(int track, int slot, uint64_t now, Host &host);

  // Bars, as the page drags them and edits them together: [from, from + bars) of a loop. An event
  // is in a bar when it starts in it or a little before, see Span in band_pattern.h. All of it or
  // nothing, and each is one step of the past, also when it changes two loops. Not while a track
  // that it changes records or waits to, and not for numbers that do not exist or when there is
  // no room: -1 then, and nothing has changed. Else what has changed, 0 when there was nothing to
  // do, which is no step
  // They go to the bar `to` of that loop or another one, in place of what is there. A loop that
  // ends before they do gets longer. copy: they stay where they are too. Not on a Looper without
  // a LoopStore, since what was there is read from the copy that undo keeps. How many events came
  // and went there. Empty bars onto empty ones do nothing, also behind the end
  int move_bars(int track, int slot, int from, int bars, int to_track, int to_slot, int to, bool copy);
  // The notes that start in them go `strength` percent of the way (1 to 100) to the nearest step.
  // How many moved
  int quantise_bars(int track, int slot, int from, int bars, uint32_t step, int strength);
  // All events in them by `by` ticks, less than a beat either way. One that goes before the start
  // of the loop comes at its end, where it is heard before the first beat, as the loop goes
  // round. more: as in edit(), so that a run of them is one step. How many moved
  int nudge_bars(int track, int slot, int from, int bars, int by, bool more = false);
  // [from, from + was) becomes [from, from + bars). Longer: the bars after them become what the
  // first `period` bars of them are, again and again, as a clip of audio repeats when it is made
  // longer. Shorter: the bars behind them are emptied. When they reach the end of the loop, the
  // loop gets longer and shorter with them. Needs a LoopStore, as move_bars() does. How many bars
  // came or went
  int resize_bars(int track, int slot, int from, int was, int bars, int period);

  // The past: one for the whole song, at most kSteps steps, the oldest go first. Undo takes back
  // the newest step of any track, redo brings back the one taken back last
  static constexpr int kSteps = 100;
  bool undo(uint64_t now, Host &host) { return step(false, now, host); }
  bool redo(uint64_t now, Host &host) { return step(true, now, host); }
  int undos() const { return count_steps(false); }
  int redos() const { return count_steps(true); }
  bool next_undo(Step &out) const { return about(newest_done(), out); }
  bool next_redo(Step &out) const { return about(oldest_undone(), out); }
  uint32_t past_changes() const { return past_changes_; }  // another number after each change of the past
  // The same without the steps of a take that nothing has gone into yet, since they change no loop
  uint32_t song_steps() const { return past_changes_ - unused_changes_; }
  void keep(int track, int slot, What what = What::Edit);  // as it is now, a step. Before a change from outside
  void keep_song(What what, int track = -1);               // the head as it is now, a step. Before it changes
  void set_keeper(Keeper *k) { keeper_ = k; }
  void forget_past();
  // For another instrument: everything on that track stops, it is empty and as it was at the start,
  // and nothing of it can be taken back. For a song that is loaded the same for all tracks. Then
  // put() for each pattern there is
  void empty(int track, uint64_t now, Host &host);
  void clear_all(uint64_t now, Host &host);
  void put(int track, int slot, const Pattern &p);
  void open(int track, int slot);  // which one is recorded and edited. Not while the track plays
  // The same as somebody chooses it, a step of the past. A loop that plays, or is about to, makes
  // room for the new one on the next bar line. One that is silent, or about to stop, stays so.
  // While a song plays the track, only the pattern it plays counts, not the next one of the song.
  // False while the track records: nothing has changed. Undo of it does nothing then either. Undo
  // and redo leave alone what plays if the song has turned the track to yet another one since
  bool choose(int track, int slot, uint64_t now);

  // What is there. With a track or slot that does not exist it is that of the first --------
  State state(int track, uint64_t now) const;
  bool muted(int track) const { return track_[real(track)].mute; }
  bool soloed(int track) const { return track_[real(track)].solo; }
  bool taken(int track) const { return track_[real(track)].taken; }
  int slot(int track) const { return track_[real(track)].slot; }
  Settings settings(int track) const;
  const Part &part(int track) const { return track_[real(track)].part; }
  const Pattern &pattern(int track, int slot) const { return store_.pattern[real(track)][valid(0, slot) ? slot : 0]; }
  uint32_t changed(int track, int slot) const { return changed_[real(track)][valid(0, slot) ? slot : 0]; }  // another number each time
  uint32_t changes() const { return changes_; }  // the same for all patterns together
  // All these numbers begin here, before anything else is done. So that who has seen them before a
  // restart does not take what he finds after it for the same
  void count_from(uint32_t n);
  int64_t ticks_of(int track, int slot) const;  // how long a pattern is
  uint32_t changes(int track) const;  // the same for all patterns of a track together
  // The tick from which a change of this track can still be heard in full
  int64_t next_bar(int track, uint64_t now) const;
  static bool valid(int track, int slot = 0) {
    return track >= 0 && track < kTracks && slot >= 0 && slot < kSlots;
  }

 private:
  struct Track {
    Part part;
    uint8_t slot = 0;
    bool mute = false, solo = false, taken = false;
    bool cued = false;  // the change to come is one of the song
    bool aim = false;   // the song has begun or changed, so what plays now may be wrong
  };
  using Finger = Take::Finger;
  struct Past {  // one copy in LoopStore::past
    bool used = false, undone = false;
    bool head = false;  // of the head, not of a loop
    bool unused = false;  // of a take, and nothing of it is in the loop yet
    What what = What::Edit;
    int8_t track = 0;  // -1: the song
    uint8_t slot = 0;  // of the loop. Of What::Slot the one that was open, and the copy is not used
    uint8_t to = 0;    // of What::Slot the one that was opened
    uint32_t order = 0;  // of its step
  };
  class Wire : public Part::Out {
   public:
    Wire(Host &host, int track) : host_(host), track_(track) {}
    void send(const uint8_t msg[3], uint64_t clock) override { host_.send(track_, msg, clock); }

   private:
    Host &host_;
    int track_;
  };

  static int real(int track) { return valid(track) ? track : 0; }
  Pattern &mine(int track, int slot) { return store_.pattern[track][slot]; }
  int64_t ticks(const Pattern &p) const { return p.bars() * clock_.ticks_in_bar(); }
  bool audible(int track) const;
  void refresh(uint64_t now, Host &host);  // who is silent
  void begin(int track, int64_t origin, bool over);
  void close(int track, int64_t now_tick);
  void finish(int track, int64_t at);
  void end_recording(int track, uint64_t now);  // without waiting for a bar line
  void call_off(int track);
  void throw_away(int track, int slot);  // what waits for that pattern, -1: for any
  void keep_before(int track);  // for a retry, when the take begins
  void arrange(uint64_t now);  // what the song wants next
  void uncue(int track);
  int song_wants(int track) const;
  int entry_now(const Moved &moved, int entry) const;
  void turn_to(int track, int slot, uint64_t now);  // as choose() says
  bool in_play(int track) const;  // it plays, or is about to because somebody said so
  // What is ready goes into the pattern. order: only what belongs to that step
  void settle(int track, bool all, uint32_t order = 0);
  uint32_t step_of(int track, int64_t start);  // the order of the step for something played then
  void drop_unused_steps(int track);
  void put(int track, const Finger &f);
  bool put_into(Pattern &p, int track, const Finger &f, bool own);
  bool put_control(Pattern &p, int track, const Finger &f, uint32_t at, int64_t length, bool own);
  Finger &new_finger(int track);
  void change(int track, int slot) {
    changed_[track][slot]++;
    changes_++;
  }
  void moved(int track, int slot);  // the same, and notes have another time
  void keep_once(int track, int slot, bool more, What what = What::Edit);  // keep(), but not if the last edit goes on
  // A copy of the loop for the past, the first of a new step or one more of the newest. Where it
  // is in LoopStore::past, -1 if there is no room or no past
  int keep_copy(int track, int slot, What what, bool same_step);
  bool bars_can(int track, int slot, int from, int bars) const;  // for the edits of bars
  bool step(bool forward, uint64_t now, Host &host);
  uint32_t newest_done() const;    // the step undo takes back, 0 if none
  uint32_t oldest_undone() const;  // the step redo brings back, 0 if none
  int count_steps(bool undone) const;
  bool about(uint32_t order, Step &out) const;
  int new_step(What what, int track);  // a free copy of a new step, -1 if there is none
  void drop_oldest();
  size_t head(uint8_t *out) const;  // as it is now, at most LoopStore::kHeadBytes
  void set_head(const uint8_t *in, const Past &p, uint64_t now, Host &host);

  LoopRoom &store_;
  Pattern *copies_ = nullptr;  // LoopStore::past, or none
  int copies_n_ = 0;
  Pattern *before_ = nullptr;  // LoopStore::before, or none
  BarClock clock_;
  uint64_t seen_ = 0;  // the time at the last call
  Track track_[kTracks];
  Past past_[LoopStore::kPast];
  uint32_t order_ = 0;
  uint32_t past_changes_ = 0;
  uint32_t unused_changes_ = 0;  // of those: steps of a take that began, or went with nothing in them
  Keeper *keeper_ = nullptr;
  uint32_t changed_[kTracks][kSlots] = {};
  struct Edited {  // the last edit of a track, changed() after it, and its step
    int slot = -1;
    uint32_t changed = 0, order = 0;
    What what = What::Edit;
  } edited_[kTracks];
  uint32_t changes_ = 0;
  const Song *song_ = nullptr;
  int song_start_ = 0;     // the entry it begins with when the clock starts again
  int song_bar_ = 0;       // and the bar of it
  int song_first_ = 0;     // the one that began at this tick:
  int64_t song_from_ = 0;
  int64_t song_opens_ = 0;  // and here it is heard from: later if it was started inside that entry
  bool song_new_ = false;   // so by play_song() or the clock, and nothing has changed it since
  int64_t first_bar() const { return (song_opens_ - song_from_) / clock_.ticks_in_bar(); }
  static constexpr int8_t kAny = -1, kSilent = -2;  // in Was::wants
};

}  // namespace band

#endif  // BAND_LOOPER_H
