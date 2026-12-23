/*
 * band_unit.cpp
 * Description: a unit's side of the band: finding its main board again, what it is asked and
 *              told, and what it tells by itself. For every kind of unit
 * Status: complete for live playing, without loops. Tested on a PC by tests/band_unit_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_unit.h"

#include <string.h>

#include <algorithm>

namespace {

constexpr uint8_t kNobody[6] = {};

bool same(const uint8_t a[6], const uint8_t b[6]) { return memcmp(a, b, 6) == 0; }

// The same but for the time, which runs by itself
bool same_tune(const band::TuneState &a, const band::TuneState &b)
{
    return a.phase == b.phase && a.song == b.song && a.songs == b.songs && a.voices == b.voices && a.id == b.id &&
           a.length_ms == b.length_ms && strncmp(a.name, b.name, sizeof a.name) == 0;
}

}  // namespace

bool BandUnit::good(const Home &h)
{
    return h.magic == Home::kMagic && memchr(h.ssid, 0, sizeof h.ssid) && memchr(h.name, 0, sizeof h.name) &&
           band::is_main_hotspot(h.ssid) && !same(h.main, kNobody) && h.channel <= 14 && h.place <= band::kMaxUnits;
}

void BandUnit::start(const Home &home, uint32_t seed, int64_t now, const Home &former)
{
    stop(on_ && same(home.main, home_.main));
    home_ = kept_ = home;
    kept_at_ = now - kKeepEvery;
    on_ = true;
    knows_run_ = changed_ = false;
    over_ = Over::No;
    started_ = waits_from_ = now;
    free_.start(seed);
    former_ = former;
    telling_ = false;
    told_news_ = news_;
    heard_ = 0;
    hurry_hello(now);
    numbers_ = band::Numbers(static_cast<uint16_t>(seed));
    ours_.restart();
    all_.restart();
    flights_ = 0;
    flying_count_ = 0;
    skin_seen_ = host_.skin();
}

void BandUnit::stop(bool again)
{
    if (in_) {
        const band::Bye bye = {band::BYE_LEAVING};
        post(band::MSG_BYE, band::encode(bye, content()));
        lose();
    }
    if (on_ && !again) {
        host_.set_skin(0);  // it has left that band, see Skin in docs/band-protocol.md
    }
    on_ = false;
}

void BandUnit::lose()
{
    in_ = false;
    asked_ = band::PORT_KEEP;
    use_port(band::PORT_KEEP);
    keys_.leave(host_);
    host_.left();
    bars_.stop();
    order_.clock = 0;
    std::fill_n(listed_, kMostRows, false);
    knows_tune_ = false;
    skin_answer_ = false;
    switch_answer_ = switch_flying_ = -1;
}

void BandUnit::end(Over why)
{
    if (in_) {
        lose();
    }
    over_ = why;
    host_.set_skin(0);  // removed, or the band was for now only
}

BandUnit::State BandUnit::state(int64_t now) const
{
    if (!on_ || over_ != Over::No) {
        return State::Off;
    }
    if (heard_ == 0 || now - heard_ >= band::kMainGoneMs * 1000LL) {
        return State::Looking;
    }
    return in_ ? State::In : State::Waiting;
}

BandUnit::Figures BandUnit::figures() const
{
    return {ours_.good() + all_.good(),         bad_,
            ours_.lost() + all_.lost(),         ours_.repeated() + all_.repeated(),
            keys_.repaired(), keys_.timeouts(),
            gaps_,            longest_gap_};
}

bool BandUnit::post(uint8_t type, size_t len)
{
    if (flights_ >= kFlights) {
        return false;
    }
    const size_t n = band::encode_frame(type, home_.band, numbers_.next(), content(), len, frame_);
    if (n == 0 || !host_.send(home_.main, frame_, n)) {
        return false;
    }
    flight_[flights_++] = type;
    return true;
}

// What was told and not confirmed goes out again
void BandUnit::radio_restarted()
{
    for (int i = 0; i < flying_count_; i++) {
        told_[flying_[i].row] = kNoValue;  // see sent()
    }
    knows_tune_ = knows_tune_ && !flies(band::MSG_TUNE_STATE);
    flights_ = 0;
    flying_count_ = 0;
    skin_answer_ = skin_answer_ || skin_flying_;
    skin_flying_ = false;
    switch_answer_ = switch_answer_ >= 0 ? switch_answer_ : switch_flying_;
    switch_flying_ = -1;
    telling_ = false;
    tell_plugged_ = port_ != band::PORT_KEEP;
}

bool BandUnit::flies(uint8_t type) const { return std::find(flight_, flight_ + flights_, type) != flight_ + flights_; }

void BandUnit::sent(const uint8_t to[6], bool arrived)
{
    if (telling_ && same(to, former_.main)) {
        telling_ = false;
        if (arrived) {
            former_ = {};
        }
        return;
    }
    if (!on_ || flights_ == 0 || !same(to, home_.main)) {
        return;
    }
    const uint8_t type = flight_[0];
    std::copy(flight_ + 1, flight_ + flights_, flight_);
    flights_--;
    // Only the word on it may be lost, and the message there. So nobody knows what the main board
    // has now, and it goes out again also if it went back meanwhile to what was told before
    if (type == band::MSG_CHANGED) {
        for (int i = 0; i < flying_count_; i++) {
            told_[flying_[i].row] = arrived ? flying_[i].value : kNoValue;
        }
        flying_count_ = 0;
        skin_answer_ = skin_answer_ || (skin_flying_ && !arrived);
        skin_flying_ = false;
        switch_answer_ = switch_answer_ >= 0 || arrived ? switch_answer_ : switch_flying_;
        switch_flying_ = -1;
    } else if (type == band::MSG_TUNE_STATE) {
        tune_told_ = tune_flying_;
        knows_tune_ = in_ && arrived;
    } else if (type == band::MSG_HELLO && arrived) {
        told_news_ = said_news_;
    } else if (type == band::MSG_MIDI) {
        out_.sent(arrived);
    } else if (type == band::MSG_KEYBOARD && !arrived) {
        tell_plugged_ = port_ != band::PORT_KEEP;
    }
}

void BandUnit::received(const uint8_t from[6], bool to_all, const uint8_t *data, size_t len, int64_t at, int64_t now)
{
    if (!on_ || over_ != Over::No) {
        return;
    }
    band::Frame f;
    const band::Bad bad = band::decode_frame(data, len, f);
    if (bad != band::Bad::Nothing) {
        bad_ += bad != band::Bad::Magic;  // other things use ESP-NOW too
        return;
    }
    if (to_all && f.type == band::MSG_HERE) {
        here(from, f, now);
        return;
    }
    if (f.type == band::MSG_CALL || f.type == band::MSG_INVITE) {
        // Ours is about to say HERE, and takes us back with that. If it has said so, it knows from
        // our HELLO that we are there
        const bool ours = home_.is(from, f.band);
        if (free(now) && !(ours && (f.type == band::MSG_INVITE || heard_ != 0))) {
            bad_ += !free_.received(from, to_all, f, now);
        }
        return;
    }
    if (same(from, kNobody) || !same(from, home_.main) || f.band == band::kNoBand || f.band != home_.band) {
        return;
    }
    if (!(to_all ? all_ : ours_).take(f.seq)) {
        return;
    }
    if (to_all != (f.type == band::MSG_BEAT)) {
        bad_++;
        return;
    }
    if (!to_all) {
        spoken_ = now;
        gap_ = kHelloEvery;
    }
    message(f, at, now);
}

void BandUnit::here(const uint8_t from[6], const band::Frame &f, int64_t now)
{
    band::Here h;
    if (f.band == band::kNoBand || !band::decode(f.content, f.len, h)) {
        bad_++;
        return;
    }
    if (!same(from, home_.main)) {
        if (former_.is(from, f.band)) {
            tell_former();
        }
        return;  // another band, or somebody who took the name of ours
    }
    const bool other_band = f.band != home_.band;  // the first one, or it has forgotten everything
    if (other_band || !knows_run_ || run_ != h.run) {
        if (in_) {
            lose();
        }
        if (knows_run_ && run_ != h.run) {
            host_.new_clock();
            heard_ = 0;  // it was off, which is no gap of the radio
            if (home_.for_now()) {
                end(Over::Ended);
                return;
            }
        }
        knows_run_ = true;
        run_ = h.run;
        all_.restart();
        ours_.restart();
        hurry_hello(now);
    }
    if (!all_.take(f.seq)) {
        return;
    }
    if (heard_ != 0 && now - heard_ > kGap) {
        gaps_++;
        longest_gap_ = std::max(longest_gap_, now - heard_);
    }
    heard_ = now;
    if (other_band) {
        home_.band = f.band;
        home_.place = 0;
    }
    home_.channel = h.channel;
    memset(home_.name, 0, sizeof home_.name);  // so that two can be compared as they are
    memcpy(home_.name, h.name, strnlen(h.name, sizeof home_.name - 1));
}

void BandUnit::message(const band::Frame &f, int64_t at, int64_t now)
{
    const uint8_t *p = f.content;
    bool ok = true;
    switch (f.type) {
    case band::MSG_WELCOME: {
        band::Welcome w;
        ok = band::decode(p, f.len, w);
        if (ok && w.place == 0 && in_) {
            lose();
        } else if (ok && w.place != 0) {
            in_ = true;
            home_.join(w.flags);
            knows_tune_ = false;  // it may have forgotten that, and asks for settings by itself
            home_.place = w.place;
        }
        break;
    }
    case band::MSG_BYE: {
        band::Bye b;
        ok = band::decode(p, f.len, b);
        if (ok && b.reason == band::BYE_REMOVED) {
            end(Over::Removed);
        } else if (ok && in_) {
            lose();  // tick() says HELLO again, once a second
        }
        break;
    }
    case band::MSG_PING: {
        band::Ping ping;
        ok = band::decode(p, f.len, ping);
        if (ok && in_ && !ping.answer) {
            uint16_t notes = 0;
            uint8_t who = 0;
            host_.played(notes, who);
            const uint32_t held = static_cast<uint32_t>(std::max<int64_t>(now - at, 0));
            post(band::MSG_PING, band::encode(band::answer(ping, held, host_.clock(), notes, who), content()));
        }
        break;
    }
    case band::MSG_MIDI: {
        band::Midi m;
        ok = band::decode(p, f.len, m);
        if (ok && in_) {
            keys_.message(m, now, host_);
        }
        break;
    }
    case band::MSG_KEYBOARD: {
        band::Keyboard k;
        ok = band::decode(p, f.len, k);
        if (ok && in_) {
            host_.keyboard(k);
        }
        break;
    }
    case band::MSG_PORT: {
        band::Port port;
        ok = band::decode(p, f.len, port);
        if (ok && in_) {
            asked_ = port.use;
            allow_port();
            tell_plugged_ = port_ != band::PORT_KEEP;  // after each one, so that it is not lost
        }
        break;
    }
    case band::MSG_SETTINGS: {
        band::SettingsAsk a;
        ok = band::is_settings_ask(p, f.len) && band::decode(p, f.len, a);
        if (ok && in_) {
            answer_settings(a.first);
        }
        break;
    }
    case band::MSG_SETTING: {
        band::Values v;
        ok = band::decode(p, f.len, v);
        for (int i = 0; ok && in_ && i < v.count; i++) {
            if (v.at[i].number == band::SET_SKIN) {
                // Not one of the host's rows. A number it cannot keep counts as none
                const uint16_t skin = v.at[i].value <= band::kMostSkin ? v.at[i].value : 0;
                skin_answer_ = host_.set_skin(static_cast<uint8_t>(skin)) || skin_answer_;
                skin_seen_ = host_.skin();
                continue;
            }
            host_.set(v.at[i].number, v.at[i].value);
            if (v.at[i].number == band::SET_SHARES_PORT) {
                switch_answer_ = listed_row(band::SET_SHARES_PORT);
            }
        }
        break;
    }
    case band::MSG_TUNE: {
        band::Tune t;
        ok = band::decode(p, f.len, t);
        if (ok && in_) {
            order_.clock = 0;  // the one that still waits
            if (t.clock) {
                order_ = t;
                clock_at_ = now;
                start_tune(now);
            } else {
                host_.tune(t);
            }
        }
        break;
    }
    case band::MSG_BEAT: {
        band::Beat b;
        ok = band::decode(p, f.len, b);
        if (ok) {
            bars_.take(b);
        }
        break;
    }
    default:
        break;  // from a later version, or not meant for a unit
    }
    bad_ += !ok;
}

void BandUnit::hurry_hello(int64_t now) { hello_at_ = now - kHelloEvery; }

// What the main board asked for, if the instrument lets the band have its port
void BandUnit::allow_port()
{
    const uint8_t use = host_.shares_port() ? asked_ : static_cast<uint8_t>(band::PORT_KEEP);
    if (use != port_) {
        const bool opens = port_ == band::PORT_KEEP;
        use_port(use);
        tell_plugged_ = tell_plugged_ || opens;  // KEYBOARD after each PORT that is not 0
    }
}

void BandUnit::use_port(uint8_t use)
{
    if (use == port_) {
        return;
    }
    if (port_ == band::PORT_KEEP || use == band::PORT_KEEP) {
        out_ = band::KeySender();  // the main board knows what it asked for
        host_.plugged(plugged_);
    } else {
        out_.let_go();  // as the port does here
    }
    port_ = use;
    tell_plugged_ = tell_plugged_ && use != band::PORT_KEEP;
    host_.port(use);
}

static bool same_keyboard(const band::Keyboard &a, const band::Keyboard &b)
{
    return a.plugged == b.plugged && a.vendor == b.vendor && a.product == b.product &&
           strncmp(a.name, b.name, sizeof a.name) == 0;
}

// What is played on the own port goes to the main board as its keys come here
void BandUnit::pass_on(int64_t now)
{
    uint8_t msg[3];
    int64_t at;
    for (int i = 0; i < kMostTaken; i++) {
        const Host::Next next = host_.next(msg, at);
        if (next == Host::Next::Nothing) {
            break;
        }
        if (port_ == band::PORT_KEEP) {
            continue;  // from before the change
        }
        if (next == Host::Next::LetGo) {
            out_.let_go();
        } else {
            out_.add(msg, 3, std::min(at, now));
        }
    }
    if (port_ == band::PORT_KEEP) {
        return;
    }
    band::Keyboard k = {};
    host_.plugged(k);
    if (!same_keyboard(k, plugged_)) {
        out_.let_go();  // the one before is gone, with everything it held
        plugged_ = k;
        tell_plugged_ = true;
    }
    if (tell_plugged_ && !flies(band::MSG_KEYBOARD)) {
        tell_plugged_ = !post(band::MSG_KEYBOARD, band::encode(plugged_, content()));
    }
    if (out_.due(now) && !flies(band::MSG_MIDI)) {
        band::Midi m;
        out_.make(now, m);
        if (!post(band::MSG_MIDI, band::encode(m, content()))) {
            out_.sent(false);
        }
    }
}

void BandUnit::hello(int64_t now)
{
    band::Hello h = {};
    host_.describe(h);
    h.place = home_.place;
    hello_at_ = now;
    said_news_ = news_;
    post(band::MSG_HELLO, band::encode(h, content()));
}

// The main board that had us may come back any time later, with us still in its list
void BandUnit::tell_former()
{
    if (telling_) {
        return;
    }
    const size_t len = band::encode(band::Bye{band::BYE_ELSEWHERE}, content());
    const size_t n = band::encode_frame(band::MSG_BYE, former_.band, numbers_.next(), content(), len, frame_);
    telling_ = n != 0 && host_.send(former_.main, frame_, n);
}

void BandUnit::answer_call(int64_t now)
{
    uint8_t to[6];
    uint32_t number;
    if (free_.due(now, to, number)) {
        band::Hello h = {};
        host_.describe(h);
        const uint8_t place = home_.is(to, number) && !home_.for_now() ? home_.place : 0;
        const size_t n = FreeUnit::answer(h, place, numbers_.next(), frame_);
        if (n) {
            host_.send(to, frame_, n);  // it calls again if this one gets lost
        }
    }
}

void BandUnit::answer_settings(uint16_t first)
{
    const int total = std::min(host_.rows(), kMostRows);
    page_.total = static_cast<uint16_t>(total);
    page_.first = first;
    page_.count = 0;
    for (int i = first; i < total && page_.count < band::kMaxSettingRows; i++) {
        host_.row(i, page_.row[page_.count++]);
    }
    if (!post(band::MSG_SETTINGS, band::encode(page_, content()))) {
        return;  // the main board asks again
    }
    for (int i = 0; i < page_.count; i++) {  // encode() has put in how many fit
        told_[first + i] = page_.row[i].value;
        listed_[first + i] = true;
    }
}

int BandUnit::listed_row(uint16_t number)
{
    band::SettingRow row;
    for (int i = 0; i < std::min(host_.rows(), kMostRows); i++) {
        if (listed_[i]) {
            host_.row(i, row);
            if (row.number == number) {
                return i;
            }
        }
    }
    return -1;
}

void BandUnit::tell_values()
{
    band::Values v = {};
    int rows = 0;  // in v after the skin
    const uint8_t skin = host_.skin();
    if (skin != skin_seen_) {  // set on its own page, so the main board does not know it
        skin_seen_ = skin;
        skin_answer_ = true;
    }
    if (skin_answer_) {
        v.at[v.count].number = band::SET_SKIN;
        v.at[v.count++].value = std::min<uint16_t>(host_.skin(), band::kMostSkin);
    }
    // values() writes one for each row, and there is room for kMostRows. One with more offers the
    // first of them only, see answer_settings(), and tells no change: docs/band-protocol.md
    const int total = host_.rows();
    if (total <= kMostRows) {
        host_.values(now_);
    }
    bool with_switch = false;
    for (int i = 0; total <= kMostRows && i < total && v.count < band::kMaxValues; i++) {
        if (listed_[i] && now_[i] != kNoValue && (now_[i] != told_[i] || i == switch_answer_)) {
            band::SettingRow row;
            host_.row(i, row);
            v.at[v.count].number = row.number;
            v.at[v.count].value = now_[i];
            flying_[rows].row = static_cast<uint16_t>(i);
            flying_[rows++].value = now_[i];
            v.count++;
            with_switch = with_switch || i == switch_answer_;
        }
    }
    if (!v.count || !post(band::MSG_CHANGED, band::encode(v, content()))) {
        flying_count_ = 0;
        return;  // what did not go out still differs, or is still to be answered
    }
    flying_count_ = rows;
    skin_flying_ = skin_answer_;
    skin_answer_ = false;
    if (with_switch) {
        switch_flying_ = switch_answer_;
        switch_answer_ = -1;
    }
}

// As exactly as tick() is called. Without the main board's network the shared clock goes on by
// itself for a while, see SharedClock, and after that nobody knows the time.
void BandUnit::start_tune(int64_t now)
{
    const uint64_t clock = host_.clock();
    if (!clock) {
        order_.clock = now - clock_at_ < kNoClock ? order_.clock : 0;
        return;
    }
    clock_at_ = now;
    if (clock >= order_.clock) {
        order_.clock = 0;
        host_.tune(order_);
    }
}

void BandUnit::keep(int64_t now)
{
    // Whether it belongs to this band, and for how long, cannot wait: without its place it would
    // come back as a stranger. Only a forged message could change these all the time.
    const bool urgent = home_.for_now() != kept_.for_now() || home_.place != kept_.place;
    if (memcmp(&home_, &kept_, sizeof home_) != 0 && now - kept_at_ >= (urgent ? kKeepSoon : kKeepEvery)) {
        kept_ = home_;
        kept_at_ = now;
        changed_ = true;
    }
}

void BandUnit::tell_tune(int64_t now)
{
    band::TuneState t = {};
    host_.tune_state(t);
    if (order_.clock) {
        t.phase = band::TUNE_WAITING;
        t.id = order_.id;
        t.song = order_.song;
    }
    const bool runs = t.phase == band::TUNE_PLAYING && now - tune_at_ >= band::kTuneStateEveryMs * 1000LL;
    if (knows_tune_ && !runs && same_tune(t, tune_told_)) {
        return;
    }
    tune_flying_ = t;
    tune_at_ = now;
    post(band::MSG_TUNE_STATE, band::encode(t, content()));
}

void BandUnit::tick(int64_t now)
{
    if (!on_ || over_ != Over::No) {
        return;
    }
    keep(now);
    keys_.tick(now, host_);
    const State s = state(now);
    waits_from_ = s == State::Waiting ? waits_from_ : now;
    if (s == State::Looking) {
        if (in_) {
            lose();
        }
        answer_call(now);  // only a unit that is free has heard one
        return;
    }
    if (s == State::Waiting) {
        if (now - hello_at_ >= kHelloEvery && !flies(band::MSG_HELLO)) {
            hello(now);
        }
        answer_call(now);
        return;
    }
    if (order_.clock) {
        start_tune(now);
    }
    allow_port();  // the switch may have moved on the page
    pass_on(now);
    // The main board shows a link to our page from this, so it goes out until it has arrived
    const bool tried = said_news_ == news_;
    if (told_news_ != news_ && now - hello_at_ >= (tried ? kHelloEvery : kSoonest) && !flies(band::MSG_HELLO)) {
        hello(now);
    }
    // It drops a unit that was out of reach for some seconds and is silent from then on, which
    // we only notice by this. Counted up to the last HERE, so that nothing is said into a gap.
    if (heard_ - spoken_ >= kSilence && heard_ > hello_at_ && now - hello_at_ >= gap_ && !flies(band::MSG_HELLO)) {
        gap_ = std::min(2 * gap_, kMostGap);
        hello(now);
    }
    if (now - values_at_ < kValuesEvery) {
        return;
    }
    values_at_ = now;
    if (!flies(band::MSG_CHANGED)) {
        tell_values();
    }
    if (!flies(band::MSG_TUNE_STATE)) {
        tell_tune(now);
    }
}
