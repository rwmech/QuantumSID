/*
 * conductor.cpp
 * Description: the main board's side of the band, see conductor.h
 * Status: complete for live playing, without loops. Tested on a PC by main_board/tests
 * Required: common/band_protocol.h. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "conductor.h"

#include <string.h>

#include <algorithm>
#include <iterator>

namespace {

constexpr int64_t ms(int64_t n) { return n * 1000; }

template <size_t N>
void copy_text(char (&to)[N], const char *from)
{
    strncpy(to, from, N - 1);
    to[N - 1] = 0;
}

}  // namespace

// Start and what is kept ---------------------------------------------------------------

uint16_t Conductor::random()  // only so that a board that restarts does not go on counting
{
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return static_cast<uint16_t>(seed_ >> 8);
}

void Conductor::begin(uint32_t band, uint32_t run, const char *name, const char *hotspot, uint8_t channel)
{
    band_ = band;
    seed_ = run ? run : 1;
    here_.run = run;
    here_.channel = channel;
    copy_text(here_.name, name);
    copy_text(here_.ssid, hotspot);
    to_all_ = band::Numbers(random());
    for (Unit &u : unit_) {
        u.numbers = band::Numbers(random());
    }
}

void Conductor::restore(const Kept &kept)
{
    if (kept.magic != Kept::kMagic) {
        return;
    }
    clock_.restore(kept.tempo, kept.beats);
    for (int i = 0; i < kPlaces; i++) {
        const auto &k = kept.unit[i];
        Unit &u = unit_[i];
        if (!k.used || find(k.id)) {
            continue;
        }
        u.used = true;
        u.kind = k.kind;
        u.abilities = k.abilities;
        memcpy(u.id, k.id, sizeof u.id);
        memcpy(u.name, k.name, sizeof u.name);
        u.name[sizeof u.name - 1] = 0;
    }
    chosen_ = at(kept.chosen) ? kept.chosen : 0;
}

void Conductor::keep(Kept &out) const
{
    out = Kept();
    out.magic = Kept::kMagic;
    out.band = band_;
    out.tempo = static_cast<uint16_t>(clock_.tempo());
    out.beats = static_cast<uint8_t>(clock_.beats());
    out.chosen = static_cast<uint8_t>(chosen_);
    for (int i = 0; i < kPlaces; i++) {
        const Unit &u = unit_[i];
        if (u.used) {
            out.unit[i].used = 1;
            out.unit[i].kind = u.kind;
            out.unit[i].abilities = u.abilities;
            memcpy(out.unit[i].id, u.id, sizeof u.id);
            memcpy(out.unit[i].name, u.name, sizeof u.name);
        }
    }
}

// Sending --------------------------------------------------------------------------------

bool Conductor::flies(const Unit &u, uint8_t type) const
{
    return std::find(u.flight, u.flight + u.flights, type) != u.flight + u.flights;
}

// The content is in its place already, see content()
bool Conductor::post(Unit &u, uint8_t type, size_t len, int64_t now)
{
    if (u.flights == kFlights) {
        return false;
    }
    const size_t n = band::encode_frame(type, band_, u.numbers.next(), content(), len, frame_);
    u.sent++;
    if (n == 0 || !radio_.send(u.id, frame_, n)) {
        u.lost++;
        return false;
    }
    if (u.flights == 0) {
        u.flight_at = now;
    }
    u.flight[u.flights++] = type;
    return true;
}

void Conductor::post_all(uint8_t type, size_t len)
{
    const size_t n = band::encode_frame(type, band_, to_all_.next(), content(), len, frame_);
    if (n) {
        radio_.send_all(frame_, n);
    }
}

void Conductor::sent(const uint8_t to[6], bool arrived, int64_t now)
{
    now_ = now;
    Unit *const u = find(to);
    if (!u || u->flights == 0) {
        return;
    }
    const uint8_t type = u->flight[0];
    u->flights--;
    memmove(u->flight, u->flight + 1, static_cast<size_t>(u->flights));
    u->flight_at = now;
    u->lost += !arrived;
    landed(*u, type, arrived, now);
    pump(*u, now);
}

void Conductor::landed(Unit &u, uint8_t type, bool arrived, int64_t now)
{
    switch (type) {
    case band::MSG_MIDI:
        u.keys.sent(arrived);
        break;
    case band::MSG_KEYBOARD:
        u.tell_keyboard = u.tell_keyboard || (!arrived && place_of(u) == chosen_);
        break;
    case band::MSG_TUNE:
        u.order = u.order && !arrived;
        break;
    case band::MSG_SETTING: {
        Row *const rows = rows_.row[&u - unit_];
        for (int i = 0; i < u.flyers && !arrived; i++) {
            Row &r = rows[u.flying[i]];
            if (r.kind == band::SETTING_PRESS) {
                r.presses += now - u.pressed_at < kPressUs;
            } else {
                r.dirty = true;
                r.held_until = now + kHoldUs;
            }
            if (r.dirty || r.presses) {
                soil(u, u.flying[i]);
            }
            u.values_at = now + kRetryUs;
        }
        u.flyers = 0;
        break;
    }
    default:
        break;
    }
}

// Sends what is to be sent to one unit, the keys first
void Conductor::pump(Unit &u, int64_t now)
{
    using namespace band;
    if (!u.used || !u.here) {
        return;
    }
    if (u.tell_keyboard && now >= u.tell_at && !flies(u, MSG_KEYBOARD)) {
        // In front of the keys, because the unit loads its knobs for this keyboard with it
        u.tell_at = now + kRetryUs;
        u.tell_keyboard = !post(u, MSG_KEYBOARD, encode(keyboard_, content()), now);
    }
    if (u.flights < kFlights && !flies(u, MSG_MIDI) && u.keys.due(now)) {
        Midi m;
        u.keys.make(now, m);
        if (!post(u, MSG_MIDI, encode(m, content()), now)) {
            u.keys.sent(false);
        }
    }
    if (u.order && now > u.order_until) {
        u.order = false;
    }
    if (u.order && now >= u.order_at && !flies(u, MSG_TUNE)) {
        u.order_at = now + kRetryUs;
        post(u, MSG_TUNE, encode(u.order_is, content()), now);
    }
    if (u.dirty && u.flights < kFlights && now >= u.values_at && !flies(u, MSG_SETTING)) {
        send_values(u, now);
    }
    if (u.asking && now >= u.ask_at) {
        u.asks++;
        u.ask_at = now + (u.asks % kMostAsks ? kAskUs : kRestUs);
        post(u, MSG_SETTINGS, encode(SettingsAsk{u.have}, content()), now);
    }
    if (now >= u.ping_at && !flies(u, MSG_PING)) {
        u.ping_at = now + ms(kPingEveryMs);
        Ping p = {};
        p.number = ++u.ping;
        p.sent_us = static_cast<uint64_t>(now);
        p.clock_us = static_cast<uint64_t>(now + shared_);
        post(u, MSG_PING, encode(p, content()), now);
    }
}

void Conductor::tick(int64_t now)
{
    using namespace band;
    now_ = now;
    if (now >= here_at_) {
        here_at_ = now + ms(kHereEveryMs);
        here_.flags = free_place(0) ? HERE_HAS_ROOM : 0;
        post_all(MSG_HERE, encode(here_, content()));
    }
    if (clock_.due(now)) {
        post_all(MSG_BEAT, encode(clock_.message(now, shared_), content()));
        clock_.said(now);
    }
    for (Unit &u : unit_) {
        if (!u.used || !u.here) {
            continue;
        }
        if (now - u.heard > ms(kUnitGoneMs)) {
            leaves(u);
            continue;
        }
        if (u.flights && now - u.flight_at > kFlightUs) {  // the radio has forgotten to tell
            while (u.flights) {
                u.lost++;
                landed(u, u.flight[--u.flights], false, now);
            }
        }
        if (u.holding) {
            settle(u, now);
        }
        pump(u, now);
    }
    for (Found &f : found_) {
        f.used = f.used && now - f.heard < ms(kUnitGoneMs);
    }
}

// Finding each other -----------------------------------------------------------------------

Conductor::Unit *Conductor::find(const uint8_t id[6])
{
    for (Unit &u : unit_) {
        if (u.used && memcmp(u.id, id, sizeof u.id) == 0) {
            return &u;
        }
    }
    return nullptr;
}

int Conductor::free_place(int wanted) const
{
    if (wanted >= 1 && wanted <= kPlaces && !unit_[wanted - 1].used) {
        return wanted;
    }
    for (int i = 0; i < kPlaces; i++) {
        if (!unit_[i].used) {
            return i + 1;
        }
    }
    return 0;
}

void Conductor::received(const uint8_t from[6], const uint8_t *data, size_t len, int64_t now)
{
    using namespace band;
    now_ = now;
    Frame f;
    const Bad bad = decode_frame(data, len, f);
    if (bad != Bad::Nothing) {
        bad_ += bad != Bad::Magic;  // that is somebody else's
        return;
    }
    if (f.type == MSG_HELLO) {
        hello(from, f, now);
        return;
    }
    if (f.band != band_) {
        return;  // of the band next door
    }
    Unit *const u = find(from);
    if (!u) {
        // It believes to be in this band. Somebody took it out, or this board forgot
        if (may_answer(now)) {
            const size_t size = encode(Bye{BYE_UNKNOWN}, content());
            radio_.send(from, frame_, encode_frame(MSG_BYE, band_, random(), content(), size, frame_));
        }
        return;
    }
    if (!u->arrivals.take(f.seq)) {
        return;
    }
    if (!u->here) {
        // It was out of reach, or somebody said BYE in its name. Only with HELLO both start afresh
        if (f.type != MSG_BYE && now - u->answered >= kAwayEvery) {
            u->answered = now;
            u->flights = 0;
            post(*u, MSG_BYE, encode(Bye{BYE_UNKNOWN}, content()), now);
        }
        return;
    }
    if (f.type == MSG_BYE) {
        Bye bye;
        if (decode(f.content, f.len, bye)) {
            leaves(*u);
        }
        return;
    }
    u->heard = now;
    bool good = true;
    switch (f.type) {
    case MSG_PING: {
        Ping p;
        good = decode(f.content, f.len, p);
        if (good && p.answer) {
            pong(*u, p, now);
        }
        break;
    }
    case MSG_SETTINGS: {
        SettingsPage page;
        good = !is_settings_ask(f.content, f.len) && decode(f.content, f.len, page);
        if (good) {
            settings_page(*u, page, now);
        }
        break;
    }
    case MSG_CHANGED: {
        Values v;
        good = decode(f.content, f.len, v);
        if (good) {
            values(*u, v, now);
        }
        break;
    }
    case MSG_TUNE_STATE: {
        TuneState t;
        good = decode(f.content, f.len, t);
        if (good) {
            u->tune = t;
            u->tune_at = now;
            u->knows_tune = true;
            news_++;
        }
        break;
    }
    default:
        break;  // from a later version
    }
    bad_ += !good;
    pump(*u, now);
}

void Conductor::hello(const uint8_t from[6], const band::Frame &f, int64_t now)
{
    band::Hello h;
    if (!band::decode(f.content, f.len, h) || memcmp(h.id, from, sizeof h.id) != 0) {
        bad_++;
        return;
    }
    if (f.band != band::kNoBand && f.band != band_) {
        return;
    }
    if (Unit *const u = find(from)) {
        u->arrivals.restart();
        u->arrivals.take(f.seq);
        changes_ += u->kind != h.kind || u->abilities != h.abilities || strcmp(u->name, h.name) != 0;
        u->kind = h.kind;
        u->abilities = h.abilities;
        u->ip = h.ip;
        memcpy(u->fw, h.fw, sizeof u->fw);
        memcpy(u->name, h.name, sizeof u->name);
        u->heard = now;
        arrives(*u, now);
        return;
    }
    // Not one of ours. Shown on the page until it is quiet, or somebody adds it
    Found *place = nullptr;
    for (Found &one : found_) {
        if (one.used && memcmp(one.hello.id, from, sizeof h.id) == 0) {
            place = &one;
            break;
        }
        // Else one that is free, or the one that was not heard for the longest time
        if (!place || (place->used && (!one.used || one.heard < place->heard))) {
            place = &one;
        }
    }
    if (!place->used || memcmp(place->hello.id, from, sizeof h.id) != 0) {
        news_++;
        place->numbers = band::Numbers(random());
    }
    place->used = true;
    place->hello = h;
    place->heard = now;
    if (!may_answer(now)) {
        return;  // it asks again
    }
    const band::Welcome later = {0, static_cast<uint64_t>(now + shared_), static_cast<uint16_t>(clock_.tempo()),
                                 static_cast<uint8_t>(clock_.beats())};
    const size_t size = band::encode(later, content());
    radio_.send(from, frame_,
                band::encode_frame(band::MSG_WELCOME, band_, place->numbers.next(), content(), size, frame_));
}

bool Conductor::may_answer(int64_t now)
{
    const int64_t more = (now - answers_at_) / kAnswerEvery;
    if (more >= kMostAnswers) {
        answers_ = kMostAnswers;
        answers_at_ = now;
    } else if (more > 0) {
        answers_ = std::min(answers_ + static_cast<int>(more), kMostAnswers);
        answers_at_ += more * kAnswerEvery;
    }
    if (answers_ == 0) {
        return false;
    }
    answers_--;
    return true;
}

void Conductor::welcome(Unit &u, int64_t now)
{
    const band::Welcome w = {static_cast<uint8_t>(place_of(u)), static_cast<uint64_t>(now + shared_),
                             static_cast<uint16_t>(clock_.tempo()), static_cast<uint8_t>(clock_.beats())};
    post(u, band::MSG_WELCOME, band::encode(w, content()), now);  // if it gets lost, the unit asks again
}

// It has joined, come back or started again. Whatever was known about it may have changed.
void Conductor::arrives(Unit &u, int64_t now)
{
    news_++;
    if (!u.here) {
        u.here = true;  // what is in flight stays: how that went is still to come
        u.keys = band::KeySender();
        u.keys.let_go();
        u.worst_us = 0;
        memset(u.played_at, 0, sizeof u.played_at);
    }
    u.knows_notes = u.knows_tune = false;
    u.order = false;
    u.dirty = u.holding = false;
    u.have = u.total = 0;
    u.flyers = 0;
    u.list = 0;
    u.asks = 0;
    u.ask_at = now;
    u.asking = u.abilities & band::CAN_SETTINGS;
    u.ping_at = now;
    welcome(u, now);
    u.tell_keyboard = place_of(u) == chosen_;
    u.tell_at = now;
    pump(u, now);
}

void Conductor::leaves(Unit &u)
{
    news_++;
    u.here = false;
    u.flights = 0;
    u.keys = band::KeySender();
    u.knows_tune = u.order = u.dirty = u.holding = u.asking = u.tell_keyboard = false;
    u.delay_us = 0;
    if (place_of(u) == chosen_) {
        memset(owned_, 0, sizeof owned_);
    }
}

// What units tell ---------------------------------------------------------------------------

void Conductor::pong(Unit &u, const band::Ping &p, int64_t now)
{
    uint32_t way;
    if (p.number == u.ping && band::delay_of(p, static_cast<uint64_t>(now), way)) {
        u.delay_us = u.delay_us ? (u.delay_us * 7 + way) / 8 : way;
        u.worst_us = std::max(u.worst_us, way);
    }
    for (int i = 0; i < kPlayers; i++) {
        if (p.played >> i & 1) {
            u.played_at[i] = now;
        }
    }
    // What came from here has had its light already
    if (u.knows_notes && u.notes != p.notes && (p.played & ~band::PLAYED_RADIO)) {
        lights_ |= 1 << (place_of(u) - 1);
    }
    u.knows_notes = true;
    u.notes = p.notes;
}

Conductor::Row *Conductor::row(Unit &u, uint16_t number)
{
    for (int i = 0; i < u.have; i++) {
        if (u.number[i] == number) {
            return &rows_.row[&u - unit_][i];
        }
    }
    return nullptr;
}

void Conductor::soil(Unit &u, int row)
{
    const uint16_t at = static_cast<uint16_t>(row);
    u.first_dirty = u.dirty ? std::min(u.first_dirty, at) : at;
    u.last_dirty = u.dirty ? std::max(u.last_dirty, at) : at;
    u.dirty = true;
}

void Conductor::settings_page(Unit &u, const band::SettingsPage &page, int64_t now)
{
    if (!u.asking || page.first != u.have) {
        return;  // one we had, or nobody asked for
    }
    if (u.have && page.total != u.total) {  // it has another list by now
        u.have = 0;
        u.ask_at = now;
        return;
    }
    u.total = page.total;
    const int most = std::min<int>(u.total, kMostRows);
    Row *const rows = rows_.row[&u - unit_];
    if (u.have == 0) {
        std::fill(std::begin(u.fixed), std::end(u.fixed), static_cast<int16_t>(-1));
    }
    for (int i = 0; i < page.count && u.have < most; i++) {
        const band::SettingRow &in = page.row[i];
        if (in.number < std::size(u.fixed) && u.fixed[in.number] < 0) {
            u.fixed[in.number] = static_cast<int16_t>(u.have);
        }
        u.number[u.have] = in.number;
        Row &r = rows[u.have++];
        r = Row();
        r.number = in.number;
        r.kind = in.kind;
        r.low = in.low;
        r.steps = static_cast<uint16_t>(std::clamp(in.high - in.low, 0, band::kFullValue));
        r.value = std::min(in.value, r.steps);
        memcpy(r.name, in.name, sizeof r.name);
        r.name[sizeof r.name - 1] = 0;
    }
    if (u.have >= most) {
        u.asking = false;
        u.list = u.have ? ++lists_ : 0;
        news_++;
    } else if (page.count) {
        u.asks = 0;
        u.ask_at = now;
    }
}

void Conductor::values(Unit &u, const band::Values &v, int64_t now)
{
    for (int i = 0; i < v.count; i++) {
        Row *const r = row(u, v.at[i].number);
        if (!r || r->kind == band::SETTING_PRESS || r->kind == band::SETTING_LEVEL) {
            continue;
        }
        const uint16_t value = std::min(v.at[i].value, r->steps);
        if (now < r->held_until) {
            // It answers to one of our earlier messages. A knob that is being turned must not
            // see an old value, or it would have to be picked up again
            r->told = value;
            r->has_told = u.holding = true;
        } else if (value != r->value) {
            r->value = value;
            r->changed_at = now;
            u.changed_at = now;
            news_++;
        }
    }
    if (!u.list || v.count < 2) {
        return;
    }
    Row *const rows = rows_.row[&u - unit_];
    int recent = 0;
    for (int i = 0; i < u.have; i++) {
        recent += rows[i].changed_at && now - rows[i].changed_at < kShowUs;
    }
    if (recent > kMostChanged) {  // a whole other sound: the page better asks for everything
        u.list = ++lists_;
        for (int i = 0; i < u.have; i++) {
            rows[i].changed_at = 0;
        }
    }
}

// What the unit told while ours was under way counts once that has settled
void Conductor::settle(Unit &u, int64_t now)
{
    u.holding = false;
    Row *const rows = rows_.row[&u - unit_];
    for (int i = 0; i < u.have; i++) {
        Row &r = rows[i];
        if (!r.has_told) {
            continue;
        }
        if (now < r.held_until) {
            u.holding = true;
            continue;
        }
        r.has_told = false;
        if (r.value != r.told) {
            r.value = r.told;
            r.changed_at = now;
            u.changed_at = now;
            news_++;
        }
    }
}

// Settings ------------------------------------------------------------------------------------

void Conductor::send_values(Unit &u, int64_t now)
{
    band::Values v = {};
    const int last = u.last_dirty;
    u.dirty = false;
    u.flyers = 0;
    Row *const rows = rows_.row[&u - unit_];
    for (int i = u.first_dirty; i <= last && i < u.have; i++) {
        Row &r = rows[i];
        if (!r.dirty && !r.presses) {
            continue;
        }
        if (v.count == band::kMaxValues) {
            soil(u, i);
            soil(u, last);
            break;
        }
        v.at[v.count].number = r.number;
        v.at[v.count++].value = r.presses ? 1 : r.value;
        u.flying[u.flyers++] = static_cast<uint16_t>(i);
        r.dirty = false;
        r.presses -= r.presses > 0;
        if (r.presses) {
            soil(u, i);
        }
    }
    u.values_at = now + kValuesEvery;
    if (v.count && !post(u, band::MSG_SETTING, band::encode(v, content()), now)) {
        landed(u, band::MSG_SETTING, false, now);
    }
}

void Conductor::set(const uint8_t unit[6], uint16_t setting, uint16_t value)
{
    Unit *const u = find(unit);
    Row *const r = u && u->here ? row(*u, setting) : nullptr;
    if (!r) {
        return;
    }
    if (r->kind == band::SETTING_PRESS) {
        r->presses += r->presses < 8;
        u->pressed_at = now_;
    } else {
        r->value = std::min(value, r->steps);
        r->dirty = true;
        r->has_told = false;
        r->held_until = now_ + kHoldUs;
        r->changed_at = now_;
        u->changed_at = now_;
        news_++;
    }
    soil(*u, static_cast<int>(r - rows_.row[u - unit_]));
    pump(*u, now_);
}

bool Conductor::about(const uint8_t unit[6], uint16_t setting, Setting &s)
{
    Unit *const u = find(unit);
    const Row *const r = u && u->here ? row(*u, setting) : nullptr;
    if (!r) {
        return false;
    }
    s = {r->kind, r->steps, r->value};
    return true;
}

Conductor::Result Conductor::change(int place, uint16_t setting, int value, int64_t now)
{
    now_ = now;
    Unit *const u = at(place);
    if (!u) {
        return Result::NoUnit;
    }
    if (!u->here) {
        return Result::Gone;
    }
    const Row *const r = row(*u, setting);
    if (!r || value < 0 || value > r->steps) {
        return Result::Refused;
    }
    set(u->id, setting, static_cast<uint16_t>(value));
    return Result::Ok;
}

const Conductor::Row *Conductor::settings(int place, int &count, uint32_t &list, uint8_t *id) const
{
    if (place < 1 || place > kPlaces || !unit_[place - 1].used || !unit_[place - 1].list) {
        return nullptr;
    }
    count = unit_[place - 1].have;
    list = unit_[place - 1].list;
    if (id) {
        memcpy(id, unit_[place - 1].id, 6);
    }
    return rows_.row[place - 1];
}

// The keyboard -----------------------------------------------------------------------------------

void Conductor::keyboard(const band::Keyboard &k, int64_t now)
{
    now_ = now;
    keyboard_ = k;
    if (Unit *const u = at(chosen_)) {
        u->tell_keyboard = true;
        u->tell_at = now;
        pump(*u, now);
    }
}

void Conductor::key(const uint8_t *msg, size_t len, int64_t now)
{
    now_ = now;
    const uint8_t status = len ? msg[0] : 0;
    if (status < 0x80 || status >= 0xf0) {
        return;  // clock, active sensing and other system messages
    }
    const uint8_t d1 = len > 1 ? msg[1] & 127 : 0;
    const uint8_t d2 = len > 2 ? msg[2] & 127 : 0;
    const uint8_t kind = status & 0xf0;
    const uint8_t channel = status & 15;
    const uint8_t bit = static_cast<uint8_t>(1 << (d1 & 7));
    const bool used = knobs_.feed(status, d1, d2, *this);
    if (kind == 0x80 || (kind == 0x90 && d2 == 0)) {
        // Only the unit that has its start gets the end, also if the key is a knob by now
        if (!owned(channel, d1)) {
            return;
        }
        owned_[channel][d1 >> 3] &= static_cast<uint8_t>(~bit);
    } else if (used) {
        return;
    }
    Unit *const u = at(chosen_);
    if (!u || !u->here) {
        return;
    }
    if (kind == 0x90 && d2) {
        owned_[channel][d1 >> 3] |= bit;
        lights_ |= 1 << (chosen_ - 1);
    }
    u->keys.add(msg, len, now);
    pump(*u, now);
}

void Conductor::let_go(int64_t now)
{
    now_ = now;
    memset(owned_, 0, sizeof owned_);
    knobs_.released(*this);
    Unit *const u = at(chosen_);
    if (u && u->here) {
        u->keys.let_go();
        pump(*u, now);
    }
}

bool Conductor::is(int place, const uint8_t id[6]) const
{
    return place >= 1 && place <= kPlaces && unit_[place - 1].used && memcmp(unit_[place - 1].id, id, 6) == 0;
}

bool Conductor::playing(int64_t now) const
{
    return std::any_of(std::begin(unit_), std::end(unit_), [&](const Unit &u) {
        return u.used && u.here && ((u.knows_tune && u.tune.phase == band::TUNE_PLAYING) ||
            std::any_of(u.played_at, u.played_at + kPlayers, [&](int64_t at) { return at && now - at < kPlayingUs; }));
    }) || (chosen_here() && keys_held());
}

bool Conductor::anybody_here() const
{
    return std::any_of(std::begin(unit_), std::end(unit_), [](const Unit &u) { return u.used && u.here; });
}

bool Conductor::keys_held() const { return chosen_ && unit_[chosen_ - 1].keys.holding(); }

// Choosing, joining, leaving ------------------------------------------------------------------------

Conductor::Result Conductor::choose(int place, int64_t now)
{
    now_ = now;
    Unit *const next = at(place);
    if (!next) {
        return Result::NoUnit;
    }
    if (place == chosen_) {
        return Result::Ok;
    }
    Unit *const before = at(chosen_);
    memset(owned_, 0, sizeof owned_);
    chosen_ = place;
    changes_++;
    news_++;
    if (before && before->here) {
        before->tell_keyboard = false;
        before->keys.let_go();
        pump(*before, now);
    }
    next->tell_keyboard = true;
    next->tell_at = now;
    pump(*next, now);
    return Result::Ok;
}

// The next one that is there
void Conductor::step(int by, int64_t now)
{
    const int from = chosen_ ? chosen_ - 1 : by > 0 ? kPlaces - 1 : 0;
    for (int i = 1; i <= kPlaces; i++) {
        const int n = (from + (by > 0 ? i : kPlaces - i)) % kPlaces;
        if (unit_[n].used && unit_[n].here) {
            choose(n + 1, now);
            return;
        }
    }
}

Conductor::Result Conductor::add(const uint8_t id[6], int64_t now)
{
    now_ = now;
    for (Found &f : found_) {
        if (!f.used || memcmp(f.hello.id, id, sizeof f.hello.id) != 0) {
            continue;
        }
        const int place = free_place(f.hello.place);
        if (!place) {
            return Result::Full;
        }
        Unit &u = unit_[place - 1];
        u = Unit();
        u.used = true;
        memcpy(u.id, f.hello.id, sizeof u.id);
        u.kind = f.hello.kind;
        u.abilities = f.hello.abilities;
        u.ip = f.hello.ip;
        memcpy(u.fw, f.hello.fw, sizeof u.fw);
        memcpy(u.name, f.hello.name, sizeof u.name);
        u.numbers = f.numbers;
        u.heard = now;
        f.used = false;
        chosen_ = chosen_ ? chosen_ : place;
        changes_++;
        arrives(u, now);
        return Result::Ok;
    }
    return Result::NoUnit;
}

Conductor::Result Conductor::forget(int place, int64_t now)
{
    now_ = now;
    Unit *const u = at(place);
    if (!u) {
        return Result::NoUnit;
    }
    if (u->here) {
        const size_t size = band::encode(band::Bye{band::BYE_REMOVED}, content());
        radio_.send(u->id, frame_,
                    band::encode_frame(band::MSG_BYE, band_, u->numbers.next(), content(), size, frame_));
    }
    leaves(*u);
    *u = Unit();
    u->numbers = band::Numbers(random());
    chosen_ = chosen_ == place ? 0 : chosen_;
    changes_++;
    return Result::Ok;
}

// Tunes, clock, everything off --------------------------------------------------------------------------

Conductor::Result Conductor::tune(int place, TuneAction what, int64_t now)
{
    now_ = now;
    Unit *const u = at(place);
    if (!u) {
        return Result::NoUnit;
    }
    if (!u->here) {
        return Result::Gone;
    }
    if (!(u->abilities & band::CAN_TUNES)) {
        return Result::Refused;
    }
    const uint8_t phase = u->knows_tune ? u->tune.phase : static_cast<uint8_t>(band::TUNE_NONE);
    band::Tune t = {};
    t.action = what == TuneAction::Stop     ? band::TUNE_STOP
               : phase == band::TUNE_PAUSED ? band::TUNE_RESUME
               : phase == band::TUNE_NONE   ? band::TUNE_PLAY
                                            : band::TUNE_PAUSE;
    u->order = true;
    u->order_is = t;
    u->order_at = now;
    u->order_until = now + kTuneUs;
    pump(*u, now);
    return Result::Ok;
}

void Conductor::press(const knobs::Knob &k)
{
    news_++;
    using knobs::Target;
    const Unit *const u = find(k.unit);
    const int place = u ? place_of(*u) : 0;  // 0 is refused
    switch (k.target) {
    case Target::Unit: choose(place, now_); break;
    case Target::NextUnit: step(1, now_); break;
    case Target::PreviousUnit: step(-1, now_); break;
    case Target::Tune: tune(place, TuneAction::Toggle, now_); break;
    case Target::TuneStop: tune(place, TuneAction::Stop, now_); break;
    case Target::Tap:
        clock_.tap(now_);
        changes_++;
        break;
    case Target::Run:
        if (clock_.running()) {
            clock_.stop();
        } else {
            clock_.run(now_);
        }
        break;
    case Target::Stop: clock_.stop(); break;
    default: break;
    }
}

void Conductor::set_tempo(int tempo)
{
    clock_.set_tempo(tempo * 100, now_);
    changes_++;
    news_++;
}

void Conductor::panic(int64_t now)
{
    now_ = now;
    memset(owned_, 0, sizeof owned_);
    for (Unit &u : unit_) {
        if (!u.used || !u.here) {
            continue;
        }
        u.keys.let_go();
        for (uint8_t channel = 0; channel < 16; channel++) {
            const uint8_t off[3] = {static_cast<uint8_t>(0xb0 | channel), 120, 0};
            u.keys.add(off, sizeof off, now);
        }
        if (u.abilities & band::CAN_TUNES) {
            tune(place_of(u), TuneAction::Stop, now);
        }
        pump(u, now);
    }
}

// For the page ------------------------------------------------------------------------------

Conductor::Shown Conductor::shown(int64_t now) const
{
    int64_t start = 0;
    const uint32_t beat = clock_.running() ? clock_.beat(now, start) : 0;
    return {clock_.running(), now >= start, beat, clock_.beats()};
}

uint8_t Conductor::take_notes()
{
    const uint8_t n = lights_;
    lights_ = 0;
    return n;
}

int Conductor::figures(Figures out[kPlaces]) const
{
    int n = 0;
    for (const Unit &u : unit_) {
        if (u.used) {
            out[n++] = {static_cast<uint8_t>(place_of(u)), u.sent, u.lost, u.arrivals.lost(), u.arrivals.repeated(),
                        u.delay_us, u.worst_us};
        }
    }
    return n;
}

void Conductor::view(View &out, int64_t now) const
{
    out = View();
    for (int i = 0; i < kPlaces; i++) {
        const Unit &u = unit_[i];
        View::Unit &v = out.unit[i];
        if (!u.used) {
            continue;
        }
        v.place = static_cast<uint8_t>(i + 1);
        v.here = u.here;
        memcpy(v.id, u.id, sizeof v.id);
        v.kind = u.kind;
        memcpy(v.fw, u.fw, sizeof v.fw);
        v.ip = u.ip;
        memcpy(v.name, u.name, sizeof v.name);
        for (int k = 0; k < kPlayers; k++) {
            v.played |= (u.here && u.played_at[k] && now - u.played_at[k] < 1000000) << k;
        }
        v.list = u.list;
        v.knows_tune = u.knows_tune;
        v.tune = u.tune;
        if (u.tune.phase == band::TUNE_PLAYING) {
            v.tune.position_ms += static_cast<uint32_t>((now - u.tune_at) / 1000);
        }
        const Row *const rows = rows_.row[i];
        for (size_t n = 0; u.list && n < std::size(v.fixed); n++) {
            if (u.fixed[n] >= 0) {
                const Row &s = rows[u.fixed[n]];
                v.fixed[n] = {true, s.low, s.steps, s.value};
            }
        }
        const bool fresh = u.list && u.changed_at && now - u.changed_at < kShowUs;
        for (int r = 0; fresh && r < u.have; r++) {
            const Row &s = rows[r];
            if (s.changed_at && now - s.changed_at < kShowUs && v.changed < kMostChanged) {
                v.change[v.changed].number = s.number;
                v.change[v.changed++].value = s.value;
            }
        }
    }
    for (const Found &f : found_) {
        if (f.used) {
            View::Found &to = out.found[out.found_count++];
            memcpy(to.id, f.hello.id, sizeof to.id);
            to.kind = f.hello.kind;
            memcpy(to.fw, f.hello.fw, sizeof to.fw);
            memcpy(to.name, f.hello.name, sizeof to.name);
        }
    }
    out.chosen = static_cast<uint8_t>(chosen_);
    out.full = free_place(0) == 0;
    out.running = clock_.running();
    out.tempo = clock_.tempo();
    out.beats = clock_.beats();
    if (out.running) {
        int64_t start;
        out.beat = clock_.beat(now, start);
        out.beat_us = static_cast<int32_t>(now - start);
    }
}
