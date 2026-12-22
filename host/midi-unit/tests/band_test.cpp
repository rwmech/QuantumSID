/*
 * band_test.cpp
 * Description: the real code of the main board plays the real code of the bridge onto a made-up
 *              piano, over a radio that loses, repeats and delays, with restarts of both boards
 * Status: complete for live playing
 * Required: built and started by run.py. fake_port.h, member.h, conductor.h of host/esp32-web/main_board
 *
 * Link stands for the task of the band and the radio, in short: what it does is done by
 * host/esp32-web/main/unit.cpp on the board. So does the part of unit::Instrument at the end.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <deque>

#include "conductor.h"
#include "fake_port.h"
#include "member.h"

namespace {

using Result = Conductor::Result;

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0};
constexpr uint8_t kOther[6] = {0xa0, 0xb0, 0xc0, 0, 0, 2};
constexpr uint32_t kBand = 0x1234567;

// The bridge, from the radio to the piano
struct Link : Member {
    uint8_t id[6] = {0xa0, 0xb0, 0xc0, 0, 0, 1};
    BandLife life;
    BandHome kept = {};  // what is in flash
    std::unique_ptr<BandUnit> me{new BandUnit(*this)};
    FreeUnit ear;
    bool solo = true;
    int64_t joins_at = 0;
    int rests = 0, gones = 0, lefts = 0;
    std::vector<Bytes> out;
    uint16_t answers = 0;
    uint8_t skin = 0;  // as unit.cpp keeps it

    bool air(const uint8_t to[6], const uint8_t *frame, size_t len)
    {
        check(memcmp(to, kMain, 6) == 0, "it speaks to somebody else");
        out.push_back(Bytes(frame, frame + len));
        return true;
    }
    // As BandUnit asks, through the interface
    void hello(band::Hello &h) { static_cast<BandUnit::Host &>(*this).describe(h); }
    void rest() override { rests++, Member::rest(); }
    void gone() override { gones++, Member::gone(); }

    void keep() { kept = life.home(); }
    void start()
    {
        solo = false;
        joins_at = 0;
        me->start(life.home(), random(1 << 20) + 1, sim::g_now, life.former());
    }
    void power_up()
    {
        out.clear();
        me.reset(new BandUnit(*this));
        life = BandLife(kept);
        joins_at = 0;
        solo = !life.begin() || !life.home().set();
        ear.start(random(1 << 20));
        if (!solo) start();
    }
    void tick()
    {
        const int64_t now = sim::g_now;
        BandHome h;
        if (solo) {
            uint8_t to[6], frame[band::kMaxFrame];
            uint32_t number;
            if (ear.due(now, to, number)) {
                band::Hello who = {};
                hello(who);
                air(to, frame, FreeUnit::answer(who, 0, answers++, frame));
            }
            if (ear.take_invite(h)) {
                life.invited(h);
                keep();
                joins_at = now + 2 * kSecond;  // the board goes over to the other network meanwhile
            }
            if (joins_at && now >= joins_at) start();
            return;
        }
        me->tick(now);
        if (me->over() != BandUnit::Over::No) {
            life.over(me->removed());
            keep();
            me->stop();
            solo = true;
            ear.start(random(1 << 20));
        } else if (me->take_changed()) {
            life.update(me->home());
            keep();
        }
    }
};

}  // namespace

// What unit.cpp does for every instrument, as far as the test needs it
bool unit::Instrument::send(const uint8_t to[6], const uint8_t *frame, size_t len)
{
    return static_cast<Link *>(this)->air(to, frame, len);
}
uint64_t unit::Instrument::clock() { return 0; }
void unit::Instrument::new_clock() {}
void unit::Instrument::describe(band::Hello &h)
{
    about(h);
    memcpy(h.id, static_cast<Link *>(this)->id, sizeof h.id);
    h.abilities |= band::CAN_SKIN;
}
void unit::Instrument::keyboard(const band::Keyboard &) {}
bool unit::Instrument::set_skin(uint8_t number)
{
    static_cast<Link *>(this)->skin = number <= band::kMostSkin ? number : 0;
    return true;
}
uint8_t unit::Instrument::skin() { return static_cast<Link *>(this)->skin; }
void unit::Instrument::left()
{
    static_cast<Link *>(this)->lefts++;
    release();
}

namespace {

struct Stage : Conductor::Radio {
    FakeDevice &piano;
    Link link;
    bool link_on = true;
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    std::unique_ptr<Conductor> main;
    Conductor::View view;
    int lost = 0, twice = 0;  // of a hundred
    int delay = 800;          // microseconds, at most that much more

    explicit Stage(FakeDevice &d) : piano(d)
    {
        fake_nvs::kept.clear();
        fake_nvs::fresh.clear();
        gear::use(Settings());
        d.piano = Piano();
        d.mood = Mood::Fine;
        if (g_plugged != &d) {
            if (g_plugged) unplug();
            sim::pass(kSecond);
            plug(d);
        }
        sim::pass(2 * kSecond);
        d.piano = Piano();
        link.look(sim::g_now);
        main_starts(77, false);
        link.power_up();
    }
    void main_starts(uint32_t run, bool again = true)
    {
        Conductor::Kept kept;
        Conductor::More more;
        if (again) main->keep(kept, more);
        main.reset(new Conductor(*this, *rows));
        main->begin(kBand, run, kMain, "QuantumBand", "QuantumBand-1A2B", 6);
        if (again) main->restore(kept, more);
        injected_.clear();
        last_seq_ = sent_seq_ = 0;
        // What is in the air arrives, and the bridge hears about what it has sent, as it always does
        const auto gone = [](const Event &e) { return e.what != kToUnit && e.what != kToAll && e.what != kUnitHears; };
        air_.erase(std::remove_if(air_.begin(), air_.end(), gone), air_.end());
    }
    // Without power for a moment. The piano has its own, and keeps what is down
    void bridge_restarts()
    {
        FakeDevice *const was = g_plugged;
        if (was) unplug();
        {
            Guard g(gear::g_lock);
            gear::g_bridge = Bridge();
        }
        gear::from_flash();
        boots_++;
        link_on = false;
        pass(300);
        if (was) plug(*was);
        link_on = true;
        link.power_up();
    }
    bool here()
    {
        main->view(view, sim::g_now);
        return view.unit[0].here;
    }
    bool join()
    {
        pass(2000);
        main->scan(sim::g_now);
        pass(1000);
        check(main->add(link.id, sim::g_now) == Result::Ok, "a bridge that was found cannot be added");
        pass(5000);
        const bool in = here() && link.me->state(sim::g_now) == BandUnit::State::In;
        check(in, "a bridge that was added is not in the band");
        return in;
    }
    void play(uint8_t status, int d1, int d2)
    {
        const uint8_t msg[3] = {status, static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
        main->key(msg, sizeof msg, sim::g_now);
    }
    void set(uint16_t number, int steps)
    {
        check(main->change(1, number, steps, sim::g_now) == Result::Ok, "a setting is refused");
        pass(200);
    }
    // Who has played since, as the page shows it. It shows that for about a second
    int seen_to_play()
    {
        int who = 0;
        for (int i = 0; i < 30; i++) {
            pass(100);
            here();
            who |= view.unit[0].played;
        }
        return who;
    }
    const Conductor::Row *row(uint16_t number)
    {
        int count = 0;
        uint32_t list;
        const Conductor::Row *r = main->settings(1, count, list);
        for (int i = 0; r && i < count; i++) {
            if (r[i].number == number) return r + i;
        }
        return nullptr;
    }
    int shown(uint16_t number)
    {
        const Conductor::Row *const r = row(number);
        return r ? r->low + r->value : -999;
    }

    // Only so much of it that the main board takes it in
    void another_joins()
    {
        band::Hello h = {};
        memcpy(h.id, kOther, sizeof h.id);
        uint8_t frame[band::kMaxFrame];
        const size_t len = band::encode(h, frame + band::kHeaderSize);
        const size_t size = band::encode_frame(band::MSG_HELLO, kBand, 1, frame + band::kHeaderSize, len, frame);
        main->received(kOther, frame, size, sim::g_now);
        check(main->add(kOther, sim::g_now) == Result::Ok, "another unit cannot be added");
        pass(20);
    }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override
    {
        if (memcmp(to, kOther, 6) == 0) {
            air_.push_back({last_, kOtherGot, true, boots_, number(frame, len)});
            return true;
        }
        if (memcmp(to, link.id, 6) != 0) return false;
        band::Frame f;
        if (band::decode_frame(frame, len, f) != band::Bad::Nothing) {
            fly(kToUnit, Bytes(frame, frame + len), number(frame, len));
            return true;
        }
        // After a PORT of ours the main board's numbers move up, as if it had sent that one itself
        uint16_t seq = f.seq;
        for (const uint16_t after : injected_) seq += f.seq > after;
        last_seq_ = std::max(last_seq_, f.seq);
        sent_seq_ = std::max(sent_seq_, seq);
        uint8_t out[band::kMaxFrame];
        const size_t size = band::encode_frame(f.type, f.band, seq, f.content, f.len, out);
        fly(kToUnit, Bytes(out, out + size), number(frame, len));
        return true;
    }
    // The confirmation of a frame says which one it is, as the radio of the board does. Its number
    // is the one the main board gave it, also when the unit sees another
    static Bytes number(const uint8_t *frame, size_t len)
    {
        const uint16_t n = Conductor::number_of(frame, len);
        return Bytes{static_cast<uint8_t>(n), static_cast<uint8_t>(n >> 8)};
    }

    // The main board of today sends no PORT, so the test does, in between its frames. It arrives
    void port(uint8_t use)
    {
        const band::Port p = {use};
        uint8_t content[8];
        const size_t len = band::encode(p, content);
        uint8_t out[band::kMaxFrame];
        const size_t size = band::encode_frame(band::MSG_PORT, kBand, ++sent_seq_, content, len, out);
        injected_.push_back(last_seq_);
        air_.push_back({std::max<int64_t>(last_, sim::g_now + 300), kToUnit, true, boots_, Bytes(out, out + size)});
        pass(100);
    }
    // What came from the gear to the main board: note-ons and who is on the port
    int heard(int key, int velocity) const
    {
        int n = 0;
        for (const auto &k : ons) n += k.first == key && k.second == velocity;
        return n;
    }
    std::vector<std::pair<int, int>> ons;
    int midis = 0, keyboards = 0;
    int lets_go = 0;     // MIDI that says all was let go
    bool holds = false;  // the last MIDI says a key or the pedal is down
    band::Keyboard keyboard = {};
    void send_all(const uint8_t *frame, size_t len) override { fly(kToAll, Bytes(frame, frame + len)); }

    void nothing_arrives(int ms)
    {
        const int before = lost;
        lost = 100;
        pass(ms);
        lost = before;
    }
    void bad_radio()
    {
        lost = 20;
        twice = 15;
        delay = 9000;
    }
    void pass(int ms)
    {
        for (const int64_t end = sim::g_now + ms * kMs; sim::g_now < end;) {
            while (!air_.empty() && air_.front().at <= sim::g_now) {
                const Event e = air_.front();
                air_.pop_front();
                arrive(e);
            }
            if (sim::g_now >= tick_at_) {
                tick_at_ = sim::g_now + 10 * kMs;
                main->tick(sim::g_now);
                if (link_on) link.tick();
            }
            if (sim::g_now >= look_at_ && link_on) {
                look_at_ = sim::g_now + 200 * kMs;
                if (link.look(sim::g_now)) link.me->introduce();
            }
            const std::vector<Bytes> out = std::move(link.out);
            link.out.clear();
            for (const Bytes &b : out) fly(kToMain, b);
            sim::pass(500);
        }
    }

private:
    enum What { kToUnit, kToAll, kToMain, kMainHears, kUnitHears, kOtherGot };
    struct Event {
        int64_t at;
        What what;
        bool good;
        int boots;  // a confirmation from before a restart is for nobody
        Bytes data;
    };
    void arrive(const Event &e)
    {
        const int64_t now = sim::g_now;
        if (e.what == kToMain) {
            band::Frame f;
            if (band::decode_frame(e.data.data(), e.data.size(), f) == band::Bad::Nothing) {
                band::Midi m;
                if (f.type == band::MSG_MIDI && band::decode(f.content, f.len, m)) {
                    midis++;
                    lets_go += (m.flags & band::MIDI_REST) != 0;
                    holds = m.pedal >= 64;
                    for (uint8_t k : m.keys) holds = holds || k;
                    for (int i = 0; i < m.count; i++) {
                        if ((m.event[i].msg[0] & 0xf0) == 0x90 && m.event[i].msg[2]) ons.push_back({m.event[i].msg[1], m.event[i].msg[2]});
                    }
                } else if (f.type == band::MSG_KEYBOARD && band::decode(f.content, f.len, keyboard)) {
                    keyboards++;
                }
            }
            main->received(link.id, e.data.data(), e.data.size(), now);
        } else if (e.what == kMainHears || e.what == kOtherGot) {
            const uint16_t number = e.data.size() == 2 ? static_cast<uint16_t>(e.data[0] | e.data[1] << 8) : 0;
            main->sent(e.what == kOtherGot ? kOther : link.id, number, e.good, now);
        } else if (!link_on) {
            return;
        } else if (e.what == kUnitHears) {
            if (e.boots == boots_ && !link.solo) link.me->sent(kMain, e.good);
        } else if (link.solo) {
            band::Frame f;
            if (band::decode_frame(e.data.data(), e.data.size(), f) == band::Bad::Nothing) {
                link.ear.received(kMain, e.what == kToAll, f, now);
            }
        } else {
            link.me->received(kMain, e.what == kToAll, e.data.data(), e.data.size(), now, now);
        }
    }
    static bool hit(int percent) { return static_cast<int>(random(100)) < percent; }
    void fly(What what, Bytes data, Bytes number = {})
    {
        last_ = std::max<int64_t>(last_, sim::g_now + 300 + random(delay));  // in order
        const bool arrives = link_on && !hit(lost);
        for (int n = arrives ? 1 + hit(twice) : 0; n > 0; n--) air_.push_back({last_, what, true, boots_, data});
        if (what != kToAll) {  // a confirmation gets lost too
            air_.push_back({last_, what == kToUnit ? kMainHears : kUnitHears, arrives && !hit(lost / 2), boots_, number});
        }
    }

    std::deque<Event> air_;
    std::vector<uint16_t> injected_;  // numbers of the main board after which one of ours came
    uint16_t last_seq_ = 0;           // the highest of the main board
    uint16_t sent_seq_ = 0;           // the highest that went out
    int64_t last_ = 0, tick_at_ = 0, look_at_ = 0;
    int boots_ = 0;
};

// The tests -------------------------------------------------------------------------------------------

// Every value lies in the span of its row, in the list and in what is told later. A main board takes
// one above it as the highest and says nothing, so a mistake here shows nowhere else
void values_fit(Link &link)
{
    std::vector<uint16_t> now(link.rows());
    link.values(now.data());
    for (int i = 0; i < link.rows(); i++) {
        band::SettingRow r;
        link.row(i, r);
        check(r.value <= r.high - r.low, "a value in the list is outside the span of its row");
        check(now[i] == BandUnit::kNoValue || now[i] <= r.high - r.low, "a value that is told is outside the span of its row");
    }
}

// From the start, and with each setting at both of its ends
void values_fit_at_the_ends(Link &link)
{
    values_fit(link);
    for (int i = 0; i < link.rows(); i++) {
        band::SettingRow r;
        link.row(i, r);
        for (const int steps : {0, r.high - r.low}) {
            if (r.kind != band::SETTING_PRESS) link.set(r.number, static_cast<uint16_t>(steps));
            values_fit(link);
        }
    }
}

void test_found_and_added(FakeDevice &d)
{
    Stage s(d);
    s.pass(1000);
    s.main->scan(sim::g_now);
    s.pass(1000);
    s.here();
    check(s.view.found_count == 1 && s.view.found[0].free && s.view.found[0].kind == Member::kKind, "the bridge is not found");
    check(!strcmp(s.view.found[0].name, "Example Piano"), "it is not found by the name of the gear");
    s.play(0x90, 60, 100);
    s.pass(100);
    check(d.piano.notes == 0, "it plays before somebody has added it");
    s.play(0x80, 60, 0);
    if (!s.join()) return;
    check(s.view.unit[0].fixed[1].known && s.view.unit[0].fixed[1].steps == 127 && s.view.unit[0].fixed[1].value == 100,
          "the main board does not know the volume");
    int count = 0;
    uint32_t list;
    check(s.main->settings(1, count, list) && count == 10, "the main board does not know the settings");
    for (int i = 0; i < count; i++) check(s.main->settings(1, count, list)[i].name[0], "a setting without a name");
    check(d.piano.controller[0][7] == 0, "the volume of the piano is moved without being asked");
    s.play(0x93, 60, 100);  // whichever channel the keyboard is on, it goes to that of the gear
    s.play(0xb3, 64, 127);
    s.play(0xe3, 0, 100);
    s.play(0xd3, 50, 0);
    s.play(0xc3, 9, 0);
    s.pass(50);
    check(d.piano.down[0][60] == 1 && d.piano.controller[0][64] == 127 && d.piano.bend[0] == 100 << 7 &&
              d.piano.pressure[0] == 50 && d.piano.program[0] == 9,
          "what is played does not reach the piano as it is");
    s.play(0x83, 60, 0);
    s.play(0xb3, 64, 0);
    s.play(0xe3, 0, 64);
    s.play(0xd3, 0, 0);
    s.pass(50);
    check(d.piano.rests(), "a key that is let go goes on");
    check(s.seen_to_play() == band::PLAYED_RADIO, "the main board does not see who plays");
    send(d, {0x09, 0x90, 60, 64, 0x08, 0x80, 60, 64});
    check(s.seen_to_play() == band::PLAYED_KEYBOARD, "playing on the piano itself is not seen");
}

void test_removed(FakeDevice &d)
{
    Stage s(d);
    if (!s.join()) return;
    s.play(0x90, 60, 100);
    s.play(0xb0, 64, 127);
    s.pass(100);
    check(!d.piano.rests(), "nothing sounds");
    // The bridge is told 0 first, so that leaving the band has no port to put back to 0, and only
    // being released can stop what is played on the gear
    s.port(band::PORT_KEEP);
    gear::pass_on(true);  // as the band asks for what is played on the gear
    check(s.main->remove(1, sim::g_now) == Result::Ok, "it cannot be removed");
    s.pass(500);
    check(d.piano.rests(), "a note hangs after the bridge was removed");
    check(s.link.solo && s.link.lefts > 0, "it does not know that it was removed");
    Played::Message m;
    while (gear::next(m) != Played::Next::Nothing) {}
    send(d, {0x09, 0x90, 60, 100, 0x08, 0x80, 60, 0});
    s.pass(100);
    check(gear::next(m) == Played::Next::Nothing, "what is played on the gear still goes to a band that removed the bridge");
    s.play(0x80, 60, 0);
    s.play(0xb0, 64, 0);
    s.pass(3000);
    s.main->scan(sim::g_now);
    s.pass(3000);
    s.here();
    check(s.view.found_count == 1 && s.view.found[0].free, "a removed bridge is not found again");
    if (!s.join()) return;
    s.play(0x90, 62, 100);
    s.pass(100);
    check(d.piano.down[0][62] == 1, "it does not play after it was added again");
    s.play(0x80, 62, 0);
    s.pass(100);

    // With a note from the console, and nobody at the keyboard
    Stage other(d);
    if (!other.join()) return;
    gear::note_on(50, 100);
    other.pass(100);
    check(d.piano.sounding() == 1, "the console does not play");
    other.main->remove(1, sim::g_now);
    other.pass(500);
    check(d.piano.rests(), "a note hangs after the bridge was removed");
}

void test_restarts(FakeDevice &d)
{
    for (const bool bad : {false, true}) {
        Stage s(d);
        if (!s.join()) return;
        if (bad) s.bad_radio();
        for (int i = 0; i < 6; i++) {
            for (int n = 0; n < 20 && !d.piano.down[0][60]; n++) {  // a start can get lost
                s.play(0x80, 60, 0);
                s.play(0x90, 60, 100);
                s.pass(100);
            }
            check(d.piano.down[0][60] > 0, "it does not play");
            if (i % 2) s.main_starts(100 + i);
            else s.bridge_restarts();
            s.pass(bad ? 12000 : 5000);
            if (i % 2) check(d.piano.rests(), "a note hangs after the main board has started again");
            s.play(0x80, 60, 0);
            s.pass(1500);
            check(d.piano.rests(), "a note hangs after a restart");
            check(s.here() && s.link.me->state(sim::g_now) == BandUnit::State::In, "it does not come back after a restart");
        }
    }
}

// Another channel, and the power goes a moment later. The new channel is not kept yet, but its note
// is swept. The key is still held at the main board, which gives it again once the bridge is back,
// now on the old channel
void test_new_channel(FakeDevice &d)
{
    Stage s(d);
    if (!s.join()) return;
    s.set(16, 6);
    s.play(0x90, 60, 100);
    s.pass(100);
    check(d.piano.down[6][60] == 1, "it does not play on another channel");
    s.bridge_restarts();
    s.pass(4000);
    int left = 0;
    for (int key = 0; key < 128; key++) left += d.piano.down[6][key];
    check(left == 0, "a note hangs on a channel that was new when the power went");
    s.play(0x80, 60, 0);
    s.pass(1500);
    check(d.piano.rests(), "a key held over a restart of the bridge hangs once it is let go");
    s.set(16, 0);
    s.pass(3000);
}

// What is played on the gear goes to the main board when it asks, without what the gear gives back of
// the band's. An echo that is not recognised goes too, and must not come back to the gear
int g_wakes_radio = 0;
void wake_radio() { g_wakes_radio++; }

void test_port(FakeDevice &d)
{
    Stage s(d);
    if (!s.join()) return;
    gear::listen(wake_radio);
    // The main board asks for a copy by itself, as it knows nothing of the gear yet, and is told who
    // is there. Asked for nothing, the bridge sends nothing
    s.pass(200);
    check(s.keyboards >= 1, "the main board does not ask by itself who is on the port");
    s.port(band::PORT_KEEP);
    const int quiet = s.midis;
    send(d, {0x09, 0x90, 64, 90, 0x08, 0x80, 64, 0});
    s.pass(200);
    check(s.midis == quiet, "what is played on the gear goes to the band before it asks");
    check(g_wakes_radio == 0, "what is played on the gear wakes the radio before the band asks");
    s.port(band::PORT_SEND);
    s.pass(200);
    check(s.keyboards >= 1 && s.keyboard.plugged && !strcmp(s.keyboard.name, "Example Piano"), "the main board is not told who is on the port");
    send(d, {0x09, 0x90, 64, 90});
    s.pass(100);
    check(s.heard(64, 90) == 1, "what is played on the gear does not reach the main board");
    check(g_wakes_radio > 0, "what is played on the gear does not wake the radio");
    send(d, {0x08, 0x80, 64, 0});
    s.pass(100);

    // The gear gives back what it gets, at once: that is no player
    d.gives_back = 20 * kMs;
    s.play(0x90, 60, 100);
    s.pass(200);
    s.play(0x80, 60, 0);
    s.pass(200);
    check(s.heard(60, 100) == 0, "what the band plays comes back from the gear as played");

    // Late, so that it counts as played. It goes to the main board, which does not play it again
    d.gives_back = 500 * kMs;
    const int before = d.piano.notes;
    s.play(0x90, 62, 100);
    s.pass(100);
    s.play(0x80, 62, 0);
    s.pass(3000);
    check(s.heard(62, 100) == 1, "an echo that comes late is not passed on as played");
    check(d.piano.notes == before + 1, "an echo that comes late loops back into the band");
    d.gives_back = 0;

    // Nothing more once it asks for nothing
    s.port(band::PORT_KEEP);
    s.pass(200);
    const int midis = s.midis;
    const int wakes = g_wakes_radio;
    send(d, {0x09, 0x90, 65, 90, 0x08, 0x80, 65, 0});
    s.pass(500);
    check(s.midis == midis, "what is played on the gear goes to the band after it asked for nothing");
    check(g_wakes_radio == wakes, "what is played on the gear wakes the radio after the band asked for nothing");

    // The main board asks for a copy while the bridge is the chosen instrument
    s.port(band::PORT_COPY);
    s.pass(200);
    send(d, {0x09, 0x90, 66, 90, 0x08, 0x80, 66, 0});
    s.pass(200);
    check(s.heard(66, 90) == 1, "what is played on the gear does not reach the main board when it asks for a copy");

    // A key is down on the gear when its messages break off: the main board has to hear that all is let go
    send(d, {0x09, 0x90, 70, 90});
    s.pass(100);
    check(s.holds, "a key held on the gear is not held in the band");
    const int lets_go = s.lets_go;
    s.link_on = false;  // nothing is taken, so the queue fills
    std::vector<uint8_t> more;
    for (int key = 0; key < 96; key++) more.insert(more.end(), {0x09, 0x90, uint8_t(key), 1});
    for (int key = 0; key < 48; key++) more.insert(more.end(), {0x08, 0x80, uint8_t(key), 0});
    for (size_t at = 0; at < more.size(); at += 64) {
        send(d, Bytes(more.begin() + at, more.begin() + std::min(more.size(), at + 64)));
        s.pass(2);
    }
    s.link_on = true;
    s.pass(500);
    check(gear::state().played.broken > 0, "the test does not break off what the gear plays");
    check(s.lets_go > lets_go && !s.holds, "a key held on the gear hangs in the band when its messages break off");
    gear::listen(nullptr);
}

void test_out_of_reach(FakeDevice &d)
{
    Stage s(d);
    if (!s.join()) return;
    s.play(0x90, 60, 100);
    s.play(0xb0, 64, 127);
    s.pass(1000);
    check(d.piano.down[0][60] == 1, "a held key does not last");
    s.nothing_arrives(450);
    check(d.piano.rests() && s.link.rests == 1, "a note hangs when the radio is gone");
    s.play(0x80, 60, 0);
    s.play(0xb0, 64, 0);
    s.nothing_arrives(9000);
    check(!s.here(), "it counts as here without a word");
    s.pass(4000);
    check(s.here(), "it does not come back after silence");
    s.play(0x90, 64, 100);
    s.pass(100);
    check(d.piano.down[0][64] == 1, "it does not play after silence");
    s.play(0x80, 64, 0);
    s.pass(100);

    // The keyboard goes to another unit while a key is down
    s.play(0x90, 66, 100);
    s.pass(100);
    check(d.piano.down[0][66] == 1, "it does not play before another unit is chosen");
    s.another_joins();
    check(s.main->choose(2, sim::g_now) == Result::Ok, "another unit cannot be chosen");
    s.pass(100);
    check(d.piano.rests() && s.link.gones > 0, "a note hangs after another unit was chosen");
    s.play(0x80, 66, 0);
    s.main->choose(1, sim::g_now);
    s.pass(100);

    s.play(0x90, 65, 100);
    s.pass(100);
    s.main->let_go(sim::g_now);
    s.pass(200);
    check(d.piano.rests(), "a note hangs after the keyboard was unplugged");
}

void test_settings(FakeDevice &d)
{
    {
        Stage alone(d);
        values_fit_at_the_ends(alone.link);
    }
    Stage s(d);
    if (!s.join()) return;
    const struct {
        uint16_t number;
        int steps, shown;
    } kAll[] = {{16, 4, 5}, {17, 60, 12}, {18, 20, 20}, {19, 110, 110}, {20, 2, 3}, {22, 3, 3}, {23, 4, 4}, {21, 8, 8}, {1, 90, 90}};
    s.play(0x90, 60, 100);
    s.pass(100);
    for (const auto &a : kAll) {
        s.set(a.number, a.steps);
        check(s.shown(a.number) == a.shown, "the main board shows another value than it has set");
    }
    const Settings want = [] {
        Settings w;
        w.channel = 4, w.transpose = 12, w.low = 20, w.high = 110, w.cable = 2;
        w.bank_high = 3, w.bank_low = 4, w.program = 7, w.volume = 90;
        return w;
    }();
    check(gear::settings() == want, "a setting of the main board does something else here");
    check(d.piano.sounding() == 0, "a note hangs after a setting was changed");
    check(d.piano.program[4] == 7 && d.piano.controller[4][0] == 3 && d.piano.controller[4][32] == 4, "the sound does not arrive");
    check(d.piano.controller[4][7] == 90, "the volume does not arrive");
    s.play(0x80, 60, 0);
    s.play(0x90, 60, 100);
    s.play(0x90, 10, 100);
    s.pass(100);
    check(d.piano.down[4][72] == 1 && d.piano.sounding() == 1, "channel, transpose or range do not count");
    s.set(24, 1);
    check(d.piano.sounding() == 0, "stop all sound does not stop it");
    check(gear::settings() == want, "stop all sound changes a setting");
    s.play(0x80, 60, 0);
    s.play(0x80, 10, 0);

    // The two ends of the range push each other
    s.set(18, 120);
    check(gear::settings().low == 120 && gear::settings().high == 120, "the lowest key does not push the highest");
    check(s.shown(19) == 120, "the main board does not hear of the other end");
    s.set(19, 30);
    check(gear::settings().low == 30 && gear::settings().high == 30, "the highest key does not push the lowest");

    // Moved by somebody else: at the console, and by a controller of the band
    Settings other = gear::settings();
    other.channel = 9;
    gear::use(other);
    s.pass(300);
    check(s.shown(16) == 10, "what is changed at the bridge is not told");
    s.play(0xb0, 7, 33);
    s.pass(300);
    check(s.shown(1) == 33, "a volume that was played is not shown");
    s.set(21, 0);
    check(gear::settings().program == Settings::kNone && s.shown(21) == 0, "no sound cannot be chosen");

    // Out of range, or no setting at all. The main board does not send that, another one might
    const Settings before = gear::settings();
    for (const uint16_t number : {0, 2, 15, 25, 255, 65535}) s.link.set(number, 1);
    for (const uint16_t number : {1, 16, 17, 18, 19, 20, 21, 22, 23, 24}) {
        for (const uint16_t value : {129, 1000, 32768, 65535}) s.link.set(number, value);
    }
    check(gear::settings() == before, "a value out of range is taken");
    s.set(16, 0);
    s.set(17, 48);
}

void test_gear_goes(FakeDevice &d)
{
    Stage s(d);
    if (!s.join()) return;
    check(!strcmp(s.view.unit[0].name, "Example Piano"), "the name of the gear is not shown");
    unplug();
    s.pass(1000);
    plug(d);
    for (int i = 0; i < 30; i++) {
        s.pass(100);
        s.here();
        check(!strcmp(s.view.unit[0].name, "Example Piano"), "gear that drops out for a moment loses its name");
    }
    s.play(0x90, 60, 100);
    s.pass(100);
    check(d.piano.down[0][60] == 1, "gear that came back does not play");
    unplug();
    s.pass(5000);
    s.here();
    check(s.view.unit[0].here, "without gear it is not in the band any more");
    check(!strcmp(s.view.unit[0].name, "MIDI bridge"), "gear that is gone is still shown");
    band::Hello h = {};
    s.link.hello(h);
    check(h.channels == 0, "without gear it says that it takes notes");
    s.play(0x80, 60, 0);
    plug(d);
    s.pass(3000);
    check(d.piano.rests(), "a note hangs after the gear was plugged in again");
    s.here();
    check(!strcmp(s.view.unit[0].name, "Example Piano"), "new gear is not shown");
    s.link.hello(h);
    check(h.channels == 1 && h.voices == 0, "with gear it does not say that it takes notes");
}

// A name of a device can be anything. It goes out cut between two letters
void test_names(FakeDevice &d)
{
    FakeDevice other;
    other.configurations = d.configurations;
    other.maker = "";
    other.product = "A piano with a name longer than fits";
    Stage s(other);
    s.pass(500);
    band::Hello h = {};
    s.link.hello(h);
    check(strlen(h.name) == band::kNameSize - 1 && !strncmp(h.name, other.product.c_str(), strlen(h.name)), "a long name is not cut");
    unplug();
    s.pass(500);
    plug(d);
    s.pass(2000);
}

// Everything at once. What counts is that nothing sounds once all keys are up.
// The bridge restarts in every other round, and the channel changes in those between: one that was
// changed right before the power went is not swept, see README.md
void test_random(FakeDevice &d, int rounds)
{
    Stage s(d);
    if (!s.join()) return;
    for (int round = 0; round < rounds; round++) {
        g_seed = round + 1;
        s.bad_radio();
        bool down[128] = {};
        bool pedal = false;
        for (int i = 0; i < 400; i++) {
            const int n = 36 + random(48);
            switch (random(40)) {
            case 0: pedal = !pedal; s.play(0xb0, 64, pedal ? 127 : 0); break;
            case 1: s.play(0xe0, 0, random(128)); break;
            case 2: if (!random(4)) d.mood = Mood::Holds; break;
            case 3: if (!random(4)) d.mood = Mood::Stalls; break;
            case 4: case 5: d.mood = Mood::Fine; break;
            case 6: if (round % 2) s.main->change(1, 16, random(16), sim::g_now); break;
            case 7: s.main->change(1, 17, random(97), sim::g_now); break;
            case 8: s.main->change(1, random(2) ? 18 : 19, random(128), sim::g_now); break;
            case 9: if (!random(6)) s.nothing_arrives(random(2000)); break;
            case 10: if (round % 2 == 0 && !random(12)) s.bridge_restarts(); break;
            case 11: if (!random(12)) s.main_starts(1000 + round * 400 + i); break;
            case 12:
                if (random(6)) break;
                if (g_plugged) unplug();
                else plug(d);
                break;
            case 13: if (!random(6)) s.main->panic(sim::g_now); break;
            default:
                down[n] = !down[n];
                s.play(down[n] ? 0x90 : 0x80, n, down[n] ? 1 + random(127) : 0);
            }
            s.pass(random(25));
        }
        d.mood = Mood::Fine;
        if (!g_plugged) plug(d);
        for (int n = 0; n < 128; n++) {
            if (down[n]) s.play(0x80, n, 0);
        }
        s.play(0xb0, 64, 0);
        s.play(0xe0, 0, 64);
        s.lost = s.twice = 0;
        s.delay = 800;
        s.pass(40000);  // the gear may be at its rest of 30 s
        check(d.piano.rests(), "something hangs after a bad evening");
        check(d.piano.nonsense == 0, "a message that is none arrives");
        check(s.here(), "it is not in the band after a bad evening");
        s.set(16, 0);
        s.set(17, 48);
        s.set(18, 0);
        s.set(19, 127);
        s.play(0x90, 60, 100);
        s.pass(100);
        check(d.piano.down[0][60] == 1, "it does not play after a bad evening");
        s.play(0x80, 60, 0);
        s.pass(3000);  // the settings are kept by then
    }
}

}  // namespace

int main(int count, char **)  // with any argument with a shorter random part, for run.py --bugs
{
    gear::start();
    FakeDevice piano;
    piano.configurations = {configuration({kMidi, kOut, kIn})};
    test_found_and_added(piano);
    test_removed(piano);
    test_restarts(piano);
    test_new_channel(piano);
    test_port(piano);
    test_out_of_reach(piano);
    test_settings(piano);
    test_gear_goes(piano);
    test_names(piano);
    test_random(piano, count < 2 ? 40 : 3);
    check(sim::g_slept_with_lock == 0, "a task sleeps with the lock held");
    printf("in the band: %s\n", g_failed ? "FAILED" : "all passed");
    fflush(stdout);
    _Exit(g_failed != 0);  // the tasks never end
}
