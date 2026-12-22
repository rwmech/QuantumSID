/*
 * both.h
 * Description: main boards and units with their real code, main/band_unit.cpp and main/band_free.h,
 *              and between them a radio that loses, repeats and delays. For the tests with both
 * Status: complete for live playing and loops
 * Required: conductor.h, main/band_unit.h, common/band_protocol.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <string.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "band_unit.h"
#include "conductor.h"
#include "test.h"

namespace {

using Bytes = std::vector<uint8_t>;
using Result = Conductor::Result;

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0}, kNext[6] = {0xa0, 0xb0, 0xc0, 1, 0, 1};
constexpr uint32_t kBand = 0x1234567;

// As main/unit.cpp has it, with three settings if wanted. What it stores, its setting Band, and when
// it listens as a free unit or as one of a band are as there
struct Unit : BandUnit::Host {
    explicit Unit(uint8_t last) : id{0xa0, 0xb0, 0xc0, 0, 0, last} {}
    uint8_t id[6];
    std::unique_ptr<BandUnit> me{new BandUnit(*this)};
    BandLife life;
    FreeUnit ears;  // on Solo
    bool band = false;
    BandUnit::Home stored = {};
    bool stored_band = false;
    bool on = true;
    bool deaf = false;   // what is sent to it gets lost
    bool mute = false;   // what it sends gets lost
    int from_type[256] = {}, to_type[256] = {};  // frames it has sent and that were sent to it, by type
    bool fresh = false;  // nobody has chosen anything on its page
    bool settings = false;
    bool has_switch = false;  // and setting 6 among them, the switch of its port as on the SID
    uint16_t abilities = band::CAN_TUNES;
    int value[4] = {180, 0, 900, 1};
    // The skin of the band, with CAN_SKIN in abilities as unit.cpp says it
    bool takes_skin = false;
    uint8_t skin_is = 0;
    int skins = 0;  // SETTINGs of it
    bool down[16][128] = {};
    uint8_t controller[16][128] = {};
    int rests = 0, gones = 0;
    int started = 0;
    int keyboards = 0;
    band::Keyboard keyboard_is = {};
    std::vector<Bytes> all;  // every message
    band::TuneState tune_now = {};
    std::vector<uint8_t> orders;
    std::vector<std::pair<const uint8_t *, Bytes>> out;
    // Its own USB port, with CAN_PORT
    band::Keyboard on_port = {};
    uint8_t port_use = band::PORT_KEEP;
    int ports = 0;                // PORT that changed something
    bool own[16][128] = {};       // what it plays from its port itself
    std::deque<std::pair<Bytes, int64_t>> port_in;  // what the port has played and when, for BandUnit

    int sounds() const
    {
        int n = 0;
        for (const auto &channel : down) {
            n += static_cast<int>(std::count(std::begin(channel), std::end(channel), true));
        }
        return n;
    }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        const bool first = memcmp(to, kMain, 6) == 0;
        CHECK(first || memcmp(to, kNext, 6) == 0);
        out.push_back({first ? kMain : kNext, Bytes(frame, frame + len)});
        return true;
    }
    uint64_t clock() override { return 0; }
    void describe(band::Hello &h) override
    {
        memcpy(h.id, id, sizeof h.id);
        h.kind = band::UNIT_SID;
        h.abilities = abilities;
        strcpy(h.name, id[5] == 1 ? "SID unit" : "Other unit");
    }
    void keyboard(const band::Keyboard &k) override { keyboards++, keyboard_is = k; }
    void left() override {}
    // Or a list as long as the SID's in host/esp32-web/main/offers.cpp: its 23 numbers with their
    // kinds and ranges, then 77 for each of its three sounds, of which every seventh starts below 0
    bool sid_list = false;
    std::map<uint16_t, uint16_t> sid_value;  // in steps above the lowest
    static constexpr int kSidRows = 23 + 3 * 77;
    static void sid_row(int i, band::SettingRow &r)
    {
        static const struct {
            uint16_t number;
            uint8_t kind;
            int16_t low, high;
        } kFixed[23] = {{1, band::SETTING_VALUE, 0, 255}, {2, band::SETTING_SWITCH, 0, 1}, {3, band::SETTING_SWITCH, 0, 1},
                        {4, band::SETTING_SWITCH, 0, 1}, {5, band::SETTING_SWITCH, 0, 1}, {6, band::SETTING_SWITCH, 0, 1},
                        {16, band::SETTING_CHOICE, 0, 2}, {17, band::SETTING_CHOICE, 0, 19}, {18, band::SETTING_VALUE, -36, 36},
                        {19, band::SETTING_SWITCH, 0, 1}, {20, band::SETTING_SWITCH, 0, 1}, {21, band::SETTING_SWITCH, 0, 1},
                        {22, band::SETTING_CHOICE, 0, 111}, {23, band::SETTING_CHOICE, 0, 111}, {24, band::SETTING_CHOICE, 0, 111},
                        {25, band::SETTING_PRESS, 0, 1}, {26, band::SETTING_PRESS, 0, 1}, {27, band::SETTING_PRESS, 0, 1},
                        {28, band::SETTING_PRESS, 0, 1}, {29, band::SETTING_PRESS, 0, 1}, {30, band::SETTING_PRESS, 0, 1},
                        {31, band::SETTING_PRESS, 0, 1}, {32, band::SETTING_PRESS, 0, 1}};
        r = {};
        if (i < 23) {
            r.number = kFixed[i].number;
            r.kind = kFixed[i].kind;
            r.low = kFixed[i].low;
            r.high = kFixed[i].high;
        } else {
            const int part = (i - 23) / 77, field = (i - 23) % 77;
            r.number = static_cast<uint16_t>(0x1000 + part * 0x100 + field);
            r.kind = band::SETTING_VALUE;
            r.low = static_cast<int16_t>(field % 7 ? 0 : -64);
            r.high = static_cast<int16_t>(field % 7 ? 255 : 63);
        }
        strcpy(r.name, "Setting");
    }
    uint16_t sid(uint16_t number) const
    {
        const auto v = sid_value.find(number);
        return v == sid_value.end() ? 0 : v->second;
    }

    // The SID keeps every value in its range (qsid::field_set() and settings::set() see to that). A
    // test that puts one outside it here is wrong, and fails at once: until lane listfix a main board
    // refused the whole page for it and asked for that page for ever, which hid such a mistake as a
    // list that never came. `loose` is an instrument of a maker with that bug, which the main board
    // takes now, with the highest value of the row, see docs/band-protocol.md
    bool loose = false;
    bool in_range(const band::SettingRow &r) const { return loose || r.kind == band::SETTING_PRESS || r.value <= r.high - r.low; }

    int rows() override { return sid_list ? kSidRows : settings ? 3 + has_switch : 0; }
    void row(int i, band::SettingRow &r) override
    {
        if (sid_list) {
            sid_row(i, r);
            r.value = r.kind == band::SETTING_PRESS ? 0 : sid(r.number);
            CHECK(in_range(r));
            return;
        }
        static const uint16_t kNumbers[] = {1, 2, 16, band::SET_SHARES_PORT};
        static const int16_t kHigh[] = {255, 1, 2047, 1};
        r = {};
        r.number = kNumbers[i];
        r.kind = i == 1 || i == 3 ? band::SETTING_SWITCH : band::SETTING_VALUE;
        r.high = kHigh[i];
        r.value = static_cast<uint16_t>(value[i]);
        strcpy(r.name, "Setting");
        CHECK(in_range(r));
    }
    void values(uint16_t *to) override
    {
        if (!sid_list) {
            std::copy(value, value + rows(), to);
            return;
        }
        for (int i = 0; i < kSidRows; i++) {
            band::SettingRow r;
            sid_row(i, r);
            to[i] = r.kind == band::SETTING_PRESS ? 0xffff : sid(r.number);
        }
    }
    void set(uint16_t number, uint16_t v) override
    {
        sets.push_back({number, v});
        if (!sid_list) {
            value[number == 1 ? 0 : number == 2 ? 1 : number == band::SET_SHARES_PORT ? 3 : 2] = v;
            return;
        }
        for (int i = 0; i < kSidRows; i++) {  // what offers.cpp would refuse is refused here
            band::SettingRow r;
            sid_row(i, r);
            if (r.number == number && r.kind != band::SETTING_PRESS) {
                CHECK(v <= r.high - r.low);
                sid_value[number] = v;
            }
        }
    }
    std::vector<std::pair<uint16_t, uint16_t>> sets;  // every value of a SETTING that came, in order
    // As sid_unit.cpp: the switch counts also while it is not listed
    bool shares_port() override { return sid_list ? sid(band::SET_SHARES_PORT) != 0 : value[3] != 0; }
    bool set_skin(uint8_t number) override
    {
        skins++;
        CHECK(number <= band::kMostSkin);
        skin_is = takes_skin ? number : skin_is;
        return takes_skin;
    }
    uint8_t skin() override { return skin_is; }
    void tune(const band::Tune &t) override
    {
        orders.push_back(t.action);
        tune_now.phase = t.action == band::TUNE_STOP ? band::TUNE_NONE : t.action == band::TUNE_PAUSE ? band::TUNE_PAUSED : band::TUNE_PLAYING;
    }
    void tune_state(band::TuneState &t) override { t = tune_now; }
    void played(uint16_t &notes, uint8_t &who) override { notes = static_cast<uint16_t>(started), who = 0; }

    void midi(const uint8_t msg[3], uint16_t) override
    {
        all.push_back(Bytes(msg, msg + 3));
        const int kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0x80 || kind == 0x90) {
            down[channel][msg[1]] = kind == 0x90 && msg[2];
            started += down[channel][msg[1]];
        } else if (kind == 0xb0 && msg[1] >= 120) {
            memset(down[channel], 0, sizeof down[channel]);
        } else if (kind == 0xb0) {
            controller[channel][msg[1]] = msg[2];
        }
    }
    void quiet()
    {
        memset(down, 0, sizeof down);
        memset(controller, 0, sizeof controller);
    }
    void port(uint8_t use) override
    {
        ports++;
        port_use = use;
        memset(own, 0, sizeof own);  // a change lets go of everything the port holds
        port_in.clear();
    }
    Next next(uint8_t msg[3], int64_t &at) override
    {
        if (port_in.empty()) {
            return Next::Nothing;
        }
        memcpy(msg, port_in.front().first.data(), 3);
        at = port_in.front().second;
        port_in.pop_front();
        return Next::Message;
    }
    void plugged(band::Keyboard &k) override { k = on_port; }
    // A key on what is plugged into its port, as sid_unit.cpp takes it
    void press(int64_t now, uint8_t status, uint8_t note, uint8_t velocity)
    {
        const int kind = status & 0xf0;
        if (port_use != band::PORT_SEND && (kind == 0x80 || kind == 0x90)) {
            own[status & 15][note] = kind == 0x90 && velocity;
        }
        if (port_use != band::PORT_KEEP) {
            port_in.push_back({Bytes{status, note, velocity}, now});
        }
    }
    int own_sounds() const
    {
        int n = 0;
        for (const auto &channel : own) {
            n += static_cast<int>(std::count(std::begin(channel), std::end(channel), true));
        }
        return n;
    }
    void rest() override { rests++, quiet(); }
    void gone() override { gones++, quiet(); }

    void power_up(uint32_t seed, int64_t now)
    {
        me.reset(new BandUnit(*this));
        life = BandLife(stored);
        band = stored_band;
        if (!life.begin()) {
            band = false;
            save();
        }
        ears.start(seed);
        seed_ = seed;
        choice_ = 0;
        quiet();
        out.clear();
        tick(now);
    }
    void received(const uint8_t from[6], bool to_all, const Bytes &data, int64_t now)
    {
        band::Frame f;
        if (me->on()) {
            me->received(from, to_all, data.data(), data.size(), now, now);
        } else if (band::decode_frame(data.data(), data.size(), f) == band::Bad::Nothing) {
            ears.received(from, to_all, f, now);
        }
    }
    void tick(int64_t now)
    {
        const bool wanted = band && life.home().set();
        if (wanted != me->on() || choice_ != life.choice()) {
            // As unit.cpp: invited again by the main board it has, it keeps the band's skin
            me->stop(wanted && me->on() && memcmp(life.home().main, me->home().main, 6) == 0);
            choice_ = life.choice();
            if (wanted) {
                me->start(life.home(), seed_ += 12345, now, life.former());
            }
        }
        BandUnit::Home to;
        if (!me->on()) {
            uint8_t whom[6];
            uint32_t number;
            if (ears.due(now, whom, number)) {
                band::Hello h = {};
                describe(h);
                uint8_t frame[band::kMaxFrame];
                send(whom, frame, FreeUnit::answer(h, 0, answers_++, frame));
            }
            if (ears.take_invite(to)) {
                life.invited(to);
                band = true;
                save();
            }
            return;
        }
        me->tick(now);
        if (me->over() != BandUnit::Over::No) {
            life.over(me->removed());
            band = false;
            save();
        } else if (me->take_invite(to)) {
            life.invited(to);
            save();
        } else {
            life.update(me->home());
            if (me->take_changed()) {
                save();
            }
        }
    }
    bool in(int64_t now) const { return me->on() && me->state(now) == BandUnit::State::In; }

private:
    void save() { stored = life.home(), stored_band = band; }

    uint32_t seed_ = 1, choice_ = 0;
    uint16_t answers_ = 0;
};

struct Both {
    enum What { kToUnit, kToAll, kToMain, kMainHears, kUnitHears };

    // A main board
    struct Board : Conductor::Radio {
        Both &both;
        const uint8_t *const id;
        const uint32_t band;
        const char *const ssid;
        std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
        std::unique_ptr<Conductor> me;

        Board(Both &both, const uint8_t *id, uint32_t band, const char *ssid) : both(both), id(id), band(band), ssid(ssid) {}
        void power_up(uint32_t run, const Conductor::Kept *kept = nullptr, const Conductor::More &more = {})
        {
            me.reset(new Conductor(*this, *rows));
            me->begin(band, run, id, "QuantumBand", ssid, 6);
            if (kept) {
                me->restore(*kept, more);
            }
        }
        bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
        {
            Unit &u = memcmp(to, both.other.id, 6) == 0 ? both.other : both.unit;
            CHECK(memcmp(to, u.id, 6) == 0);
            const Bytes data(frame, frame + len);
            const int lost = both.lost;
            both.lost = both.loses ? both.loses(u, data) : lost;
            both.fly(*this, u, kToUnit, data);
            both.lost = lost;
            return true;
        }
        void send_all(const uint8_t *frame, size_t len) override
        {
            both.fly(*this, both.unit, kToAll, Bytes(frame, frame + len));
            if (both.two) {
                both.fly(*this, both.other, kToAll, Bytes(frame, frame + len));
            }
        }
    };

    Unit unit{1}, other{2};
    const bool two;
    Board board{*this, kMain, kBand, "QuantumBand-1A2B"};
    Board next{*this, kNext, kBand + 1, "QuantumBand-3C4D"};  // another band close by, off at first
    std::unique_ptr<Conductor> &main = board.me;
    int64_t now = 1000000;
    int lost = 0, twice = 0;  // of a hundred
    int delay = 800;          // microseconds, at most that much more
    bool silent = false;      // nothing is confirmed, whether it arrives or not
    test::Random random{2026};

    explicit Both(bool two = false) : two(two)
    {
        main_starts(77, nullptr);
        unit_starts(unit);
        other.on = two;
        if (two) {
            unit_starts(other);
        }
    }
    void main_starts(uint32_t run, const Conductor::Kept *kept, const Conductor::More &more = {})
    {
        board.power_up(run, kept, more);
        air_.clear();
    }
    void main_restarts(uint32_t run)
    {
        Conductor::Kept kept;
        Conductor::More more;
        main->keep(kept, more);
        main_starts(run, &kept, more);
    }
    // Power off and on, so with what it has stored. One that has nothing has had this main board
    // chosen on its own page, unless it is fresh
    void unit_starts(Unit &u)
    {
        if (!u.stored.set() && !u.fresh) {
            u.stored.magic = BandUnit::Home::kMagic;
            strcpy(u.stored.ssid, "QuantumBand-1A2B");
            memcpy(u.stored.main, kMain, 6);
            u.stored_band = true;
        }
        u.power_up(random.next(), now);
    }
    // Nobody has it, and nobody has chosen anything
    void unpack(Unit &u)
    {
        u.fresh = true;
        u.stored = {};
        u.stored_band = false;
        unit_starts(u);
    }
    bool finds(Conductor &by, const Unit &u)  // as one that is free
    {
        by.view(view, now);
        return std::any_of(view.found, view.found + view.found_count,
                           [&](const auto &f) { return f.free && memcmp(f.id, u.id, 6) == 0; });
    }
    Conductor::Is is(Conductor &by, int place)
    {
        by.view(view, now);
        return view.unit[place - 1].is;
    }
    // Milliseconds until it is so, -1 if not in that time
    int until(int most, const std::function<bool()> &so)
    {
        for (int ms = 0; ms <= most; ms += 10) {
            if (so()) {
                return ms;
            }
            pass(10);
        }
        return -1;
    }
    bool join()
    {
        pass(1500);
        CHECK(main->add(unit.id, now) == Result::Ok);
        pass(1500);
        if (two) {
            CHECK(main->add(other.id, now) == Result::Ok);
            pass(1500);
            CHECK(other.in(now));
        }
        return CHECK(here()) && CHECK(unit.in(now));
    }
    bool here()
    {
        main->view(view, now);
        return view.unit[0].here;
    }
    void play(uint8_t status, uint8_t d1, uint8_t d2)
    {
        const uint8_t msg[3] = {status, d1, d2};
        main->key(msg, sizeof msg, now);
    }

    // What is sent meanwhile is lost, also what `act` sends
    void nothing_arrives(int ms, const std::function<void()> &act = [] {})
    {
        const int before = lost;
        lost = 100;
        act();
        pass(ms);
        lost = before;
    }

    void pass(int ms)
    {
        for (const int64_t end = now + ms * 1000LL; now < end; now += 500) {
            if (each) {
                each();
            }
            while (!air_.empty() && air_.front().at <= now) {
                const Event e = air_.front();
                air_.pop_front();
                if (e.what == kToUnit || e.what == kToAll) {
                    if (e.unit->on) {
                        e.unit->received(e.board->id, e.what == kToAll, e.data, now);
                    }
                } else if (e.what == kUnitHears) {
                    e.unit->me->sent(e.board->id, e.good);
                } else if (!e.board->me) {
                    // it is off
                } else if (e.what == kToMain) {
                    e.board->me->received(e.unit->id, e.data.data(), e.data.size(), now);
                } else {
                    e.board->me->sent(e.unit->id, Conductor::number_of(e.data.data(), e.data.size()), e.good, now);
                }
            }
            if (now % 10000 == 0) {
                for (Board *b : {&board, &next}) {
                    if (b->me) {
                        b->me->tick(now);
                    }
                }
                if (unit.on) {
                    unit.tick(now);
                }
                if (two && other.on) {
                    other.tick(now);
                }
            }
            for (Unit *u : {&unit, &other}) {
                const auto out = std::move(u->out);
                u->out.clear();
                for (const auto &o : out) {
                    fly(o.first == kMain ? board : next, *u, kToMain, o.second);
                }
            }
        }
    }
    // The start of a key can get lost, and is not sent again: late is worse than never
    bool holds(uint8_t note)
    {
        for (int i = 0; i < 20 && !unit.down[0][note]; i++) {
            play(0x80, note, 0);
            play(0x90, note, 100);
            pass(100);
        }
        return unit.sounds() == 1 && unit.down[0][note];
    }
    Conductor::View view;
    std::function<void()> each;  // called twice a millisecond
    // If set: what of a hundred get lost of what a main board sends to that unit, this one included
    std::function<int(const Unit &, const Bytes &)> loses;

private:
    struct Event {
        int64_t at;
        Board *board;
        Unit *unit;
        What what;
        bool good;
        Bytes data;
    };
    bool hit(int percent) { return static_cast<int>(random.below(100)) < percent; }
    void fly(Board &b, Unit &u, What what, Bytes data)
    {
        last_ = std::max(last_, now + 300 + static_cast<int64_t>(random.below(static_cast<uint32_t>(delay))));  // in order
        const bool arrives = u.on && b.me && !(u.deaf && (what == kToUnit || what == kToAll)) && !(u.mute && what == kToMain) && !hit(lost);
        if (data.size() > 3) {
            (what == kToMain ? u.from_type : u.to_type)[data[3]]++;
        }
        for (int n = arrives ? 1 + hit(twice) : 0; n > 0; n--) {
            air_.push_back({last_, &b, &u, what, true, data});
        }
        if (what != kToAll) {  // a confirmation gets lost too
            air_.push_back({last_, &b, &u, what == kToUnit ? kMainHears : kUnitHears, arrives && !silent && !hit(lost / 2), data});
        }
    }

    std::deque<Event> air_;
    int64_t last_ = 0;
};

inline void bad_radio(Both &b)
{
    b.lost = 20;
    b.twice = 15;
    b.delay = 9000;
}

}  // namespace
