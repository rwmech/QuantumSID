/*
 * looping.cpp
 * Description: joins the loops to the band, see looping.h
 * Status: complete for loops
 * Required: looping.h. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "looping.h"

#include <string.h>

#include <algorithm>
#include <memory>
#include <new>

#include "band_json.h"
#include "qsid_crc.h"

namespace {

using band::Looper;

const char *const kNonsense = "That request makes no sense";
constexpr uint8_t kPage[6] = {};  // its options are kept as if they were those of an instrument
constexpr size_t kOptionsSize = 4 + 5 + 4;  // QLO3, and QLO2 of before with its count-in and click. QLO1 had no click
constexpr size_t kOptionsBefore = 4 + 4 + 4;

void put32(uint8_t *to, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        to[i] = static_cast<uint8_t>(v >> (8 * i));
    }
}
uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }

}  // namespace

// What the loops ask for --------------------------------------------------------------

// The instruments play at once what they get, and take no time for it. So clock is not needed yet:
// nothing is handed over before it is due
void Looping::send(int track, const uint8_t msg[3], uint64_t)
{
    if (track >= kPlaces) {
        return;
    }
    if (outs_ == kOut) {
        deliver();
    }
    if (msg[0] >= 0xa0) {
        // What it still sends of a pattern that is cut off is not in the pattern
        const band::Part &p = looper_.part(track);
        const bool of_it = in_tick_ && p.pattern() && !(p.changes() && p.tick() >= p.change_at());
        room_.turns[track].sent(of_it, now_);
    }
    out_[outs_++] = {static_cast<uint8_t>(track), {msg[0], msg[1], msg[2]}};
}

void Looping::run_clock(uint64_t beat_0)
{
    let_go();
    band::Beat beat;
    {
        Held g(conductor_);
        band_.start_clock(static_cast<int64_t>(beat_0));
        clock_changes_ = band_.clock().changes();
        beat = band_.clock().message(now_, 0);
    }
    looper_.beat(beat, static_cast<uint64_t>(now_), *this);
    for (int i = 0; i < kPlaces; i++) {
        room_.turns[i].look_again(looper_.part(i));
    }
}

void Looping::watch(int i)
{
    const band::Part &p = looper_.part(i);
    const int slot = p.pattern() ? static_cast<int>(p.pattern() - &looper_.pattern(i, 0)) : -1;
    room_.turns[i].played(p, slot, slot < 0 ? 0 : looper_.changed(i, slot), looper_.clock().ticks_in_bar(),
                          slot < 0 ? 0 : looper_.ticks_of(i, slot), now_);
}

void Looping::deliver()
{
    if (!outs_) {
        return;
    }
    Held g(conductor_);
    for (int i = 0; i < kPlaces; i++) {
        band_.loop_turns(i + 1, room_.turns[i].now_is(now_));
    }
    for (int i = 0; i < outs_; i++) {
        band_.loop(out_[i].track + 1, owner_[out_[i].track].id, out_[i].msg, now_);
    }
    band_.send_loops(now_);
    g.sent = true;
    outs_ = 0;
}

void Looping::let_go()
{
    if (heard_until_) {
        heard_until_ = 0;
        heard_[0] = static_cast<uint8_t>(0x80 | (heard_[0] & 15));
        heard_[2] = 0;
        send(heard_track_, heard_, 0);
    }
}

// The task of the loops ------------------------------------------------------------------

int64_t Looping::run(int64_t now)
{
    Held g(loops_);
    if (due_ && now > due_) {
        latest_ = std::max(latest_, static_cast<int>(std::min<int64_t>(now - due_, 1000000)));
    }
    catch_up(now);
    for (int i = 0; i < kPlaces; i++) {
        room_.turns[i].look_again(looper_.part(i));  // what was asked for since can have moved it
    }
    in_tick_ = true;
    looper_.tick(static_cast<uint64_t>(now_), *this);
    in_tick_ = false;
    if (looper_.clock().running()) {
        for (int i = 0; i < kPlaces; i++) {
            watch(i);
        }
    }
    deliver();
    due_ = static_cast<int64_t>(looper_.next(static_cast<uint64_t>(now_)));
    due_ = heard_until_ ? std::min(due_, heard_until_) : due_;
    return due_;
}

void Looping::catch_up(int64_t now)
{
    uint8_t id[kPlaces][6];
    char called[kPlaces][band::kNameSize];
    bool there[kPlaces], set;
    Conductor::Touched touched[kPlaces];
    int items;
    band::Beat beat = {};
    // The page takes its time before it waits for the loops, so it can be earlier than the last one
    now_ = std::max(now_, now);
    {
        Held g(conductor_);
        items = inbox_.take(item_);
        for (int i = 0; i < kPlaces; i++) {
            band_.loop_turns(i + 1, room_.turns[i].now_is(now_));
            there[i] = band_.who(i + 1, id[i]);
            touched[i] = band_.touched(i + 1);
            snprintf(called[i], sizeof called[i], "%s", band_.called(i + 1));
        }
        const uint32_t changes = band_.clock().changes();
        tempo_ = band_.clock().tempo();
        beats_ = band_.clock().beats();
        set = !clock_known_ || changes != clock_changes_ || now_ >= beat_at_;
        clock_changes_ = changes;
        beat = band_.clock().message(now_, 0);
    }
    if (now_ >= heard_until_ || beat.running) {
        let_go();
    }
    if (!clock_known_) {
        started_ = copied_ = song_state();  // the loops that come back are kept with their instruments, so a start makes no copy
    }
    if (set) {
        clock_known_ = true;
        beat_at_ = now_ + kBeatUs;
        looper_.beat(beat, static_cast<uint64_t>(now_), *this);
    }
    for (int i = 0; i < kPlaces; i++) {
        follow(i, there[i], id[i]);
        Owner &o = owner_[i];
        o.channel_open = o.channel_open || !looper_.recording(i);
        if (o.is == Owner::Is::Ready && there[i]) {  // a new name goes into the song, one that comes along does not
            renames_ += o.named && strcmp(o.called, called[i]) != 0;
            memcpy(o.called, called[i], sizeof o.called);
            o.named = true;
        }
        heed(i, touched[i], there[i]);
    }
    for (int i = 0; i < items; i++) {
        now_ = std::max(now_, item_[i].at);  // it can have come after `now` was looked at
        hear(item_[i]);
    }
}

bool Looping::in_the_song(int track) const { return songs_.sets().track[track].count > 0 || has_loops(track); }

void Looping::heed(int i, const Conductor::Touched &is, bool there)
{
    const bool here = is.here != touched_[i].here, told = is.there != touched_[i].there;
    touched_[i] = is;
    if ((!here && !told) || !there || owner_[i].is != Owner::Is::Ready || !in_the_song(i)) {
        return;
    }
    if (here) {
        settings_changes_++;
    } else if ((sets_due_ | sets_sent_) >> i & 1) {
        told_ = static_cast<uint16_t>(told_ | 1u << i);  // send_sets() looks once they are in
    } else {
        settings_changes_++;
    }
}

void Looping::follow(int track, bool there, const uint8_t id[6])
{
    Owner &o = owner_[track];
    if (there && memcmp(id, o.id, sizeof o.id) == 0) {
        o.is = o.is == Owner::Is::Nobody ? Owner::Is::Loading : o.is;
        return;
    }
    if (o.is == Owner::Is::Loading || o.is == Owner::Is::Ready) {
        looper_.stop_at_once(track, static_cast<uint64_t>(now_), *this);
        deliver();  // while the track still has that name
        o.is = Owner::Is::Leaving;
        songs_.touch();
    } else if (o.is == Owner::Is::Nobody && there) {
        songs_.touch();
        o = Owner();
        memcpy(o.id, id, sizeof o.id);
        o.is = Owner::Is::Loading;
    }
}

void Looping::hear(const Inbox::Item &i)
{
    const uint64_t now = static_cast<uint64_t>(now_);
    if (i.what == Inbox::Item::What::Panic) {
        for (int track = 0; track < band::kTracks; track++) {
            looper_.stop_at_once(track, now, *this);
        }
        return;
    }
    const int track = i.place - 1;
    if (track < 0 || track >= kPlaces || owner_[track].is != Owner::Is::Ready) {
        return;
    }
    if (i.what == Inbox::Item::What::Order) {
        order(i);
        return;
    }
    // An empty loop has no channel yet. The first key of a new one gives it one
    Owner &o = owner_[track];
    if (looper_.recording(track) && o.channel_open && (i.msg[0] & 0xf0) == 0x90 && i.msg[2]) {
        o.channel_open = false;
        Looper::Settings s = looper_.settings(track);
        if (looper_.pattern(track, looper_.slot(track)).empty() && s.channel != (i.msg[0] & 15)) {
            s.channel = i.msg[0] & 15;
            looper_.set(track, s, now, *this);
        }
    }
    looper_.key(track, i.msg, static_cast<uint64_t>(std::max<int64_t>(i.at, 0)), *this);
}

void Looping::choose(int track)
{
    Held g(conductor_);
    if (band_.chosen() != track + 1) {
        band_.choose(track + 1, now_);
        g.sent = true;
    }
}

void Looping::order(const Inbox::Item &i)
{
    const uint64_t now = static_cast<uint64_t>(now_);
    const int track = i.place - 1;
    switch (i.order) {
    case knobs::Target::LoopRecord:
        if (!looper_.recording(track)) {
            choose(track);
        }
        looper_.record(track, now, *this);
        break;
    case knobs::Target::LoopStop: {
        const Looper::State is = looper_.state(track, now);
        if (is == Looper::State::Stopped) {
            looper_.play(track, looper_.slot(track), now);
        } else {
            looper_.stop(track, now);
        }
        break;
    }
    case knobs::Target::LoopMute: looper_.mute(track, !looper_.muted(track), now, *this); break;
    case knobs::Target::LoopTake:
        if (!looper_.taken(track)) {
            choose(track);
        }
        looper_.take_over(track, !looper_.taken(track), now, *this);
        break;
    case knobs::Target::LoopUndo:
        if (!busy()) {
            looper_.undo(static_cast<uint64_t>(now_), *this);  // of the whole song, as on the page
        }
        break;
    default: break;
    }
}

// The page ---------------------------------------------------------------------------------

// What it shows may be old, so it says which instrument it means
const char *Looping::ready(int track, const uint8_t id[6]) const
{
    if (track < 0 || track >= kPlaces || owner_[track].is == Owner::Is::Nobody || owner_[track].is == Owner::Is::Leaving ||
        memcmp(owner_[track].id, id, 6) != 0) {
        return "That instrument is not at this place any more, so nothing was changed";
    }
    return owner_[track].is == Owner::Is::Ready ? nullptr : "The loops of this instrument are still being read. Try again in a moment";
}

const char *Looping::change(const cJSON *body, int64_t now, uint32_t &changed, uint32_t *of_song)
{
    const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
    const auto is = [&](const char *s) { return cJSON_IsString(word) && strcmp(word->valuestring, s) == 0; };
    const bool options = is("options"), hears = is("hear"), edits = song_edit::is_edit(body), song = is("song") || edits, past = is("undo") || is("redo"), plays = (is("record") || is("take")) && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "on"));
    const cJSON *const track = cJSON_GetObjectItemCaseSensitive(body, "track");
    const cJSON *const unit = cJSON_GetObjectItemCaseSensitive(body, "unit");
    uint8_t id[6];
    if (!options && !song && !past && (!cJSON_IsNumber(track) || !cJSON_IsString(unit) || !band_json::id_from(unit->valuestring, id))) {
        return kNonsense;
    }
    Held g(loops_);
    if (const char *const other = loop_json::other_song(body, opened_)) {
        return other;
    }
    catch_up(now);  // what was played before this was asked for
    if (edits) {
        const char *const problem = songs_.edit(body, looper_, static_cast<uint64_t>(now_));
        deliver();
        changed = songs_.changed();
        if (of_song) {
            *of_song = songs_.changed();
        }
        return problem;
    }
    if (song) {
        const cJSON *const title = cJSON_GetObjectItemCaseSensitive(body, "title");
        if (cJSON_IsString(title) && strncmp(title->valuestring, songs_.title(), band::Song::kTitle) != 0) {
            looper_.keep_song(band::Looper::What::Title);
        }
        const char *const problem = songs_.change(body, looper_, static_cast<uint64_t>(now_));
        const cJSON *const play = cJSON_GetObjectItemCaseSensitive(body, "play");
        if (!problem && cJSON_IsNumber(play) && play->valueint == 0) {  // from its start: its sounds again
            sets_due(band::tracks_of(songs_.sets()));
            send_sets(now_);
        }
        deliver();
        changed = 0;
        if (of_song) {
            *of_song = songs_.changed();
        }
        return problem;
    }
    const char *problem = options ? nullptr : past ? (busy() ? "The loops of an instrument are still being read or stored. Try again in a moment" : nullptr)
                                                   : ready(track->valueint, id);
    if (!problem && is("moveBars")) {  // the instrument where they go, too
        const cJSON *const to = cJSON_GetObjectItemCaseSensitive(body, "toTrack");
        const cJSON *const to_unit = cJSON_GetObjectItemCaseSensitive(body, "toUnit");
        uint8_t to_id[6];
        problem = cJSON_IsNumber(to) && cJSON_IsString(to_unit) && band_json::id_from(to_unit->valuestring, to_id) ? ready(to->valueint, to_id) : kNonsense;
    }
    if (!problem && plays) {
        choose(track->valueint);
    }
    if (hears) {
        uint8_t msg[3];
        problem = problem ? problem : loop_json::hear(looper_, body, msg);
        if (!problem) {
            let_go();
            heard_until_ = now_ + loop_json::kHeardUs;
            heard_track_ = static_cast<uint8_t>(track->valueint);
            memcpy(heard_, msg, sizeof heard_);
            send(heard_track_, msg, 0);
        }
    } else if (!problem) {
        const uint32_t sounds = settings_sum();
        problem = loop_json::change(looper_, *this, body, static_cast<uint64_t>(now_));
        settings_changes_ += settings_sum() != sounds;  // they go into the file of the song
    }
    deliver();
    // Undo and redo may name the loop the page shows, which may have changed with the song
    const bool named = cJSON_IsNumber(track) && band::Looper::valid(track->valueint);
    changed = problem || options || hears || (past && !named) ? 0 : loop_json::answer(looper_, body, track->valueint);
    if (of_song) {
        *of_song = songs_.changed();
    }
    return problem;
}

void Looping::keep_clock(const cJSON *body, int64_t now, int tempo, int beats)
{
    const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
    const auto is = [&](const char *s) { return cJSON_IsString(word) && strcmp(word->valuestring, s) == 0; };
    Held g(loops_);
    catch_up(now);  // the clock as it is now
    const int tempo_now = tempo_, beats_now = beats_;
    const bool took = (is("tempo") && tempo != tempo_now) || (is("beats") && beats != beats_now);
    if (took && tempo >= Clock::kSlowest && tempo <= Clock::kFastest && beats >= 1 && beats <= Clock::kMostBeats) {
        tempo_ = tempo;  // what the step keeps is from before
        beats_ = beats;
        looper_.keep_song(is("tempo") ? band::Looper::What::Tempo : band::Looper::What::Beats);
        tempo_ = tempo_now;
        beats_ = beats_now;
    }
    deliver();
}

size_t Looping::keep(uint8_t *out, size_t room)
{
    const char *const title = songs_.title();
    const size_t length = strnlen(title, band::Song::kTitle - 1);
    static_assert(6 + band::Song::kTitle + song_edit::kKept <= band::LoopStore::kHeadBytes - 8, "all of it is kept");
    if (room < 6 + length) {
        return 0;
    }
    put32(out, static_cast<uint32_t>(tempo_));
    out[4] = static_cast<uint8_t>(beats_);
    out[5] = static_cast<uint8_t>(length);
    memcpy(out + 6, title, length);
    return 6 + length + songs_.keep(out + 6 + length, room - 6 - length);
}

void Looping::restore(const uint8_t *in, size_t size, band::Looper::What what, uint64_t now)
{
    using What = band::Looper::What;
    if (size < 6 || size_t{6} + in[5] > size || in[5] >= band::Song::kTitle) {
        return;
    }
    if (what == What::Title) {
        char *const title = songs_.title();
        memcpy(title, in + 6, in[5]);
        title[in[5]] = 0;
        return;
    }
    if (what >= What::Cell) {
        songs_.restore(in + 6 + in[5], size - 6 - in[5], looper_, now);
        return;
    }
    const int tempo = static_cast<int>(get32(in)), beats = in[4];
    const bool tempo_back = what == What::Tempo && tempo >= Clock::kSlowest && tempo <= Clock::kFastest;
    const bool beats_back = what == What::Beats && beats >= 1 && beats <= Clock::kMostBeats;
    Held g(conductor_);  // after the lock of the loops, as everywhere
    Clock &clock = band_.clock();
    if ((tempo_back && tempo != clock.tempo()) || (beats_back && beats != clock.beats())) {
        if (tempo_back) {
            clock.set_tempo(tempo, static_cast<int64_t>(now));
        } else {
            clock.set_beats(beats);  // only while it stands still, as on the page
        }
        band_.clock_kept();
        g.sent = true;
    }
}

const char *Looping::edit(const uint8_t *data, size_t size, int64_t now, uint32_t &changed)
{
    if (size < loop_json::kEditHead) {
        return kNonsense;
    }
    Held g(loops_);
    catch_up(now);
    const char *problem = loop_json::other_song(data, opened_);
    problem = problem ? problem : ready(data[0], data + loop_json::kEditUnit);
    problem = problem ? problem : loop_json::edit(looper_, data, size);
    deliver();
    changed = problem ? 0 : looper_.changed(data[0], data[1]);
    return problem;
}

bool Looping::playing(int64_t now)
{
    Held g(loops_);
    bool on = false;
    for (int i = 0; i < band::kTracks && !on; i++) {
        const band::Looper::State s = looper_.state(i, static_cast<uint64_t>(now));
        on = s == band::Looper::State::Playing || s == band::Looper::State::Recording || s == band::Looper::State::Over;
    }
    return on;
}

void Looping::look(loop_json::View &v, int64_t now, bool page)
{
    Held g(loops_);
    loop_json::look(looper_, static_cast<uint64_t>(now), v);
    for (int i = 0; i < band::kTracks; i++) {
        v.track[i].ready = i < kPlaces && owner_[i].is == Owner::Is::Ready;
        v.track[i].there = i == 0 || (i < kPlaces && owner_[i].is != Owner::Is::Nobody);  // the page always shows one
    }
    v.kept = kept_;
    songs_.look(looper_, static_cast<uint64_t>(now), v);
    v.song.unsaved = unsaved();
    v.song.opened = opened_;
    v.song.missings = 0;
    missing([&](const char *name) {
        if (v.song.missings < band::kTracks) {
            snprintf(v.song.missing[v.song.missings++], sizeof *v.song.missing, "%s", name);
        }
    });
    if (take_file()) {  // or it stays as the last look saw it
        strncpy(v.song.name, name_, sizeof v.song.name - 1);
        const song_list::List &list = room_.songs;
        static_assert(song_list::kCopies == 2 && sizeof v.song.copies / sizeof *v.song.copies == 2, "all of them are shown");
        const int newest = waiting_copy(0), other = newest < 0 ? -1 : 1 - newest;
        const int show[2] = {newest, other == own_ ? -1 : other};
        for (int i = 0; i < 2; i++) {
            loop_json::View::Song::Copy &c = v.song.copies[i];
            c.id = show[i] < 0 ? 0 : list.copy(show[i]).id;
            c.dropped = c.id && dropped_[show[i]];
            snprintf(c.name, sizeof c.name, "%s", c.id ? list.copy(show[i]).name : "");
        }
        v.song.keeps = !list.loaded() || (!no_room_ && list.room_for_copy(std::max<size_t>(copy_size_, 4096)));
        v.song.over = free_copy() < 0 ? list.copy(oldest_copy()).id : 0;
        if (!v.song.unsaved || !v.song.over) {
            warned_ = 0;
        } else if (page && warned_ != v.song.over) {
            warned_ = v.song.over;
            warned_at_ = now;
        }
        give_file();
    }
}

// The instruments of the band, as a song sees them: names and whether they play drums. names
// point into room_.band until the next call
int Looping::instruments(band::MidiReader::Instrument *list, const char *names[band::kTracks], int64_t now)
{
    {
        Held g(conductor_);
        band_.view(room_.band, now);
    }
    int count = 0;
    for (int i = 0; i < band::kTracks; i++) {
        names[i] = nullptr;
        if (i >= kPlaces || owner_[i].is != Owner::Is::Ready) {
            continue;
        }
        const Conductor::View::Unit &u = room_.band.unit[i];
        names[i] = u.called[0] ? u.called : u.name;
        list[count++] = {static_cast<uint8_t>(i), u.kind == band::UNIT_SAMPLER, names[i]};
    }
    return count;
}

// The file is read outside the lock, it can take a while. Only the task of the web server uses it
const char *Looping::open_song(size_t size, int64_t now, Json &offer)
{
    band::MidiReader::Instrument list[band::kTracks];
    const char *names[band::kTracks];
    int count;
    {
        Held g(loops_);
        catch_up(now);
        count = instruments(list, names, now_);
        deliver();
    }
    const char *const problem = songs_.open(size, list, count);
    if (!problem) {
        songs_.offer(offer);
    }
    return problem;
}

// Before and after it is read, inside the lock: who is there and how many voices each has. The
// file is read outside it, which can take half a second, and then put in place at once. Not
// while the loops of an instrument are being read, they would come over the song, nor while
// those of one that leaves are still to be stored, the song would empty them first
const char *Looping::load_song(const cJSON *body, int64_t now, Json &left)
{
    const char *const problem = load_as(body, body, now, left, nullptr);
    if (!problem && room_.songs.loaded()) {
        room_.songs.set_open("");  // the one that was open is no longer
    }
    return problem;
}

// way: what the page said about what is open, see make_way(). as: the song on the board that it is,
// null for a file from elsewhere. copy: the id of the recovery copy that it is, or 0
const char *Looping::load_as(const cJSON *body, const cJSON *way, int64_t now, Json &left, const char *as, uint32_t copy)
{
    const char *const kLoading = "The loops of an instrument are still being read. Try again in a moment";
    const char *const kLeaving = "The loops of an instrument that left are still being stored. Try again in a moment";
    const char *const kChanged = "An instrument came or went meanwhile. Load it again";
    static_assert(band::kTracks <= 16, "a bit for each track");
    uint8_t voices[band::kTracks];
    const auto ready = [&](const char *&busy) {
        uint16_t bits = 0;
        busy = nullptr;
        for (int i = 0; i < kPlaces; i++) {
            busy = owner_[i].is == Owner::Is::Loading ? kLoading : owner_[i].is == Owner::Is::Leaving && !busy ? kLeaving : busy;
            bits = static_cast<uint16_t>(bits | (owner_[i].is == Owner::Is::Ready ? 1u << i : 0u));
        }
        return bits;
    };
    const char *busy;
    uint16_t there;
    {
        Held g(loops_);
        catch_up(now);
        there = ready(busy);
        for (int i = 0; i < band::kTracks; i++) {
            voices[i] = looper_.settings(i).voices;
        }
        deliver();
    }
    if (busy) {
        return busy;
    }
    bool was_unsaved;
    if (const char *problem = make_way(was_unsaved, way, now, copy)) {  // before stage(), which works in the same room
        return problem;
    }
    if (const char *problem = songs_.stage(body, voices, there)) {
        return problem;
    }
    uint32_t left_here[band::kTracks];
    for (int i = 0; i < band::kTracks; i++) {
        left_here[i] = there >> i & 1 ? 0 : songs_.staged_sum(i);
    }
    {
        Held g(loops_);
        catch_up(now);
        const uint16_t staged_for = there;
        there = ready(busy);
        if (busy || there != staged_for) {  // somebody came or went meanwhile. The file stays, and can be loaded again
            deliver();
            return busy ? busy : kChanged;
        }
        songs_.swap_in(there, looper_, *this, static_cast<uint64_t>(now_));
        take_clock(songs_.song());
        sets_due(band::tracks_of(songs_.sets()));
        send_sets(now_);
        deliver();
        songs_.left(left);
        catch_up(now);  // with the tempo it brought
        if (as) {
            snprintf(songs_.title(), band::Song::kTitle, "%s", as);
        }
        settle(as ? as : "", !as || copy);
        memcpy(left_, left_here, sizeof left_);
        deliver();
    }
    put_by(was_unsaved);
    if (copy && !songs_.left_out()) {  // else it has more than what is open, and waits on
        own_ = waiting_copy(copy);
        dropped_[own_] = false;
    }
    return nullptr;
}

// Another song is open now. Under the lock
void Looping::settle(const char *as, bool unsaved)
{
    snprintf(name_, sizeof name_, "%s", as);
    saved_ = copied_ = song_state();
    dirty_ = unsaved;
    opened_++;
    memset(gone_, 0, sizeof gone_);
    memset(left_, 0, sizeof left_);
    back_.on = false;
    note_sounds();
}

void Looping::note_sounds()
{
    for (int i = 0; i < band::kTracks; i++) {
        const bool here = i < kPlaces && owner_[i].is == Owner::Is::Ready && has_loops(i);
        sound_[i] = here ? song_json::sound_of(looper_.settings(i)) : song_list::List::kUnknown;
    }
    sound_joined_ = joined_;
}

// One that was away when the song was opened brings its loops with the sound it has. As long as the
// song counts as saved with that, it does after a restart too
void Looping::keep_sounds()
{
    song_list::List &list = room_.songs;
    {
        Held g(loops_);
        note_sounds();
        if (!name_[0] || unsaved()) {
            return;  // only Open or Save ends that, and they look themselves
        }
    }
    for (int i = 0; i < band::kTracks; i++) {
        sound_[i] = sound_[i] == list.kUnknown ? list.open_sound(i) : sound_[i];
    }
    list.set_open(name_, sound_);
}

template <typename Each>
void Looping::missing(Each each) const
{
    for (int i = 0; i < band::kTracks; i++) {
        if (left_[i]) {
            const char *const name = songs_.song().track[i].name;
            each(*name ? name : "an instrument");
        }
    }
    for (const Gone &g : gone_) {
        if (g.loops) {
            each(*g.called ? g.called : "an instrument");
        }
    }
}

int Looping::free_copy() const
{
    if (own_ >= 0) {
        return own_;
    }
    for (int i = 0; i < song_list::kCopies; i++) {
        if (!room_.songs.copy(i).id) {
            return i;
        }
    }
    return -1;
}

int Looping::oldest_copy(uint32_t except) const
{
    int best = -1;
    for (int i = 0; i < song_list::kCopies; i++) {
        const uint32_t id = room_.songs.copy(i).id;
        if (!id || i == own_ || id == except) {
            continue;
        }
        if (best < 0 || dropped_[i] > dropped_[best] || (dropped_[i] == dropped_[best] && id < room_.songs.copy(best).id)) {
            best = i;
        }
    }
    return best;
}

int Looping::waiting_copy(uint32_t id) const
{
    int best = -1;
    for (int i = 0; i < song_list::kCopies; i++) {
        const uint32_t its = room_.songs.copy(i).id;
        if (its && i != own_ && (id ? its == id : best < 0 || its > room_.songs.copy(best).id)) {
            best = i;
        }
    }
    return best;
}

// Something is about to take the place of what is open. If that is in no saved song a copy of it is
// made first, also when a player has said not to save it. Null, or why nothing may be done. opens:
// the copy that takes its place, which can not go for it
const char *Looping::make_way(bool &unsaved, const cJSON *body, int64_t now, uint32_t opens)
{
    char name[song_list::kName];
    uint32_t changes;
    bool content;
    {
        Held g(loops_);
        catch_up(now);
        unsaved = this->unsaved();
        content = has_content();
        changes = song_state();
        memcpy(name, name_, sizeof name);
        deliver();
    }
    if (!unsaved) {
        return nullptr;
    }
    const cJSON *const how = cJSON_GetObjectItemCaseSensitive(body, "unsaved");
    if (cJSON_IsFalse(how)) {
        return "The open song was changed just now and is not saved, so nothing was done. Look and try again";
    }
    if (how && (!cJSON_IsString(how) || (strcmp(how->valuestring, "copy") != 0 && strcmp(how->valuestring, "lose") != 0))) {
        return kNonsense;
    }
    if (!content || (how && how->valuestring[0] == 'l')) {  // the last one that was made of it stays, 30 s old at most
        return nullptr;
    }
    song_list::List &list = room_.songs;
    if (!list.loaded()) {
        return "The songs on the board are still being read. Try again in a moment";
    }
    int place = free_copy();
    if (place < 0) {
        const cJSON *const over = cJSON_GetObjectItemCaseSensitive(body, "over");
        place = oldest_copy(opens);
        if (!cJSON_IsNumber(over) || over->valuedouble != list.copy(place).id) {
            return "Both places for copies are taken, so nothing was done. Save the open song first, or throw a copy away";
        }
    }
    const size_t size = write_song(0, now);
    no_room_ = !size || !list.keep_copy(place, name, songs_.written(), size);
    if (no_room_) {
        return size ? "The board is full, so no copy of the open song could be kept, and nothing was done. Save it, or delete another song first"
                    : "The open song is larger than a MIDI file of 512 KB, so no copy could be kept, and nothing was done";
    }
    own_ = place;
    dropped_[place] = false;
    copied_ = changes;
    copy_size_ = size;
    return nullptr;
}

// Another song is open now. The copy of the one before waits for an answer, if that was not saved
void Looping::put_by(bool unsaved)
{
    if (!unsaved) {
        drop_own_copy();
    } else if (own_ >= 0) {
        dropped_[own_] = true;
        own_ = -1;
    }
}

// The tempo and the bar of a song that was loaded go to the band. The bar only while the clock
// stands still, as on the page: a bar that changes under a loop that plays would move it
void Looping::take_clock(const band::Song &s)
{
    Held g(conductor_);  // after the lock of the loops, as everywhere
    Clock &clock = band_.clock();
    const bool tempo = s.tempo >= Clock::kSlowest && s.tempo <= Clock::kFastest && s.tempo != clock.tempo();
    if (tempo) {
        clock.set_tempo(s.tempo, now_);
    }
    // The beats in a bar only while the clock stands still, as set_beats() says, since the bars are
    // counted from beat 0 and loops that play would jump
    const bool beats = s.beats != clock.beats() && clock.set_beats(s.beats);
    if (tempo || beats) {
        band_.clock_kept();
        g.sent = true;
    }
}

void Looping::sets_due(uint16_t tracks)
{
    sets_due_ = sets_sent_ = told_ = 0;
    memset(set_tries_, 0, sizeof set_tries_);
    for (int i = 0; i < kPlaces; i++) {
        if ((tracks >> i & 1) && owner_[i].is == Owner::Is::Ready) {
            sets_due_ = static_cast<uint16_t>(sets_due_ | 1u << i);
            memcpy(due_id_[i], owner_[i].id, sizeof due_id_[i]);
        }
    }
}

// Up to about 240 values for a SID, which the band sends as SETTINGs of 56, paced as for a knob.
// Each track holds the lock of the band only for its own, and it is never held while the radio sends
void Looping::send_sets(int64_t now)
{
    const band::Sets &sets = songs_.sets();
    for (int i = 0; i < kPlaces; i++) {
        const uint16_t bit = static_cast<uint16_t>(1u << i);
        if (!((sets_due_ | sets_sent_) & bit)) {
            continue;
        }
        Held g(conductor_);
        if (sets_sent_ & bit) {
            const Conductor::Result r = band_.values_landed(i + 1, due_id_[i], set_era_[i]);
            if (r == Conductor::Result::Full || (r == Conductor::Result::Ok && !set_landed_[i])) {
                set_landed_[i] = r == Conductor::Result::Ok ? std::max<int64_t>(now, 1) : 0;
                continue;  // still on their way, or just arrived
            }
            if (r == Conductor::Result::Ok && now - set_landed_[i] < kSettledUs) {
                continue;
            }
            sets_sent_ = static_cast<uint16_t>(sets_sent_ & ~bit);
            if (r == Conductor::Result::Gone && set_tries_[i] < kSetTries) {
                sets_due_ = static_cast<uint16_t>(sets_due_ | bit);  // lost on the way: again, once it is back
                continue;
            }
            const band::Sets::Track &t = sets.track[i];
            settings_changes_ += (told_ & bit) && r == Conductor::Result::Ok && !band_.has_values(i + 1, due_id_[i], t.at, t.count);
            told_ = static_cast<uint16_t>(told_ & ~bit);
            continue;
        }
        const band::Sets::Track &t = sets.track[i];
        int sent = 0;
        uint32_t era = 0;
        const Conductor::Result r = band_.take_values(i + 1, due_id_[i], t.kind, t.at, t.count, now, sent, era);
        g.sent = sent > 0;
        if (r == Conductor::Result::Gone) {
            continue;  // away, or its list is not all in yet
        }
        sets_due_ = static_cast<uint16_t>(sets_due_ & ~bit);
        if (r == Conductor::Result::Ok) {  // else not for this one: another kind, another instrument
            sets_sent_ = static_cast<uint16_t>(sets_sent_ | bit);
            set_era_[i] = era;
            set_landed_[i] = 0;
            set_tries_[i]++;
        }
    }
}

const char *Looping::take_in(size_t size, const cJSON *way, int64_t now, const char *as, uint32_t copy)
{
    Json offer, left;
    if (const char *problem = open_song(size, now, offer)) {
        return problem;
    }
    cJSON *const body = cJSON_CreateObject();
    if (!body) {
        return "The board is out of memory. Try again";
    }
    cJSON_AddNumberToObject(body, "serial", songs_.serial());
    cJSON_AddItemToObject(body, "to", cJSON_CreateArray());
    const char *const problem = load_as(body, way, now, left, as, copy);
    cJSON_Delete(body);
    return problem;
}

// What opens a song, saves it or ends it says so to the list with set_open(), so that it is known
// after a restart, see bring_back(). Nothing else does: the song that was open may still be waited for
const char *Looping::shelf(const cJSON *body, int64_t now, Json &out)
{
    song_list::List &list = room_.songs;
    const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
    const auto is = [&](const char *s) { return cJSON_IsString(word) && strcmp(word->valuestring, s) == 0; };
    const auto text = [&](const char *key) -> const char * {
        const cJSON *const v = cJSON_GetObjectItemCaseSensitive(body, key);
        return cJSON_IsString(v) ? v->valuestring : nullptr;
    };
    const char *const name = text("name");
    const cJSON *const date = cJSON_GetObjectItemCaseSensitive(body, "date");
    const int64_t when = cJSON_IsNumber(date) && date->valuedouble >= 0 && date->valuedouble < 4e9 ? static_cast<int64_t>(date->valuedouble) : 0;
    const auto is_song = [&](const char *n, const char *song) { return n && song[0] && list.find(n) >= 0 && list.find(n) == list.find(song); };
    const auto open_is = [&](const char *n) { return is_song(n, name_); };
    const auto waited_for = [&](const char *n) { return back_.on && is_song(n, back_.name); };
    if (!list.loaded()) {
        return "The songs on the board are still being read. Try again in a moment";
    }
    if (is("save") || is("saveAs")) {
        const bool as_new = is("saveAs") || !name_[0];
        char to[song_list::kName];
        if (!(as_new ? name : name_)) {
            return "A song needs a name";
        }
        snprintf(to, sizeof to, "%s", as_new ? name : name_);
        if (const char *bad = song_list::List::bad_name(as_new ? name : name_)) {
            return bad;
        }
        if (as_new && list.find(to) >= 0) {
            return "There is a song of that name already";
        }
        char was[band::Song::kTitle];
        uint32_t changes, joined;
        {
            Held g(loops_);
            catch_up(now);
            joined = joined_;
            bool lost = false;
            missing([&](const char *) { lost = true; });
            if (lost && !as_new && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "without"))) {
                deliver();
                return "This song has loops of an instrument that are not here, so it was not saved. Save it under another name, or bring the instrument back and open the song again";
            }
            memcpy(was, songs_.title(), sizeof was);
            snprintf(songs_.title(), band::Song::kTitle, "%s", to);  // the file has the name
            changes = song_state();
            note_sounds();
            deliver();
        }
        const size_t size = write_song(when, now);
        const char *const problem = size ? list.save(to, songs_.written(), size, static_cast<uint32_t>(when), as_new) : nullptr;
        if (!size || problem) {
            {
                Held g(loops_);
                memcpy(songs_.title(), was, sizeof was);
            }
            return size ? problem : why_not_written();
        }
        list.set_open(to, sound_);
        Held g(loops_);
        back_.on = false;
        snprintf(name_, sizeof name_, "%s", to);
        saved_ = copied_ = changes;  // what changed while it was written is not saved
        dirty_ = joined != joined_;  // and so are the loops of an instrument that came meanwhile
        memset(gone_, 0, sizeof gone_);
        memset(left_, 0, sizeof left_);
        songs_.keep_sets();  // what the instruments were set to is the song now
        drop_own_copy();
        out.str("name", name_);
        return nullptr;
    }
    const cJSON *const copy = cJSON_GetObjectItemCaseSensitive(body, "copy");
    const int waits = !copy ? waiting_copy(0) : cJSON_IsNumber(copy) && copy->valuedouble >= 1 && copy->valuedouble <= UINT32_MAX
                                              ? waiting_copy(static_cast<uint32_t>(copy->valuedouble)) : -1;
    if (is("open") || is("recover")) {
        const bool open = is("open");
        size_t size = 0;
        const char *problem = open ? list.read(name ? name : "", songs_.file(), band::kMostFile, size)
                              : waits >= 0 && list.read_copy(waits, songs_.file(), band::kMostFile + song_json::Room::kMore, size)
                                  ? nullptr : "There is no copy to open";
        if (problem) {
            return problem;
        }
        char as[song_list::kName];
        snprintf(as, sizeof as, "%s", open ? list.entry(list.find(name)).name : list.copy(waits).name);
        if ((problem = take_in(size, body, now, as, open ? 0 : list.copy(waits).id))) {
            return problem;
        }
        if (!open) {  // a copy is not what is saved under the name
            std::fill_n(sound_, band::kTracks, song_list::List::kUnknown);
        }
        list.set_open(name_, sound_);
        out.str("name", name_).arr("missing");
        Held g(loops_);
        missing([&](const char *one) { out.str(nullptr, one); });
        out.end_arr();
        return nullptr;
    }
    if (is("new")) {
        bool was_unsaved;
        if (const char *problem = make_way(was_unsaved, body, now)) {
            return problem;
        }
        put_by(was_unsaved);
        list.set_open("");
        Held g(loops_);
        catch_up(now);
        looper_.clear_all(static_cast<uint64_t>(now_), *this);
        songs_.clear();  // what was still due goes nowhere now
        settle("", false);
        deliver();
        return nullptr;
    }
    if (is("rename")) {
        const bool open = open_is(name), waits_for = waited_for(name);
        const char *const to = text("to");
        if (const char *problem = list.rename(name ? name : "", to ? to : "")) {
            return problem;
        }
        if (open || waits_for) {
            list.set_open(to);
        }
        if (waits_for) {
            Held g(loops_);
            snprintf(back_.name, sizeof back_.name, "%s", to);
        }
        if (open) {
            Held g(loops_);
            const bool saved = !dirty_ && song_state() == saved_;
            snprintf(name_, sizeof name_, "%s", to);
            snprintf(songs_.title(), band::Song::kTitle, "%s", to);
            if (saved) {
                saved_ = copied_ = song_state();  // the name only, as it is kept
            }
        }
        return nullptr;
    }
    if (is("read")) {  // into song_file(), for a download
        return list.read(name ? name : "", songs_.file(), band::kMostFile, read_size_);
    }
    if (is("duplicate")) {
        char made[song_list::kName];
        if (const char *problem = list.duplicate(name ? name : "", made, songs_.file(), band::kMostFile)) {
            return problem;
        }
        out.str("name", made);
        return nullptr;
    }
    if (is("delete")) {
        const bool open = open_is(name), waits_for = waited_for(name);
        if (const char *problem = list.remove(name ? name : "")) {
            return problem;
        }
        if (open || waits_for) {
            list.set_open("");
        }
        if (waits_for) {
            Held g(loops_);
            back_.on = false;  // its loops are in no song now
        }
        if (open) {
            Held g(loops_);
            name_[0] = 0;
            songs_.title()[0] = 0;
        }
        no_room_ = false;  // until the next one has been tried
        return nullptr;
    }
    if (is("forget")) {
        if (waits >= 0) {
            list.drop_copy(waits);
            no_room_ = dropped_[waits] = false;
        }
        return nullptr;
    }
    return "That request makes no sense";
}

// A song without a name is in no file, so its loops, scenes and order are nowhere else. That goes
// for the loops that are back after a restart too, unless they are those of the song that was open.
// With nothing in it there is nothing to save. Under the lock
bool Looping::unsaved() const { return name_[0] ? dirty_ || song_state() != saved_ : has_content() && !is_back(); }

bool Looping::has_content() const
{
    if (songs_.song().scenes || songs_.song().entries) {
        return true;
    }
    if (content_at_ != looper_.changes()) {  // the page asks many times a second
        content_at_ = looper_.changes();
        content_ = false;
        for (int track = 0; track < band::kTracks && !content_; track++) {
            content_ = has_loops(track);
        }
    }
    return content_;
}

bool Looping::has_loops(int track) const
{
    bool has = false;
    for (int slot = 0; slot < band::kSlots && !has; slot++) {
        has = !looper_.pattern(track, slot).empty();
    }
    return has;
}

const char *Looping::why_not_written()
{
    Held g(loops_);
    return has_content() ? "This song is larger than a MIDI file of 512 KB, so it can not be written" : "This song has no notes yet";
}

// All that a MIDI file of the song holds, as a number that changes with it: the notes of every
// pattern, the past, tempo, beats, the settings of each track, the names of the instruments and
// the title. A tempo turned by a knob is no step of the past, and the notes of a round after its
// first are none either, but both go into the file. The loops an instrument brings along when it
// joins do not count, and neither does what goes with one that leaves, so that the song is saved
// again once it is back. load() sees when it brings others. Under the lock
uint32_t Looping::song_state() const
{
    uint32_t sum = 2166136261u;
    const auto add = [&](uint32_t n) { sum = (sum ^ n) * 16777619u; };
    add(looper_.changes() - brought_);
    add(looper_.song_steps() - past_brought_);
    add(renames_);
    add(static_cast<uint32_t>(tempo_));
    add(static_cast<uint32_t>(beats_));
    add(settings_changes_);  // the open pattern is left out: a song that plays changes it
    for (const char *c = songs_.title(); *c; c++) {
        add(static_cast<uint8_t>(*c));
    }
    return sum;
}

uint32_t Looping::settings_sum() const
{
    uint32_t sum = 2166136261u;
    for (int i = 0; i < band::kTracks; i++) {
        const band::Looper::Settings t = looper_.settings(i);
        sum = (sum ^ t.voices) * 16777619u;
        sum = (sum ^ static_cast<uint32_t>(t.early)) * 16777619u;
    }
    return sum;
}

// The others wait for Open or Throw away
void Looping::drop_own_copy()
{
    if (own_ >= 0) {
        room_.songs.drop_copy(own_);
        own_ = -1;
    }
}

void Looping::keep_copy(int64_t now)
{
    {
        Held g(loops_);
        if (sets_due_ | sets_sent_) {
            send_sets(std::max(now_, now));
        }
    }
    song_list::List &list = room_.songs;
    if (!list.loaded()) {
        if (now >= list_at_ && take_file()) {
            list_at_ = now + 5000000;
            if (list.load() && list.was_open() >= 0) {
                Held g(loops_);
                snprintf(back_.name, sizeof back_.name, "%s", list.entry(list.was_open()).name);
                back_.on = true;
            }
            give_file();
        }
        return;
    }
    if (back_.on && (!back_.known || back_.joined != joined_ || back_.same) && take_file()) {
        bring_back(now);
        give_file();
    }
    if (joined_ != sound_joined_ && take_file()) {
        keep_sounds();
        give_file();
    }
    if (now < copy_at_) {
        return;
    }
    uint32_t changes;
    {
        Held g(loops_);
        changes = song_state();
        if (!unsaved() || changes == copied_) {
            return;
        }
    }
    if (!take_file()) {
        return;  // the web server has it, next time
    }
    int place = free_copy();
    if (place < 0) {
        place = oldest_copy();
        if (warned_ != list.copy(place).id || now - warned_at_ < kCopyUs) {
            give_file();  // nobody has seen yet that it goes
            return;
        }
    }
    copy_at_ = now + kCopyUs;
    const size_t size = write_song(0, now);
    if (size && list.keep_copy(place, name_, songs_.written(), size)) {
        copied_ = changes;
        own_ = place;
        dropped_[place] = no_room_ = false;
        copy_size_ = size;
    } else {
        no_room_ = true;
    }
    give_file();
}

// One pattern at a time under the lock, so that a note waits for no more than one. The loops that
// instruments bring or take along come and go in the task that calls this, and what anybody else
// changes meanwhile is another song_state(), which ends all of it
void Looping::compare()
{
    uint32_t sum[band::kTracks] = {};
    for (int track = 0; track < band::kTracks; track++) {
        for (int slot = 0; slot < band::kSlots; slot++) {
            Held g(loops_);
            sum[track] = song_json::loops_sum(looper_.pattern(track, slot), slot, sum[track]);
        }
    }
    Held g(loops_);
    back_.joined = joined_;
    back_.same = true;
    for (int i = 0; i < band::kTracks; i++) {
        if (sum[i] && (sum[i] != back_.sum[i] || song_json::sound_of(looper_.settings(i)) != back_.sound[i])) {
            back_.same = false;
        }
    }
}

void Looping::bring_back(int64_t now)
{
    const auto read = [&] {
        size_t size = 0;
        return !room_.songs.read(back_.name, songs_.file(), band::kMostFile, size) && songs_.peek(size);
    };
    bool fresh = false;
    if (!back_.known) {
        if (!read()) {
            back_.on = false;
            return;
        }
        for (int i = 0; i < band::kTracks; i++) {
            back_.sum[i] = songs_.peeked_sum(i);
            const uint32_t sound = room_.songs.open_sound(i);
            back_.sound[i] = sound == song_list::List::kUnknown ? songs_.peeked_sound(i) : sound;
        }
        back_.known = fresh = true;
        back_.joined = joined_ - 1;
    }
    if (back_.joined != joined_) {
        compare();
    }
    // Under the lock. True if all loops are here, and nothing plays
    const auto look = [&] {
        catch_up(now);
        if (!back_.on || song_state() != started_) {
            back_.on = false;  // somebody has begun something else
            return false;
        }
        bool all = true;
        for (int i = 0; i < band::kTracks; i++) {
            all = all && (!back_.sum[i] || (i < kPlaces && owner_[i].is == Owner::Is::Ready && has_loops(i))) && !looper_.recording(i);
        }
        return all && back_.same && !looper_.clock().running();
    };
    {
        Held g(loops_);
        const bool all = look();
        deliver();
        if (!all) {
            return;
        }
    }
    if (!fresh && !read()) {  // the file was read long ago, and the room was used since
        back_.on = false;
        return;
    }
    Held g(loops_);
    if (look()) {
        songs_.take_song(looper_);
        take_clock(songs_.song());
        catch_up(now);
        snprintf(songs_.title(), band::Song::kTitle, "%s", back_.name);
        settle(back_.name, false);
    }
    deliver();
}

// Pattern by pattern into a copy, as store() does, and the file is made from that
size_t Looping::write_song(int64_t date, int64_t now)
{
    bool ready[kPlaces];
    uint8_t id[kPlaces][6];
    {
        Held g(loops_);
        catch_up(now);
        band::MidiReader::Instrument list[band::kTracks];
        const char *names[band::kTracks];
        instruments(list, names, now_);
        songs_.prepare(looper_, date, names, tempo_, beats_);
        for (int i = 0; i < kPlaces; i++) {
            ready[i] = owner_[i].is == Owner::Is::Ready;
            memcpy(id[i], owner_[i].id, sizeof id[i]);
        }
        deliver();
    }
    // What each instrument is set to now. One that has not told it keeps what the song had
    band::Sets &sets = songs_.sets_out();
    for (int i = 0; i < kPlaces; i++) {
        uint8_t kind = 0;
        Held g(conductor_);
        const int n = ready[i] ? band_.song_values(i + 1, id[i], kind, sets.track[i].at, band::kMostSet) : -1;
        if (n >= 0) {
            sets.track[i].kind = kind;
            sets.track[i].count = static_cast<uint16_t>(n);
        }
    }
    for (int track = 0; track < band::kTracks; track++) {
        for (int slot = 0; slot < band::kSlots; slot++) {
            Held g(loops_);
            songs_.copy(looper_, track, slot);
        }
    }
    return songs_.write();
}

size_t Looping::pattern(int track, int slot, uint8_t *out, size_t room)
{
    Held g(loops_);
    return loop_json::pattern(looper_, track, slot, out, room);
}

bool Looping::song(Json &j)
{
    const std::unique_ptr<band::Song> copy(new (std::nothrow) band::Song);  // 2 KB, too much for a stack
    if (!copy) {
        return false;
    }
    uint32_t changed;
    {
        Held g(loops_);
        *copy = songs_.song();
        changed = songs_.changed();
    }
    song_edit::json(j, *copy, changed);
    return true;
}

void Looping::patterns(Json &j)
{
    j.obj();
    {
        Held g(loops_);
        j.num("changed", looper_.changes()).num("beats", static_cast<int>(looper_.clock().ticks_in_bar() / band::kTicks));
    }
    j.arr("tracks");
    for (int track = 0; track < band::kTracks; track++) {
        loop_json::Filled f;
        {
            Held g(loops_);
            loop_json::filled(looper_, track, f);
        }
        loop_json::state(j, f);
    }
    j.end_arr().end_obj();
}

bool Looping::news(int64_t now)
{
    loop_json::View &v = room_.seen;  // of this task alone, and too large for its stack
    look(v, now);
    uint32_t sum = 2166136261u, notes = sum;
    const auto add = [&](uint32_t n) { sum = (sum ^ n) * 16777619u; };
    for (const auto &t : v.track) {
        add(static_cast<uint32_t>(t.state) | static_cast<uint32_t>(t.slot) << 8 | static_cast<uint32_t>(t.bars) << 16);
        add(static_cast<uint32_t>(t.mute | t.solo << 1 | t.taken << 2 | t.lost << 3 | t.ready << 4 | t.there << 5) | static_cast<uint32_t>(t.voices) << 8);
        notes = (notes ^ t.changed) * 16777619u;
        add(static_cast<uint32_t>(t.origin));
        add(static_cast<uint32_t>(t.lead | t.key << 8));
        add(static_cast<uint32_t>(t.early));
    }
    notes = (notes ^ v.patterns) * 16777619u;
    add(v.song.unsaved);
    add(static_cast<uint32_t>(v.past.undos | v.past.redos << 16));
    add(v.past.changes);  // the number of the song never changes without this one or an instrument that comes or goes
    add(static_cast<uint32_t>(v.first_key | v.stay << 1 | v.kept << 2 | v.metronome << 3 | v.lead_in << 8 | v.new_bars << 16));
    add(static_cast<uint32_t>(v.song.playing | v.song.entries << 1 | (v.song.entry & 0xFF) << 9 | (v.song.bars & 0x7FFF) << 17));
    add(v.song.sounds);
    add(static_cast<uint32_t>(v.song.missings));
    add(v.song.keeps);
    add(v.song.over);
    add(v.song.copies[0].id);
    add(v.song.copies[1].id);
    for (const char *c = v.song.title; *c; c++) {
        add(static_cast<uint8_t>(*c));
    }
    if (sum == shown_ && (notes == shown_notes_ || now - notes_at_ < kNotesUs)) {
        return false;
    }
    notes_at_ = notes == shown_notes_ ? notes_at_ : now;
    shown_ = sum;
    shown_notes_ = notes;
    return true;
}

// What is kept ---------------------------------------------------------------------------------

Looping::Options Looping::options() const
{
    return {looper_.lead_in, looper_.new_bars, looper_.start == Looper::Start::FirstKey, looper_.stay, looper_.metronome};
}

void Looping::set_options(const Options &o)
{
    looper_.lead_in = o.lead_in;
    looper_.new_bars = o.new_bars;
    looper_.start = o.first_key ? Looper::Start::FirstKey : Looper::Start::NextBar;
    looper_.stay = o.stay;
    looper_.metronome = o.metronome;
}

void Looping::keep(Files &files, int64_t now, bool at_once)
{
    if (!knows_options_ && !load_options(files)) {
        return;  // the files are not ready yet, so nothing was read and nothing can have changed
    }
    // Who leaves is stored before who comes is read, below: it can be the same one, at another
    // place. One that comes is Ready only after it was read, so these two rounds could also swap
    for (const bool leaving : {true, false}) {
        for (int i = 0; i < kPlaces; i++) {
            Owner &o = owner_[i];
            bool due = false, gone = false;
            {
                Held g(loops_);
                gone = o.is == Owner::Is::Leaving;
                if (gone == leaving && (gone || o.is == Owner::Is::Ready)) {
                    const Mark is = mark(i);
                    if (!(is == o.seen)) {
                        o.seen = is;
                        o.changed_at = now;
                        o.since = o.since ? o.since : now;
                    }
                    const bool late = now - o.changed_at >= kQuietUs || now - o.since >= kLatestUs;
                    due = o.whole && !(is == o.stored) && (gone || at_once || (late && now >= o.again_at));
                }
            }
            if (due && !store(i, files)) {
                o.again_at = now + kAgainUs;
            }
            if (gone && leaving) {
                Held g(loops_);
                now_ = std::max(now_, now);
                if (o.whole) {  // else what is kept of it is as it was
                    Gone *const before = std::find_if(gone_, gone_ + kPlaces, [&](const Gone &x) { return memcmp(x.id, o.id, sizeof x.id) == 0; });
                    Gone &g = before < gone_ + kPlaces ? *before : gone_[gone_at_++ % kPlaces];
                    memcpy(g.id, o.id, sizeof g.id);
                    g.sum = o.stored == mark(i) ? o.sum : 0;
                    g.loops = g.loops || has_loops(i);
                    memcpy(g.called, o.called, sizeof g.called);
                }
                const uint32_t was = looper_.changes(), past = looper_.song_steps();
                looper_.empty(i, static_cast<uint64_t>(now_), *this);
                brought_ += looper_.changes() - was;  // it takes along what it brought, and that changes no song either
                past_brought_ += looper_.song_steps() - past;
                outs_ = 0;  // there is nobody to hear it
                o = Owner();
            }
        }
    }
    for (int i = 0; i < kPlaces; i++) {
        bool wanted;
        {
            Held g(loops_);
            wanted = owner_[i].is == Owner::Is::Loading && !leaving(owner_[i].id);
        }
        if (wanted) {
            load(i, files);
        }
    }
    Options o;
    {
        Held g(loops_);
        o = options();
    }
    if (!(o == stored_options_) && now >= options_again_) {
        uint8_t *const f = room_.file;
        memcpy(f, "QLO3", 4);
        f[4] = o.lead_in;
        f[5] = o.new_bars;
        f[6] = o.first_key;
        f[7] = o.stay;
        f[8] = o.metronome;
        put32(f + 9, qsid::crc32(f, 9));
        kept_ = files.write(kPage, f, kOptionsSize);
        if (kept_) {
            stored_options_ = o;
        } else {
            options_again_ = now + kAgainUs;
        }
    }
}

// One pattern at a time, so that a note of a loop waits for no more than that
bool Looping::store(int track, Files &files)
{
    uint8_t *const f = room_.file;
    size_t size = kFileHead;
    Mark as_of;
    uint8_t count = 0;
    for (int slot = 0; slot < band::kSlots; slot++) {
        Held g(loops_);
        if (slot == 0) {
            as_of = mark(track);
            memset(f, 0, kFileHead);
            memcpy(f, "QLP1", 4);
            memcpy(f + 4, owner_[track].id, 6);
            f[10] = as_of.sound.channel;
            f[11] = as_of.sound.voices;
            put32(f + 12, static_cast<uint32_t>(as_of.sound.early));
        }
        const band::Pattern &p = looper_.pattern(track, slot);
        if (p.empty() && p.bars() == 1) {
            continue;
        }
        f[size] = static_cast<uint8_t>(slot);
        f[size + 1] = static_cast<uint8_t>(p.bars());
        f[size + 2] = static_cast<uint8_t>(p.count());
        f[size + 3] = static_cast<uint8_t>(p.count() >> 8);
        size += kPatternHead;
        for (int i = 0; i < p.count(); i++, size += band::kEventSize) {
            band::put_event(p.at(i), f + size);
        }
        count++;
    }
    f[16] = count;
    const uint32_t sum = qsid::crc32(f, size);
    put32(f + size, sum);
    const bool ok = files.write(owner_[track].id, f, size + kFileEnd);
    Held g(loops_);
    kept_ = ok;
    if (ok) {
        owner_[track].stored = as_of;
        owner_[track].sum = sum;
        owner_[track].since = 0;
    }
    return ok;
}

bool Looping::is_ours(const uint8_t *file, size_t size, const char *magic, size_t least)
{
    return size >= least && memcmp(file, magic, 4) == 0 && qsid::crc32(file, size - 4) == get32(file + size - 4);
}

// False while the files are not there yet
bool Looping::load_options(Files &files)
{
    size_t size = 0;
    const Files::Is is = files.read(kPage, room_.file, sizeof room_.file, size);
    if (is == Files::Is::NotYet) {
        return false;
    }
    Held g(loops_);
    knows_options_ = true;
    stored_options_ = options();
    kept_ = is != Files::Is::Broken;
    const uint8_t *const f = room_.file;
    // QLO2 and QLO1 of before had a count-in of 1 to 4 bars where the lead-in is now, and the
    // click of an instrument, which is gone. The metronome is off for them
    const bool now = size == kOptionsSize && is_ours(f, size, "QLO3", kOptionsSize) && f[8] <= 1;
    const bool two = size == kOptionsSize && is_ours(f, size, "QLO2", kOptionsSize) && f[8] <= band::kTracks;
    const bool before = size == kOptionsBefore && is_ours(f, size, "QLO1", kOptionsBefore);
    if (is == Files::Is::There && (now || two || before) && f[4] >= 1 && f[4] <= Looper::kMostLeadIn && f[5] <= band::kMaxPatternBars) {
        stored_options_ = {f[4], f[5], f[6] != 0, f[7] != 0, now && f[8] != 0};
        set_options(stored_options_);
    }
    return true;
}

// Anything can be in a file. What makes no sense ends it there, and what came before stays
void Looping::load(int track, Files &files)
{
    Owner &o = owner_[track];
    uint8_t id[6];
    {
        Held g(loops_);
        memcpy(id, o.id, sizeof id);
    }
    size_t size = 0;
    const Files::Is is = files.read(id, room_.file, sizeof room_.file, size);
    if (is == Files::Is::NotYet) {
        return;
    }
    const uint8_t *const f = room_.file;
    const bool good = is == Files::Is::There && is_ours(f, size, "QLP1", kFileHead + kFileEnd) && memcmp(f + 4, id, sizeof id) == 0;
    const size_t end = good ? size - kFileEnd : 0;
    size_t at = kFileHead;
    uint32_t loops = 0;  // song_json::loops_sum(), as far as store() writes them, in the order of their slots
    for (int n = good ? f[16] : 0; n > 0 && at + kPatternHead <= end; n--) {
        const int slot = f[at], bars = f[at + 1], events = f[at + 2] | f[at + 3] << 8;
        at += kPatternHead;
        if (slot >= band::kSlots || bars < 1 || bars > band::kMaxPatternBars || events > band::kMaxEvents ||
            static_cast<size_t>(events) * band::kEventSize > end - at) {
            break;
        }
        band::Pattern &p = room_.pattern;
        p.clear();
        p.set_bars(bars);
        for (int i = 0; i < events; i++, at += band::kEventSize) {
            band::Event e;
            if (band::get_event(f + at, e)) {
                p.insert(e);
            }
        }
        loops = song_json::loops_sum(p, slot, loops);
        Held g(loops_);
        if (o.is == Owner::Is::Loading) {
            const uint32_t was = looper_.changes();
            looper_.put(track, slot, p);
            brought_ += looper_.changes() - was;  // what an instrument brings along changes no song
        }
    }
    Held g(loops_);
    if (o.is != Owner::Is::Loading) {
        return;  // it has gone meanwhile. Whatever came in goes too, and is not stored
    }
    if (good) {
        Looper::Settings s;
        s.channel = f[10] & 15;
        s.voices = std::min<uint8_t>(f[11], band::Part::kSounding);
        s.early = static_cast<int32_t>(get32(f + 12));
        looper_.set(track, s, static_cast<uint64_t>(now_), *this);
    }
    o.sum = good ? get32(f + end) : 0;
    if (has_loops(track)) {
        joined_++;
        // As it was when it left while this song was open, or as the file of the song has them. Others
        // are in no song, or in another one
        Gone *const g = std::find_if(gone_, gone_ + kPlaces, [&](const Gone &x) { return x.sum && x.sum == o.sum && memcmp(x.id, id, sizeof id) == 0; });
        if (g < gone_ + kPlaces) {
            g->loops = false;
        } else if (left_[track] && left_[track] == loops) {
            left_[track] = 0;
        } else {
            dirty_ = true;
        }
    }
    o.is = Owner::Is::Ready;
    o.whole = true;
    o.stored = o.seen = mark(track);
}
