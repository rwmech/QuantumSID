/*
 * conductor.cpp
 * Description: the main board's side of the band, see conductor.h
 * Status: complete. Tested on a PC by main_board/tests
 * Required: conductor.h. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "conductor.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <iterator>

#include "band_renew.h"

namespace {

constexpr int64_t ms(int64_t n) { return n * 1000; }
constexpr int64_t kLateUs = ms(100);  // KeySender leaves out the start of a note that is older
constexpr uint8_t kNobody[6] = {};
// A HELLO that ends with the name is from firmware before 2026-12-20. It knows no INVITE, and
// after a BYE it goes on asking
constexpr size_t kHelloBefore = 21 + band::kNameSize - 1;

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

void Conductor::begin(uint32_t band, uint32_t run, const uint8_t address[6], const char *name, const char *hotspot,
                      uint8_t channel)
{
    memcpy(address_, address, sizeof address_);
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

void Conductor::restore(const Kept &kept, const More &more)
{
    if (kept.magic != Kept::kMagic) {
        return;
    }
    const bool both = more.magic == More::kMagic;
    clock_.restore(kept.tempo, kept.beats);
    for (int i = 0; i < kPlaces; i++) {
        const auto &k = kept.unit[i];
        const auto *const m = both && memcmp(more.unit[i].id, k.id, sizeof k.id) == 0 ? &more.unit[i] : nullptr;
        Unit &u = unit_[i];
        if (memcmp(k.id, kNobody, sizeof kNobody) == 0 || find(k.id) || !(k.used || (m && m->as))) {
            continue;
        }
        // In the band with older firmware since, which keeps no More, then that counts
        const int as = !m ? kUsed : k.used && !(m->as & kElsewhere) ? m->as & ~kOut : m->as;
        u.used = true;
        u.kind = k.kind;
        u.abilities = k.abilities;
        memcpy(u.id, k.id, sizeof u.id);
        memcpy(u.name, k.name, sizeof u.name);
        u.name[sizeof u.name - 1] = 0;
        u.elsewhere = as & kElsewhere;
        u.always = !(as & kOnce);
        u.out = (as & kOut) || u.elsewhere || !u.always;
        u.been = !(as & kNew);
        u.late = !u.been;
        if (m) {
            memcpy(u.called, m->called, sizeof u.called);
            u.called[sizeof u.called - 1] = 0;
        }
    }
    for (Unit &u : unit_) {  // now that all the others have theirs
        if (u.used && !u.called[0]) {
            call_by_kind(u);
        }
    }
    chosen_ = kept.chosen >= 1 && kept.chosen <= kPlaces && unit_[kept.chosen - 1].used ? kept.chosen : 0;
    for (int i = 0; both && i < kMostRemoved; i++) {
        const uint8_t *const id = more.removed[i];
        if (memcmp(id, kNobody, sizeof kNobody) != 0 && !find(id) && !removed(id)) {
            removed_[i].used = true;
            memcpy(removed_[i].id, id, sizeof removed_[i].id);
        }
    }
}

void Conductor::keep(Kept &out, More &more) const
{
    out = Kept();
    more = More();
    more.magic = More::kMagic;
    out.magic = Kept::kMagic;
    out.band = band_;
    out.tempo = static_cast<uint16_t>(clock_.tempo());
    out.beats = static_cast<uint8_t>(clock_.beats());
    out.chosen = static_cast<uint8_t>(chosen_);
    for (int i = 0; i < kPlaces; i++) {
        const Unit &u = unit_[i];
        if (u.used) {
            out.unit[i].used = !ghost(u);
            more.unit[i].as = static_cast<uint8_t>(kUsed | (u.out ? kOut : 0) | (u.elsewhere ? kElsewhere : 0) |
                                                   (u.been ? 0 : kNew) | (u.always ? 0 : kOnce));
            memcpy(more.unit[i].id, u.id, sizeof u.id);
            memcpy(more.unit[i].called, u.called, sizeof u.called);
            out.unit[i].kind = u.kind;
            out.unit[i].abilities = u.abilities;
            memcpy(out.unit[i].id, u.id, sizeof u.id);
            memcpy(out.unit[i].name, u.name, sizeof u.name);
        }
    }
    for (int i = 0; i < kMostRemoved; i++) {
        if (removed_[i].used) {
            memcpy(more.removed[i], removed_[i].id, sizeof more.removed[i]);
        }
    }
}

// Sending --------------------------------------------------------------------------------

bool Conductor::flies(const Unit &u, uint8_t type) const
{
    return std::find(u.flight + u.dead, u.flight + u.flights, type) != u.flight + u.flights;
}

// The content is in its place already, see content()
namespace {

// What comes from the port of a unit plays here as one more device
struct PortOut : band::KeyReceiver::Out {
    PortOut(Conductor &c, int d, int64_t now) : c(c), d(d), now(now) {}
    // Played now, as it is here. Its age only counts for the looper, which will want the time
    void midi(const uint8_t msg[3], uint16_t) override { c.key(d, msg, 3, now); }
    void rest() override { c.let_go(d, now); }
    void gone() override { c.let_go(d, now); }
    Conductor &c;
    int d;
    int64_t now;
};

}  // namespace

bool Conductor::post(Unit &u, uint8_t type, size_t len, int64_t now)
{
    if (!room(u, now)) {
        return false;
    }
    const uint16_t number = u.numbers.next();
    const size_t n = band::encode_frame(type, band_, number, content(), len, frame_);
    u.sent++;
    if (n == 0 || !radio_.send(u.id, frame_, n)) {
        u.lost++;
        return false;
    }
    if (u.flights == u.dead) {
        u.flight_at = now;
    }
    u.flight[u.flights] = type;
    u.flight_number[u.flights++] = number;
    return true;
}

void Conductor::post_all(uint8_t type, size_t len)
{
    const size_t n = band::encode_frame(type, band_, to_all_.next(), content(), len, frame_);
    if (n) {
        radio_.send_all(frame_, n);
    }
}

void Conductor::drop_oldest(Unit &u, int n)
{
    n = std::max(std::min(n, u.flights), 0);
    u.flights -= n;
    memmove(u.flight, u.flight + n, static_cast<size_t>(u.flights));
    memmove(u.flight_number, u.flight_number + n, static_cast<size_t>(u.flights) * sizeof u.flight_number[0]);
    u.dead = std::max(u.dead - n, 0);
}

void Conductor::lose_flights(Unit &u, int64_t now)
{
    while (u.flights > u.dead) {
        u.lost++;
        landed(u, u.flight[--u.flights], false, now);
    }
}

int Conductor::flying(const uint8_t id[6]) const
{
    int n = 0;
    for (const Unit &u : unit_) {
        n += u.used && (!id || memcmp(u.id, id, 6) == 0) ? u.flights : 0;
    }
    return n;
}

// What is not sent yet is not sent at all. What is in the air already stays on the books as
// given up, so that its word, which comes later, is known by its number and taken for nothing.
// A word that never comes stays until the next one comes, which shows that it was skipped
void Conductor::give_up(Unit &u, bool land, int64_t now)
{
    const int waiting = std::min(radio_.forget(u.id), u.flights - u.dead);
    const int keep = u.flights - waiting;
    for (int i = u.flights - 1; i >= u.dead; i--) {
        u.lost += land;
        if (land) {
            landed(u, u.flight[i], false, now);
        }
    }
    u.flights = u.dead = keep;
    drop_oldest(u, u.dead - kFlights);  // the oldest of them are the least likely to come
}

void Conductor::radio_lost(int64_t now)
{
    now_ = now;
    for (Unit &u : unit_) {
        if (u.used) {  // as when the radio forgets to tell, in tick()
            lose_flights(u, now);
        }
        u.flights = u.dead = 0;  // a radio that stops tells nothing more
    }
}

// The word on each message comes in the order they were sent, with its number. One that has
// none before it never comes: band_radio always gives one, but the Conductor does not count on it
void Conductor::sent(const uint8_t to[6], uint16_t number, bool arrived, int64_t now)
{
    now_ = now;
    Unit *const u = find(to);
    if (!u) {
        return;
    }
    int k = 0;
    while (k < u->flights && u->flight_number[k] != number) {
        k++;
    }
    if (k == u->flights) {
        return;  // given up so long ago that it is off the books, or never ours
    }
    if (k < u->dead) {
        drop_oldest(*u, k + 1);  // late, and given up already
        return;
    }
    drop_oldest(*u, u->dead);
    while (u->flights > 1 && u->flight_number[0] != number) {
        const uint8_t skipped = u->flight[0];
        drop_oldest(*u, 1);
        u->lost++;
        landed(*u, skipped, false, now);
    }
    const uint8_t type = u->flight[0];
    drop_oldest(*u, 1);
    u->flight_at = now;
    u->lost += !arrived;
    if (!arrived && !u->failures) {
        u->failing_since = now;
    }
    u->pause_until = now + (devices_of(place_of(*u)) ? kBadPauseChosen : kBadPause);
    landed(*u, type, arrived, now);
    u->failures = arrived ? 0 : std::min(u->failures + 1, kBad);
    pump(*u, now);
}

void Conductor::landed(Unit &u, uint8_t type, bool arrived, int64_t now)
{
    switch (type) {
    case band::MSG_MIDI:
        u.keys.sent(arrived);
        if (arrived) {
            u.given = false;
            missed_some(u, now);
            u.sure_at = now;
        } else {
            u.failed_at = u.keys_at;
            if (u.given) {  // KeySender sends no start of a note again
                give(u, now, u.given_before);
            }
        }
        break;
    case band::MSG_KEYBOARD:
        u.tell_keyboard = u.tell_keyboard || (!arrived && place_of(u) == chosen_);
        break;
    case band::MSG_TUNE:
        u.order = u.order && !arrived;
        break;
    case band::MSG_WELCOME:
        u.tell_welcome = u.tell_welcome || !arrived;
        if (arrived) {
            u.port_told = kPortUnknown;  // it is told again after each WELCOME
            tell_skin(u, now);           // and so is the skin
        }
        if (arrived && u.fresh) {
            u.fresh = false;
            u.sure_at = now;
            if (played(u)) {
                give(u, now, now);
                u.given = true;
                u.given_before = now;
            }
        }
        break;
    case band::MSG_INVITE:
        u.invited = u.invited || arrived;
        break;
    case band::MSG_PORT:
        if (arrived && u.port_told != u.port_flying) {
            if (u.port_flying == band::PORT_KEEP) {
                unplug_port(u, now);  // it keeps it to itself now
            }
            u.port_told = u.port_flying;
        }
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
    if (u.tell_welcome && now >= u.welcome_at && room(u, now) && !flies(u, MSG_WELCOME)) {
        welcome(u, now);
    }
    const uint8_t use = port_use(u);
    const bool can = u.abilities & band::CAN_PORT;  // one without it would not know the message
    if (can && !u.fresh && use != u.port_told && now >= u.port_at && room(u, now) && !flies(u, MSG_PORT)) {
        u.port_flying = use;
        u.port_at = now + kRetryUs;  // also when the radio here refuses it, as for TUNE
        post(u, MSG_PORT, encode(Port{use}, content()), now);
    }
    if (u.tell_keyboard && now >= u.tell_at && room(u, now) && !flies(u, MSG_KEYBOARD)) {
        // In front of the keys, because the unit loads its knobs for this keyboard with it
        u.tell_at = now + kRetryUs;
        u.tell_keyboard = !post(u, MSG_KEYBOARD, encode(device_[0], content()), now);
    }
    if (!u.fresh && room(u, now) && !flies(u, MSG_MIDI) && u.keys.due(now)) {
        Midi m;
        u.keys_at = now;
        u.keys.make(now, m);
        if (!post(u, MSG_MIDI, encode(m, content()), now)) {
            landed(u, MSG_MIDI, false, now);
        }
    }
    if (u.order && now > u.order_until) {
        u.order = false;
    }
    if (u.order && now >= u.order_at && room(u, now) && !flies(u, MSG_TUNE)) {
        u.order_at = now + kRetryUs;
        post(u, MSG_TUNE, encode(u.order_is, content()), now);
    }
    if (u.skin_due && u.skin_tries >= kSkinTries) {
        u.skin_due = false;  // it does not answer. The next WELCOME or change tries again
    }
    if (u.skin_due && (u.abilities & CAN_SKIN) && !u.fresh && now >= u.skin_at && room(u, now) &&
        !flies(u, MSG_SETTING)) {
        Values v = {};
        v.count = 1;
        v.at[0].number = SET_SKIN;
        v.at[0].value = skin_;
        u.flyers = 0;  // none of the rows is in this one
        // A try also when the radio here refuses it, so that it waits and is not tried for ever
        u.skin_tries++;
        u.skin_at = now + kSkinAgainUs;
        post(u, MSG_SETTING, encode(v, content()), now);
    }
    if (u.dirty && room(u, now) && now >= u.values_at && !flies(u, MSG_SETTING)) {
        send_values(u, now);
    }
    if (u.asking && now >= u.ask_at && room(u, now)) {
        u.asks++;
        u.ask_at = now + (u.asks % kMostAsks ? kAskUs : kRestUs);
        post(u, MSG_SETTINGS, encode(SettingsAsk{static_cast<uint16_t>(u.have + u.skipped)}, content()), now);
    }
    if (now >= u.ping_at && room(u, now) && !flies(u, MSG_PING)) {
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
    if (moving_ && now - moving_at_ >= kMovedUs) {
        moving_ = 0;
    }
    if (now >= here_at_) {
        here_at_ = now + (moving_ && now - moving_at_ < kMoveUs ? kMoveEvery : ms(kHereEveryMs));
        here_.flags = free_place(0) ? HERE_HAS_ROOM : 0;
        post_all(MSG_HERE, encode(here_, content()));
    }
    if (now >= call_at_) {
        calls_ -= calls_ > 0;
        call_at_ = now + (calls_ ? kCallAgain : ms(kCallEveryMs));
        Call call = {};
        copy_text(call.ssid, here_.ssid);
        post_all(MSG_CALL, encode(call, content()));
    }
    if (clock_.due(now)) {
        post_all(MSG_BEAT, encode(clock_.message(now, shared_), content()));
        clock_.said(now);
    }
    for (Unit &u : unit_) {
        if (!u.used) {
            continue;
        }
        if (u.here && now - u.heard > ms(kUnitGoneMs)) {
            leaves(u);
            continue;
        }
        if (u.flights > u.dead && now - u.flight_at > kFlightUs) {  // the radio has forgotten to tell
            give_up(u, true, now);
        }
        if (!u.here) {
            expect(u, now);
            continue;
        }
        if (u.holding) {
            settle(u, now);
        }
        pump(u, now);
    }
    for (int d = 1; d < kDevices; d++) {
        if (homed_[d]) {
            PortOut out(*this, d, now);
            port_keys_[d].tick(now, out);
        }
    }
    choose_the_only_one(now);
    for (Found &f : found_) {
        const bool quiet = now - f.heard >= (f.free ? kFreeUs : ms(kUnitGoneMs));
        news_ += f.used && quiet;
        f.used = f.used && !quiet;
    }
    for (Removed &r : removed_) {
        if (r.used && now < r.tell_until && now >= r.tell_at) {
            tell_removed(r, now);
        }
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
    for (const bool off : {true, false}) {  // the place of one that is not in the band, better of one that is off
        for (int i = 0; i < kPlaces; i++) {
            if (ghost(unit_[i]) && !(off && unit_[i].free_at)) {
                return i + 1;
            }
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
    if (Removed *const r = u ? nullptr : removed(from)) {
        if (f.type == MSG_BYE) {
            r->used = false;  // it has left by itself
            changes_++;
        } else if (now >= r->tell_at) {
            tell_removed(*r, now);
        }
        return;
    }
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
    Bye bye = {};
    if (f.type == MSG_BYE && decode(f.content, f.len, bye) && bye.reason == BYE_ELSEWHERE) {
        if (u->here) {
            leaves(*u);
            u->heard = 0;
        }
        changes_ += !u->elsewhere;
        news_++;
        u->out = u->elsewhere = true;
        u->late = false;
        u->come_until = u->free_at = 0;
        return;
    }
    if (!u->here) {
        // It was out of reach, or somebody said BYE in its name. Only with HELLO both start afresh
        if (f.type != MSG_BYE && now - u->answered >= kAwayEvery) {
            u->answered = now;
            give_up(*u, false, now);
            post(*u, MSG_BYE, encode(Bye{ghost(*u) && !u->always ? BYE_REMOVED : BYE_UNKNOWN}, content()), now);
        }
        return;
    }
    if (f.type == MSG_BYE) {
        if (decode(f.content, f.len, bye)) {
            leaves(*u);
            u->heard = 0;  // it was not lost
        }
        return;
    }
    heard(*u, now);
    u->last_number = f.seq;
    u->knows_last = true;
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
        good = decode(f.content, f.len, v, true);
        if (good) {
            values(*u, v, now);
        }
        break;
    }
    case MSG_KEYBOARD: {
        Keyboard k;
        good = decode(f.content, f.len, k);
        if (good) {
            port_keyboard(*u, k, now);
        }
        break;
    }
    case MSG_MIDI: {
        Midi m;
        good = decode(f.content, f.len, m);
        if (good) {
            port_keys(*u, m, now);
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
    if (h.flags & band::HELLO_FREE) {
        if (f.band == band::kNoBand) {
            free_unit(h, now);
        }
        return;
    }
    if (f.band != band::kNoBand && f.band != band_) {
        return;
    }
    const bool before = f.len <= kHelloBefore;
    if (Removed *const r = removed(from)) {
        // It has not heard that it was taken out. An older one says the same when it has
        if (h.place && !(before && now >= r->tell_until)) {
            if (now >= r->tell_at) {
                tell_removed(*r, now);
            }
            return;
        }
        r->used = false;  // somebody has chosen this band on its own page, or may as well have
        changes_++;
    }
    Unit *const u = find(from);
    // One that always comes back is let in, whoever said meanwhile that it was free
    if (u && ghost(*u) && h.place && !(u->always && f.band == band_)) {
        // It was to stay until one of us restarts. This board has, and it has not noticed
        if (now - u->answered >= kAwayEvery) {
            u->answered = now;
            give_up(*u, false, now);
            if (before) {
                post(*u, band::MSG_WELCOME, not_now(now), now);
            } else {
                post(*u, band::MSG_BYE, band::encode(band::Bye{band::BYE_REMOVED}, content()), now);
            }
        }
        if (before) {  // that would not stop it. It is shown as one that wants to join
            news_ += !u->asks_at;
            u->asks_at = now;
        }
        return;
    }
    if (u) {
        u->arrivals.restart();
        u->arrivals.take(f.seq);
        changes_ += u->kind != h.kind || u->abilities != h.abilities || strcmp(u->name, h.name) != 0;
        if (!(h.abilities & band::CAN_PORT)) {
            unplug_port(*u, now);  // another firmware, without a port: its device goes, and its place is free
        }
        u->kind = h.kind;
        u->abilities = h.abilities;
        u->ip = h.ip;
        memcpy(u->fw, h.fw, sizeof u->fw);
        memcpy(u->name, h.name, sizeof u->name);
        heard(*u, now);
        // One that has started again holds no keys, also if that took it no time
        const uint16_t ahead = static_cast<uint16_t>(f.seq - u->last_number);
        u->fresh = u->fresh || !u->here || !u->knows_last || ahead > kContinues;  // 0: it came twice
        u->last_number = f.seq;
        u->knows_last = true;
        arrives(*u, now);
        return;
    }
    found(h, false, now);
    if (!may_answer(now)) {
        return;  // it asks again
    }
    const size_t size = not_now(now);
    for (Found &one : found_) {
        if (one.used && memcmp(one.hello.id, from, sizeof h.id) == 0) {
            radio_.send(from, frame_,
                        band::encode_frame(band::MSG_WELCOME, band_, one.numbers.next(), content(), size, frame_));
        }
    }
}

size_t Conductor::not_now(int64_t now)
{
    band::Welcome later = {};
    later.clock = static_cast<uint64_t>(now + shared_);
    later.tempo = static_cast<uint16_t>(clock_.tempo());
    later.beats_in_bar = static_cast<uint8_t>(clock_.beats());
    return band::encode(later, content());
}

// Not one of ours. Shown on the page until it is quiet, or somebody adds it
void Conductor::found(const band::Hello &h, bool free, int64_t now)
{
    Found *place = nullptr;
    for (Found &one : found_) {
        if (one.used && memcmp(one.hello.id, h.id, sizeof h.id) == 0) {
            place = &one;
            break;
        }
        // Else one that is free, or the one that was not heard for the longest time
        if (!place || (place->used && (!one.used || one.heard < place->heard))) {
            place = &one;
        }
    }
    const bool known = place->used && memcmp(place->hello.id, h.id, sizeof h.id) == 0;
    if (!known || place->free != free) {
        // Anybody can make up any number of them, and each would push another one off the list
        if (!new_.take(now, kMostNew, kNewEvery)) {
            return;
        }
        news_++;
    }
    if (!known) {
        place->numbers = band::Numbers(random());
    }
    place->used = true;
    place->free = free;
    place->hello = h;
    place->heard = now;
}

// It is in no band, and has heard our CALL
void Conductor::free_unit(const band::Hello &h, int64_t now)
{
    if (Removed *const r = removed(h.id)) {
        r->used = false;  // so it knows
        changes_++;
    }
    Unit *const u = find(h.id);
    if (!u) {
        found(h, true, now);
        return;
    }
    if (u->here) {
        if (now - u->heard < kReallyFree) {
            return;  // one that is in the band does not say this, somebody else does in its name
        }
        leaves(*u);
        u->heard = 0;
    }
    news_ += !u->free_at;
    u->free_at = now;
    if (u->come_until) {
        if (u->invited && now - u->invite_at >= kReallyFree) {  // and knows nothing of it: it has started again
            u->invited = false;
            u->invite_gap = kInviteFirst;
            u->invite_until = u->come_until;
        }
    } else if (u->elsewhere || (!u->out && !u->late && (!u->always || !h.place))) {
        // The other band has let it go, or it is to be added each time, or somebody has set it to Solo
        u->out = true;
        u->elsewhere = false;
        changes_++;
        news_++;
    } else if (!u->out && u->been && u->always && now >= u->invite_at) {
        invite(*u, now);  // it had given up waiting for this board
    }
}

// What it is called until somebody types a name: by its kind, the second one with a 2. A MIDI
// bridge by the name of its gear, which it sends
void Conductor::call_by_kind(Unit &u)
{
    const bool gear = u.kind == band::UNIT_GEAR && u.name[0];
    const char *const kind = u.kind == band::UNIT_SID       ? "SID"
                             : u.kind == band::UNIT_SAMPLER ? "Drums"
                             : u.kind == band::UNIT_SYNTH   ? "Synth"
                             : gear                         ? u.name
                             : u.kind == band::UNIT_GEAR    ? "MIDI bridge"
                                                            : "Instrument";
    u.called[0] = 0;
    for (int n = 1; n <= kPlaces; n++) {
        char name[sizeof u.called];
        snprintf(name, sizeof name, n == 1 ? "%s" : "%s %d", kind, n);
        if (std::none_of(std::begin(unit_), std::end(unit_),
                         [&](const Unit &other) { return other.used && strcmp(other.called, name) == 0; })) {
            copy_text(u.called, name);
            return;
        }
    }
}

void Conductor::invite(Unit &u, int64_t now)
{
    news_++;
    changes_ += u.out;
    u.out = u.elsewhere = u.late = u.invited = false;
    u.invite_at = now;
    u.invite_until = now + kInviteUs;
    u.invite_gap = kInviteFirst;
    u.come_until = now + kComeUs;
    expect(u, now);
}

void Conductor::expect(Unit &u, int64_t now)
{
    if (u.free_at && now - u.free_at >= kFreeUs) {
        u.free_at = 0;
        news_++;
    }
    if (u.asks_at && now - u.asks_at >= ms(band::kUnitGoneMs)) {
        u.asks_at = 0;
        news_++;
    }
    if (!u.come_until) {
        return;
    }
    if (now >= u.come_until) {
        u.come_until = 0;
        u.late = true;
        u.invite_at = now + kInviteRest;
        news_++;
        return;
    }
    if (!u.invited && now >= u.invite_at && now < u.invite_until && !flies(u, band::MSG_INVITE)) {
        if (u.invite_gap > kInviteFirst && keys_held()) {  // the first one goes at once, the others can wait
            u.invite_until = std::max(u.invite_until, now + kInviteMost);
            return;
        }
        u.invite_at = now + u.invite_gap;
        u.invite_gap = std::min(u.invite_gap * 2, kInviteMost);
        band::Invite in = {};
        in.channel = here_.channel;
        in.flags = u.always ? 0 : band::JOIN_FOR_NOW;
        memcpy(in.main, address_, sizeof in.main);
        copy_text(in.ssid, here_.ssid);
        post(u, band::MSG_INVITE, band::encode(in, content()), now);
    }
}

Conductor::Removed *Conductor::removed(const uint8_t id[6])
{
    for (Removed &r : removed_) {
        if (r.used && memcmp(r.id, id, sizeof r.id) == 0) {
            return &r;
        }
    }
    return nullptr;
}

void Conductor::tell_removed(Removed &r, int64_t now)
{
    r.tell_at = now + kAwayEvery;
    const size_t size = band::encode(band::Bye{band::BYE_REMOVED}, content());
    radio_.send(r.id, frame_, band::encode_frame(band::MSG_BYE, band_, random(), content(), size, frame_));
}

bool Conductor::Few::take(int64_t now, int most, int64_t every)
{
    const int64_t more = (now - at) / every;
    if (more >= most) {
        left = most;
        at = now;
    } else if (more > 0) {
        left = std::min(left + static_cast<int>(more), most);
        at += more * every;
    }
    if (left == 0) {
        return false;
    }
    left--;
    return true;
}

void Conductor::welcome(Unit &u, int64_t now)
{
    band::Welcome w = {};
    w.place = static_cast<uint8_t>(place_of(u));
    w.clock = static_cast<uint64_t>(now + shared_);
    w.tempo = static_cast<uint16_t>(clock_.tempo());
    w.beats_in_bar = static_cast<uint8_t>(clock_.beats());
    w.flags = u.always ? 0 : band::JOIN_FOR_NOW;
    u.welcome_at = now + kRetryUs;
    u.tell_welcome = !post(u, band::MSG_WELCOME, band::encode(w, content()), now);
}

// It has joined, come back or started again. Whatever was known about it may have changed.
void Conductor::arrives(Unit &u, int64_t now)
{
    news_++;
    changes_ += u.out || !u.been;
    u.out = u.elsewhere = u.late = u.invited = false;
    u.been = true;
    u.come_until = u.free_at = u.asks_at = u.invite_at = 0;
    if (!u.here || u.fresh) {
        u.here = u.fresh = true;  // what is in flight stays: how that went is still to come
        band::renew(u.keys);
        u.keys.let_go();
        u.failures = 0;
        u.worst_us = 0;
        memset(u.played_at, 0, sizeof u.played_at);
    }
    u.knows_notes = u.knows_tune = false;
    u.order = false;
    u.dirty = u.holding = false;
    u.have = u.skipped = u.total = 0;
    u.flyers = 0;
    u.list = 0;
    u.era = ++eras_;  // what was dirty is not sent any more
    u.asks = 0;
    u.ask_at = now;
    u.asking = u.abilities & band::CAN_SETTINGS;
    u.keeps_port = u.keeps_port && u.asking;  // else it can have no switch. With a list it stays until that is in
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
    unplug_port(u, now_);
    u.port_told = kPortUnknown;
    give_up(u, false, now_);
    u.failures = 0;
    band::renew(u.keys);
    u.knows_tune = u.order = u.dirty = u.holding = u.asking = u.tell_keyboard = u.tell_welcome = false;
    u.skin_due = false;
    u.delay_us = 0;
}

// Its messages arrive again. After so long without them it has let go of everything by itself,
// and what was pressed since is lost: in a message that was not confirmed, or so late that
// KeySender has left it out. What is in the message that arrived is not given again.
void Conductor::missed_some(Unit &u, int64_t now)
{
    const int64_t since = u.failures ? std::min(u.sure_at, u.failing_since) : u.sure_at;
    if (played(u) && now - since >= ms(band::kKeysGoneMs)) {
        // KeySender still sends a start that is exactly kLateUs old
        u.given_before = std::max(u.keys_at - kLateUs - 1, u.failed_at);
        give(u, now, u.given_before);
        u.given = true;
    }
}

// Anything from it, so it is in reach
void Conductor::heard(Unit &u, int64_t now)
{
    const int64_t silent = u.heard ? now - u.heard : 0;
    if (silent >= kDropUs) {
        u.drops++;
        if (silent < ms(band::kUnitGoneMs)) {  // longer is mostly switched off, and would hide the real ones
            u.longest = std::max(u.longest, silent);
        }
    }
    u.heard = now;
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
    if (!u.asking || page.first != u.have + u.skipped) {
        return;  // one we had, or nobody asked for
    }
    if (page.first && page.total != u.total) {  // it has another list by now
        u.have = u.skipped = 0;
        u.dirty = false;  // the rows are made again
        u.era = ++eras_;
        u.ask_at = now;
        return;
    }
    u.total = page.total;
    const int most = std::min<int>(u.total, kMostRows);
    Row *const rows = rows_.row[&u - unit_];
    if (page.first == 0) {
        std::fill(std::begin(u.fixed), std::end(u.fixed), static_cast<int16_t>(-1));
    }
    for (int i = 0; i < page.count && u.have + u.skipped < most; i++) {
        const band::SettingRow &in = page.row[i];
        if (in.kind == band::kNoSetting) {
            u.skipped++;
            continue;
        }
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
    if (u.have + u.skipped >= most) {
        u.asking = false;
        u.list = u.have ? ++lists_ : 0;
        rows_.hand[&u - unit_].still_from = now;
        rows_.hand[&u - unit_].known = false;
        news_++;
        switched(u, now);
    } else if (page.count) {
        u.asks = 0;
        u.ask_at = now;
    }
}

void Conductor::values(Unit &u, const band::Values &v, int64_t now)
{
    for (int i = 0; i < v.count; i++) {
        if (v.at[i].number == band::SET_SKIN) {
            // Not one of its rows. Only the skin we sent says that it has arrived. Another one, after
            // a late answer to an older SETTING had ended the tries, starts them again, but only
            // once until the next WELCOME or change. While they go on it changes nothing, so a unit
            // that always says another skin, as one that knows fewer skins may, gets 16 at most
            if (v.at[i].value == skin_) {
                u.skin_due = false;
            } else if (!u.skin_due && !u.skin_again && (u.abilities & band::CAN_SKIN)) {
                tell_skin(u, now);
                u.skin_again = true;
            }
            continue;
        }
        if (v.at[i].number == band::SET_SHARES_PORT && (u.abilities & band::CAN_PORT)) {
            u.port_told = kPortUnknown;  // PORT goes again after every CHANGED of its switch
        }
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
            told(u, *r, value, now);
        }
    }
    switched(u, now);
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
        rows_.hand[&u - unit_].still_from = now;
        for (int i = 0; i < u.have; i++) {
            rows[i].changed_at = 0;
        }
    }
}

bool Conductor::by_loop(const Unit &u, const Row &r, uint16_t value)
{
    Rows::Hand &h = rows_.hand[&u - unit_];
    if (h.unsure || !h.lives) {
        return h.unsure;
    }
    const auto all = [&](auto leaves_alone) { return std::all_of(h.live, h.live + h.lives, leaves_alone); };
    const int64_t still = std::max(r.changed_at, h.still_from);
    const auto has = [&](const Span &s, int bar) { return s.proves(still) && bar >= s.first && bar < s.end; };
    if (all([&](const Turns::Bar &b) { return std::any_of(h.span[b.slot], h.span[b.slot] + Rows::Hand::kSpans, [&](const Span &s) { return has(s, b.bar); }); })) {
        for (int i = 0; i < band::kSlots; i++) {
            h.bars[i] = 0;
            for (const Span &s : h.span[i]) {
                if (s.proves(still) && s.end > s.first) {
                    h.bars[i] |= ~uint64_t{0} >> (64 - (s.end - s.first)) << s.first;
                }
            }
        }
        h.known = true;
        h.number = r.number;
        h.was = r.value;
        return false;
    }
    // It has moved a moment ago. If that was by hand, this is too, unless the loop has put it back
    const bool known = h.known && h.number == r.number && all([&](const Turns::Bar &b) { return h.bars[b.slot] >> b.bar & 1; });
    return !known || value == h.was;
}

void Conductor::loop_turns(int place, const Turns &t)
{
    if (place < 1 || place > kPlaces) {
        return;
    }
    Rows::Hand &h = rows_.hand[place - 1];
    std::copy(t.live, t.live + t.lives, h.live);
    h.lives = t.lives;
    h.unsure = t.unsure;
    for (int i = 0; i < band::kSlots; i++) {
        if (t.forget >> i & 1) {
            std::fill(h.span[i], h.span[i] + Rows::Hand::kSpans, Span());
            h.bars[i] = 0;
        }
    }
    for (int i = 0; i < t.learns; i++) {
        // In place of one that it has in it, or of the oldest
        const Span &is = t.learnt[i].span;
        Span *to = h.span[t.learnt[i].slot];
        for (Span &s : h.span[t.learnt[i].slot]) {
            if (is.first <= s.first && is.end >= s.end) {
                s = Span();
            }
            to = s.from < to->from ? &s : to;
        }
        *to = is;
    }
}

void Conductor::told(Unit &u, Row &r, uint16_t value, int64_t now)
{
    u.touched.there += band::in_song(u.kind, r.number, r.kind) && !by_loop(u, r, value);
    r.value = value;
    r.changed_at = now;
    u.changed_at = now;
    news_++;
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
            told(u, r, r.told, now);
        }
    }
    switched(u, now);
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
        const uint16_t was = r->value;
        r->value = std::min(value, r->steps);
        u->touched.here += r->value != was && band::in_song(u->kind, r->number, r->kind);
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
    if (setting == band::SET_SHARES_PORT) {
        switched(*u, now);  // at once. From the page, so no device is in the middle of a message
        pump(*u, now);
    }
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

// A row is looked for from the one after the last that was found, since a song keeps them in the
// order of the list. Only a number that is not offered any more costs a whole round, so a hostile
// file of 512 such takes 512 by 512 comparisons at most
int Conductor::song_values(int place, const uint8_t id[6], uint8_t &kind, band::SetValue *out, int most) const
{
    if (!in_band(place) || memcmp(unit_[place - 1].id, id, 6) != 0 || !unit_[place - 1].list || unit_[place - 1].asking) {
        return -1;  // with half a list Save keeps what the song had
    }
    const Unit &u = unit_[place - 1];
    const Row *const rows = rows_.row[place - 1];
    kind = u.kind;
    int n = 0;
    for (int i = 0; i < u.have && n < most; i++) {
        if (band::in_song(u.kind, rows[i].number, rows[i].kind)) {
            out[n++] = {rows[i].number, rows[i].low, rows[i].value};
        }
    }
    return n;
}

int Conductor::row_for(const Unit &u, const band::SetValue &v, int &next, uint16_t &steps) const
{
    int i = -1;
    for (int n = 0; n < u.have && i < 0; n++) {
        const int j = (next + n) % u.have;
        i = u.number[j] == v.number ? j : -1;
    }
    if (i < 0) {
        return -1;  // it offers that one no more
    }
    next = i + 1;
    const Row &r = rows_.row[&u - unit_][i];
    const int32_t above = int32_t{v.low} + v.value - r.low;
    if (!band::in_song(u.kind, r.number, r.kind) || above < 0 || above > r.steps) {
        return -1;
    }
    steps = static_cast<uint16_t>(above);
    return i;
}

bool Conductor::has_values(int place, const uint8_t id[6], const band::SetValue *in, int count) const
{
    if (!in_band(place) || memcmp(unit_[place - 1].id, id, 6) != 0 || !unit_[place - 1].list || unit_[place - 1].asking) {
        return true;
    }
    const Unit &u = unit_[place - 1];
    int next = 0;
    for (int k = 0; k < count; k++) {
        uint16_t steps;
        const int i = row_for(u, in[k], next, steps);
        if (i >= 0 && rows_.row[place - 1][i].value != steps) {
            return false;
        }
    }
    return true;
}

Conductor::Result Conductor::take_values(int place, const uint8_t id[6], uint8_t kind, const band::SetValue *in, int count, int64_t now,
                                         int &sent, uint32_t &era)
{
    now_ = now;
    sent = 0;
    Unit *const u = at(place);
    if (!u || memcmp(u->id, id, sizeof u->id) != 0) {
        return Result::NoUnit;
    }
    if (!u->here || !u->list || u->asking || !u->have) {
        return Result::Gone;
    }
    era = u->era;
    if (u->kind != kind) {
        return Result::Refused;
    }
    Row *const rows = rows_.row[u - unit_];
    int next = 0;
    for (int k = 0; k < count; k++) {
        uint16_t steps;
        const int i = row_for(*u, in[k], next, steps);
        if (i < 0) {
            continue;
        }
        Row &r = rows[i];
        r.value = steps;
        r.dirty = true;
        r.has_told = false;
        r.held_until = now + kHoldUs;
        r.changed_at = now;
        soil(*u, i);
        sent++;
    }
    if (sent) {
        u->changed_at = now;
        news_++;
        pump(*u, now);
    }
    return Result::Ok;
}

Conductor::Result Conductor::values_landed(int place, const uint8_t id[6], uint32_t era) const
{
    if (!in_band(place) || memcmp(unit_[place - 1].id, id, 6) != 0) {
        return Result::NoUnit;
    }
    const Unit &u = unit_[place - 1];
    if (!u.here || u.era != era) {
        return Result::Gone;
    }
    return u.dirty || u.flyers ? Result::Full : Result::Ok;
}

// The skin of the band ---------------------------------------------------------------------------

void Conductor::tell_skin(Unit &u, int64_t now)
{
    u.skin_due = true;
    u.skin_again = false;
    u.skin_tries = 0;
    u.skin_at = now;
}

void Conductor::skin(int number, int64_t now)
{
    now_ = now;
    const uint8_t skin = static_cast<uint8_t>(number >= 0 && number <= band::kMostSkin ? number : 0);
    if (skin == skin_) {
        return;
    }
    skin_ = skin;
    for (Unit &u : unit_) {
        if (u.used && u.here) {  // one that comes back gets it after its WELCOME
            tell_skin(u, now);
            pump(u, now);
        }
    }
}

// The channel ----------------------------------------------------------------------------------

void Conductor::channel(uint8_t channel)
{
    if (moving_ && channel != moving_) {
        return;  // it is on its way
    }
    moving_ = 0;
    here_.channel = channel;
}

bool Conductor::move_to(uint8_t channel, int64_t now)
{
    now_ = now;
    if (!channel || (channel == here_.channel && !moving_) || !anybody_here()) {
        return true;
    }
    if (channel != moving_) {
        moving_ = here_.channel = channel;
        moving_at_ = here_at_ = now;
    }
    return now - moving_at_ >= kMoveUs;
}

// The keyboard -----------------------------------------------------------------------------------

void Conductor::device(int d, const band::Keyboard &k, int64_t now)
{
    now_ = now;
    if (d < 0 || d >= kDevices) {
        return;
    }
    const bool again = k.plugged && device_[d].plugged && k.vendor == device_[d].vendor && k.product == device_[d].product &&
                       strncmp(k.name, device_[d].name, sizeof k.name) == 0;
    if (device_[d].plugged && !again) {
        let_go(d, now);  // what the one before held ends where it went, also if it is told the other way round
    }
    device_[d] = k;
    device_[d].name[sizeof device_[d].name - 1] = 0;
    if (k.plugged && !again) {  // another one plays what it played last time, or all to the chosen one
        const uint32_t id = device_id(d);
        plays_[d] = devices::start();
        if (homed_[d]) {  // or the unit it is plugged into, as without a band
            plays_[d].part[0].target[0].chosen = 0;
            memcpy(plays_[d].part[0].target[0].id, home_[d], 6);
        }
        for (const auto &known : plays_known_.known) {
            if (known.id == id) {
                plays_[d] = known.setup;
            }
        }
        news_++;
    }
    if (d != 0) {
        return;
    }
    if (Unit *const u = at(chosen_)) {
        u->tell_keyboard = true;
        u->tell_at = now;
        pump(*u, now);
    }
}

bool Conductor::still(int d, const View::Device &v) const
{
    if (d < 0 || d >= kDevices) {
        return false;
    }
    const band::Keyboard &k = device_[d];
    return k.plugged == v.plugged && k.vendor == v.vendor && k.product == v.product && memcmp(k.name, v.name, sizeof v.name) == 0 &&
           home_of(d) == v.home;
}

Conductor::Result Conductor::plays(int d, const devices::Setup &s, int64_t now)
{
    now_ = now;
    devices::Setup clean = s;
    if (d < 0 || d >= kDevices || !devices::clean(clean)) {
        return Result::Refused;
    }
    // What is held goes on where it went, and ends there. The pedal, wheels and pressure it holds
    // are put back where it does not play any more, as choose() does: all of them where nobody
    // else plays, else only the pedal and the wheel, and the pedal not if another holds its own
    const uint32_t before = places_of(d);
    plays_[d] = clean;
    remember(d);
    changes_++;
    news_++;
    const uint32_t left = before & ~places_of(d);
    Rest rest;
    if (left) {
        rest.of(hands_, 1u << d);
    }
    for (int place = 1; place <= kPlaces && rest.count; place++) {
        if (!(left >> (place - 1) & 1)) {
            continue;
        }
        const uint32_t others = devices_of(place);
        for (int i = 0; i < rest.count; i++) {
            const uint8_t *const m = rest.msg[i];
            bool pedal_held = false;
            for (int o = 0; o < kDevices && m[1] == 64 && (m[0] & 0xf0) == 0xb0; o++) {
                pedal_held = pedal_held || (others >> o & 1 && hands_.pedal_down(static_cast<uint8_t>(o)) &&
                                            hands_.pedal_channel(static_cast<uint8_t>(o)) == (m[0] & 15));
            }
            if ((!others || (m[0] & 0xf0) == 0xb0) && !pedal_held) {
                send_key(place, m, sizeof rest.msg[i], now);
            }
        }
    }
    return Result::Ok;
}

void Conductor::remember(int d)
{
    if (!device_[d].plugged) {
        return;
    }
    const uint32_t id = device_id(d);
    int at = Plays::kKnown - 1;  // the oldest makes room
    for (int i = 0; i < Plays::kKnown; i++) {
        if (plays_known_.known[i].id == id) {
            at = i;
            break;
        }
    }
    memmove(plays_known_.known + 1, plays_known_.known, static_cast<size_t>(at) * sizeof plays_known_.known[0]);
    plays_known_.known[0].id = id;
    plays_known_.known[0].setup = plays_[d];
}

void Conductor::restore(const Plays &plays)
{
    plays_known_ = {Plays::kMagic, {}};
    if (plays.magic != Plays::kMagic) {
        return;
    }
    int n = 0;
    for (const auto &known : plays.known) {
        devices::Setup s = known.setup;
        if (known.id && devices::clean(s)) {
            plays_known_.known[n].id = known.id;
            plays_known_.known[n++].setup = s;
        }
    }
}

// The same keyboard on another unit is another device here
uint32_t Conductor::device_id(int d) const
{
    uint32_t id = Shelf::id_of(device_[d].vendor, device_[d].product, device_[d].name);
    for (int i = 0; homed_[d] && i < 6; i++) {
        id = (id ^ home_[d][i]) * 16777619u;
    }
    return id ? id : 1;
}

int Conductor::home_of(int d) const
{
    return d > 0 && d < kDevices && homed_[d] ? place_by_id(home_[d]) : 0;
}

// What it was told last, or is being told. Its word can come before the radio says it arrived
uint8_t Conductor::asked(const Unit &u) const
{
    return flies(u, band::MSG_PORT) ? u.port_flying : u.port_told;
}

uint8_t Conductor::port_use(const Unit &u) const
{
    if (!(u.abilities & band::CAN_PORT) || u.keeps_port) {
        return band::PORT_KEEP;
    }
    const int d = u.port_device;
    if (!d) {
        // So that it says what is plugged in, and plays it as before. With no room for another
        // device it keeps it, and sends nothing that would be dropped here
        return free_device() ? band::PORT_COPY : band::PORT_KEEP;
    }
    // It plays its keys itself if any of them are for it, and sends them all
    const devices::Setup &s = plays_[d];
    const int place = place_of(u);
    for (int p = 0; p < s.parts && p < devices::kParts; p++) {
        for (int t = 0; t < s.part[p].count && t < devices::kTargets; t++) {
            const devices::Target &target = s.part[p].target[t];
            if (target.chosen ? chosen_ == place : memcmp(target.id, u.id, 6) == 0) {
                return band::PORT_COPY;
            }
        }
    }
    return band::PORT_SEND;
}

void Conductor::port_keyboard(Unit &u, const band::Keyboard &k, int64_t now)
{
    if (!(u.abilities & band::CAN_PORT) || u.keeps_port || asked(u) == band::PORT_KEEP) {
        return;  // it was not asked for it, or is still on its way from before the switch went off
    }
    if (!k.plugged) {
        unplug_port(u, now);
        return;
    }
    const int d = u.port_device ? u.port_device : free_device();
    if (!d) {
        return;  // no room for another device. It plays its unit there as before
    }
    if (u.port_device != d) {
        u.port_device = static_cast<uint8_t>(d);
        homed_[d] = true;
        memcpy(home_[d], u.id, 6);
        port_keys_[d] = band::KeyReceiver();
    }
    device(d, k, now);
}

void Conductor::port_keys(Unit &u, const band::Midi &m, int64_t now)
{
    const int d = u.port_device;
    if (d && asked(u) != band::PORT_KEEP) {
        PortOut out(*this, d, now);
        port_keys_[d].message(m, now, out);
    }
}

void Conductor::unplug_port(Unit &u, int64_t now)
{
    const int d = u.port_device;
    if (!d) {
        return;
    }
    let_go(d, now);
    device(d, band::Keyboard{}, now);
    homed_[d] = false;
    port_keys_[d] = band::KeyReceiver();
    u.port_device = 0;
    news_++;
}

// Setting 6, as its list and its CHANGED say, or the page here. A knob counts once the unit has
// answered it, as it comes in the middle of what its device sends, which this may unplug. Off: what its port holds ends
// at once, everywhere, and not only after 300 ms without MIDI, PORT 0 goes in the next pump(), and
// what is still on its way from the port is dropped. Without the setting it counts as on: older
// firmware, or the MIDI bridge
void Conductor::switched(Unit &u, int64_t now)
{
    static_assert(band::SET_SHARES_PORT < sizeof(Unit::fixed) / sizeof(Unit::fixed[0]), "the switch has a place among the fixed ones");
    if (u.asking) {
        return;  // its list is on its way, and with it the switch
    }
    const int at = u.fixed[band::SET_SHARES_PORT];
    const bool off = at >= 0 && at < u.have && rows_.row[&u - unit_][at].value == 0;  // port_use() asks for CAN_PORT
    if (off == u.keeps_port) {
        return;
    }
    u.keeps_port = off;
    news_++;
    if (off) {
        unplug_port(u, now);
    }
}

int Conductor::free_device() const
{
    for (int d = 1; d < kDevices; d++) {
        if (!device_[d].plugged && !homed_[d]) {
            return d;
        }
    }
    return 0;
}

int Conductor::place_by_id(const uint8_t id[6]) const
{
    for (const Unit &u : unit_) {
        if (u.used && !ghost(u) && memcmp(u.id, id, sizeof u.id) == 0) {
            return place_of(u);
        }
    }
    return 0;
}

int Conductor::targets(int d, uint8_t note, Hands::To (&out)[devices::kTargets]) const
{
    const devices::Setup &s = plays_[d];
    const int p = devices::part_of(s, note);
    int n = 0;
    for (int t = 0; p >= 0 && t < s.part[p].count && t < devices::kTargets; t++) {
        const devices::Target &target = s.part[p].target[t];
        const int place = target.chosen ? (in_band(chosen_) ? chosen_ : 0) : place_by_id(target.id);
        const int key = devices::moved(note, target);
        if (place && place == home_of(d)) {
            continue;  // it plays them itself, and gear would play them twice
        }
        bool twice = false;
        for (int i = 0; i < n; i++) {
            if (out[i].place == place && out[i].note == key) {
                // The one you play is also there by name: one note, which stays when another is chosen
                twice = true;
                out[i].chosen = out[i].chosen && target.chosen == 1;
            }
        }
        if (place && key >= 0 && !twice) {
            out[n++] = {static_cast<uint8_t>(place), static_cast<uint8_t>(key), target.chosen == 1};
        }
    }
    return n;
}

uint32_t Conductor::places_of(int d, bool own) const
{
    uint32_t places = 0;
    if (d != 0 && !device_[d].plugged) {
        return 0;  // nothing there plays anybody. The keyboard counts also before it is seen
    }
    const devices::Setup &s = plays_[d];
    for (int p = 0; p < s.parts && p < devices::kParts; p++) {
        for (int t = 0; t < s.part[p].count && t < devices::kTargets; t++) {
            const devices::Target &target = s.part[p].target[t];
            const int place = target.chosen ? (in_band(chosen_) ? chosen_ : 0) : place_by_id(target.id);
            places |= place ? 1u << (place - 1) : 0;
        }
    }
    const int home = own ? 0 : home_of(d);
    return home ? places & ~(1u << (home - 1)) : places;
}

int Conductor::own_note(int d, uint8_t note) const
{
    const int home = home_of(d);
    const devices::Setup &s = plays_[d];
    const int p = home ? devices::part_of(s, note) : -1;
    for (int t = 0; p >= 0 && t < s.part[p].count && t < devices::kTargets; t++) {
        const devices::Target &target = s.part[p].target[t];
        const int place = target.chosen ? (in_band(chosen_) ? chosen_ : 0) : place_by_id(target.id);
        const int key = devices::moved(note, target);
        if (place == home && key >= 0) {
            return key;
        }
    }
    return -1;
}

uint32_t Conductor::devices_of(int place) const
{
    uint32_t out = 0;
    for (int d = 0; place >= 1 && place <= kPlaces && d < kDevices; d++) {
        out |= (places_of(d) >> (place - 1) & 1) << d;
    }
    return out;
}

bool Conductor::send_key(int place, const uint8_t *msg, size_t len, int64_t now)
{
    Unit *const u = at(place);
    if (!u || !len) {
        return false;
    }
    uint8_t whole[3] = {msg[0], static_cast<uint8_t>(len > 1 ? msg[1] & 127 : 0), static_cast<uint8_t>(len > 2 ? msg[2] & 127 : 0)};
    if ((whole[0] & 0xf0) == 0xb0 && (whole[1] == 120 || whole[1] == 123)) {
        u->loop.take(whole, now);  // the notes of the loops on that channel end too, none is given back
    }
    hear(place, whole, at_ ? at_ : now);
    if (!u->here) {
        return false;  // one that is away for a moment gets what is still held when it comes back
    }
    if ((whole[0] & 0xf0) == 0x90 && whole[2]) {
        lights_ |= 1 << (place - 1);
    }
    if (u->fresh) {
        return false;  // it gets what is held then
    }
    if (!u->loop.share(whole)) {
        return true;  // a loop holds it too, and ends it
    }
    if (!u->keys.holding()) {
        u->sure_at = now;  // until here there was nothing it could have lost
    }
    u->keys.add(whole, sizeof whole, now);
    pump(*u, now);
    return true;
}

void Conductor::end_there(int place, const uint8_t (*notes)[2], int count, const Rest &rest, bool alone, int64_t now)
{
    Unit *const u = at(place);
    if (!u) {
        return;
    }
    if (alone && !u->loop.any()) {
        // Nobody plays there any more: it lets go of everything at once, which also holds when
        // messages get lost. The loops hear each end
        for (int i = 0; i < count; i++) {
            const uint8_t end[3] = {static_cast<uint8_t>(0x80 | notes[i][0]), notes[i][1], 0};
            hear(place, end, now);
        }
        for (int i = 0; i < rest.count; i++) {
            hear(place, rest.msg[i], now);
        }
        if (u->here) {
            u->keys.let_go();
            pump(*u, now);
        }
        return;
    }
    for (int i = 0; i < count; i++) {
        const uint8_t end[3] = {static_cast<uint8_t>(0x80 | notes[i][0]), notes[i][1], 0};
        send_key(place, end, sizeof end, now);
    }
    for (int i = 0; i < rest.count; i++) {
        // Alone there it puts back all it moved. With other players there only the pedal goes up
        if (alone || (rest.msg[i][0] & 0xf0) == 0xb0) {
            send_key(place, rest.msg[i], sizeof rest.msg[i], now);
        }
    }
}

void Conductor::Rest::of(const Hands &hands, uint32_t devices)
{
    for (int d = 0; d < kDevices; d++) {
        if (devices >> d & 1) {
            hands.rest(static_cast<uint8_t>(d), [&](int status, int d1, int d2) {
                if (count < kMost) {
                    msg[count][0] = static_cast<uint8_t>(status);
                    msg[count][1] = static_cast<uint8_t>(d1);
                    msg[count++][2] = static_cast<uint8_t>(d2);
                }
            });
        }
    }
}

void Conductor::key(int d, const uint8_t *msg, size_t len, int64_t now, int64_t at)
{
    now_ = now;
    struct Pressed {
        int64_t &at_;
        Pressed(int64_t &to, int64_t at) : at_(to) { at_ = at ? at : 1; }
        ~Pressed() { at_ = 0; }
    } pressed(at_, at);
    const uint8_t status = len ? msg[0] : 0;
    if (d < 0 || d >= kDevices || status < 0x80 || status >= 0xf0) {
        return;  // clock, active sensing and other system messages
    }
    if (d != 0 && !device_[d].plugged) {
        return;  // late from one that is gone
    }
    const uint8_t d1 = len > 1 ? msg[1] & 127 : 0;
    const uint8_t d2 = len > 2 ? msg[2] & 127 : 0;
    const uint8_t kind = status & 0xf0;
    const uint8_t channel = status & 15;
    const bool used = d == 0 && knobs_.feed(status, d1, d2, *this);  // the knobs of the main board
    const auto ends = [&](const Hands::Note &n) {
        const uint8_t velocity = kind == 0x80 ? d2 : uint8_t{0};
        for (int t = 0; t < n.count; t++) {
            if (!hands_.sounds(n.to[t].place, n.channel, n.to[t].note)) {
                const uint8_t end[3] = {static_cast<uint8_t>(0x80 | n.channel), n.to[t].note, velocity};
                send_key(n.to[t].place, end, sizeof end, now);
            }
        }
        if (n.own_place) {
            const uint8_t end[3] = {static_cast<uint8_t>(0x80 | n.channel), n.own_note, velocity};
            hear(n.own_place, end, at_);
        }
    };
    if (kind == 0x80 || (kind == 0x90 && d2 == 0)) {
        // Only where its start went gets the end, also if the key is a knob by now
        Hands::Note n;
        if (hands_.end(static_cast<uint8_t>(d), channel, d1, n)) {
            ends(n);
        }
        return;
    }
    if (used) {
        return;
    }
    if (kind == 0x90) {
        Hands::Note n = {static_cast<uint8_t>(d), channel, d1, d2, now, 0, {}, 0, 0};
        Hands::Note old = {};
        hands_.end(n.device, channel, d1, old);  // pressed twice: it goes where it went first
        n.count = static_cast<uint8_t>(targets(d, d1, n.to));
        const int own = own_note(d, d1);
        if (own >= 0) {
            n.own_place = static_cast<uint8_t>(home_of(d));
            n.own_note = static_cast<uint8_t>(own);
        }
        if (old.count || old.own_place) {
            n.count = old.count;
            memcpy(n.to, old.to, sizeof n.to);
            n.own_place = old.own_place;
            n.own_note = old.own_note;
        }
        if (!n.count && !n.own_place) {
            return;
        }
        Hands::Note dropped;
        if (hands_.start(n, dropped)) {
            ends(dropped);  // more keys than anybody holds: the oldest ends, so that none hangs
        }
        for (int t = 0; t < n.count; t++) {
            const uint8_t start[3] = {static_cast<uint8_t>(0x90 | channel), n.to[t].note, d2};
            send_key(n.to[t].place, start, sizeof start, now);
        }
        if (n.own_place) {  // it plays it itself, and a loop there records it
            const uint8_t start[3] = {static_cast<uint8_t>(0x90 | channel), n.own_note, d2};
            hear(n.own_place, start, at_);
        }
        return;
    }
    if (kind == 0xa0) {
        // Pressure on one key goes where that key went, moved as the key was
        Hands::Note n;
        if (len < 3 || !hands_.find(static_cast<uint8_t>(d), channel, d1, n)) {
            return;
        }
        for (int t = 0; t < n.count; t++) {
            const uint8_t pressure[3] = {status, n.to[t].note, d2};
            send_key(n.to[t].place, pressure, sizeof pressure, now);
        }
        if (n.own_place) {
            const uint8_t pressure[3] = {status, n.own_note, d2};
            hear(n.own_place, pressure, at_);
        }
        return;
    }
    const uint8_t whole[3] = {status, d1, d2};
    // The loops hear the end of each key that all notes off takes away. Where the device plays now
    // the 120 or 123 itself goes next, so those instruments get no note off over the radio: one
    // for each held key would only hold it up. A key held since before a change of the setup or of
    // the chosen one may sound where the 120 or 123 does not go, so there it ends with a note off
    const uint32_t places = places_of(d);
    const auto heard_end = [&](const Hands::Note &n) {
        for (int t = 0; t < n.count; t++) {
            const uint8_t end[3] = {static_cast<uint8_t>(0x80 | n.channel), n.to[t].note, 0};
            if (places >> (n.to[t].place - 1) & 1) {
                hear(n.to[t].place, end, at_ ? at_ : now);
            } else if (!hands_.sounds(n.to[t].place, n.channel, n.to[t].note)) {
                send_key(n.to[t].place, end, sizeof end, now);  // the loop hears it there too
            }
        }
        if (n.own_place) {
            const uint8_t end[3] = {static_cast<uint8_t>(0x80 | n.channel), n.own_note, 0};
            hear(n.own_place, end, at_ ? at_ : now);
        }
    };
    hands_.control(static_cast<uint8_t>(d), whole, heard_end);
    // Wheels, pedal and pressure go to all it plays, the rest only where it is the first device
    const bool played = kind == 0xe0 || kind == 0xd0 ||
                        (kind == 0xb0 && (d1 == 1 || d1 == 64 || d1 == 120 || d1 == 123));
    for (int place = 1; place <= kPlaces; place++) {
        if (places >> (place - 1) & 1 && (played || (devices_of(place) & ((1u << d) - 1)) == 0)) {
            send_key(place, whole, sizeof whole, now);
        }
    }
    const int home = home_of(d);
    if (home && played && places_of(d, true) >> (home - 1) & 1) {
        hear(home, whole, at_);  // it plays them itself, and a loop there records them
    }
}

void Conductor::let_go(int d, int64_t now)
{
    now_ = now;
    if (d < 0 || d >= kDevices) {
        return;
    }
    if (d == 0) {
        knobs_.released(*this);
    }
    uint32_t places = places_of(d);
    auto &notes = ending_;  // from here on nothing comes back into let_go()
    int count[kPlaces] = {};
    Rest rest;
    rest.of(hands_, 1u << d);
    const int home = places_of(d, true) & ~places ? home_of(d) : 0;
    hands_.forget_device(static_cast<uint8_t>(d), [&](const Hands::Note &n) {
        for (int t = 0; t < n.count; t++) {
            const int i = n.to[t].place - 1;
            places |= 1u << i;
            if (!hands_.sounds(n.to[t].place, n.channel, n.to[t].note) && count[i] < Hands::kNotes) {
                notes[i][count[i]][0] = n.channel;
                notes[i][count[i]++][1] = n.to[t].note;
            }
        }
        if (n.own_place) {
            const uint8_t end[3] = {static_cast<uint8_t>(0x80 | n.channel), n.own_note, 0};
            hear(n.own_place, end, now);
        }
    });
    for (int i = 0; home && i < rest.count; i++) {
        hear(home, rest.msg[i], now);
    }
    for (int place = 1; place <= kPlaces; place++) {
        if (!(places >> (place - 1) & 1)) {
            continue;
        }
        Unit *const u = at(place);
        if (u) {
            u->given = false;
        }
        const bool alone = (devices_of(place) & ~(1u << d)) == 0 && !hands_.holds(static_cast<uint8_t>(place));
        end_there(place, notes[place - 1], count[place - 1], rest, alone, now);
    }
}

void Conductor::loop(int place, const uint8_t id[6], const uint8_t msg[3], int64_t now)
{
    if (!is(place, id)) {
        return;
    }
    Unit &u = unit_[place - 1];
    u.loop.take(msg, now);
    if (!u.here || u.fresh) {
        return;  // it gets what is held when it is back
    }
    uint8_t out[3] = {msg[0], msg[1], msg[2]};
    if (!hands_.share(static_cast<uint8_t>(place), devices_of(place), out)) {
        return;
    }
    if ((msg[0] & 0xf0) == 0x90 && msg[2]) {
        lights_ |= 1 << (place - 1);
    }
    if (!u.keys.holding()) {
        u.sure_at = now;
    }
    u.keys.add(out, sizeof out, now);
    u.looped = true;
}

void Conductor::send_loops(int64_t now)
{
    now_ = now;
    for (Unit &u : unit_) {
        if (u.looped) {
            u.looped = false;
            pump(u, now);
        }
    }
}

bool Conductor::who(int place, uint8_t id[6]) const
{
    if (!in_band(place)) {
        return false;
    }
    memcpy(id, unit_[place - 1].id, 6);
    return true;
}

bool Conductor::is(int place, const uint8_t id[6]) const
{
    return in_band(place) && memcmp(unit_[place - 1].id, id, 6) == 0;
}

bool Conductor::playing(int64_t now) const
{
    return std::any_of(std::begin(unit_), std::end(unit_), [&](const Unit &u) {
        return u.used && u.here && ((u.knows_tune && u.tune.phase == band::TUNE_PLAYING) ||
            std::any_of(u.played_at, u.played_at + kPlayers, [&](int64_t at) { return at && now - at < kPlayingUs; }) ||
            u.loop.holding());
    }) || (chosen_here() && keys_held());
}

bool Conductor::anybody_here() const
{
    return std::any_of(std::begin(unit_), std::end(unit_), [](const Unit &u) { return u.used && (u.here || u.come_until); });
}

bool Conductor::keys_held() const { return chosen_ && hands_.holds(static_cast<uint8_t>(chosen_)); }

void Conductor::give_keyboard(int place)
{
    if (place != chosen_) {
        hands_.forget(static_cast<uint8_t>(chosen_), true, [](uint8_t, uint8_t) {});
    }
    chosen_ = place;
    for (Unit &u : unit_) {
        u.given = u.given && u.loop.any();
    }
    if (Unit *const u = at(place)) {
        u->pause_until = 0;
    }
}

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
    const int was = chosen_;
    const uint32_t played = devices_of(was);
    // The keys that went there because it was chosen end there
    uint8_t notes[Hands::kNotes][2];
    int count = 0;
    hands_.forget(static_cast<uint8_t>(was), true, [&](uint8_t channel, uint8_t note) {
        if (count < Hands::kNotes) {
            notes[count][0] = channel;
            notes[count++][1] = note;
        }
    });
    give_keyboard(place);
    changes_++;
    news_++;
    if (before) {
        before->tell_keyboard = false;
        Rest rest;
        rest.of(hands_, played & ~devices_of(was));  // of those that played it because it was chosen
        end_there(was, notes, count, rest, !devices_of(was) && !hands_.holds(static_cast<uint8_t>(was)), now);
    }
    next->tell_keyboard = true;
    next->tell_at = now;
    pump(*next, now);
    return Result::Ok;
}

// With one in the band and nobody chosen there is nothing to choose
void Conductor::choose_the_only_one(int64_t now)
{
    if (in_band(chosen_)) {
        return;
    }
    int only = 0;
    for (int place = 1; place <= kPlaces; place++) {
        if (in_band(place)) {
            if (only) {
                return;
            }
            only = place;
        }
    }
    if (only) {
        choose(only, now);
    }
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

void Conductor::scan(int64_t now)
{
    now_ = now;
    if (!calls_) {  // else it goes on already
        calls_ = kMostCalls;
        call_at_ = now;
    }
}

Conductor::Result Conductor::add(const uint8_t id[6], int64_t now)
{
    now_ = now;
    if (Unit *const u = find(id)) {
        if (u->elsewhere) {
            return Result::Elsewhere;
        }
        if (!u->here && !u->come_until) {
            if (!in_band(chosen_)) {
                give_keyboard(place_of(*u));
            }
            changes_++;
            urgent_++;
            if (u->asks_at) {
                arrives(*u, now);
            } else {
                invite(*u, now);
            }
        }
        return Result::Ok;
    }
    for (Found &f : found_) {
        if (!f.used || memcmp(f.hello.id, id, sizeof f.hello.id) != 0) {
            continue;
        }
        const int place = free_place(f.hello.place);
        if (!place) {
            return Result::Full;
        }
        Unit &u = unit_[place - 1];
        const bool chosen = in_band(chosen_);
        hands_.forget(static_cast<uint8_t>(place), false, [](uint8_t, uint8_t) {});
        band::renew(u);
        u.used = u.always = true;
        memcpy(u.id, f.hello.id, sizeof u.id);
        u.kind = f.hello.kind;
        u.abilities = f.hello.abilities;
        u.ip = f.hello.ip;
        memcpy(u.fw, f.hello.fw, sizeof u.fw);
        memcpy(u.name, f.hello.name, sizeof u.name);
        u.numbers = f.numbers;
        u.heard = now;
        f.used = false;
        call_by_kind(u);
        if (!chosen) {
            give_keyboard(place);
        }
        changes_++;
        urgent_++;
        if (f.free) {
            u.free_at = now;
            invite(u, now);
        } else {
            arrives(u, now);
        }
        return Result::Ok;
    }
    return Result::NoUnit;
}

Conductor::Result Conductor::remove(int place, int64_t now)
{
    now_ = now;
    Unit *const u = at(place);
    if (!u) {
        return Result::NoUnit;
    }
    leaves(*u);  // first, as that drops what waits for it
    if (!u->elsewhere) {
        // It is told when it speaks, until it says that it is free. With too many the oldest goes
        Removed *r = removed_;
        for (Removed &one : removed_) {
            r = r->used && (!one.used || one.tell_until < r->tell_until) ? &one : r;
        }
        r->used = true;
        memcpy(r->id, u->id, sizeof r->id);
        r->tell_until = now + kTellUs;
        tell_removed(*r, now);
    }
    // What was held there ends for the loops too, they would wait for it
    const auto off = [&](uint8_t channel, uint8_t note) {
        const uint8_t end[3] = {static_cast<uint8_t>(0x80 | channel), note, 0};
        hear(place, end, now);  // what its port held is gone already, see leaves()
    };
    hands_.forget(static_cast<uint8_t>(place), false, off);
    band::renew(*u);
    u->numbers = band::Numbers(random());
    if (chosen_ == place) {
        give_keyboard(0);
    }
    changes_++;
    urgent_++;
    return Result::Ok;
}

Conductor::Result Conductor::rename(int place, const char *name)
{
    Unit *const u = at(place);
    if (!u) {
        return Result::NoUnit;
    }
    copy_text(u->called, name);
    if (!u->called[0]) {
        call_by_kind(*u);
    }
    changes_++;
    news_++;
    return Result::Ok;
}

Conductor::Result Conductor::always(int place, bool on, int64_t now)
{
    now_ = now;
    Unit *const u = at(place);
    if (!u) {
        return Result::NoUnit;
    }
    if (u->always != on) {
        u->always = on;
        u->tell_welcome = u->here;  // it has to know too
        u->welcome_at = now;
        changes_++;
        urgent_++;
        news_++;
        pump(*u, now);
    }
    return Result::Ok;
}

// Tunes, clock, everything off --------------------------------------------------------------------------

Conductor::Result Conductor::order(int place, int64_t now, Unit *&u)
{
    now_ = now;
    u = at(place);
    return !u ? Result::NoUnit : !u->here ? Result::Gone : u->abilities & band::CAN_TUNES ? Result::Ok : Result::Refused;
}

void Conductor::order(Unit &u, const band::Tune &t, int64_t now)
{
    u.order = true;
    u.order_is = t;
    u.order_at = now;
    u.order_until = now + kTuneUs;
    pump(u, now);
}

Conductor::Result Conductor::play(int place, uint32_t id, int song, int64_t now)
{
    if (id == 0 || song < 0 || song > UINT8_MAX) {
        return Result::Refused;
    }
    Unit *u;
    const Result r = order(place, now, u);
    if (r == Result::Ok) {
        band::Tune t = {};
        t.action = band::TUNE_PLAY;
        t.id = id;
        t.song = static_cast<uint8_t>(song);
        order(*u, t, now);
    }
    return r;
}

Conductor::Result Conductor::tune(int place, TuneAction what, int64_t now)
{
    Unit *u;
    const Result r = order(place, now, u);
    if (r != Result::Ok) {
        return r;
    }
    const uint8_t phase = u->knows_tune ? u->tune.phase : static_cast<uint8_t>(band::TUNE_NONE);
    band::Tune t = {};
    t.action = what == TuneAction::Stop     ? band::TUNE_STOP
               : phase == band::TUNE_PAUSED ? band::TUNE_RESUME
               : phase == band::TUNE_NONE   ? band::TUNE_PLAY
                                            : band::TUNE_PAUSE;
    order(*u, t, now);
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
    case Target::LoopRecord:
    case Target::LoopStop:
    case Target::LoopMute:
    case Target::LoopTake:
    case Target::LoopUndo: {
        const int meant = memcmp(k.unit, kNobody, sizeof kNobody) == 0 ? chosen_ : place;
        if (ear_ && in_band(meant)) {
            ear_->order(k.target, meant);
        }
        break;
    }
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
    hands_.empty();
    give_keyboard(chosen_);
    if (ear_) {
        ear_->panic();
    }
    for (Unit &u : unit_) {
        // The panic stops the loops too, but only once their task has got it. Until then nothing
        // that they held may be given back after the CC 120 below
        u.loop.empty();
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

int Conductor::figures(Figures out[kPlaces], int64_t now) const
{
    int n = 0;
    for (const Unit &u : unit_) {
        if (u.used && !ghost(u)) {
            const int64_t silent = u.heard ? now - u.heard : 0;
            const bool gone = silent >= kDropUs;  // and not back yet
            const int64_t longest = std::max(u.longest, gone && silent < ms(band::kUnitGoneMs) ? silent : 0) / 1000;
            out[n++] = {static_cast<uint8_t>(place_of(u)), u.sent, u.lost, u.arrivals.lost(), u.arrivals.repeated(),
                        u.delay_us, u.worst_us, u.drops + gone, static_cast<uint32_t>(std::min<int64_t>(longest, UINT32_MAX))};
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
        if (ghost(u)) {
            auto &known = out.known[out.known_count++];
            memcpy(known.id, u.id, sizeof known.id);
            memcpy(known.called, u.called, sizeof known.called);
            if (u.free_at || u.asks_at) {
                View::Found &f = out.found[out.found_count++];
                f.free = !u.asks_at;
                memcpy(f.id, u.id, sizeof f.id);
                f.kind = u.kind;
                memcpy(f.fw, u.fw, sizeof f.fw);
                memcpy(f.name, u.name, sizeof f.name);
                memcpy(f.called, u.called, sizeof f.called);
            }
        }
        if (!in_band(i + 1)) {
            continue;
        }
        v.place = static_cast<uint8_t>(i + 1);
        v.here = u.here;
        v.is = u.here ? Is::Here : u.come_until ? Is::Joining : u.elsewhere ? Is::Elsewhere : u.late ? Is::Late : Is::Away;
        v.always = u.always;
        memcpy(v.called, u.called, sizeof v.called);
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
            if (u.fixed[n] >= 0 && (n != band::SET_SHARES_PORT || (u.abilities & band::CAN_PORT))) {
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
            to.free = f.free;
            memcpy(to.id, f.hello.id, sizeof to.id);
            to.kind = f.hello.kind;
            memcpy(to.fw, f.hello.fw, sizeof to.fw);
            memcpy(to.name, f.hello.name, sizeof to.name);
        }
    }
    out.chosen = static_cast<uint8_t>(in_band(chosen_) ? chosen_ : 0);
    out.full = free_place(0) == 0;
    for (int d = 0; d < kDevices; d++) {
        View::Device &v = out.device[d];
        v.plugged = device_[d].plugged;
        v.vendor = device_[d].vendor;
        v.product = device_[d].product;
        memcpy(v.name, device_[d].name, sizeof v.name);
        v.plays = plays_[d];
        v.home = static_cast<uint8_t>(home_of(d));
    }
    out.running = clock_.running();
    out.tempo = clock_.tempo();
    out.beats = clock_.beats();
    if (out.running) {
        int64_t start;
        out.beat = clock_.beat(now, start);
        out.beat_us = static_cast<int32_t>(now - start);
    }
}
