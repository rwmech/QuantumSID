/*
 * band_unit_test.cpp
 * Description: PC tests for band_unit.cpp: a unit and a small main board talk over a radio that
 *              loses, repeats and delays messages
 * Status: complete
 * Required: common/band_protocol.h, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "band_air.h"
#include "test.h"

namespace {

using namespace air;

// Only as much of a main board as a unit needs to see
struct Main {
    explicit Main(Air &a) : air(a) {}
    Air &air;
    uint32_t band = 0x12345678, run = 1;
    bool on = true, allows = true, knows = false;
    bool deaf = false;  // says HERE and nothing else
    int place = 3;
    int64_t here_at = 0, ping_at = 0, ask_at = 0, heard_at = 0;
    band::Numbers to_all{60000}, to_unit{65000};
    band::Arrivals from_unit;
    band::KeySender keys;
    std::deque<uint8_t> flights;
    band::Hello hello = {};
    int hellos = 0;
    std::vector<int64_t> hello_times;
    std::map<int, std::string> names;
    std::map<int, int> values;  // by number
    int total = -1, have = 0;
    band::Ping pong = {};
    int pongs = 0;
    band::TuneState tune = {};
    int tunes = 0;
    int byes = 0;
    // What the port of the unit plays
    struct Port : band::KeyReceiver::Out {
        bool down[128] = {};
        int knob[128] = {};  // the last value of each controller
        int gones = 0, notes = 0, rests = 0;
        void midi(const uint8_t m[3], uint16_t) override
        {
            if ((m[0] & 0xf0) == 0xb0) {
                knob[m[1]] = m[2];
            }
            const bool on = (m[0] & 0xf0) == 0x90 && m[2];
            if (on || (m[0] & 0xf0) == 0x80) {
                down[m[1]] = on;
                notes += on;
            }
        }
        void rest() override
        {
            rests++;
            std::fill_n(down, 128, false);
        }
        void gone() override
        {
            gones++;
            std::fill_n(down, 128, false);
        }
        int held() const { return static_cast<int>(std::count(down, down + 128, true)); }
    } port;
    band::KeyReceiver from_port;
    band::Keyboard gear = {};
    int midis = 0, gears = 0;
    uint8_t buffer[band::kMaxFrame] = {};

    uint8_t *content() { return buffer + band::kHeaderSize; }
    template <typename T>
    void say(uint8_t type, const T &m)
    {
        const size_t len = band::encode(m, content());
        const size_t n = band::encode_frame(type, band, to_unit.next(), content(), len, buffer);
        flights.push_back(type);
        air.put(true, false, buffer, n);
    }
    band::Here here() const
    {
        band::Here h = {};
        h.run = run;
        h.channel = 6;
        strcpy(h.name, "The band");
        strcpy(h.ssid, "QuantumBand-12AB");
        return h;
    }
    template <typename T>
    void say_all(uint8_t type, const T &m)
    {
        const size_t len = band::encode(m, content());
        const size_t n = band::encode_frame(type, band, to_all.next(), content(), len, buffer);
        air.put(true, true, buffer, n);
    }
    void forget()
    {
        knows = false;
        tune = {};
        total = -1;
        have = 0;
        values.clear();
        names.clear();
        keys = band::KeySender();
        flights.clear();
    }
    void restart()
    {
        run++;
        forget();
        to_unit = band::Numbers(static_cast<uint16_t>(air.random()));
        to_all = band::Numbers(static_cast<uint16_t>(air.random()));
        from_unit.restart();
    }
    void sent(bool arrived)
    {
        if (flights.empty()) {
            return;
        }
        if (flights.front() == band::MSG_MIDI) {
            keys.sent(arrived);
        }
        flights.pop_front();
    }
    void welcome()
    {
        say(band::MSG_WELCOME, band::Welcome{static_cast<uint8_t>(allows ? place : 0), 0, 12000, 4});
    }
    void received(const std::string &data)
    {
        band::Frame f;
        if (band::decode_frame(reinterpret_cast<const uint8_t *>(data.data()), data.size(), f) != band::Bad::Nothing) {
            CHECK(false);
            return;
        }
        CHECK_EQ(f.band, band);
        if (f.type == band::MSG_HELLO) {
            CHECK(band::decode(f.content, f.len, hello));
            hellos++;
            hello_times.push_back(air.now);
            heard_at = air.now;
            from_unit.restart();
            from_unit.take(f.seq);
            if (deaf) {
                return;
            }
            knows = allows;
            welcome();
            return;
        }
        if (!from_unit.take(f.seq)) {
            return;
        }
        heard_at = air.now;
        if (!knows) {
            say(band::MSG_BYE, band::Bye{band::BYE_UNKNOWN});
            return;
        }
        band::SettingsPage page;
        band::Values v;
        switch (f.type) {
        case band::MSG_SETTINGS:
            CHECK(band::decode(f.content, f.len, page));
            if (page.first == have) {
                total = page.total;
                for (int i = 0; i < page.count; i++) {
                    names[page.row[i].number] = page.row[i].name;
                    values[page.row[i].number] = page.row[i].value;
                }
                have += page.count;
                ask_at = 0;
            }
            break;
        case band::MSG_CHANGED:
            CHECK(band::decode(f.content, f.len, v));
            for (int i = 0; i < v.count; i++) {
                values[v.at[i].number] = v.at[i].value;
            }
            break;
        case band::MSG_PING:
            CHECK(band::decode(f.content, f.len, pong) && pong.answer);
            pongs++;
            break;
        case band::MSG_TUNE_STATE:
            CHECK(band::decode(f.content, f.len, tune));
            tunes++;
            break;
        case band::MSG_BYE:
            byes++;
            knows = false;
            break;
        case band::MSG_MIDI: {
            band::Midi m;
            CHECK(band::decode(f.content, f.len, m));
            from_port.message(m, air.now, port);
            midis++;
            break;
        }
        case band::MSG_KEYBOARD:
            CHECK(band::decode(f.content, f.len, gear));
            gears++;
            break;
        default:
            CHECK(false);
        }
    }
    void tick()
    {
        if (!on) {
            return;
        }
        if (air.now - here_at >= band::kHereEveryMs * kMs) {
            here_at = air.now;
            say_all(band::MSG_HERE, here());
        }
        from_port.tick(air.now, port);
        if (knows && air.now - heard_at > band::kUnitGoneMs * kMs) {
            forget();  // and says nothing to it any more
        }
        if (!knows || deaf) {
            return;
        }
        if (flights.size() < 4 && keys.due(air.now)) {
            band::Midi m;
            keys.make(air.now, m);
            say(band::MSG_MIDI, m);
        }
        if (air.now - ping_at >= band::kPingEveryMs * kMs) {
            ping_at = air.now;
            band::Ping p = {};
            p.number = 5;
            p.sent_us = static_cast<uint64_t>(air.now);
            say(band::MSG_PING, p);
        }
        if ((total < 0 || have < total) && air.now - ask_at >= 100 * kMs) {
            ask_at = air.now;
            say(band::MSG_SETTINGS, band::SettingsAsk{static_cast<uint16_t>(have)});
        }
    }
};

struct Stage {
    Air air;
    Unit unit{air};
    Main main{air};

    static BandUnit::Home chosen()
    {
        BandUnit::Home h = {};
        h.magic = BandUnit::Home::kMagic;
        strcpy(h.ssid, "QuantumBand-12AB");
        memcpy(h.main, kMain, 6);
        return h;
    }
    void start() { unit.me.start(chosen(), 1234, air.now); }
    void run(int ms)
    {
        for (int i = 0; i < ms; i++) {
            air.now += kMs;
            main.tick();
            unit.me.tick(air.now);
            std::vector<Packet> packets;
            packets.swap(air.packets);
            std::stable_sort(packets.begin(), packets.end(), [](const Packet &a, const Packet &b) { return a.at < b.at; });
            for (const Packet &p : packets) {
                if (p.at > air.now) {
                    air.packets.push_back(p);
                } else if (p.to_unit) {
                    unit.me.received(kMain, p.to_all, reinterpret_cast<const uint8_t *>(p.data.data()), p.data.size(), p.at, air.now);
                } else if (main.on) {
                    main.received(p.data);
                }
            }
            std::vector<Report> reports;
            reports.swap(air.reports);
            std::stable_sort(reports.begin(), reports.end(), [](const Report &a, const Report &b) { return a.at < b.at; });
            for (const Report &r : reports) {
                if (r.at > air.now) {
                    air.reports.push_back(r);
                } else if (r.to_unit) {
                    main.sent(r.arrived);
                } else {
                    unit.me.sent(kMain, r.arrived);
                }
            }
        }
    }
    void key(uint8_t note, bool on)
    {
        const uint8_t m[3] = {static_cast<uint8_t>(on ? 0x90 : 0x80), note, 100};
        main.keys.add(m, 3, air.now);
    }
    BandUnit::State state() const { return unit.me.state(air.now); }
    bool in() const { return state() == BandUnit::State::In; }
    bool agree() const
    {
        for (size_t i = 0; i < unit.value.size(); i++) {
            const auto v = main.values.find(static_cast<int>(100 + 3 * i));
            if (v == main.values.end() || (i != 5 && v->second != unit.value[i])) {
                return false;
            }
        }
        return true;
    }
};

}  // namespace

TEST(band_unit_finds_its_main_board)
{
    const auto s = std::make_unique<Stage>();
    CHECK(s->state() == BandUnit::State::Off);
    s->main.on = false;
    s->start();
    s->run(3000);
    CHECK(s->state() == BandUnit::State::Looking);
    s->main.on = true;
    s->main.allows = false;
    s->run(400);
    for (int i = 0; i < 62; i++) {
        s->run(50);
        CHECK(s->state() == BandUnit::State::Waiting);
    }
    CHECK_EQ(s->unit.lefts, 0);  // it was never in, not even for a moment
    CHECK(s->unit.me.take_changed());  // it knows the band by now
    CHECK(s->main.hellos >= 3 && s->main.hellos <= 5);  // once a second until somebody lets it in
    CHECK_EQ(s->main.hello.place, 0);
    s->main.allows = true;
    s->run(1500);
    CHECK(s->in());
    CHECK(s->unit.me.take_changed());  // its place cannot wait, or it would come back as a stranger
    s->run(61000);
    CHECK(!s->unit.me.take_changed());
    const BandUnit::Home home = s->unit.me.home();
    CHECK(BandUnit::good(home) && home.place == 3 && home.band == s->main.band && home.channel == 6);
    CHECK(memcmp(home.main, kMain, 6) == 0 && strcmp(home.name, "The band") == 0);
    const int hellos = s->main.hellos;
    s->run(5000);
    CHECK_EQ(s->main.hellos, hellos);  // it is in, so there is nothing to ask
    CHECK(s->main.pongs > 10 && s->main.pong.clock_us == 777 && s->main.pong.played == band::PLAYED_PAGE);
    // The same one again after a restart of the unit, at its old place
    s->unit.me.stop();
    s->run(50);
    CHECK_EQ(s->main.byes, 1);
    s->unit.me.start(home, 99, s->air.now);
    s->run(600);
    CHECK(s->in() && s->main.hello.place == 3);
}

TEST(band_unit_says_hello_again_with_its_address)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    const int hellos = s->main.hellos;
    s->key(60, true);
    s->run(50);
    s->unit.address = 0x0304a8c0;
    s->unit.me.introduce();
    s->run(200);
    CHECK_EQ(s->main.hellos, hellos + 1);
    CHECK_EQ(s->main.hello.ip, 0x0304a8c0);
    CHECK(s->in() && s->unit.held() == 1 && s->unit.lefts == 0);
    // It gets lost: again until it has arrived, or the main board would never have a link to us
    s->air.loss = 100;
    s->unit.address = 0x0404a8c0;
    s->unit.me.introduce();
    s->run(200);
    s->air.loss = 0;
    s->run(1100);
    CHECK_EQ(s->main.hello.ip, 0x0404a8c0);
    const int then = s->main.hellos;
    s->run(3000);
    CHECK_EQ(s->main.hellos, then);
    // Another address while the one before is still on its way
    s->air.delay_ms = 20;
    s->unit.address = 5;
    s->unit.me.introduce();
    s->run(1);
    s->unit.address = 6;
    s->unit.me.introduce();
    s->run(1500);
    CHECK_EQ(s->main.hello.ip, 6);
}

TEST(band_unit_listens_to_its_own_main_board_only)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    uint8_t frame[band::kMaxFrame], content[band::kMaxContent];
    uint16_t seq = 1;
    const auto hears = [&](const uint8_t from[6], bool all, uint8_t type, uint32_t number, size_t len) {
        const size_t n = band::encode_frame(type, number, seq++, content, len, frame);
        s->unit.me.received(from, all, frame, n, s->air.now, s->air.now);
    };
    band::Here other = s->main.here();
    strcpy(other.ssid, "QuantumBand-0000");
    hears(kOther, true, band::MSG_HERE, 5, band::encode(other, content));
    CHECK(s->state() == BandUnit::State::Looking);
    s->run(1500);
    CHECK(s->in());
    band::Midi m = {};
    m.count = 1;
    m.event[0] = {{0x90, 60, 100}, 0};
    m.keys[60 / 8] = 1 << 60 % 8;
    const size_t midi = band::encode(m, content);
    hears(kOther, false, band::MSG_MIDI, s->main.band, midi);     // not our main board
    hears(kMain, false, band::MSG_MIDI, s->main.band + 1, midi);  // another band
    hears(kMain, true, band::MSG_MIDI, s->main.band, midi);       // nobody says that to all
    CHECK_EQ(s->unit.begun, 0);
    // A copy of our main board's hotspot name does not take the unit over
    hears(kOther, true, band::MSG_HERE, 9, band::encode(s->main.here(), content));
    CHECK(s->in() && s->unit.me.home().band == s->main.band);
    // Not at the first start either, when nothing of it is known but what somebody has picked
    const auto t = std::make_unique<Stage>();
    t->start();
    const size_t n = band::encode_frame(band::MSG_HERE, 9, 1, content, band::encode(t->main.here(), content), frame);
    t->unit.me.received(kOther, true, frame, n, t->air.now, t->air.now);
    CHECK(t->state() == BandUnit::State::Looking && t->unit.me.home().band == 0);
    t->run(1500);
    CHECK(t->in() && memcmp(t->unit.me.home().main, kMain, 6) == 0);
}

TEST(band_unit_seldom_writes_to_flash)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    CHECK(s->unit.me.take_changed());
    s->run(2500);
    CHECK(s->unit.me.take_changed());  // its place
    int stores = 0;
    const auto hears = [&](uint16_t seq, uint8_t channel) {
        uint8_t frame[band::kMaxFrame], content[band::kMaxContent];
        band::Here h = s->main.here();
        h.channel = channel;
        const size_t n = band::encode_frame(band::MSG_HERE, s->main.band, seq, content, band::encode(h, content), frame);
        s->unit.me.received(kMain, true, frame, n, s->air.now, s->air.now);
        s->air.now += kMs;
        s->unit.me.tick(s->air.now);
        stores += s->unit.me.take_changed();
    };
    // The same frame again and again, but for the channel
    const uint16_t old = static_cast<uint16_t>(s->main.to_all.next());
    for (int i = 0; i < 100; i++) {
        hears(old, static_cast<uint8_t>(1 + i % 13));
    }
    CHECK_EQ(stores, 0);
    CHECK_EQ(s->unit.me.home().channel, 1);  // what was here before says nothing new
    // And with numbers of their own: in use at once, in flash once a minute
    for (int i = 1; i <= 1000; i++) {
        hears(static_cast<uint16_t>(old + i), static_cast<uint8_t>(1 + i % 13));
        CHECK_EQ(s->unit.me.home().channel, 1 + i % 13);
    }
    CHECK_EQ(stores, 0);
    s->main.on = false;
    s->run(56000);
    CHECK(!s->unit.me.take_changed());
    s->run(4000);
    CHECK(s->unit.me.take_changed());
    s->run(70000);
    CHECK(!s->unit.me.take_changed());  // it has not changed since
    // Another band at the same address, without the place in the one before
    s->main.band++;
    s->main.allows = false;
    s->main.on = true;
    s->main.restart();
    s->run(300);
    CHECK(s->unit.me.take_changed() && s->unit.me.home().place == 0);
    // Places that come and go all the time, from somebody who forges them
    for (int i = 0; i < 1000; i++) {
        s->main.say(band::MSG_WELCOME, band::Welcome{static_cast<uint8_t>(1 + i % 5), 0, 12000, 4});
        s->run(10);
        stores += s->unit.me.take_changed();
    }
    CHECK(stores >= 4 && stores <= 6);
    stores = 0;
    // The number of the band costs no more than the channel, whoever makes it change
    s->main.on = false;
    for (int i = 0; i < 60; i++) {
        s->main.band++;
        for (int k = 0; k < 5; k++) {
            hears(static_cast<uint16_t>(i), 6);
        }
        s->run(995);
    }
    CHECK(stores <= 1);
    s->run(60000);
    CHECK(s->unit.me.home().band == s->main.band);
}

TEST(band_unit_starts_a_tune_at_its_time)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    const auto says = [&](uint8_t action, uint64_t clock) {
        band::Tune t = {};
        t.action = action;
        t.song = 2;
        t.id = 9;
        t.clock = clock;
        s->main.say(band::MSG_TUNE, t);
        s->run(100);
    };
    const auto &orders = s->unit.orders;
    s->unit.time = 1000000;
    says(band::TUNE_PLAY, 2000000);
    CHECK(orders.empty());
    CHECK(s->main.tune.phase == band::TUNE_WAITING && s->main.tune.id == 9 && s->main.tune.song == 2);
    CHECK(s->unit.me.waits());
    s->unit.time = 1999999;
    s->run(50);
    CHECK(orders.empty());
    s->unit.time = 2000000;
    s->run(2);
    CHECK(orders.size() == 1 && orders[0].action == band::TUNE_PLAY && orders[0].id == 9 && orders[0].song == 2);
    CHECK(!s->unit.me.waits());
    s->run(100);
    CHECK(orders.size() == 1 && s->main.tune.phase == band::TUNE_NONE);
    says(band::TUNE_PLAY, 1500000);  // too late is now
    CHECK_EQ(orders.size(), 2);
    says(band::TUNE_PLAY, 3000000);
    says(band::TUNE_STOP, 0);  // in place of that one
    s->unit.time = 4000000;
    s->run(50);
    CHECK(orders.size() == 3 && orders[2].action == band::TUNE_STOP);
    // Out of the band nothing starts by itself any more
    says(band::TUNE_PLAY, 5000000);
    s->main.on = false;
    s->run(11000);
    s->main.on = true;
    s->unit.time = 6000000;
    s->run(2000);
    CHECK(s->in() && orders.size() == 3);
    // The shared clock is gone for a moment, which is no reason to start early
    says(band::TUNE_PLAY, 7000000);
    s->unit.time = 0;
    s->run(3000);
    CHECK(orders.size() == 3 && s->unit.me.waits() && s->main.tune.phase == band::TUNE_WAITING);
    s->unit.time = 6900000;
    s->run(3000);
    CHECK(orders.size() == 3 && s->unit.me.waits());
    s->unit.time = 0;
    s->run(3000);
    s->unit.time = 7000000;
    s->run(2);
    CHECK_EQ(orders.size(), 4);
    // It does not come back. The time may be long over by then, so the tune is given up
    s->unit.time = 0;
    says(band::TUNE_PLAY, 8000000);
    s->run(4700);
    CHECK(s->unit.me.waits());
    s->run(500);
    CHECK(!s->unit.me.waits() && s->main.tune.phase == band::TUNE_NONE);
    s->unit.time = 9000000;
    s->run(100);
    CHECK_EQ(orders.size(), 4);
    // One without a time needs no clock
    s->unit.time = 0;
    says(band::TUNE_PLAY, 0);
    CHECK_EQ(orders.size(), 5);
    // Somebody presses Stop at this board
    s->unit.time = 9000000;
    says(band::TUNE_PLAY, 10000000);
    s->unit.me.cancel_tune();
    s->run(100);
    CHECK_EQ(s->main.tune.phase, band::TUNE_NONE);
    s->unit.time = 11000000;
    s->run(100);
    CHECK_EQ(orders.size(), 5);
}

TEST(band_unit_is_played_over_a_bad_radio)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    s->air.loss = 20;
    s->air.repeat = 10;
    s->air.delay_ms = 4;
    int pressed = 0;
    bool down[128] = {};
    for (int i = 0; i < 1500; i++) {
        const uint8_t note = static_cast<uint8_t>(40 + s->air.random() % 12);
        down[note] = !down[note];
        pressed += down[note];
        s->key(note, down[note]);
        s->run(1 + static_cast<int>(s->air.random() % 40));
    }
    s->run(1000);
    CHECK(s->in());
    for (int n = 0; n < 128; n++) {
        CHECK(!s->unit.down[n] || down[n]);  // nothing sounds that nobody holds
    }
    // The start of a note is not sent again, so every fifth one is missing. Never one too many
    CHECK(s->unit.begun > pressed * 74 / 100 && s->unit.begun <= pressed);
    for (int n = 0; n < 128; n++) {
        if (down[n]) {
            s->key(static_cast<uint8_t>(n), false);
        }
    }
    s->run(500);
    CHECK_EQ(s->unit.held(), 0);
    const BandUnit::Figures f = s->unit.me.figures();
    CHECK(f.lost > 100 && f.repeated > 20 && f.repaired > 0 && f.bad == 0);
}

TEST(band_unit_lets_go_when_the_radio_goes_quiet)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    s->key(60, true);
    s->run(50);
    CHECK(s->unit.held() == 1 && s->unit.me.holding());
    s->main.on = false;
    s->run(400);
    CHECK(s->unit.held() == 0 && s->unit.rests == 1 && !s->unit.me.holding());
    CHECK(s->in());  // a short gap is no goodbye
    CHECK_EQ(s->unit.lefts, 0);
    s->run(10000);
    CHECK(s->state() == BandUnit::State::Looking);
    CHECK_EQ(s->unit.lefts, 1);
    // The main board was switched off and on, and has another number for this start
    s->main.restart();
    s->main.on = true;
    s->run(1500);
    CHECK(s->in());
    s->key(62, true);
    s->run(50);
    CHECK_EQ(s->unit.held(), 1);
    // It starts again so fast that nobody noticed it was gone
    s->main.restart();
    const int hellos = s->main.hellos;
    s->run(600);
    CHECK(s->in() && s->main.hellos > hellos && s->unit.held() == 0 && s->unit.lefts == 2);
}

TEST(band_unit_says_hello_to_a_main_board_that_does_not_know_it)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(2500);
    const int hellos = s->main.hellos;
    s->main.knows = false;  // it lost track, for example while the unit was far away
    s->unit.state.song++;   // makes the unit say something
    s->run(60);             // at once
    CHECK(s->main.hellos == hellos + 1 && s->in());
    // Taken out by somebody: it can be let in again
    s->key(60, true);
    s->run(60);
    const int held = s->unit.held(), left = s->unit.lefts;
    s->main.allows = s->main.knows = false;
    s->main.say(band::MSG_BYE, band::Bye{band::BYE_REMOVED});
    s->run(100);
    CHECK(!s->in() && s->unit.me.removed() && held == 1 && s->unit.held() == 0 && s->unit.lefts == left + 1);
    s->main.keys = band::KeySender();
    // It says nothing more there, also when it would be let in. unit.cpp sets it to Solo, where
    // it is free for anybody, see band_free_test.cpp
    const int then = s->main.hellos, lefts = s->unit.lefts;
    s->main.allows = true;
    s->run(3000);
    // Nor does it listen
    s->main.welcome();
    s->run(50);
    band::Midi m = {};
    m.count = 1;
    m.event[0] = {{0x90, 60, 100}, 0};
    m.keys[60 >> 3] = 1 << (60 & 7);
    s->main.say(band::MSG_MIDI, m);
    s->run(50);
    CHECK_EQ(s->unit.held(), 0);
    CHECK(s->main.hellos == then && s->state() == BandUnit::State::Off && s->unit.lefts == lefts);
    s->start();
    s->run(1500);
    CHECK(s->in() && !s->unit.me.removed());
    // A flood of them does not make a flood of answers
    const int before = s->main.hellos;
    s->main.allows = false;
    for (int i = 0; i < 200; i++) {
        s->main.say(band::MSG_BYE, band::Bye{band::BYE_UNKNOWN});
        s->run(1);
    }
    CHECK(s->main.hellos - before <= 3);
}

TEST(band_unit_comes_back_after_a_gap)
{
    // Out of reach for so long that the main board has dropped it, but not so long that the
    // unit has noticed. Nothing says so: the main board is silent and still says HERE to all.
    for (const int gap : {1000, 4000, 5000, 5500, 7000, 9500, 12000, 20000, 60000}) {
        const auto s = std::make_unique<Stage>();
        s->start();
        s->unit.state.phase = band::TUNE_PAUSED;
        s->unit.state.id = 7;
        s->run(2500);
        const int hellos = s->main.hellos;
        CHECK(s->in() && s->main.knows && s->agree());
        CHECK_EQ(s->unit.me.figures().gaps, 0);
        s->key(64, true);
        s->run(100);
        CHECK_EQ(s->unit.held(), 1);
        s->air.loss = 100;
        s->run(500);
        CHECK(s->unit.held() == 0 && !s->unit.me.holding());  // nothing hangs
        s->key(64, false);
        s->run(gap - 500);
        CHECK(s->main.knows == (gap < 5000) || gap == 5000);
        s->air.loss = 0;
        s->run(1600);
        CHECK(s->in() && s->main.knows && s->main.hellos <= hellos + 2);
        CHECK(s->unit.me.home().place == 3 && s->unit.held() == 0);
        CHECK(s->main.hellos == hellos || s->main.hello.place == 3);
        const BandUnit::Figures f = s->unit.me.figures();
        CHECK_EQ(f.gaps, 1);
        CHECK(f.longest_gap >= (gap - 300) * kMs && f.longest_gap <= (gap + 600) * kMs);
        s->run(500);
        CHECK(s->agree() && s->main.tune.id == 7);  // the main board had forgotten these too
        s->key(60, true);
        s->run(50);
        CHECK_EQ(s->unit.held(), 1);
        const int then = s->main.hellos;
        s->run(5000);
        CHECK_EQ(s->main.hellos, then);
    }
}

TEST(band_unit_counts_no_gap_while_the_main_board_is_off)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(2500);
    CHECK_EQ(s->unit.clocks, 0);
    s->main.on = false;
    s->run(20000);
    s->main.restart();
    s->main.on = true;
    s->run(2000);
    CHECK(s->in() && s->unit.me.figures().gaps == 0);
    CHECK_EQ(s->unit.clocks, 1);  // the shared clock began anew too
}

TEST(band_unit_goes_on_after_its_radio_restarted)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(2500);
    CHECK(s->agree());
    // It is asked and has something to say, and nothing of that comes through. How it went is
    // never told, as the queue of the radio is gone
    const auto out = [](const auto &p) { return !p.to_unit; };
    for (int i = 0; i < 40; i++) {
        s->unit.value[1] = i + 1;
        s->unit.state.song++;
        for (int ms = 0; ms < 100; ms++) {
            s->run(1);
            auto &p = s->air.packets;
            auto &q = s->air.reports;
            p.erase(std::remove_if(p.begin(), p.end(), out), p.end());
            q.erase(std::remove_if(q.begin(), q.end(), out), q.end());
        }
    }
    s->unit.me.radio_restarted();
    s->run(2000);
    CHECK(s->in() && s->agree());
    CHECK(s->main.tune.song == s->unit.state.song);
}

TEST(band_unit_asks_less_and_less)
{
    // A main board that says HERE and nothing else, whatever it is told
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(2500);
    CHECK(s->in());
    s->main.deaf = true;
    s->main.hello_times.clear();
    const int64_t from = s->air.now;
    s->run(60000);
    const std::vector<int64_t> &t = s->main.hello_times;
    CHECK(t.size() >= 6 && t.size() <= 9);
    CHECK(t[0] - from >= 2700 * kMs && t[0] - from <= 3500 * kMs);
    for (size_t i = 1; i < t.size(); i++) {
        const int64_t gap = t[i] - t[i - 1];
        CHECK(gap >= 1000 * kMs && gap <= 10500 * kMs);
        CHECK(i == 1 || gap + 500 * kMs >= t[i - 1] - t[i - 2]);
    }
    CHECK(t.back() - t[t.size() - 2] >= 9500 * kMs);
    // It speaks again, so the next silence starts from the beginning
    s->main.deaf = false;
    s->run(11000);
    CHECK(s->in() && s->main.pongs > 0);
    s->main.deaf = true;
    s->main.hello_times.clear();
    s->run(6000);
    CHECK_EQ(s->main.hello_times.size(), 2);
}

TEST(band_unit_tells_its_settings_and_every_change)
{
    const auto s = std::make_unique<Stage>();
    for (size_t i = 0; i < s->unit.value.size(); i++) {
        s->unit.value[i] = static_cast<int>(i);
    }
    s->start();
    s->air.loss = 25;
    s->air.repeat = 10;
    s->air.delay_ms = 3;
    for (int i = 0; i < 500; i++) {  // somebody turns knobs all the time, on both sides
        s->unit.value[s->air.random() % 90] = static_cast<int>(s->air.random() % 300);
        if (s->main.have == 90 && i % 3 == 0) {
            band::Values v = {};
            v.count = 2;
            v.at[0].number = static_cast<uint16_t>(100 + 3 * (s->air.random() % 90));
            v.at[0].value = static_cast<uint16_t>(s->air.random() % 300);
            v.at[1].number = 99;  // there is no such setting
            v.at[1].value = 1;
            s->main.say(band::MSG_SETTING, v);
        }
        s->run(12);
    }
    s->air.loss = 0;
    s->run(1500);
    CHECK_EQ(s->main.have, 90);
    CHECK_EQ(s->main.total, 90);
    CHECK(s->agree());
    CHECK(s->main.names[103] == "Setting 1 of it");
    // All at once, which is more than one message holds
    for (int &v : s->unit.value) {
        v = 301;
    }
    s->run(300);
    CHECK(s->agree());
    // And nothing while nothing changes
    s->main.pongs = 0;
    const uint32_t before = s->main.from_unit.good();
    s->run(2000);
    CHECK(s->main.from_unit.good() - before <= static_cast<uint32_t>(s->main.pongs) + 1);
}

// The word on a message can get lost though the message did arrive
TEST(band_unit_tells_what_went_back_while_the_word_got_lost)
{
    for (bool restarts : {false, true}) {
        const auto s = std::make_unique<Stage>();
        s->start();
        s->run(6000);
        CHECK(s->agree() && s->main.tune.phase == band::TUNE_NONE);
        const auto lose_word = [&](uint8_t type) {
            for (int i = 0; i < 200; i++) {
                s->run(1);
                for (const Packet &p : s->air.packets) {
                    if (!p.to_unit && static_cast<uint8_t>(p.data[3]) == type) {
                        for (Report &r : s->air.reports) {
                            r.arrived = r.arrived && r.to_unit;
                        }
                        if (restarts) {
                            s->unit.me.radio_restarted();
                            s->air.reports.clear();
                        }
                        return true;
                    }
                }
            }
            return false;
        };
        s->unit.value[2] = 50;
        CHECK(lose_word(band::MSG_CHANGED));
        s->unit.value[2] = 0;
        s->run(1000);
        CHECK_EQ(s->main.values[106], 0);
        CHECK(s->agree());
        s->unit.state.phase = band::TUNE_PLAYING;
        CHECK(lose_word(band::MSG_TUNE_STATE));
        s->unit.state.phase = band::TUNE_NONE;
        s->run(1000);
        CHECK_EQ(s->main.tune.phase, band::TUNE_NONE);
        // And then it is quiet again
        const int tunes = s->main.tunes;
        s->run(3000);
        CHECK_EQ(s->main.tunes, tunes);
    }
}

// The skin of the band, setting 7, which is in no list: kept, a number out of range as 0, and
// answered with CHANGED each time, also with the same number and when a CHANGED got lost.
// Out of the band for good it is 0 again. One that does not keep it says nothing
TEST(band_unit_keeps_the_skin_of_the_band_and_answers_it)
{
    const auto s = std::make_unique<Stage>();
    s->unit.value.assign(4, 7);
    s->start();
    s->run(2000);
    CHECK(s->in());
    const auto skin = [&](uint16_t number) {
        band::Values v = {};
        v.count = 2;
        v.at[0] = {band::SET_SKIN, number};
        v.at[1] = {100, 9};  // and a setting of its list in the same message
        s->main.values.erase(band::SET_SKIN);
        s->main.say(band::MSG_SETTING, v);
        s->run(200);
    };
    skin(4);
    CHECK_EQ(s->unit.skin_is, 4);
    CHECK_EQ(s->main.values[band::SET_SKIN], 4);
    CHECK_EQ(s->unit.value[0], 9);
    CHECK(!s->main.names.count(band::SET_SKIN));  // never in the list
    skin(4);
    CHECK_EQ(s->main.values.count(band::SET_SKIN), 1u);  // the same again is answered again
    skin(band::kMostSkin);
    CHECK_EQ(s->unit.skin_is, band::kMostSkin);
    skin(band::kMostSkin + 1);
    CHECK_EQ(s->unit.skin_is, 0);
    CHECK_EQ(s->main.values[band::SET_SKIN], 0);
    skin(9);
    skin(band::kFullValue);  // the most a value on the radio can be
    CHECK_EQ(s->unit.skin_is, 0);
    // Over a radio that loses half of all: what arrives is answered, and a lost answer is not
    // the end of it, the next SETTING is answered again
    s->air.loss = 50;
    int answered = 0;
    for (int i = 0; i < 40; i++) {
        skin(static_cast<uint16_t>(1 + i % 13));
        answered += s->main.values.count(band::SET_SKIN) && s->main.values[band::SET_SKIN] == 1 + i % 13;
    }
    CHECK(answered >= 5);
    s->air.loss = 0;
    s->run(500);
    skin(5);
    CHECK_EQ(s->main.values[band::SET_SKIN], 5);
    // Its CHANGED is lost and nothing asks again: it goes out again by itself
    band::Values one = {};
    one.count = 1;
    one.at[0] = {band::SET_SKIN, 2};
    s->main.values.erase(band::SET_SKIN);
    s->main.say(band::MSG_SETTING, one);
    s->run(2);
    s->air.loss = 100;
    s->run(100);
    s->air.loss = 0;
    CHECK_EQ(s->unit.skin_is, 2);
    CHECK(!s->main.values.count(band::SET_SKIN));
    s->run(200);
    CHECK_EQ(s->main.values[band::SET_SKIN], 2);
    // Removed: back to none
    s->main.say(band::MSG_BYE, band::Bye{band::BYE_REMOVED});
    s->run(200);
    CHECK(s->unit.me.removed());
    CHECK_EQ(s->unit.skin_is, 0);

    // Leaving on its own, for Solo or another band, is the end of the skin too
    const auto solo = std::make_unique<Stage>();
    solo->start();
    solo->run(2000);
    CHECK(solo->in());
    band::Values v = {};
    v.count = 1;
    v.at[0] = {band::SET_SKIN, 6};
    solo->main.say(band::MSG_SETTING, v);
    solo->run(200);
    CHECK_EQ(solo->unit.skin_is, 6);
    solo->unit.me.stop();
    CHECK_EQ(solo->unit.skin_is, 0);

    // One that does not keep it gives no answer, and its settings go on as before
    const auto other = std::make_unique<Stage>();
    other->unit.value.assign(4, 7);
    other->unit.takes_skin = false;
    other->start();
    other->run(2000);
    v.count = 2;
    v.at[0] = {band::SET_SKIN, 3};
    v.at[1] = {100, 9};
    other->main.say(band::MSG_SETTING, v);
    other->run(300);
    CHECK(!other->main.values.count(band::SET_SKIN));
    CHECK_EQ(other->main.values[100], 9);
}

// Started again by the main board it has, as after an INVITE of it: the skin of the band stays and
// is not set to none in between (the review of lane/skinpush). With another main board it is none
TEST(band_unit_keeps_the_skin_when_its_main_board_starts_it_again)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(2000);
    CHECK(s->in());
    band::Values v = {};
    v.count = 1;
    v.at[0] = {band::SET_SKIN, 6};
    s->main.say(band::MSG_SETTING, v);
    s->run(200);
    CHECK_EQ(s->unit.skin_is, 6);
    const int skins = s->unit.skins;
    s->start();  // start() stops first, as it did before
    CHECK_EQ(s->unit.skins, skins);
    CHECK_EQ(s->unit.skin_is, 6);
    s->unit.me.stop(true);  // and as unit.cpp does when it is invited again
    CHECK_EQ(s->unit.skin_is, 6);
    s->start();
    s->run(2000);
    CHECK(s->in());
    CHECK_EQ(s->unit.skins, skins);
    CHECK_EQ(s->unit.skin_is, 6);
    BandUnit::Home other = Stage::chosen();
    other.main[5] ^= 1;
    s->unit.me.start(other, 99, s->air.now);
    CHECK_EQ(s->unit.skin_is, 0);
}

// Set on the instrument's own page, the skin goes to the main board in a CHANGED too, which then
// knows what the page shows (the review of lane/skinpush), and once only
TEST(band_unit_tells_a_skin_set_on_its_own_page)
{
    const auto s = std::make_unique<Stage>();
    s->unit.value.assign(4, 7);
    s->start();
    s->run(2000);
    CHECK(s->in());
    CHECK(!s->main.values.count(band::SET_SKIN));  // nothing to tell yet
    s->unit.skin_is = 3;
    s->run(200);
    CHECK_EQ(s->main.values[band::SET_SKIN], 3);
    s->main.values.erase(band::SET_SKIN);
    s->run(1000);
    CHECK(!s->main.values.count(band::SET_SKIN));
    // A CHANGED that gets lost goes again
    s->air.loss = 100;
    s->unit.skin_is = 9;
    s->run(100);
    s->air.loss = 0;
    s->run(300);
    CHECK_EQ(s->main.values[band::SET_SKIN], 9);
}

// The SID offers 254 (the review of d14251f). One with more than kMostRows offers the first of
// them and tells no changes by itself, since values() would write past the room for them
TEST(band_unit_offers_no_more_settings_than_it_has_room_for)
{
    const auto s = std::make_unique<Stage>();
    s->unit.value.assign(BandUnit::kMostRows + 40, 7);
    s->start();
    s->run(3000);
    CHECK_EQ(s->main.total, BandUnit::kMostRows);
    CHECK_EQ(s->main.have, BandUnit::kMostRows);
    CHECK(s->main.names.count(100 + 3 * (BandUnit::kMostRows - 1)) && !s->main.names.count(100 + 3 * BandUnit::kMostRows));
    s->unit.value[3] = 9;
    s->run(500);
    CHECK_EQ(s->main.values[109], 7);
    CHECK(!s->unit.too_many);
    // Up to the room it all goes as before
    const auto full = std::make_unique<Stage>();
    full->unit.value.assign(BandUnit::kMostRows, 7);
    full->start();
    full->run(3000);
    CHECK_EQ(full->main.have, BandUnit::kMostRows);
    full->unit.value[BandUnit::kMostRows - 1] = 9;
    full->run(500);
    CHECK(full->agree() && !full->unit.too_many);
}

TEST(band_unit_tells_about_its_tune)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    CHECK_EQ(s->main.tunes, 1);  // that there is none
    s->air.loss = 40;
    s->unit.state.phase = band::TUNE_PLAYING;
    s->unit.state.id = 7;
    s->unit.state.voices = 7;
    strcpy(s->unit.state.name, "A tune");
    s->run(600);
    CHECK(s->main.tune.phase == band::TUNE_PLAYING && s->main.tune.id == 7 && strcmp(s->main.tune.name, "A tune") == 0);
    s->air.loss = 0;
    s->unit.state.voices = 5;
    s->run(100);
    CHECK_EQ(s->main.tune.voices, 5);
    // Nothing runs, so only what got lost makes it say that again
    s->unit.state.phase = band::TUNE_PAUSED;
    s->run(100);
    s->air.loss = 100;
    s->unit.state.voices = 3;
    s->run(100);
    CHECK_EQ(s->main.tune.voices, 5);
    s->air.loss = 0;
    s->run(100);
    CHECK_EQ(s->main.tune.voices, 3);
    s->unit.state.phase = band::TUNE_PLAYING;
    s->run(100);
    const int before = s->main.tunes;
    for (int i = 0; i < 10; i++) {
        s->unit.state.position_ms += 1000;
        s->run(1000);
    }
    CHECK(s->main.tunes - before >= 9 && s->main.tunes - before <= 11);
    band::Tune order = {};
    order.action = band::TUNE_PAUSE;
    s->main.say(band::MSG_TUNE, order);
    s->run(50);
    CHECK(s->unit.orders.size() == 1 && s->unit.orders[0].action == band::TUNE_PAUSE);
}

TEST(band_unit_passes_on_the_keyboard_and_the_beat)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    band::Keyboard k = {};
    k.plugged = true;
    k.vendor = 0x1234;
    k.product = 0x5678;
    strcpy(k.name, "Keys");
    s->main.say(band::MSG_KEYBOARD, k);
    s->main.say_all(band::MSG_BEAT, band::Beat{true, 1000000, 4, 12000, 4});
    s->run(20);
    CHECK(s->unit.far.plugged && s->unit.far.product == 0x5678 && strcmp(s->unit.far.name, "Keys") == 0);
    CHECK(s->unit.me.bars().running() && s->unit.me.bars().last().number == 4);
    s->main.on = false;
    s->run(11000);
    CHECK(!s->unit.me.bars().running());  // a band that is gone has no beat
}

TEST(band_unit_passes_on_its_own_port)
{
    const auto s = std::make_unique<Stage>();
    s->unit.gear = {true, 0x0499, 0x1234, "Piano"};
    s->start();
    s->run(1500);
    // Nothing goes out before the main board asks for it, and it plays here
    CHECK(s->unit.play(0x90, 60, 100));
    CHECK(s->unit.play(0x80, 60, 0));
    s->run(100);
    CHECK(s->main.midis == 0 && s->main.gears == 0 && s->unit.uses.empty());
    s->main.say(band::MSG_PORT, band::Port{band::PORT_SEND});
    s->run(20);
    CHECK(s->unit.uses == std::vector<int>{band::PORT_SEND});
    CHECK(s->main.gears == 1 && s->main.gear.plugged && s->main.gear.vendor == 0x0499 && strcmp(s->main.gear.name, "Piano") == 0);
    CHECK_EQ(s->unit.me.port(), band::PORT_SEND);
    CHECK(s->main.port.rests == 0 && s->main.port.gones == 0);  // there was nothing to let go of
    // Sent, and not played here apart from the end of a note, or while the page learns a knob
    CHECK(!s->unit.play(0x90, 62, 90));
    CHECK_EQ(s->unit.stalls, 1);  // what it held here was let go once
    s->run(20);
    CHECK(s->main.port.down[62] && s->main.port.held() == 1);
    CHECK(s->unit.play(0x80, 62, 0));
    CHECK(!s->unit.play(0xb0, 74, 1));
    s->unit.learning = true;
    CHECK(s->unit.play(0xb0, 74, 0));
    s->unit.learning = false;
    s->run(20);
    CHECK_EQ(s->main.port.held(), 0);
    CHECK_EQ(s->unit.stalls, 1);
    // Over a bad radio, as the other way round
    s->air.loss = 20;
    s->air.repeat = 10;
    s->air.delay_ms = 4;
    bool down[128] = {};
    for (int i = 0; i < 800; i++) {
        const uint8_t note = static_cast<uint8_t>(40 + s->air.random() % 12);
        down[note] = !down[note];
        s->unit.play(down[note] ? 0x90 : 0x80, note, 100);
        s->run(1 + static_cast<int>(s->air.random() % 40));
    }
    s->run(1000);
    for (int n = 0; n < 128; n++) {
        CHECK(!s->main.port.down[n] || down[n]);  // nothing sounds that nobody holds
    }
    for (int n = 0; n < 128; n++) {
        if (down[n]) {
            s->unit.play(0x80, static_cast<uint8_t>(n), 0);
        }
    }
    s->run(500);
    CHECK_EQ(s->main.port.held(), 0);
    CHECK(s->main.port.notes > 200);
    // A knob ends where it was left, as what was lost goes out again
    for (int i = 0; i < 40; i++) {
        const uint8_t to = static_cast<uint8_t>(s->air.random() % 128);
        s->unit.play(0xb0, 74, static_cast<uint8_t>(127 - to));
        s->run(3);
        s->unit.play(0xb0, 74, to);
        s->run(300);
        CHECK_EQ(s->main.port.knob[74], to);
    }
    s->air.loss = s->air.repeat = 0;
    s->air.delay_ms = 1;
    // Unplugged: everything rests, and the main board hears about it
    s->unit.play(0x90, 70, 100);
    s->run(20);
    const int gears = s->main.gears, gones = s->main.port.gones;
    s->unit.gear = {};
    s->run(50);
    CHECK(s->main.gears == gears + 1 && !s->main.gear.plugged);
    CHECK(s->main.port.gones > gones && s->main.port.held() == 0);
    // A radio that starts again tells it once more
    s->unit.me.radio_restarted();
    s->run(50);
    CHECK_EQ(s->main.gears, gears + 2);
}

// The switch on the page of the instrument, or SETTING 6 from the main board (owner, 2026-12-21)
TEST(the_switch_of_the_instrument_keeps_its_port)
{
    const auto s = std::make_unique<Stage>();
    s->unit.gear = {true, 1, 2, "Pads"};
    s->unit.share = false;
    s->start();
    s->run(1500);
    s->main.say(band::MSG_PORT, band::Port{band::PORT_SEND});
    s->run(20);
    // Off: it plays here, and the band gets nothing of it
    CHECK(s->unit.uses.empty() && s->unit.me.port() == band::PORT_KEEP);
    CHECK(s->unit.play(0x90, 60, 100));
    s->run(50);
    CHECK(s->unit.play(0x80, 60, 0));
    s->run(50);
    CHECK(s->main.midis == 0 && s->main.gears == 0);
    // On: what the main board asked for counts at once, and KEYBOARD comes with it
    s->unit.share = true;
    s->run(20);
    CHECK(s->unit.uses == std::vector<int>{band::PORT_SEND});
    CHECK_EQ(s->main.gears, 1);
    CHECK(!s->unit.play(0x90, 62, 90));
    s->run(20);
    CHECK(s->main.port.down[62]);
    // Off while a key is down: it plays here again, and the main board lets go of it
    s->unit.share = false;
    s->run(20);
    CHECK(s->unit.uses.back() == band::PORT_KEEP && s->unit.me.port() == band::PORT_KEEP);
    const int midis = s->main.midis;
    CHECK(s->unit.play(0x90, 64, 90));
    CHECK(s->unit.play(0x80, 62, 0));
    s->run(400);
    CHECK_EQ(s->main.midis, midis);
    CHECK_EQ(s->main.port.held(), 0);  // 300 ms without MIDI from the port
    // A PORT that comes while it is off waits for the switch
    s->main.say(band::MSG_PORT, band::Port{band::PORT_COPY});
    s->run(20);
    CHECK_EQ(s->unit.me.port(), band::PORT_KEEP);
    s->unit.share = true;
    s->run(20);
    CHECK_EQ(s->unit.me.port(), band::PORT_COPY);
    CHECK_EQ(s->main.gears, 2);
    // Out of the band, what was asked for is gone with it. The main board asks again
    s->main.on = false;
    s->run(11000);
    CHECK_EQ(s->unit.me.port(), band::PORT_KEEP);
    s->main.on = true;
    s->run(3000);
    CHECK_EQ(s->unit.me.port(), band::PORT_KEEP);
    s->main.say(band::MSG_PORT, band::Port{band::PORT_COPY});
    s->run(20);
    CHECK_EQ(s->unit.me.port(), band::PORT_COPY);
}

TEST(band_unit_gives_back_its_port)
{
    const auto s = std::make_unique<Stage>();
    s->unit.gear = {true, 1, 2, "Pads"};
    s->start();
    s->run(1500);
    s->main.say(band::MSG_PORT, band::Port{band::PORT_COPY});
    s->run(20);
    s->unit.play(0x90, 60, 100);
    s->run(50);
    CHECK(s->main.port.down[60]);
    // Another use lets go of what the port holds
    const int gones = s->main.port.gones;
    s->main.say(band::MSG_PORT, band::Port{band::PORT_SEND});
    s->run(50);
    CHECK(s->main.port.gones > gones && s->main.port.held() == 0);
    CHECK((s->unit.uses == std::vector<int>{band::PORT_COPY, band::PORT_SEND}));
    // The same again changes nothing, but says KEYBOARD again
    const int gears = s->main.gears;
    s->main.say(band::MSG_PORT, band::Port{band::PORT_SEND});
    s->run(50);
    CHECK_EQ(s->unit.uses.size(), 2u);
    CHECK_EQ(s->main.gears, gears + 1);
    // A use it does not know is a bad message
    uint8_t three = 3;
    const size_t n = band::encode_frame(band::MSG_PORT, s->main.band, s->main.to_unit.next(), &three, 1, s->main.buffer);
    s->air.put(true, false, s->main.buffer, n);
    s->run(50);
    CHECK(s->unit.uses.size() == 2u && s->unit.me.figures().bad == 1);
    // Back to 0: nothing goes out any more
    s->main.say(band::MSG_PORT, band::Port{band::PORT_KEEP});
    s->run(50);
    CHECK_EQ(s->unit.uses.back(), band::PORT_KEEP);
    const int midis = s->main.midis;
    const int told = s->main.gears;
    s->unit.play(0x90, 61, 100);
    s->unit.gear = {};
    s->run(200);
    CHECK_EQ(s->main.midis, midis);
    CHECK_EQ(s->main.gears, told);
    // Without the band it is 0 again
    s->main.say(band::MSG_PORT, band::Port{band::PORT_COPY});
    s->run(50);
    s->main.on = false;
    s->run(11000);
    CHECK(s->unit.uses.back() == band::PORT_KEEP && s->unit.me.port() == band::PORT_KEEP);
    s->main.restart();
    s->main.on = true;
    s->run(1500);
    CHECK(s->in());
    const int later = s->main.midis;
    s->unit.play(0x90, 63, 100);
    s->run(200);
    CHECK_EQ(s->main.midis, later);  // until it asks again
    // Lost again while the port is 0: the port hears nothing new
    const size_t uses = s->unit.uses.size();
    s->main.on = false;
    s->run(11000);
    CHECK(!s->in());
    CHECK_EQ(s->unit.uses.size(), uses);
}

TEST(band_unit_lets_go_when_its_port_overflows)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    s->main.say(band::MSG_PORT, band::Port{band::PORT_SEND});
    s->run(20);
    // The radio task is held up, by a write to flash say, while a knob turns. The end of the note
    // finds no room
    for (int i = 0; i < PortCopy::kRoom - 1; i++) {
        s->unit.play(0xb0, 1, static_cast<uint8_t>(i & 127));
    }
    s->unit.play(0x90, 60, 100);
    s->unit.play(0x80, 60, 0);
    s->run(2000);
    CHECK_EQ(s->main.port.held(), 0);
    // The note went out before, and only its end finds no room
    s->unit.play(0x90, 64, 100);
    s->run(20);
    CHECK(s->main.port.down[64]);
    for (int i = 0; i < PortCopy::kRoom; i++) {
        s->unit.play(0xb0, 1, static_cast<uint8_t>(i & 127));
    }
    s->unit.play(0x80, 64, 0);
    s->run(2000);
    CHECK_EQ(s->main.port.held(), 0);
    // And it goes on
    s->unit.play(0x90, 62, 100);
    s->run(20);
    CHECK(s->main.port.down[62]);
    s->unit.play(0x80, 62, 0);
    s->run(20);
    CHECK_EQ(s->main.port.held(), 0);
}

TEST(band_unit_lets_go_of_a_keyboard_that_is_plugged_in_again)
{
    const auto s = std::make_unique<Stage>();
    s->unit.gear = {true, 1, 2, "Keys"};
    s->start();
    s->run(1500);
    s->main.say(band::MSG_PORT, band::Port{band::PORT_COPY});
    s->run(20);
    s->unit.play(0x90, 64, 100);
    s->unit.play(0xb0, 64, 127);  // the pedal
    s->run(20);
    CHECK(s->main.port.down[64]);
    // Out and in again within one round of the housekeeping: the same keyboard as before
    s->unit.copy.let_go();
    s->unit.play(0x90, 65, 100);
    s->run(200);
    CHECK(!s->main.port.down[64] && s->main.port.down[65]);
    s->unit.play(0x80, 65, 0);
    s->run(20);
    CHECK_EQ(s->main.port.held(), 0);
}

TEST(band_unit_takes_no_port_outside_the_band)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    CHECK(s->in());
    // The main board started again and has not taken it back yet
    s->main.restart();
    s->main.deaf = true;
    s->run(1500);
    CHECK(!s->in());
    s->main.say(band::MSG_PORT, band::Port{band::PORT_SEND});
    s->run(50);
    CHECK(s->unit.uses.empty() && s->unit.me.port() == band::PORT_KEEP);
    CHECK(s->unit.play(0x90, 60, 100));  // the keyboard here goes on playing here
}

TEST(band_unit_survives_anything_on_the_radio)
{
    const auto s = std::make_unique<Stage>();
    s->start();
    s->run(1500);
    std::mt19937 &random = s->air.random;
    uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
    const uint8_t types[] = {1, 2, 3, 4, 5, 0x10, 0x11, 0x21, 0x22, 0x23, 0x30, 0x31, 0x32, 0x40, 0xff};
    s->main.on = false;
    for (int i = 0; i < 60000; i++) {
        const size_t len = random() % (band::kMaxContent + 1);
        for (uint8_t &c : content) {
            c = random() % 3 ? 0 : static_cast<uint8_t>(random());
        }
        const uint8_t type = types[random() % sizeof types];
        const size_t n = band::encode_frame(type, s->main.band, static_cast<uint16_t>(i), content, len, frame);
        const bool all = type == 1 || type == 0x30 || random() % 8 == 0;
        s->unit.me.received(kMain, all, frame, n, s->air.now, s->air.now);
        if (i % 4 == 0) {
            s->air.now += 2 * kMs;
            s->unit.me.tick(s->air.now);
            while (!s->air.reports.empty()) {
                s->unit.me.sent(kMain, random() % 2);
                s->air.reports.pop_back();
            }
            s->air.packets.clear();
        }
        CHECK(BandUnit::good(s->unit.me.home()));
    }
}

TEST(band_unit_checks_what_was_stored)
{
    BandUnit::Home h = Stage::chosen();
    CHECK(BandUnit::good(h));
    strcpy(h.ssid, "QuantumBand-12ab");
    CHECK(!BandUnit::good(h));
    h = Stage::chosen();
    h.place = 9;
    CHECK(!BandUnit::good(h));
    h = Stage::chosen();
    h.channel = 15;
    CHECK(!BandUnit::good(h));
    h = Stage::chosen();
    memset(h.name, 'x', sizeof h.name);
    CHECK(!BandUnit::good(h));
    h = Stage::chosen();
    memset(h.main, 0, 6);
    CHECK(!BandUnit::good(h));
    h = Stage::chosen();
    h.magic = 0;
    CHECK(!BandUnit::good(h));
}
