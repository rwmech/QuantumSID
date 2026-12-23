/*
 * lengths.cpp
 * Description: works out how long the tunes are, in the background, and keeps the results
 * Status: complete, tested on a PC by tests/board_test.cpp, not yet run on the board
 * Required: ESP-IDF 5.4, library.h, length.h, engine/tune_length.h, PSRAM
 *
 * Locks are taken in this order and never the other way round: g_turn, g_lock, the library's,
 * the storage's. None of them is held while a tune runs, apart from g_turn, which only hold()
 * waits for.
 *
 * g_mark says what is in work, for the case that it crashes the board: a song while it runs, and
 * the tune with song 0 from the first look at its files until its results are stored. Only what
 * holds g_turn sets it. It is empty while the work waits for a key, a demo or stand_back(), and
 * when there is nothing left to do.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "lengths.h"

#include <algorithm>
#include <atomic>
#include <string>

#include "board.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "library.h"
#include "midi.h"
#include "player.h"
#include "sound.h"
#include "storage.h"
#include "tune_length.h"

namespace lengths {
namespace {

const char *TAG = "lengths";

constexpr int64_t kMostWork = 60000000;  // us for one song, then it counts as not found
constexpr int64_t kMostWorkAsked = 300000000;  // the same if somebody asked for another try
constexpr uint32_t kMostWorkFile = 900000;  // ms for all songs of a tune
constexpr unsigned kEmulated = 900;      // seconds of a tune that are run at most. 1.2 MB of memory
constexpr uint32_t kSlice = 20000;       // C64 cycles between two looks at the clock
constexpr int64_t kBurst = 8000;         // us of work, and then
constexpr int kRestMs = 2;               // a rest, in which the idle task feeds the watchdog
constexpr int kPausedMs = 20;
constexpr int kIdleMs = 250;
constexpr int64_t kStandBack = 1000000;  // us
constexpr int64_t kSaveEvery = 300000000;  // us. Otherwise a tune is saved once it is left
constexpr int64_t kNoMemoryWait = 60000000;
constexpr int kCountAfter = 16;  // files. Counting the space reads the whole partition

// What to do next. The higher ranks interrupt the lower ones from kUrgent on.
enum Rank : uint8_t { kNothing, kOtherSongs, kFirstSongs, kLookUp, kUrgent, kChosen = kUrgent, kUploaded };
struct Job {
    uint32_t id = 0;
    int song = 0;
    Rank rank = kNothing;
    bool asked = false;  // for another try
};

struct Done {  // for measuring on the board
    uint32_t id;
    uint16_t song;
    Found found;
    uint32_t work_ms, ran_ms;
};

// Two tunes at a time, in PSRAM: the one that is worked on, and the last one somebody asked for
enum { kOwn, kAsked };

Lock g_turn;  // held during a turn, so that hold() can wait for its end
Lock g_lock;  // guards the records and what stats_json() reads
Record *g_record[2] = {};
uint32_t g_id[2] = {};
bool g_dirty = false;  // the own one has results that are not saved
int64_t g_saved_at = 0;
Job g_job;  // in work
Job g_crashed;  // was in work when the board crashed
bool g_settle = false;  // and that is not stored yet
std::atomic<bool> g_off{false};  // crashed too often
int g_unsaid = 0;  // files saved since g_files went up
std::atomic<uint32_t> g_files{0};
Done g_done[16] = {};
int g_done_count = 0;
bool g_paused = false;
std::atomic<int> g_holds{0};
std::atomic<int64_t> g_back_at{0};  // see stand_back()
TaskHandle_t g_task = nullptr;

// Only a turn touches these
qsid::TuneLengthScan g_scan;
uint8_t *g_area = nullptr;
uint8_t *g_file = nullptr;
uint32_t g_run_from = 0;
std::atomic<uint32_t> g_work_us{0};
int64_t g_not_before = 0;
struct Seen {
    uint32_t library, lengths, id;
    uint16_t song;
    bool operator==(const Seen &o) const
    {
        return library == o.library && lengths == o.lengths && id == o.id && song == o.song;
    }
} g_seen = {};

// A crash of another part of the board counts as well, because nobody can tell them apart
RTC_NOINIT_ATTR ScanMark g_mark;

void after_restart()
{
    bool crash = false;
    switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
    case ESP_RST_CPU_LOCKUP:
        crash = true;
        break;
    default:
        break;
    }
    g_settle = g_mark.restart(crash, g_crashed.id, g_crashed.song);
    if (g_settle) {
        ESP_LOGE(TAG, "the board crashed at tune %u song %d, which is left out now", unsigned(g_crashed.id),
                 g_crashed.song);
    }
    g_off = g_mark.too_many();
    if (g_off) {
        ESP_LOGE(TAG, "%u crashes, so no lengths are worked out until the next normal start", unsigned(g_mark.crashes));
    }
}

// With g_lock held --------------------------------------------------------------------

// Nobody works on a tune that is given up
Length in_words(Length l, uint8_t todo)
{
    if (todo & library::kGivenUp && l.how == Length::How::Wait) {
        l.how = Length::How::None;
    }
    return l;
}

// The list of tunes has the length of the first song, and what is left to do
void tell(uint32_t id, const Record &r, uint8_t more = 0)
{
    library::Tune t;
    if (!library::get(id, t)) {
        return;
    }
    const bool first = r.found[t.first - 1].waits();
    int left = 0;
    for (int i = 0; i < r.songs; i++) {
        left += r.found[i].waits();
    }
    if (g_off && left > 0) {
        more |= library::kGivenUp;  // only until the next start
    }
    const Length l = in_words(r.of(t.first), more);
    library::note(id, l, (first ? library::kFirst | (t.todo & library::kFresh) : 0) | (left > first ? library::kRest : 0) | more);
}

// Until a tune is deleted, somebody asks for it or the board starts again
void give_up(uint32_t id)
{
    library::Tune t;
    if (library::get(id, t)) {
        Length none;
        none.how = Length::How::None;
        library::note(id, none, t.todo | library::kGivenUp);
    }
}

void saved_one()
{
    if (++g_unsaid >= kCountAfter) {
        g_unsaid = 0;
        g_files++;
    }
}

void save_own()
{
    const uint32_t id = g_id[kOwn];
    if (g_dirty) {
        g_mark.set(id, 0);
    }
    if (g_dirty && library::save_beside(id, library::Beside::Found, pack_found(*g_record[kOwn]))) {
        saved_one();
    } else if (g_dirty && library::index_of(id) >= 0) {
        ESP_LOGW(TAG, "the lengths of tune %u could not be saved", unsigned(id));
        tell(id, *g_record[kOwn], library::kGivenUp);
        g_id[kOwn] = 0;
    }
    g_dirty = false;
    g_saved_at = esp_timer_get_time();
}

// Null if the tune is gone or cannot be read. For the scan there is take()
Record *open(uint32_t id, int where)
{
    if (!g_record[kOwn] || !g_record[kAsked] || id == 0) {
        return nullptr;
    }
    if (g_id[kOwn] == id) {
        return g_record[kOwn];
    }
    const bool have = g_id[kAsked] == id;
    if (have && where == kAsked) {
        return g_record[kAsked];
    }
    library::Tune t;
    if (!have && !library::identify(id, t)) {
        give_up(id);
        return nullptr;
    }
    Record &r = *g_record[where];
    g_id[where] = id;
    if (have) {
        r = *g_record[kAsked];
        g_id[kAsked] = 0;
        return &r;
    }
    r.size = t.size;
    r.crc = t.crc;
    r.songs = t.songs;
    const std::string found = library::load_beside(id, library::Beside::Found);
    if (!unpack_found(found, r) && !found.empty()) {
        ESP_LOGI(TAG, "tune %u is worked out again", unsigned(id));
    }
    unpack_typed(library::load_beside(id, library::Beside::Typed), r);
    if (!(t.todo & library::kGivenUp && t.length.there())) {  // else the list may know more than the files
        tell(id, r, t.todo & library::kGivenUp);
    }
    return &r;
}

// Within a turn -----------------------------------------------------------------------

// With g_lock held. Only this one opens the own record, and stores the one before it first
Record *take(uint32_t id, int where)
{
    if (where == kOwn && g_id[kOwn] != id) {
        save_own();
    }
    g_mark.set(id, 0);
    return open(id, where);
}

Seen look()
{
    Seen s = {library::serial(), library::length_serial(), 0, 0};
    player::chosen(s.id, s.song);
    return s;
}

bool is_fresh_first(const Job &job)
{
    library::Tune t;
    return library::get(job.id, t) && job.song == t.first && (t.todo & library::kFresh);
}

Job choose(const Seen &now)
{
    library::Tune t;
    if (const uint32_t id = library::waiting(library::kFresh | library::kFirst)) {
        if (library::get(id, t)) {
            return {id, t.first, kUploaded};
        }
    }
    if (now.id && library::get(now.id, t) && !(t.todo & library::kGivenUp)) {
        Guard g(g_lock);
        const Record *r = take(now.id, kAsked);
        const int song = now.song ? now.song : t.first;
        if (r && song <= r->songs && r->found[song - 1].waits()) {
            return {now.id, song, kChosen};
        }
    }
    if (const uint32_t id = library::waiting(library::kUnread)) {
        return {id, 0, kLookUp};
    }
    if (const uint32_t id = library::waiting(library::kFirst)) {
        if (library::get(id, t)) {
            return {id, t.first, kFirstSongs};
        }
    }
    return {library::waiting(library::kRest), 0, kOtherSongs};
}

// The song has its turn again later. What it took so far counts, or a tune could be started
// over and over. Another try has its own time.
void drop_job()
{
    Guard g(g_lock);
    if (g_work_us && g_job.id && g_id[kOwn] == g_job.id && !g_job.asked) {
        g_record[kOwn]->spend(g_work_us / 1000, kMostWorkFile);
        g_dirty = true;
        tell(g_job.id, *g_record[kOwn]);
    }
    g_job = {};
}

// Nothing to do, or nothing may be done
void rest()
{
    drop_job();
    g_seen = {};
    Guard g(g_lock);
    save_own();
    if (g_unsaid) {
        g_unsaid = 0;
        g_files++;
    }
    heap_caps_free(g_area);
    heap_caps_free(g_file);
    g_area = g_file = nullptr;
    g_mark.set(0, 0);
}

bool begin(Job job)
{
    const size_t size = qsid::TuneLengthScan::area_size(kEmulated);
    if (!g_area) {
        g_area = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
    }
    if (!g_file) {
        g_file = static_cast<uint8_t *>(heap_caps_malloc(library::kMaxFile, MALLOC_CAP_SPIRAM));
    }
    if (!g_area || !g_file) {
        ESP_LOGW(TAG, "no memory to work out lengths, trying again in a minute");
        g_not_before = esp_timer_get_time() + kNoMemoryWait;
        return false;
    }
    library::Tune t;
    Guard g(g_lock);
    Record *r = take(job.id, kOwn);
    if (!r || !library::get(job.id, t)) {
        return false;
    }
    if (job.song == 0) {
        job.song = r->next(t.first);
    }
    if (job.song == 0) {
        tell(job.id, *r);
        return false;
    }
    job.asked = r->found[job.song - 1].end == Found::Asked;
    const size_t length = library::load(job.id, g_file, library::kMaxFile);
    g_mark.set(job.id, job.song);
    if (length == 0 || !g_scan.begin(g_area, size, kEmulated, g_file, length, job.song)) {
        tell(job.id, *r, library::kGivenUp);
        return false;
    }
    g_job = job;
    g_run_from = run_time();
    g_work_us = 0;
    return true;
}

Found meaning(const qsid::TuneLength &l)
{
    Found f;
    f.ms = l.length_ms;
    switch (l.end) {
    case qsid::TUNE_LOOPS:
        f.end = l.rough ? Found::LoopsAbout : Found::Loops;
        f.loop_ms = l.loop_ms;
        break;
    case qsid::TUNE_STOPS:
        f.end = Found::Stops;
        break;
    case qsid::TUNE_NOT_FOUND:
        f.end = Found::NotFound;
        break;
    case qsid::TUNE_FAILED:
        f.end = Found::Failed;
        break;
    }
    const bool length = f.end == Found::Stops || (f.ms && f.loop_ms);
    if (f.end != Found::Failed && (!length || f.ms == 0)) {
        f = Found();
        f.end = Found::NotFound;
    }
    return f;
}

void finish(const Found &f, uint32_t ran_ms)
{
    const uint32_t work_ms = g_work_us / 1000;
    ESP_LOGI(TAG, "tune %u song %d: %s, %u.%u s long, %u ms of work for %u s of the tune", unsigned(g_job.id), g_job.song,
             end_name(f.end), unsigned(f.ms / 1000), unsigned(f.ms / 100 % 10), unsigned(work_ms), unsigned(ran_ms / 1000));
    Guard g(g_lock);
    g_done[g_done_count++ % 16] = {g_job.id, static_cast<uint16_t>(g_job.song), f, work_ms, ran_ms};
    if (Record *r = open(g_job.id, kOwn)) {
        r->found[g_job.song - 1] = f;
        if (!g_job.asked) {
            r->spend(work_ms, kMostWorkFile);
        }
        g_dirty = true;
        tell(g_job.id, *r);
        if (esp_timer_get_time() - g_saved_at > kSaveEvery) {
            save_own();
        }
    }
    g_mark.set(g_job.id, 0);  // the song is done, its tune not until it is stored
    g_job = {};
    g_seen = {};  // look for the next one
}

void work()
{
    g_mark.set(g_job.id, g_job.song);  // again, since the last turn may have been a pause
    const int64_t from = esp_timer_get_time();
    const uint32_t before = run_time() - g_run_from;  // up to the last rest
    int64_t spent = 0;
    bool done = false;
    while (!done && spent < kBurst) {
        done = g_scan.advance(kSlice);
        spent = esp_timer_get_time() - from;
    }
    g_work_us = before + static_cast<uint32_t>(spent);
    if (done) {
        finish(meaning(g_scan.result()), g_scan.result().emulated_ms);
    } else if (g_work_us > (g_job.asked ? kMostWorkAsked : kMostWork)) {
        Found f;
        f.end = Found::OutOfTime;
        finish(f, 0);
    }
}

// The song that was in work at the crash is not tried again. If it was the files of a tune, they
// are not touched before the next start.
void settle()
{
    Guard g(g_lock);
    g_settle = false;
    if (g_crashed.song < 1) {
        give_up(g_crashed.id);
        return;
    }
    Record *r = take(g_crashed.id, kOwn);
    if (r && g_crashed.song <= r->songs && r->found[g_crashed.song - 1].waits()) {
        r->found[g_crashed.song - 1].end = Found::Crashed;
        g_dirty = true;
        tell(g_crashed.id, *r);
        save_own();
    }
}

// Crashed too often. Only of() still reads what is known, when a tune is played or looked at.
// False once all are given up.
bool give_up_next()
{
    const uint32_t id = library::waiting(library::kUnread);
    if (id) {
        give_up(id);
    }
    return id != 0;
}

void task(void *)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(turn()));
    }
}

}  // namespace

int turn()
{
    Guard g(g_turn);
    if (g_holds > 0) {
        return kIdleMs;
    }
    g_paused = !midi::resting() || sound::playing_demo() >= 0 || esp_timer_get_time() < g_back_at;
    if (g_paused) {
        g_mark.set(0, 0);
        return kPausedMs;
    }
    if (!library::ready() || esp_timer_get_time() < g_not_before) {
        rest();
        return kIdleMs;
    }
    storage::count_if_tight(4 * kMaxLengthFile);  // a turn stores less than that
    if (g_settle) {
        settle();
        return kRestMs;
    }
    if (g_off) {
        if (give_up_next()) {
            return kRestMs;
        }
        rest();
        return kIdleMs;
    }
    const Seen now = look();
    if (!(now == g_seen)) {
        if (g_job.id && library::index_of(g_job.id) < 0) {
            drop_job();
        }
        const Job best = choose(now);
        if (g_job.id && best.rank >= kUrgent && !(best.id == g_job.id && best.song == g_job.song)) {
            const Rank present = is_fresh_first(g_job)                            ? kUploaded
                                 : g_job.id == now.id && g_job.song == now.song ? kChosen
                                                                                : kNothing;
            if (present < best.rank) {
                drop_job();
            }
        }
        if (!g_job.id) {
            if (!best.id) {
                rest();
                g_seen = look();
                return kIdleMs;
            }
            if (best.rank == kLookUp) {
                Guard records(g_lock);
                if (const Record *r = take(best.id, kOwn)) {
                    tell(best.id, *r);
                }
            } else {
                begin(best);
            }
            return kRestMs;  // g_seen stays as it is, so this goes on choosing until one has begun
        }
        g_seen = now;
    }
    if (!g_job.id) {
        return kIdleMs;
    }
    work();
    return kRestMs;
}

void start()
{
    after_restart();
    for (Record *&r : g_record) {
        if (!r) {
            r = static_cast<Record *>(heap_caps_calloc(1, sizeof(Record), MALLOC_CAP_SPIRAM));
        }
    }
    if (!g_record[kOwn] || !g_record[kAsked]) {
        ESP_LOGE(TAG, "no memory for the lengths of tunes");
        return;
    }
    xTaskCreatePinnedToCore(task, "lengths", 6144, nullptr, kPrioLengths, &g_task, kCoreWeb);
}

void stand_back() { g_back_at = esp_timer_get_time() + kStandBack; }

Length of(uint32_t id, int song)
{
    Guard g(g_lock);
    library::Tune t;
    Length l;
    l.how = Length::How::None;
    if (!library::get(id, t)) {
        return l;
    }
    const bool given_up = t.todo & library::kGivenUp;
    const bool have = g_id[kOwn] == id || g_id[kAsked] == id;
    // The list has the length of the first song of one that is given up, also if it could not be
    // stored. For what somebody typed for the others its files are read, unless the tune itself
    // cannot be: it would be read again each time.
    if (given_up && !g_off && song == t.first && t.length.there()) {
        l = t.length;
    } else if (const Record *r = have || !given_up || g_off || t.crc_known ? open(id, kAsked) : nullptr) {
        l = r->of(song);
    }
    return in_words(l, library::get(id, t) ? t.todo : 0);
}

const char *type(uint32_t id, int song, int seconds)
{
    storage::count_if_tight(2 * kMaxLengthFile);
    Guard g(g_lock);
    Record *r = open(id, kAsked);
    if (!r) {
        return "That tune is no longer in the library";
    }
    if (song < 1 || song > r->songs || seconds < 0 || seconds > kLongestTyped) {
        return "Enter a time from 0:01 to 60:00";
    }
    const char *const kNotSaved = "The length could not be saved. Is the storage full?";
    const uint16_t before = r->typed[song - 1];
    Found &found = r->found[song - 1];
    const uint8_t end = found.end;
    const bool again = seconds == 0 && (end == Found::OutOfTime || end == Found::Crashed);
    if (before == seconds && !again) {
        return nullptr;
    }
    if (again) {  // first, so that what was typed stays if this cannot be stored
        found.end = Found::Asked;
        if (!library::save_beside(id, library::Beside::Found, pack_found(*r))) {
            found.end = end;
            return kNotSaved;
        }
        saved_one();
    }
    const char *problem = nullptr;
    if (before != seconds) {
        r->typed[song - 1] = static_cast<uint16_t>(seconds);
        if (!library::save_beside(id, library::Beside::Typed, r->any_typed() ? pack_typed(*r) : "")) {
            r->typed[song - 1] = before;
            problem = kNotSaved;
        } else {
            saved_one();
        }
    }
    library::Tune t;
    const uint8_t given_up = library::get(id, t) && !again ? t.todo & library::kGivenUp : 0;
    // As in open(): the list may know more of the first song than r, and nothing changed for that one
    if (!(given_up && t.length.there() && (problem || song != t.first))) {
        tell(id, *r, given_up);
    }
    return problem;
}

Hold::Hold()
{
    g_holds++;
    Guard g(g_turn);  // the turn in progress ends first, after some 10 ms
    storage::count_if_tight(kMaxLengthFile);
    rest();
}

Hold::~Hold()
{
    {
        Guard g(g_lock);  // what was in the files may be gone by now
        g_id[kOwn] = g_id[kAsked] = 0;
    }
    if (!kept_) {
        g_holds--;
    }
}

bool songs_json(Json &j, uint32_t id)
{
    Guard g(g_lock);
    library::Tune t;
    const Record *r = library::get(id, t) ? open(id, kAsked) : nullptr;
    if (!r) {
        return false;
    }
    library::get(id, t);  // open() may have given it up
    j.obj().num("id", id).num("first", t.first).arr("songs");
    for (int song = 1; song <= r->songs; song++) {
        const Length l = in_words(r->of(song), t.todo), w = in_words(r->worked_out(song), t.todo);
        const uint8_t end = r->found[song - 1].end;  // these two can have another try
        const char *how = end == Found::OutOfTime ? "late" : end == Found::Crashed ? "crash" : how_name(w.how);
        j.arr().str(how_name(l.how)).num(l.ms).str(how).num(w.ms).end_arr();
    }
    j.end_arr().end_obj();
    return true;
}

void stats_json(Json &j, const char *key)
{
    // Tunes, not songs
    j.obj(key).num("waiting", library::how_many(library::kFirst | library::kRest));
    j.num("firstSongs", library::how_many(library::kFirst)).num("otherSongs", library::how_many(library::kRest));
    Guard g(g_lock);
    j.flag("paused", g_paused && g_job.id).num("id", g_job.id).num("song", g_job.song);
    j.flag("off", g_off).num("crashes", g_mark.crashes).num("crashedId", g_crashed.id).num("crashedSong", g_crashed.song);
    j.num("stackFree", g_task ? uxTaskGetStackHighWaterMark(g_task) : 0);  // bytes never used so far, also while it stored something
    j.num("workMs", g_job.id ? g_work_us / 1000 : 0).num("done", g_done_count);
    j.arr("last");  // the newest first
    for (int i = g_done_count - 1; i >= 0 && i >= g_done_count - 16; i--) {
        const Done &d = g_done[i % 16];
        j.obj().num("id", d.id).num("song", d.song).str("end", end_name(d.found.end)).num("ms", d.found.ms);
        j.num("loopMs", d.found.loop_ms).num("workMs", d.work_ms).num("ranMs", d.ran_ms).end_obj();
    }
    j.end_arr().end_obj();
}

uint32_t files_serial() { return g_files; }

uint32_t run_time()
{
    TaskStatus_t s = {};
    if (g_task) {
        vTaskGetInfo(g_task, &s, pdFALSE, eReady);  // eReady only keeps it from looking that up
    }
    return s.ulRunTimeCounter;
}

}  // namespace lengths
