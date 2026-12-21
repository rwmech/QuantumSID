/*
 * band_free_test.cpp
 * Description: PC tests for band_free.h, band_search.h, band_ear.cpp and what band_unit.cpp does
 *              with them: several main boards and units on the same air, found, taken, taken out
 *              and switched off
 * Status: complete
 * Required: common/band_protocol.h, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "band_ear.h"
#include "band_free.h"
#include "band_search.h"
#include "band_unit.h"
#include "esp_now.h"
#include "test.h"

namespace {

constexpr int64_t kMs = 1000;
using Id = std::string;  // 6 bytes

Id id_of(int kind, int n) { return {2, 0, 0, 0, static_cast<char>(kind), static_cast<char>(n)}; }
const uint8_t *raw(const std::string &s) { return reinterpret_cast<const uint8_t *>(s.data()); }
Id id(const uint8_t *p) { return Id(reinterpret_cast<const char *>(p), 6); }

struct Node {
    virtual ~Node() = default;
    Id me;
    bool on = true;
    virtual void heard(const Id &from, bool to_all, const std::string &data) = 0;
    virtual void sent(const Id &to, bool arrived) = 0;
    virtual void tick() = 0;
};

struct Stage {
    struct Packet {
        Id from, to;  // to nobody in particular: empty
        std::string data;
        bool lost;
    };
    std::mt19937 random{7};
    int loss = 0;  // percent
    int64_t now = 5000 * kMs;
    std::vector<Node *> nodes;
    std::vector<Packet> air;
    std::vector<Packet> log;  // all that was ever sent

    void put(const Id &from, const Id &to, const uint8_t *frame, size_t len)
    {
        Packet p = {from, to, std::string(reinterpret_cast<const char *>(frame), len), static_cast<int>(random() % 100) < loss};
        air.push_back(p);
        log.push_back(p);
    }
    void run(int ms)
    {
        for (int i = 0; i < ms; i++) {
            now += kMs;
            std::vector<Packet> in;
            in.swap(air);
            for (const Packet &p : in) {
                bool arrived = false;
                for (Node *n : nodes) {
                    if (n->on && n->me != p.from && (p.to.empty() ? static_cast<int>(random() % 100) >= loss : n->me == p.to && !p.lost)) {
                        n->heard(p.from, p.to.empty(), p.data);
                        arrived = true;
                    }
                }
                for (Node *n : nodes) {
                    if (!p.to.empty() && n->on && n->me == p.from) {
                        n->sent(p.to, arrived && static_cast<int>(random() % 100) >= loss / 2);
                    }
                }
            }
            for (Node *n : nodes) {
                if (n->on) {
                    n->tick();
                }
            }
        }
    }
    // How often this went from one to another, or to anybody
    int count(uint8_t type, const Id &from, size_t since = 0) const
    {
        return static_cast<int>(std::count_if(log.begin() + static_cast<long>(since), log.end(), [&](const Packet &p) {
            return static_cast<uint8_t>(p.data[3]) == type && p.from == from;
        }));
    }
};

// As much of a main board as a unit needs to see
struct Band : Node {
    Band(Stage &s, int n) : stage(s)
    {
        me = id_of(1, n);
        number = 0x1000u + static_cast<uint32_t>(n);
        snprintf(ssid, sizeof ssid, "QuantumBand-00%02d", n);
        s.nodes.push_back(this);
    }
    Stage &stage;
    uint32_t number, run = 1;
    char ssid[band::kSsidSize] = {};
    bool says_here = true;
    int64_t here_at = 0, call_at = 0, ask_at = 0;
    uint16_t seq = 100, all_seq = 900;
    struct Member {
        int place;
        bool always;
    };
    std::map<Id, Member> members;
    std::set<Id> taken_out;       // and not told yet
    std::map<Id, int> found;      // free ones and their place
    std::map<Id, int64_t> found_at;
    std::set<Id> inside, waiting;
    std::set<Id> asking;          // invited until they are in
    std::set<Id> elsewhere;       // have told so

    uint8_t flags(const Member &m) const { return m.always ? 0 : band::JOIN_FOR_NOW; }
    template <typename T>
    void say(const Id &to, uint8_t type, const T &m)
    {
        uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
        const size_t len = band::encode(m, content);
        stage.put(me, to, frame, band::encode_frame(type, number, to.empty() ? all_seq++ : seq++, content, len, frame));
    }
    void welcome(const Id &to)
    {
        const auto m = members.find(to);
        const bool is = m != members.end();
        say(to, band::MSG_WELCOME,
            band::Welcome{static_cast<uint8_t>(is ? m->second.place : 0), 0, 12000, 4, is ? flags(m->second) : uint8_t{0}});
        if (is) {
            inside.insert(to);
            waiting.erase(to);
            asking.erase(to);
        } else {
            waiting.insert(to);
        }
    }
    band::Invite invite(const Member &m) const
    {
        band::Invite i = {};
        memcpy(i.main, me.data(), 6);
        i.channel = 6;
        i.flags = flags(m);
        strcpy(i.ssid, ssid);
        return i;
    }
    void take(const Id &who, bool always = true)
    {
        taken_out.erase(who);
        const auto had = members.find(who);
        const int place = had != members.end() ? had->second.place : static_cast<int>(members.size()) + 3;
        members[who] = {place, always};
        asking.insert(who);
    }
    void remove(const Id &who)
    {
        members.erase(who);
        inside.erase(who);
        taken_out.insert(who);
    }
    void restart()
    {
        run++;
        seq = static_cast<uint16_t>(stage.random());
        all_seq = static_cast<uint16_t>(stage.random());
        inside.clear();
        waiting.clear();
        asking.clear();
        found.clear();
        for (auto m = members.begin(); m != members.end();) {
            m = m->second.always ? std::next(m) : members.erase(m);
        }
    }
    void heard(const Id &from, bool, const std::string &data) override
    {
        band::Frame f;
        if (band::decode_frame(raw(data), data.size(), f) != band::Bad::Nothing) {
            CHECK(false);
            return;
        }
        if (f.type == band::MSG_HELLO) {
            band::Hello h;
            CHECK(band::decode(f.content, f.len, h) && id(h.id) == from);
            CHECK_EQ(f.band == band::kNoBand, (h.flags & band::HELLO_FREE) != 0);
            if (h.flags & band::HELLO_FREE) {
                found[from] = h.place;
                found_at[from] = stage.now;
                if (h.place && members.count(from)) {
                    asking.insert(from);  // it belongs here, so nobody has to say so
                }
                return;
            }
            if (f.band != number) {
                return;
            }
            found.erase(from);
            if (taken_out.count(from) && h.place) {
                say(from, band::MSG_BYE, band::Bye{band::BYE_REMOVED});
                return;
            }
            welcome(from);
        } else if (f.type == band::MSG_BYE && f.band == number) {
            band::Bye b;
            CHECK(band::decode(f.content, f.len, b));
            inside.erase(from);
            if (b.reason == band::BYE_ELSEWHERE) {
                members.erase(from);
                elsewhere.insert(from);
            }
        }
    }
    void sent(const Id &, bool) override {}
    void tick() override
    {
        if (says_here && stage.now - here_at >= band::kHereEveryMs * kMs) {
            here_at = stage.now;
            band::Here h = {};
            h.run = run;
            h.channel = 6;
            strcpy(h.name, "A band");
            strcpy(h.ssid, ssid);
            say({}, band::MSG_HERE, h);
        }
        if (stage.now - call_at >= band::kCallEveryMs * kMs) {
            call_at = stage.now;
            band::Call c = {};
            strcpy(c.ssid, ssid);
            say({}, band::MSG_CALL, c);
        }
        if (stage.now - ask_at >= 200 * kMs) {
            ask_at = stage.now;
            for (const Id &who : asking) {
                say(who, band::MSG_INVITE, invite(members[who]));
            }
            for (const Id &who : taken_out) {
                say(who, band::MSG_BYE, band::Bye{band::BYE_REMOVED});
            }
        }
    }
};

// A unit as unit.cpp runs it, with what stays over a power-off
struct Board : Node, BandUnit::Host {
    Board(Stage &s, int n) : stage(s)
    {
        me = id_of(2, n);
        s.nodes.push_back(this);
        power_on();
    }
    Stage &stage;
    BandHome stored = {};  // flash
    bool setting = false, stored_setting = false;  // Solo or Band, now and in flash
    int64_t unsaved = 0;                           // it is written after 2 s, as every setting is
    bool plays = false;                            // somebody does
    BandKeep keep;
    int writes = 0;

    BandLife life;
    std::unique_ptr<BandUnit> unit;
    FreeUnit ear;
    bool wanted = false, save = false;
    int set_to = -1;
    uint32_t choice = 0;
    int64_t housekeeping = 0;
    struct Heard {
        Id from;
        bool to_all;
        std::string data;
    };
    std::vector<Heard> ring;

    void power_on()
    {
        on = true;
        unit.reset(new BandUnit(*this));
        ear.start(stage.random());
        ring.clear();
        choice = 0;
        save = false;
        set_to = -1;
        life = BandLife(BandUnit::good(stored) ? stored : BandHome{});
        setting = stored_setting;
        unsaved = 0;
        keep = {};
        if (!life.begin()) {
            setting = false;
            store();
        }
        wanted = setting && life.home().set();
    }
    void store()
    {
        stored_setting = setting;
        stored = life.home();
        unsaved = 0;
        writes++;
    }
    void choose(bool band)  // on its page
    {
        setting = band;
        unsaved = stage.now;
    }
    void restart(int off_ms = 100)
    {
        on = false;
        stage.run(off_ms);
        power_on();
    }
    BandUnit::State state() const { return unit->state(stage.now); }
    bool in(const Band &b) const
    {
        return state() == BandUnit::State::In && life.home().is(raw(b.me), b.number) && b.inside.count(me);
    }
    bool solo() const { return !wanted && !unit->on() && !setting; }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        stage.put(me, id(to), frame, len);
        return true;
    }
    uint64_t clock() override { return 1; }
    void describe(band::Hello &h) override
    {
        memcpy(h.id, me.data(), 6);
        h.kind = band::UNIT_SID;
        strcpy(h.name, "A unit");
    }
    void keyboard(const band::Keyboard &) override {}
    void left() override {}
    int rows() override { return 0; }
    void row(int, band::SettingRow &) override {}
    void values(uint16_t *) override {}
    void set(uint16_t, uint16_t) override {}
    void played(uint16_t &, uint8_t &) override {}
    void midi(const uint8_t[3], uint16_t) override {}
    void rest() override {}
    void gone() override {}

    void heard(const Id &from, bool to_all, const std::string &data) override
    {
        if (unit->on()) {
            unit->received(raw(from), to_all, raw(data), data.size(), stage.now, stage.now);
        } else if (!wanted && ring.size() < 4) {
            const uint8_t type = static_cast<uint8_t>(data[3]);
            if (type == band::MSG_CALL || type == band::MSG_INVITE) {
                ring.push_back({from, to_all, data});
            }
        }
    }
    bool untold = false;  // the radio does not say how it went
    void sent(const Id &to, bool arrived) override
    {
        if (!untold) {
            unit->sent(raw(to), arrived);
        }
    }
    void tick() override
    {
        if (stage.now - housekeeping >= 200 * kMs) {
            housekeeping = stage.now;
            if (set_to >= 0) {
                choose(set_to);
                set_to = -1;
            }
            if (save) {
                save = false;
                keep.want(stage.now);
            }
            if (keep.due(stage.now, !plays)) {
                store();
            }
            if (unsaved && stage.now - unsaved >= 2000 * kMs) {
                stored_setting = setting;
                unsaved = 0;
            }
            wanted = setting && life.home().set();
            if (!wanted && !unit->on()) {
                listen();
            }
        }
        if (life.choice() != choice || wanted != unit->on()) {
            unit->stop();
            ring.clear();  // band_ear::open() starts empty too
            choice = life.choice();
            if (wanted) {
                unit->start(life.home(), stage.random(), stage.now, life.former());
            }
        }
        if (!unit->on()) {
            return;
        }
        unit->tick(stage.now);
        BandHome other;
        const bool kept = unit->take_changed();
        if (unit->over() != BandUnit::Over::No) {
            life.over(unit->removed());
            set_to = 0;
            save = true;
        } else if (unit->take_invite(other)) {
            life.invited(other);
            save = true;
        } else {
            life.update(unit->home());
            save = save || kept;
        }
    }
    void listen()
    {
        for (const Heard &h : ring) {
            band::Frame f;
            if (band::decode_frame(raw(h.data), h.data.size(), f) == band::Bad::Nothing) {
                ear.received(raw(h.from), h.to_all, f, stage.now);
            }
        }
        ring.clear();
        uint8_t to[6], frame[band::kMaxFrame];
        uint32_t number;
        if (ear.due(stage.now, to, number)) {
            band::Hello h = {};
            describe(h);
            send(to, frame, FreeUnit::answer(h, 0, 1, frame));
        }
        BandHome h;
        if (ear.take_invite(h)) {
            life.invited(h);
            save = true;
            set_to = 1;
        }
    }
};

// Into the band in the way somebody does it on the page
bool join(Stage &s, Band &b, Board &u, bool always = true)
{
    for (int i = 0; i < 60 && !b.found.count(u.me); i++) {
        s.run(500);
    }
    b.take(u.me, always);
    for (int i = 0; i < 60 && !u.in(b); i++) {
        s.run(100);
    }
    return u.in(b);
}

band::Frame frame_of(uint8_t type, uint32_t number, const std::string &content)
{
    return {type, number, 1, raw(content), content.size()};
}

template <typename T>
std::string content_of(const T &m)
{
    uint8_t c[band::kMaxContent];
    const size_t len = band::encode(m, c);
    return std::string(reinterpret_cast<const char *>(c), len);
}

}  // namespace

TEST(a_free_unit_is_found_and_taken)
{
    for (const int loss : {0, 50}) {
        Stage s;
        s.loss = loss;
        Band a(s, 1);
        Board u(s, 1);
        s.run(loss ? 20000 : 3600);
        CHECK(a.found.count(u.me) && a.found[u.me] == 0);
        CHECK(u.solo() && a.inside.empty() && u.writes == 0);
        a.take(u.me);
        s.run(loss ? 5000 : 1500);
        CHECK(u.in(a) && u.setting);
        CHECK_EQ(u.life.home().place, 3);
        s.run(3000);
        CHECK(u.stored.is(raw(a.me), a.number) && u.stored.place == 3 && !u.stored.for_now());
        // Nobody asks, and the answer to a CALL is for the ones that are free
        a.found.clear();
        s.run(20000);
        CHECK(a.found.empty() && u.in(a));
    }
}

TEST(a_unit_that_was_just_added_keeps_its_place)
{
    // It loses its power right after, and must not come back as a stranger
    Stage s;
    Band a(s, 1);
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(3000);
    u.restart();
    CHECK_EQ(u.life.home().place, 3);
    s.run(2000);
    CHECK(u.in(a) && a.waiting.empty());
    // Taken out while it was off: it is told, and waits for nobody
    u.on = false;
    a.remove(u.me);
    s.run(1000);
    u.power_on();
    s.run(3000);
    CHECK(u.solo() && u.life.removed() && a.waiting.empty());
    CHECK(u.writes < 10);
    // Over a bad radio it learns its place later than the rest
    for (int seed = 0; seed < 20; seed++) {
        Stage t;
        t.random.seed(static_cast<unsigned>(seed));
        Band c(t, 1);
        Board v(t, 1);
        t.run(4000);
        t.loss = 70;
        for (int i = 0; i < 600 && !v.in(c); i++) {
            c.take(v.me);
            t.run(100);
        }
        CHECK(v.in(c));
        t.run(2500);
        CHECK_EQ(v.stored.place, 3);
    }
}

TEST(only_an_invite_that_holds_takes_a_unit)
{
    Stage s;
    Band a(s, 1);
    const std::string good = content_of(a.invite({3, true}));
    const auto takes = [&](const Id &from, bool to_all, uint32_t number, const std::string &content) {
        FreeUnit f;
        f.start(1);
        BandHome h;
        const bool heard = f.received(raw(from), to_all, frame_of(band::MSG_INVITE, number, content), s.now);
        const bool taken = f.take_invite(h);
        CHECK_EQ(heard, taken);
        CHECK(!taken || (BandUnit::good(h) && !f.take_invite(h)));
        return taken;
    };
    CHECK(takes(a.me, false, a.number, good));
    CHECK(!takes(a.me, true, a.number, good));
    CHECK(!takes(a.me, false, band::kNoBand, good));
    CHECK(!takes(id_of(1, 2), false, a.number, good));  // in the name of somebody else
    CHECK(!takes(a.me, false, a.number, good.substr(0, 5)));
    std::string other = good;
    other.replace(8, 7, "Network");
    CHECK(!takes(a.me, false, a.number, other));
    // Again and again changes nothing
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(3000);
    const uint32_t choice = u.life.choice();
    const int writes = u.writes;
    for (int i = 0; i < 50; i++) {
        a.say(u.me, band::MSG_INVITE, a.invite({9, true}));
        s.run(20);
    }
    CHECK(u.in(a) && u.life.choice() == choice && u.writes == writes && u.life.home().place == 3);
}

TEST(every_band_that_calls_gets_its_answer)
{
    Stage s;
    Band a(s, 1), b(s, 2), c(s, 3);
    Board u(s, 1);
    s.run(15000);
    CHECK(a.found.count(u.me) && b.found.count(u.me) && c.found.count(u.me));
    CHECK(s.count(band::MSG_HELLO, u.me) <= 8);
    // Many that call all the time get no more answers than one
    FreeUnit f;
    f.start(99);
    int answers = 0, spread = 0;
    int64_t last = -10000000;
    const std::string call = content_of([] { band::Call x = {}; strcpy(x.ssid, "QuantumBand-0001"); return x; }());
    for (int64_t now = 1000000; now < 61000000; now += 10000) {
        f.received(raw(id_of(5, static_cast<int>(now / 10000 % 50))), true, frame_of(band::MSG_CALL, 5, call), now);
        uint8_t to[6];
        uint32_t number;
        if (f.due(now, to, number)) {
            CHECK(now - last >= FreeUnit::kEvery);
            last = now;
            answers++;
        }
        CHECK_EQ(f.called(), now);
    }
    CHECK(answers >= 25 && answers <= 30);
    // Not all at the same moment, and the first answer comes soon
    std::set<int64_t> times;
    for (uint32_t seed = 1; seed <= 20; seed++) {
        FreeUnit g;
        g.start(seed * 2654435761u);
        g.received(raw(a.me), true, frame_of(band::MSG_CALL, 5, call), 1000000);
        uint8_t to[6];
        uint32_t number;
        int64_t at = 1000000;
        while (!g.due(at, to, number) && at < 2000000) {  // a bug fails, it does not hang
            at += 1000;
        }
        CHECK(at <= 1101000 && number == 5 && id(to) == a.me);
        times.insert(at);
        spread = std::max(spread, static_cast<int>(at - 1000000));
    }
    CHECK(times.size() >= 12 && spread > 50000);
    // Not to somebody who called long ago
    FreeUnit old;
    old.start(1);
    old.received(raw(a.me), true, frame_of(band::MSG_CALL, 5, call), 1000000);
    uint8_t to[6];
    uint32_t number;
    CHECK(!old.due(20000000, to, number));
}

TEST(a_unit_stays_in_its_band)
{
    Stage s;
    Band a(s, 1), b(s, 2);
    Board u(s, 1);
    CHECK(join(s, a, u));
    const auto ask = [&] {
        b.found.clear();
        for (int i = 0; i < 300; i++) {
            b.say(u.me, band::MSG_INVITE, b.invite({3, true}));
            s.run(200);
        }
        return b.found.empty() && u.life.home().is(raw(a.me), a.number);
    };
    CHECK(ask() && u.in(a));
    // Also while its main board is away
    a.on = false;
    CHECK(ask() && u.state() == BandUnit::State::Looking);
    a.on = true;
    s.run(2000);
    CHECK(u.in(a));
}

TEST(after_a_start_its_own_band_comes_first)
{
    for (const int own_back : {0, 3000, 10000, 14000, 40000}) {
        Stage s;
        Band a(s, 1), b(s, 2);
        Board u(s, 1);
        CHECK(join(s, a, u));
        s.run(3000);
        u.on = a.on = false;
        b.found.clear();
        s.run(1000);
        a.restart();
        u.power_on();
        for (int ms = 0; ms < own_back; ms += 200) {
            b.say(u.me, band::MSG_INVITE, b.invite({3, true}));  // somebody else tries it all the time
            CHECK(ms >= 14800 || (b.found.empty() && !u.unit->free(s.now)));
            s.run(200);
        }
        if (own_back > 15000) {
            CHECK(u.life.home().is(raw(b.me), b.number));  // and then it has
            continue;
        }
        a.on = true;
        s.run(2500);
        CHECK(u.in(a));
    }
    // Free, and nobody takes it: it still goes back by itself
    Stage s;
    Band a(s, 1), b(s, 2);
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(3000);
    u.on = a.on = false;
    b.found.clear();
    s.run(1000);
    u.power_on();
    s.run(40000);
    CHECK(b.found.count(u.me) && b.found[u.me] == 0 && u.unit->free(s.now));
    a.on = true;
    s.run(2000);
    CHECK(u.in(a) && !u.unit->free(s.now));
}

TEST(both_start_at_about_the_same_moment)
{
    for (const int apart : {-15400, -3000, 0, 3000, 14000, 15400, 30000}) {
        for (const int loss : {0, 40}) {
            Stage s;
            Band a(s, 1);
            Board u(s, 1);
            CHECK(join(s, a, u));
            s.run(3000);
            u.on = a.on = false;
            s.run(5000);
            s.loss = loss;
            a.restart();
            if (apart < 0) {
                a.on = true;
                s.run(-apart);
                u.power_on();
            } else {
                u.power_on();
                s.run(apart);
                a.on = true;
            }
            s.run(loss ? 12000 : 2500);
            CHECK(u.in(a) && a.waiting.empty() && a.members[u.me].place == 3);
        }
    }
}

TEST(the_place_is_for_the_band_it_belongs_to)
{
    // A main board that calls and has not said HERE yet
    for (const bool always : {true, false}) {
        Stage s;
        Band a(s, 1), b(s, 2);
        Board u(s, 1);
        CHECK(join(s, a, u, always));
        s.run(3000);
        u.on = false;
        a.says_here = false;
        a.found.clear();
        b.found.clear();
        s.run(1000);
        u.power_on();
        s.run(25000);
        CHECK(a.found.count(u.me) && b.found.count(u.me));
        CHECK_EQ(b.found[u.me], 0);
        // Only one that is always connected may be taken without asking
        CHECK_EQ(a.found[u.me], always ? 3 : 0);
        if (always) {  // and is asked to stay only for now, by the same one
            u.life.invited([&] {
                BandHome h = u.life.home();
                h.join(band::JOIN_FOR_NOW);
                return h;
            }());
            s.run(1000);
            a.found.clear();
            s.run(25000);
            CHECK(u.life.home().place == 3 && a.found.count(u.me) && a.found[u.me] == 0);
        }
    }
}

TEST(the_band_before_is_told_once)
{
    for (const int loss : {0, 60, 61, 62, 63, 64}) {
        Stage s;
        s.random.seed(static_cast<unsigned>(loss));
        Band a(s, 1), b(s, 2);
        Board u(s, 1);
        CHECK(join(s, a, u));
        s.run(3000);
        u.on = a.on = false;
        b.found.clear();
        s.run(500);
        u.power_on();
        s.run(21000);
        CHECK(join(s, b, u));
        CHECK(a.elsewhere.empty() && a.members.count(u.me));
        s.loss = loss;
        a.on = true;
        a.restart();
        s.run(loss ? 10000 : 1000);
        CHECK(a.elsewhere.count(u.me) && !a.members.count(u.me));
        s.loss = 0;
        s.run(1000);
        const int byes = s.count(band::MSG_BYE, u.me);
        s.run(20000);
        CHECK_EQ(s.count(band::MSG_BYE, u.me), byes);
        CHECK(u.in(b));
        // Back to the first one, and the second is told
        b.remove(u.me);
        s.run(1000);
        a.taken_out.clear();
        CHECK(join(s, a, u));
        // That one takes it out itself, so it need not hear anything when the second has it
        a.remove(u.me);
        s.run(1000);
        b.taken_out.clear();
        const size_t from = s.log.size();
        CHECK(join(s, b, u));
        s.run(5000);
        CHECK_EQ(s.count(band::MSG_BYE, u.me, from), 0);
    }
}

TEST(the_band_before_is_told_by_a_radio_that_restarted)
{
    Stage s;
    Band a(s, 1), b(s, 2);
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(3000);
    a.on = false;
    u.restart();
    s.run(16000);
    CHECK(join(s, b, u));
    u.untold = true;
    s.loss = 100;
    a.on = true;
    s.run(500);
    u.heard(a.me, true, s.log.back().data);  // whatever that was
    s.loss = 0;
    s.run(1000);
    const size_t from = s.log.size();
    s.run(1000);
    CHECK_EQ(s.count(band::MSG_BYE, u.me, from), 0);  // it waits to hear how the last one went
    u.untold = false;
    u.unit->radio_restarted();
    s.run(1000);
    CHECK_EQ(s.count(band::MSG_BYE, u.me, from), 1);
}

TEST(a_unit_that_is_taken_out_is_free_at_once)
{
    for (const int loss : {0, 50}) {
        Stage s;
        Band a(s, 1), b(s, 2);
        Board u(s, 1);
        CHECK(join(s, a, u));
        s.run(3000);
        s.loss = loss;
        a.remove(u.me);
        s.run(loss ? 3000 : 800);
        CHECK(u.solo() && u.life.removed() && u.life.home().place == 0);
        a.taken_out.clear();
        a.found.clear();
        b.found.clear();
        s.run(loss ? 30000 : 8000);
        CHECK(u.solo() && a.found.count(u.me) && a.found[u.me] == 0 && b.found.count(u.me));
        CHECK(!BandUnit::good(u.stored) || u.stored.place == 0);
        u.restart();
        CHECK(u.solo());
        CHECK(join(s, b, u) && !u.life.removed());
    }
    // Only its own main board can say so
    Stage s;
    Band a(s, 1), b(s, 2);
    Board u(s, 1);
    CHECK(join(s, a, u));
    b.say(u.me, band::MSG_BYE, band::Bye{band::BYE_REMOVED});
    b.number = a.number;
    b.say(u.me, band::MSG_BYE, band::Bye{band::BYE_REMOVED});
    s.run(500);
    CHECK(u.in(a));
}

TEST(a_unit_on_solo_is_not_taken_back_by_itself)
{
    Stage s;
    Band a(s, 1);
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(3000);
    u.choose(false);
    s.run(1000);
    CHECK(u.solo() && a.members.count(u.me));
    s.run(30000);
    CHECK(u.solo() && a.found.count(u.me) && a.found[u.me] == 0);
    u.restart();
    s.run(30000);
    CHECK(u.solo());
    // One press on the main board's page, or back to Band on its own
    u.choose(true);
    s.run(2000);
    CHECK(u.in(a));
}

TEST(a_unit_can_be_in_a_band_only_for_now)
{
    Stage s;
    Band a(s, 1);
    Board u(s, 1);
    CHECK(join(s, a, u, false));
    s.run(3000);
    CHECK(u.in(a) && u.stored.for_now());
    // Out of reach for a while is no end
    for (const int ms : {1000, 5000, 20000, 60000}) {
        s.loss = 100;
        s.run(ms);
        s.loss = 0;
        a.inside.clear();
        s.run(11000);
        CHECK(u.in(a));
    }
    // The unit starts again
    u.restart();
    CHECK(u.solo());
    s.run(30000);
    CHECK(u.solo() && a.found.count(u.me) && a.found[u.me] == 0);
    u.restart();
    CHECK(u.solo() && !u.stored.for_now());
    // The main board does
    a.members.clear();
    CHECK(join(s, a, u, false));
    a.on = false;
    s.run(5000);
    CHECK(!u.solo());
    a.restart();
    a.on = true;
    s.run(1000);
    CHECK(u.solo() && !u.life.removed());
    s.run(5000);
    CHECK(a.found.count(u.me) && a.waiting.empty());
}

TEST(the_power_may_go_off_at_any_moment)
{
    for (const int ms : {250, 400, 700, 1000, 1500, 2000, 2500, 4000}) {
        {  // after it was added
            Stage s;
            Band a(s, 1);
            Board u(s, 1);
            CHECK(join(s, a, u));
            s.run(ms);
            CHECK(u.stored_setting && u.stored.is(raw(a.me), a.number));
            u.restart();
            s.run(2000);
            CHECK(u.in(a));
        }
        {  // after it was taken out
            Stage s;
            Band a(s, 1);
            Board u(s, 1);
            CHECK(join(s, a, u));
            s.run(5000);
            a.remove(u.me);
            s.run(600);
            CHECK(u.solo());
            s.run(ms);
            u.restart();
            CHECK(u.solo());
            s.run(30000);
            CHECK(u.solo());
        }
        {  // twice, when it was only for now
            Stage s;
            Band a(s, 1);
            Board u(s, 1);
            CHECK(join(s, a, u, false));
            s.run(5000);
            u.restart();
            s.run(ms - 250);
            u.restart();
            CHECK(u.solo());
        }
    }
}

TEST(nothing_is_written_while_somebody_plays)
{
    Stage s;
    Band a(s, 1);
    Board u(s, 1);
    u.plays = true;
    CHECK(join(s, a, u));
    s.run(500);
    CHECK(u.writes == 0 && !u.stored_setting);
    u.plays = false;
    s.run(250);
    CHECK(u.stored_setting && u.stored.is(raw(a.me), a.number));
    // Not longer than any other setting waits, and both at the same time
    s.run(5000);
    u.plays = true;
    const int writes = u.writes;
    a.remove(u.me);
    s.run(1500);
    CHECK(u.solo() && u.writes == writes && u.stored_setting && u.stored.place != 0);
    s.run(1500);
    CHECK(u.writes == writes + 1 && !u.stored_setting && u.stored.place == 0);
}

TEST(a_unit_that_its_main_board_has_forgotten_is_free)
{
    Stage s;
    Band a(s, 1), b(s, 2);
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(5000);
    a.members.clear();  // its power went off before it had stored this unit
    a.restart();
    s.log.clear();
    s.run(13000);
    CHECK(u.state() == BandUnit::State::Waiting && !b.found.count(u.me));
    a.found.clear();
    s.run(9000);
    CHECK(b.found.count(u.me) && b.found[u.me] == 0);
    // That one knows it already, and is not told a second time
    CHECK(a.waiting.count(u.me) && std::none_of(s.log.begin(), s.log.end(), [&](const Stage::Packet &p) {
        band::Frame f;
        return p.from == u.me && p.to == a.me && p.data[3] == band::MSG_HELLO &&
               band::decode_frame(raw(p.data), p.data.size(), f) == band::Bad::Nothing && f.band == band::kNoBand;
    }));
    // The first one can still let it in, and then it is not free
    a.members[u.me] = {5, true};
    s.run(2000);
    b.found.clear();
    s.run(20000);
    CHECK(u.in(a) && !b.found.count(u.me));
    // Or the other one takes it
    a.members.clear();
    a.restart();
    CHECK(join(s, b, u));
    s.run(30000);
    CHECK(u.in(b));
}

TEST(a_unit_remembers_its_place_for_the_same_band_only)
{
    BandHome h = {};
    h.magic = BandHome::kMagic;
    h.band = 5;
    h.main[0] = 2;
    h.place = 4;
    strcpy(h.ssid, "QuantumBand-0001");
    strcpy(h.name, "A band");
    CHECK(h.is(h.main, 5) && !h.is(h.main, 6));
    BandHome again = h;
    again.place = 0;
    again.name[0] = 0;
    BandLife life(h);
    life.invited(again);
    CHECK(life.home().place == 4 && strcmp(life.home().name, "A band") == 0 && life.former().place == 0);
    // Its main board has forgotten everything, so this is another band on the same board
    again.band = 6;
    life.invited(again);
    CHECK(life.home().place == 0 && life.home().band == 6);
    CHECK(life.former().is(h.main, 5));
}

TEST(always_connect_can_be_changed_while_it_plays)
{
    Stage s;
    Band a(s, 1);
    Board u(s, 1);
    CHECK(join(s, a, u));
    s.run(5000);
    const int writes = u.writes;
    const uint32_t choice = u.life.choice();
    for (const bool always : {false, true, false}) {
        a.members[u.me].always = always;
        a.welcome(u.me);
        s.run(5000);
        CHECK(u.in(a) && u.stored.for_now() == !always && u.life.choice() == choice);
    }
    CHECK_EQ(u.writes, writes + 3);
    a.welcome(u.me);
    s.run(5000);
    CHECK_EQ(u.writes, writes + 3);  // the same is not stored again
    u.restart();
    CHECK(u.solo());
}

TEST(what_earlier_firmware_stored_is_always_connected)
{
    // Those two bytes were whatever was in memory
    BandHome h = {};
    int for_now = 0;
    for (int a = 0; a < 256; a++) {
        for (int b = 0; b < 256; b++) {
            h.flags = static_cast<uint8_t>(a);
            h.flags_again = static_cast<uint8_t>(b);
            for_now += h.for_now();
        }
    }
    CHECK_EQ(for_now, 128);  // of 65536, and never for 0 and 0
    h.flags = h.flags_again = 0;
    CHECK(!h.for_now());
    h.join(band::JOIN_FOR_NOW);
    CHECK(h.for_now());
    h.join(0);
    CHECK(!h.for_now());
    h.join(0xfe);  // what a later main board may mean by the others is not known
    CHECK(!h.for_now() && h.flags == 0);
}

TEST(a_free_unit_looks_on_other_channels)
{
    BandSearch look;
    constexpr int64_t kStep = 200000;
    int64_t now = 1000000, called = 0;
    BandSearch::Out out = {};
    int scans = 0;
    const auto run = [&](int seconds, bool may = true) {
        for (int i = 0; i < seconds * 5; i++) {
            now += kStep;
            out = look.step(now, may, called);
            scans += out.scan;
        }
    };
    const auto until_scan = [&](int seconds) {
        const int before = scans;
        for (int i = 0; i < seconds && scans == before; i++) {
            run(1);
        }
        return scans == before + 1;
    };
    run(9);
    CHECK(scans == 0 && out.listen == 0);
    CHECK(until_scan(3) && look.scans());
    // The strongest first, each channel once, and not where it is already
    const BandSearch::Found found[] = {{1, -50}, {11, -70}, {6, -20}, {11, -40}, {0, -10}}, one[] = {{11, -60}};
    look.found(found, 5, 6);
    run(1);
    CHECK_EQ(out.listen, 11);
    run(9);
    CHECK_EQ(out.listen, 11);
    run(2);
    CHECK_EQ(out.listen, 1);
    run(11);
    CHECK_EQ(out.listen, 0);  // nobody called: where the hotspot usually is
    // A CALL there keeps it there
    CHECK(until_scan(31));
    look.found(one, 1, 6);
    run(1);
    CHECK_EQ(out.listen, 11);
    const int before = scans;
    for (int i = 0; i < 60; i++) {
        called = now;
        run(3);
    }
    CHECK(out.listen == 11 && scans == before);
    // That one is gone
    run(12);
    CHECK_EQ(out.listen, 0);
    // A key, or somebody on the hotspot, in the middle of a scan
    CHECK(until_scan(45));
    run(1, false);
    CHECK(!look.scans() && scans >= 3);
    look.step(now += kStep, true, called);
    look.found(found, 5, 6);  // too late
    const int then = scans;
    run(12);
    CHECK(out.listen == 0 && scans == then);
    // And it stays where it is while somebody uses it
    CHECK(until_scan(45));
    look.found(one, 1, 6);
    run(1);
    run(60, false);
    CHECK_EQ(out.listen, 11);
    // Nobody wants it: less often after some minutes
    const auto minutes = [&](int n) {
        const int earlier = scans;
        for (int i = 0; i < 20 * n; i++) {
            run(3);
            look.found(nullptr, 0, 6);
        }
        return scans - earlier;
    };
    const int first = minutes(4);
    CHECK(first >= 6 && first <= 8);
    minutes(3);
    const int later = minutes(10);
    CHECK(later >= 4 && later <= 6);
}

TEST(a_scan_may_find_any_number_of_main_boards)
{
    BandSearch look;
    int64_t now = 0;
    while (!look.step(now += 200000, true, 0).scan && now < 3600000000LL) {  // a bug fails, it does not hang
    }
    BandSearch::Found all[13];
    for (uint8_t i = 0; i < 13; i++) {
        all[i] = {static_cast<uint8_t>(i + 1), static_cast<int8_t>(-50 - i)};
    }
    look.found(all, 13, 6);
    int seen = 0, last = 0;
    for (int i = 0; i < 70 * 5; i++) {
        const BandSearch::Out out = look.step(now += 200000, true, 0);
        if (out.scan) {
            break;
        }
        seen += out.listen && out.listen != last;
        last = out.listen;
        CHECK(out.listen <= 4);  // the strongest ones
    }
    CHECK_EQ(seen, BandSearch::kMost);
}

TEST(the_hotspot_is_not_left_on_a_channel_where_it_listened)
{
    BandSearch look;
    int64_t now = 0;
    while (!look.step(now += 200000, true, 0).scan && now < 3600000000LL) {  // a bug fails, it does not hang
    }
    const BandSearch::Found one[] = {{11, -60}};
    look.found(one, 1, 6);
    CHECK_EQ(look.step(now += 200000, true, 0).listen, 11);
    // Its own main board is there
    look.home();
    for (int i = 0; i < 100; i++) {
        CHECK_EQ(look.step(now += 200000, false, 0).listen, 0);
    }
}

TEST(a_stopped_scan_is_stopped_once)
{
    BandSearch look;
    int64_t now = 0;
    while (!look.step(now += 200000, true, 0).scan && now < 3600000000LL) {  // a bug fails, it does not hang
    }
    CHECK(look.step(now += 200000, false, 0).stop);
    CHECK(!look.step(now += 200000, false, 0).stop);
}

TEST(the_ear_hears_calls_and_nothing_else)
{
    Stage s;
    Band a(s, 1);
    const auto comes = [&](const Id &from, bool to_all, const std::string &frame) {
        std::string src = from, des = to_all ? std::string(6, '\xff') : id_of(2, 1);
        const esp_now_recv_info_t info = {reinterpret_cast<uint8_t *>(&src[0]), reinterpret_cast<uint8_t *>(&des[0]), nullptr};
        fake_now.receive(&info, raw(frame), static_cast<int>(frame.size()));
    };
    const auto frame = [&](uint8_t type, const std::string &content) {
        uint8_t f[band::kMaxFrame];
        return std::string(reinterpret_cast<const char *>(f), band::encode_frame(type, a.number, 1, raw(content), content.size(), f));
    };
    band::Call c = {};
    strcpy(c.ssid, a.ssid);
    const std::string call = frame(band::MSG_CALL, content_of(c)), invite = frame(band::MSG_INVITE, content_of(a.invite({3, true})));
    CHECK(band_ear::open() && band_ear::open() && fake_now.on && fake_now.told == nullptr);
    FreeUnit f;
    f.start(1);
    BandHome h;
    // A band that plays next to it fills nothing up
    for (int i = 0; i < 100; i++) {
        comes(a.me, true, frame(band::MSG_HERE, std::string(64, '\1')));
        comes(a.me, false, frame(band::MSG_MIDI, std::string(30, '\1')));
        comes(a.me, true, std::string(i, 'x'));
    }
    comes(a.me, true, call);
    comes(a.me, false, invite);
    band_ear::listen(f, 5000);
    CHECK(f.called() == 5000 && f.take_invite(h) && h.is(raw(a.me), a.number));
    // Damaged, too long, or more than fit: nothing happens
    std::string bad = invite;
    bad[20] ^= 1;
    comes(a.me, false, bad);
    comes(a.me, false, invite + std::string(60, 'x'));
    band_ear::listen(f, 6000);
    CHECK(!f.take_invite(h));
    comes(a.me, false, invite);  // what was there first stays
    for (int i = 0; i < 10; i++) {
        comes(a.me, true, call);
    }
    band_ear::listen(f, 7000);
    CHECK(f.called() == 7000 && f.take_invite(h));
    comes(a.me, false, invite);
    band_ear::listen(f, 8000);
    CHECK(f.called() == 7000 && f.take_invite(h));
    // Answers to many different ones keep one place in the list of the radio, which has 20
    for (int i = 0; i < 50; i++) {
        band_ear::say(raw(id_of(5, i)), raw(call), call.size());
    }
    CHECK(fake_now.sent.size() == 50 && fake_now.peers.size() == 1);
    band_ear::close();
    band_ear::close();
    CHECK(!fake_now.on);
    band_ear::say(raw(a.me), raw(call), call.size());
    CHECK(fake_now.sent.empty());
}
