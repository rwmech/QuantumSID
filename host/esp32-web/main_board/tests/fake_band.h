/*
 * fake_band.h
 * Description: units, a radio that loses, repeats and delays, and a clock, so that a PC can let
 *              a whole band play
 * Status: complete for what units of version 1 do
 * Required: conductor.h, common/band_protocol.h, tests/test.h from the top of the repo
 *
 * The unit in here follows docs/band-protocol.md and is not the code of a real unit.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <string.h>

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "conductor.h"
#include "test.h"

namespace fake {

using Bytes = std::vector<uint8_t>;

struct Setting {
    uint16_t number;
    uint8_t kind;
    int low, high;
    uint16_t value;
    std::string name;
};

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0};  // the hotspot of the main board

class Unit : public band::KeyReceiver::Out {
public:
    uint8_t id[6];
    std::string name;
    uint8_t kind = band::UNIT_SID;
    uint16_t abilities = band::CAN_TUNES | band::CAN_SETTINGS | band::CAN_VOLUME | band::CAN_MUTE;
    bool on = true;
    bool near = true;   // else it runs and nothing gets through
    bool hears = true;  // else it is only heard
    int channel = 0;    // as the main board says
    std::vector<Setting> settings;
    int early = 0;    // "put everything to rest" before it was in, so it gets lost
    int presses = 0;  // of settings that are a press
    // The skin of the band, band::SET_SKIN, which it gets only with CAN_SKIN
    int skins = 0;              // SETTINGs of it
    uint16_t skin = 0xffff;     // the last one, 0xffff for none
    bool answers_skin = true;   // else it takes it and never says so
    int skin_answer = -1;       // the skin it says it has, -1 for the one it got

    uint32_t band = band::kNoBand, run = 0;
    bool minds = true;  // speaks up when it hears the main board and is not spoken to
    int place = 0;
    bool asks_again = true;
    uint8_t last_bye = 0xff;
    // In no band: it answers CALL, and an INVITE takes it into this one after `travel`
    bool solo = false, accepts = true;
    int home = 0;  // the place it has in this band, if it only gave up waiting for it
    int travel = 2000000;
    int calls = 0, invites = 0;
    bool always = false;
    bool sounding[16][128] = {};
    std::vector<Bytes> heard;  // MIDI as it came
    int rests = 0, gones = 0;
    int again = 0;  // starts of a note that sounds already
    band::Keyboard keyboard = {};
    int keyboards = 0;
    uint8_t port = 0xff;  // the last PORT, 0xff for none
    int opened = 0;       // PORT that was not 0
    band::TuneState tune = {};
    band::Tune tune_order = {};  // the last one
    std::vector<uint8_t> orders;
    band::BarClock bars;
    uint16_t notes = 0;
    uint8_t played = 0;
    band::KeyReceiver keys;
    std::vector<Bytes> out;  // frames to send

    void midi(const uint8_t msg[3], uint16_t) override
    {
        heard.push_back({msg[0], msg[1], msg[2]});
        const uint8_t channel = msg[0] & 15;
        if ((msg[0] & 0xf0) == 0x90 && msg[2]) {
            again += sounding[channel][msg[1]];
            sounding[channel][msg[1]] = true;
            notes++;
            played |= band::PLAYED_RADIO;
        } else if ((msg[0] & 0xf0) == 0x80 || (msg[0] & 0xf0) == 0x90) {
            sounding[channel][msg[1]] = false;
        } else if ((msg[0] & 0xf0) == 0xb0 && (msg[1] == 120 || msg[1] == 123)) {
            memset(sounding[channel], 0, sizeof sounding[channel]);
        }
    }
    void rest() override
    {
        rests++;
        memset(sounding, 0, sizeof sounding);
    }
    void gone() override
    {
        gones++;
        memset(sounding, 0, sizeof sounding);
    }
    int sounds() const
    {
        int n = 0;
        for (const auto &c : sounding) {
            for (const bool s : c) {
                n += s;
            }
        }
        return n;
    }

    void start_again()
    {
        band = band::kNoBand;
        place = 0;
        run = 0;
        asks_again = true;
        numbers_ = band::Numbers(static_cast<uint16_t>(numbers_.next() - 30));  // close to the old ones
        keys = band::KeyReceiver();
        memset(sounding, 0, sizeof sounding);
    }
    template <typename Message>
    void say(uint8_t type, Message m)
    {
        uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
        const size_t n = band::encode(m, content);
        const size_t size = band::encode_frame(type, band, numbers_.next(), content, n, frame);
        out.push_back(Bytes(frame, frame + size));
    }
    void change(uint16_t number, uint16_t value)
    {
        for (Setting &s : settings) {
            if (s.number == number) {
                s.value = value;
                band::Values v = {};
                v.count = 1;
                v.at[0].number = number;
                v.at[0].value = value;
                say(band::MSG_CHANGED, v);
            }
        }
    }
    uint16_t value(uint16_t number) const
    {
        for (const Setting &s : settings) {
            if (s.number == number) {
                return s.value;
            }
        }
        return 0xffff;
    }

    band::Hello describe() const
    {
        band::Hello h = {};
        memcpy(h.id, id, sizeof h.id);
        h.kind = kind;
        h.fw[1] = 2;
        h.abilities = abilities;
        h.ip = 0x0004a8c0 + (static_cast<uint32_t>(id[5]) << 24);
        strncpy(h.name, name.c_str(), sizeof h.name - 1);
        return h;
    }
    // Power off and on while it is free
    void alone()
    {
        start_again();
        solo = true;
        arrive_at_ = 0;
    }

    void tick(int64_t now)
    {
        keys.tick(now, *this);
        if (arrive_at_ && now >= arrive_at_) {
            arrive_at_ = 0;
            solo = false;
            band = call_band_;
            run = 0;
            asks_again = true;
        }
        if (solo) {
            return;
        }
        if (band && asks_again && now >= hello_at_) {
            hello_at_ = now + band::kHelloEveryMs * 1000;
            band::Hello h = describe();
            h.place = static_cast<uint8_t>(place ? place : home);
            say(band::MSG_HELLO, h);
        }
        if (place && tune.phase == band::TUNE_PLAYING && now >= tune_at_) {
            tune_at_ = now + 1000000;
            say(band::MSG_TUNE_STATE, tune);
        }
    }

    void frame(const uint8_t *data, size_t len, bool to_all, int64_t now)
    {
        using namespace band;
        Frame f;
        if (!CHECK(decode_frame(data, len, f) == Bad::Nothing)) {
            return;
        }
        if (f.type == MSG_CALL) {
            Call call;
            CHECK(decode(f.content, f.len, call));
            CHECK(to_all);
            calls++;
            if (solo && !arrive_at_) {
                Hello h = describe();
                h.place = static_cast<uint8_t>(home);
                h.flags = HELLO_FREE;
                this->band = kNoBand;
                say(MSG_HELLO, h);
            }
            return;
        }
        if (f.type == MSG_INVITE) {
            Invite in;
            CHECK(decode(f.content, f.len, in));
            CHECK(!to_all);
            CHECK(memcmp(in.main, kMain, 6) == 0);
            CHECK(in.channel == 6 && strcmp(in.ssid, "QuantumBand-1A2B") == 0);
            invites++;
            if (solo && accepts && !arrive_at_) {
                arrive_at_ = now + travel;
                call_band_ = f.band;
                always = !(in.flags & JOIN_FOR_NOW);
            }
            return;
        }
        if (solo) {
            return;
        }
        if (f.type == MSG_HERE) {
            Here h;
            if (!CHECK(decode(f.content, f.len, h))) {
                return;
            }
            channel = h.channel;
            if (h.run != run) {
                run = h.run;
                this->band = f.band;
                asks_again = true;
                hello_at_ = 0;
                all_.restart();
                one_.restart();
                spoken_at_ = now;
            } else if (minds && now - spoken_at_ > 3000000) {
                asks_again = true;
            }
            return;
        }
        if (f.band != this->band || !(to_all ? all_ : one_).take(f.seq)) {
            return;
        }
        spoken_at_ = now;
        switch (f.type) {
        case MSG_WELCOME: {
            Welcome w;
            CHECK(decode(f.content, f.len, w));
            place = home = w.place;  // kept, and said again after BYE_UNKNOWN
            always = !(w.flags & JOIN_FOR_NOW);
            asks_again = w.place == 0;
            break;
        }
        case MSG_BYE: {
            Bye b;
            CHECK(decode(f.content, f.len, b));
            last_bye = b.reason;
            keys.leave(*this);
            place = 0;
            asks_again = b.reason == BYE_UNKNOWN;
            if (b.reason == BYE_REMOVED) {
                home = 0;
                solo = true;
            }
            break;
        }
        case MSG_PING: {
            Ping p;
            CHECK(decode(f.content, f.len, p));
            say(MSG_PING, answer(p, 100, 0, notes, played));
            played = 0;
            break;
        }
        case MSG_MIDI: {
            Midi m;
            CHECK(decode(f.content, f.len, m));
            if (place) {
                keys.message(m, now, *this);
            }
            early += !place && (m.flags & MIDI_REST);
            break;
        }
        case MSG_KEYBOARD:
            CHECK(decode(f.content, f.len, keyboard));
            keyboards++;
            break;
        case MSG_PORT: {
            Port use;
            CHECK(decode(f.content, f.len, use));
            port = use.use;
            opened += use.use != PORT_KEEP;
            break;
        }
        case MSG_SETTINGS: {
            SettingsAsk ask;
            CHECK(decode(f.content, f.len, ask));
            SettingsPage page = {};
            page.total = static_cast<uint16_t>(settings.size());
            page.first = ask.first;
            for (size_t i = ask.first; i < settings.size() && page.count < kMaxSettingRows; i++) {
                SettingRow &r = page.row[page.count++];
                const Setting &s = settings[i];
                r.number = s.number;
                r.kind = s.kind;
                r.low = static_cast<int16_t>(s.low);
                r.high = static_cast<int16_t>(s.high);
                r.value = s.value;
                strncpy(r.name, s.name.c_str(), sizeof r.name - 1);
            }
            uint8_t content[kMaxContent], bytes[kMaxFrame];
            const size_t n = encode(page, content);
            const size_t size = encode_frame(MSG_SETTINGS, this->band, numbers_.next(), content, n, bytes);
            out.push_back(Bytes(bytes, bytes + size));
            break;
        }
        case MSG_SETTING: {
            Values v;
            CHECK(decode(f.content, f.len, v));
            for (int i = 0; i < v.count; i++) {
                if (v.at[i].number == SET_SKIN) {
                    CHECK(abilities & CAN_SKIN);
                    CHECK(v.at[i].value <= kMostSkin);
                    skins++;
                    skin = v.at[i].value;
                    if (!answers_skin) {
                        v.at[i] = v.at[--v.count];
                        i--;
                    } else if (skin_answer >= 0) {
                        v.at[i].value = static_cast<uint16_t>(skin_answer);
                    }
                    continue;
                }
                for (Setting &s : settings) {
                    if (s.number == v.at[i].number) {
                        CHECK(v.at[i].value <= s.high - s.low);
                        s.value = v.at[i].value;
                        presses += s.kind == SETTING_PRESS;
                    }
                }
            }
            if (v.count) {
                say(MSG_CHANGED, v);
            }
            break;
        }
        case MSG_TUNE: {
            Tune t;
            CHECK(decode(f.content, f.len, t));
            orders.push_back(t.action);
            static const uint8_t kThen[] = {TUNE_PLAYING, TUNE_NONE, TUNE_PAUSED, TUNE_PLAYING};
            tune_order = t;
            tune.phase = kThen[t.action & 3];
            say(MSG_TUNE_STATE, tune);
            break;
        }
        case MSG_BEAT: {
            Beat b;
            CHECK(decode(f.content, f.len, b));
            bars.take(b);
            break;
        }
        default:
            break;
        }
    }

private:
    band::Numbers numbers_{4711};
    band::Arrivals one_, all_;
    int64_t hello_at_ = 0, tune_at_ = 0, spoken_at_ = 0, arrive_at_ = 0;
    uint32_t call_band_ = 0;
};

// The main board, its units, and what is between them
class Band : public Conductor::Radio {
public:
    int lost = 0;       // of a hundred frames
    int unsure = 0;     // of a hundred that arrive, how many are said to be lost
    int twice = 0;      // of a hundred that arrive, how many do so again
    int delay = 800;    // microseconds
    int jitter = 400;
    bool deaf = false;  // confirmations do not come at all
    int64_t now = 1000000;
    int64_t shared = 777000000;  // the clock of the hotspot is that much ahead
    std::vector<std::unique_ptr<Unit>> units;
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    std::unique_ptr<Conductor> main;
    uint32_t sent = 0;
    int invites = 0, ports = 0;
    uint8_t lose_type = 0;  // the next messages of this type do not arrive
    int lose_next = 0;
    int lose_skip = 0;   // of that type that still arrive first
    int doubt_next = 0;  // of that type that arrive and are said to be lost
    uint8_t refuse_type = 0;  // the radio here does not even take frames of this type
    int refused = 0;          // so many it did not take
    test::Random random{2026};

    explicit Band(int count = 1)
    {
        start(77);
        for (int i = 0; i < count; i++) {
            auto u = std::make_unique<Unit>();
            const uint8_t id[6] = {0xa0, 0xb0, 0xc0, 0, 0, static_cast<uint8_t>(i + 1)};
            memcpy(u->id, id, sizeof id);
            u->name = "Unit " + std::to_string(i + 1);
            u->settings = {{1, band::SETTING_VALUE, 0, 255, 180, "Volume"},     {2, band::SETTING_SWITCH, 0, 1, 0, "Mute"},
                           {3, band::SETTING_SWITCH, 0, 1, 1, "Voice 1"},       {16, band::SETTING_VALUE, 0, 2047, 900, "Cutoff"},
                           {17, band::SETTING_VALUE, -36, 36, 36, "Transpose"}, {18, band::SETTING_PRESS, 0, 1, 0, "Next"}};
            units.push_back(std::move(u));
        }
    }
    void start(uint32_t run)
    {
        main.reset(new Conductor(*this, *rows));
        main->begin(0x1234567, run, kMain, "QuantumBand", "QuantumBand-1A2B", 6);
        main->shared_clock(shared);
    }

    // Everybody joins
    bool gather()
    {
        pass(1500);
        for (auto &u : units) {
            main->add(u->id, now);
        }
        pass(1500);
        bool all = true;
        for (auto &u : units) {
            all = all && u->place;
        }
        return CHECK(all);
    }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        CHECK(len > 0 && len <= band::kMaxFrame);
        if (refuse_type && frame[3] == refuse_type) {
            refused++;
            return false;
        }
        sent++;
        invites += frame[3] == band::MSG_INVITE;
        ports += frame[3] == band::MSG_PORT;
        for (size_t i = 0; i < units.size(); i++) {
            if (memcmp(units[i]->id, to, 6) != 0) {
                continue;
            }
            const bool mine = frame[3] == lose_type && !(lose_skip && lose_skip--);
            const bool gone = mine && lose_next;
            const bool doubt = mine && !gone && doubt_next;
            lose_next -= gone;
            doubt_next -= doubt;
            const bool arrives = reach(*units[i]) && !gone && !hit(lost);
            for (int n = arrives ? 1 + hit(twice) : 0; n > 0; n--) {
                air_.push_back({at(), kToUnit, static_cast<int>(i), true, Bytes(frame, frame + len)});
            }
            if (!deaf) {
                air_.push_back({at(), kConfirm, static_cast<int>(i), arrives && !hit(unsure) && !doubt, Bytes(frame, frame + len)});
            }
        }
        return true;
    }
    void send_all(const uint8_t *frame, size_t len) override
    {
        for (size_t i = 0; i < units.size(); i++) {
            if (reach(*units[i]) && !hit(lost)) {
                air_.push_back({at(), kToAll, static_cast<int>(i), true, Bytes(frame, frame + len)});
            }
        }
    }

    void pass(int ms)
    {
        for (const int64_t end = now + ms * 1000LL; now < end; now += 500) {
            while (!air_.empty() && air_.front().at <= now) {
                const Event e = air_.front();
                air_.pop_front();
                Unit &u = *units[e.unit];
                if (e.what == kConfirm) {
                    main->sent(u.id, Conductor::number_of(e.data.data(), e.data.size()), e.good, now);
                } else if (e.what == kToMain) {
                    main->received(e.data.data(), e.data.data() + 6, e.data.size() - 6, now);
                } else if (u.on) {
                    u.frame(e.data.data(), e.data.size(), e.what == kToAll, now);
                }
            }
            if (now % 10000 == 0) {
                main->tick(now);
                for (auto &u : units) {
                    if (u->on) {
                        u->tick(now);
                    }
                }
            }
            for (size_t i = 0; i < units.size(); i++) {
                for (Bytes &b : units[i]->out) {
                    Bytes with(units[i]->id, units[i]->id + 6);  // the address it comes from
                    with.insert(with.end(), b.begin(), b.end());
                    for (int n = units[i]->on && units[i]->near && !hit(lost) ? 1 + hit(twice) : 0; n > 0; n--) {
                        air_.push_back({at(), kToMain, static_cast<int>(i), true, with});
                    }
                }
                units[i]->out.clear();
            }
        }
    }
    void play(uint8_t status, uint8_t d1, uint8_t d2)
    {
        const uint8_t msg[3] = {status, d1, d2};
        main->key(msg, sizeof msg, now);
    }
    void play_on(int device, uint8_t status, uint8_t d1, uint8_t d2)
    {
        const uint8_t msg[3] = {status, d1, d2};
        main->key(device, msg, sizeof msg, now);
    }
    const Conductor::View &view()
    {
        main->view(view_, now);
        return view_;
    }

private:
    enum { kToUnit, kToAll, kToMain, kConfirm };
    struct Event {
        int64_t at;
        int what, unit;
        bool good;
        Bytes data;
    };
    static bool reach(const Unit &u) { return u.on && u.near && u.hears; }
    int hit(int percent) { return percent && static_cast<int>(random.below(100)) < percent; }
    int64_t at()  // frames stay in order
    {
        last_ = std::max(last_, now + delay + static_cast<int64_t>(random.below(static_cast<uint32_t>(jitter) + 1)));
        return last_;
    }

    std::deque<Event> air_;
    int64_t last_ = 0;
    Conductor::View view_;
};

}  // namespace fake
