/*
 * band_test.cpp
 * Description: the real code of the main board plays the real member.cpp of the synth, over a
 *              radio that loses, repeats and delays, with restarts of both boards. Also keeper.cpp
 * Status: complete for live playing
 * Required: built and started by run.py. band_stub/, member.h, keeper.h, conductor.h of
 *           host/esp32-web/main_board
 *
 * The same as tests/band_test.cpp of the MIDI bridge, with a stand-in for synth.h in place of the
 * piano. Link stands for the task of the band and the radio, in short: what it does is done by
 * host/esp32-web/main/unit.cpp on the board. So does the part of unit::Instrument at the end.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <deque>
#include <memory>
#include <new>
#include <vector>

#include "band_free.h"
#include "band_unit.h"
#include "conductor.h"
#include "keeper.h"
#include "member.h"
#include "synth.h"

namespace {

int g_failed = 0;

void check(bool good, const char *what)
{
    if (good) return;
    g_failed++;
    if (g_failed < 40) printf("FAIL %s (at %.3f s)\n", what, sim::g_now / 1e6);
}

uint32_t g_seed = 1;
uint32_t random(uint32_t below)
{
    g_seed = g_seed * 1664525 + 1013904223;
    return (g_seed >> 8) % below;
}

constexpr int64_t kMs = 1000, kSecond = 1000000;
using Bytes = std::vector<uint8_t>;

// What the stand-in for synth.h has heard. It takes what the real one takes and counts the rest
struct Engine {
    static constexpr int kSounds = 112;
    bool down[128] = {};
    bool pedal = false;
    int bend = 0;
    int cc[128] = {};
    int sound = 0, voices = 8, max_voices = 16, volume = 64;
    bool muted = false, demo = false;
    int demo_of = -1, stops = 0, nonsense = 0;

    Engine()
    {
        cc[7] = cc[11] = 127;
        cc[74] = 64;
    }
    int sounding() const { return static_cast<int>(std::count(std::begin(down), std::end(down), true)); }
    bool rests() const { return !sounding() && !pedal && !bend; }
    void all_off()
    {
        std::fill(std::begin(down), std::end(down), false);
        pedal = false;
    }
    bool operator==(const Engine &o) const
    {
        return std::equal(std::begin(down), std::end(down), o.down) && pedal == o.pedal && bend == o.bend &&
               std::equal(std::begin(cc), std::end(cc), o.cc) && sound == o.sound && voices == o.voices &&
               volume == o.volume && muted == o.muted && demo == o.demo && stops == o.stops;
    }
};
Engine g_synth;

}  // namespace

namespace synth {
void note_on(uint8_t note, uint8_t velocity)
{
    if (note < 1 || note > 127 || velocity > 127) {
        g_synth.nonsense++;
        return;
    }
    g_synth.down[note] = velocity > 0;
    if (velocity) g_synth.demo = false;
}
void note_off(uint8_t note) { note_on(note, 0); }
void bend(int value)
{
    if (value < -8192 || value > 8191) {
        g_synth.nonsense++;
        return;
    }
    g_synth.bend = value;
}
void controller(uint8_t number, uint8_t value)
{
    if (number > 127 || value > 127) {
        g_synth.nonsense++;
        return;
    }
    g_synth.cc[number] = value;
    if (number == 64) g_synth.pedal = value >= 64;
    if (number == 120 || number == 123) std::fill(std::begin(g_synth.down), std::end(g_synth.down), false);
    if (number == 123 || number == 121) g_synth.pedal = false;
    if (number == 121) g_synth.cc[1] = 0, g_synth.cc[11] = 127, g_synth.bend = 0;
}
void sustain(bool down) { controller(64, down ? 127 : 0); }
void release()
{
    g_synth.all_off();
    g_synth.cc[7] = g_synth.cc[11] = 127, g_synth.cc[74] = 64, g_synth.cc[1] = 0, g_synth.bend = 0;
}
void stop()
{
    g_synth.stops++;
    g_synth.demo = false;
    std::fill(std::begin(g_synth.down), std::end(g_synth.down), false);
}
int count() { return Engine::kSounds; }
void choose(int sound)
{
    if (sound < 0 || sound >= Engine::kSounds) {
        g_synth.nonsense++;
        return;
    }
    g_synth.sound = sound;
}
void voices(int number)
{
    if (number < 1 || number > 32) {
        g_synth.nonsense++;
        return;
    }
    g_synth.voices = std::min(number, g_synth.max_voices);
}
void volume(int percent)
{
    if (percent < 0 || percent > 100) {
        g_synth.nonsense++;
        return;
    }
    g_synth.volume = percent;
}
void mute(bool on) { g_synth.muted = on; }
void demo(int sound)
{
    choose(sound);
    g_synth.demo = true;
    g_synth.demo_of = sound;
}
State state()
{
    State s = {};
    s.sound = g_synth.sound;
    s.voices = g_synth.voices;
    s.max_voices = g_synth.max_voices;
    s.volume = g_synth.volume;
    s.demo = g_synth.demo;
    s.muted = g_synth.muted;
    s.held = g_synth.sounding() + g_synth.pedal;
    return s;
}
}  // namespace synth

namespace {

using Result = Conductor::Result;

constexpr uint8_t kMain[6] = {0xa0, 0xb0, 0xc0, 1, 0, 0};
constexpr uint8_t kOther[6] = {0xa0, 0xb0, 0xc0, 0, 0, 2};
constexpr uint32_t kBand = 0x1234567;

// The synth, from the radio to the sound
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
    h.sounds = static_cast<uint16_t>(sounds());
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
    Link link;
    Keeper keeper;  // only its tick(), as unit.cpp calls it
    bool link_on = true;
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    std::unique_ptr<Conductor> main;
    Conductor::View view;
    int lost = 0, twice = 0;  // of a hundred
    int delay = 800;          // microseconds, at most that much more

    Stage()
    {
        Member::hear_again();  // nothing is left over from the test before
        g_synth = Engine();
        main_starts(77, false);
        link.power_up();
        link.look();
    }
    void main_starts(uint32_t run, bool again = true)
    {
        Conductor::Kept kept;
        Conductor::More more;
        if (again) main->keep(kept, more);
        main.reset(new Conductor(*this, *rows));
        main->begin(kBand, run, kMain, "QuantumBand", "QuantumBand-1A2B", 6);
        if (again) main->restore(kept, more);
        // What is in the air arrives, and the synth hears about what it has sent, as it always does
        const auto gone = [](const Event &e) { return e.what != kToUnit && e.what != kToAll && e.what != kUnitHears; };
        air_.erase(std::remove_if(air_.begin(), air_.end(), gone), air_.end());
    }
    // Without power for a moment. The sound starts from nothing, as on the board
    void synth_restarts()
    {
        const Engine was = g_synth;
        Member::hear_again();  // what was in memory is gone
        keeper = Keeper();
        g_synth = Engine();
        g_synth.sound = was.sound, g_synth.voices = was.voices, g_synth.volume = was.volume;
        boots_++;
        link_on = false;
        pass(300);
        link_on = true;
        link.~Link();  // all it had in memory is gone, what is in flash stays
        new (&link) Link();
        link.kept = was_kept_;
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
        check(main->add(link.id, sim::g_now) == Result::Ok, "a synth that was found cannot be added");
        pass(5000);
        const bool in = here() && link.me->state(sim::g_now) == BandUnit::State::In;
        check(in, "a synth that was added is not in the band");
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
        fly(kToUnit, Bytes(frame, frame + len), number(frame, len));
        return true;
    }
    // The confirmation of a frame says which one it is, as the radio of the board does
    static Bytes number(const uint8_t *frame, size_t len)
    {
        const uint16_t n = Conductor::number_of(frame, len);
        return Bytes{static_cast<uint8_t>(n), static_cast<uint8_t>(n >> 8)};
    }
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
                if (link_on) {
                    link.tick();
                    was_kept_ = link.kept;
                }
            }
            if (sim::g_now >= look_at_ && link_on) {
                look_at_ = sim::g_now + 200 * kMs;
                if (link.look()) link.me->introduce();
                keeper.tick(!link.solo && link.me->state(sim::g_now) == BandUnit::State::In, !link.solo);
            }
            const std::vector<Bytes> out = std::move(link.out);
            link.out.clear();
            for (const Bytes &b : out) fly(kToMain, b);
            sim::g_now += 500;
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
    int64_t last_ = 0, tick_at_ = 0, look_at_ = 0;
    int boots_ = 0;
    BandHome was_kept_ = {};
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

// The rows as main boards have stored them. A number never gets another meaning
void test_numbers()
{
    Link link;
    const struct {
        uint16_t number;
        uint8_t kind;
        int low, high;
        const char *name;
    } kWant[] = {
        {1, band::SETTING_VALUE, 0, 100, "Volume"},
        {2, band::SETTING_SWITCH, 0, 1, "Mute"},
        {16, band::SETTING_CHOICE, 0, Engine::kSounds - 1, "Sound"},
        {17, band::SETTING_VALUE, 1, 32, "Voices"},
        {18, band::SETTING_LEVEL, 0, 127, "Brightness"},
        {19, band::SETTING_PRESS, 0, 1, "Play the demo of the sound"},
        {20, band::SETTING_PRESS, 0, 1, "Stop all sound"},
    };
    constexpr int kCount = sizeof kWant / sizeof kWant[0];
    check(link.rows() == kCount, "the main board does not know the settings");
    for (int i = 0; i < kCount && i < link.rows(); i++) {
        band::SettingRow r;
        link.row(i, r);
        check(r.number == kWant[i].number && r.kind == kWant[i].kind, "a setting has another number than before");
        check(r.low == kWant[i].low && r.high == kWant[i].high && !strcmp(r.name, kWant[i].name),
              "a setting has another range or name than before");
    }
    band::SettingRow r;
    link.row(kCount, r);
    check(r.number == 0, "a row past the end is not empty");
    link.row(-1, r);
    check(r.number == 0, "a row before the start is not empty");

    g_synth = Engine();
    values_fit_at_the_ends(link);
    g_synth = Engine();
    link.look();
    check(!link.look(), "the same number of voices is told again and again");
    g_synth.voices = 4;
    check(link.look() && !link.look(), "a new number of voices is not told");
}

void test_found_and_added()
{
    Stage s;
    s.pass(1000);
    s.main->scan(sim::g_now);
    s.pass(1000);
    s.here();
    check(s.view.found_count == 1 && s.view.found[0].free && s.view.found[0].kind == band::UNIT_SYNTH, "the synth is not found");
    check(!strcmp(s.view.found[0].name, "Synth"), "it is not found by its name");
    s.play(0x90, 60, 100);
    s.pass(100);
    check(!g_synth.down[60], "it plays before somebody has added it");
    s.play(0x80, 60, 0);
    if (!s.join()) return;
    check(s.view.unit[0].fixed[1].known && s.view.unit[0].fixed[1].steps == 100 && s.view.unit[0].fixed[1].value == 64,
          "the main board does not know the volume");
    check(s.view.unit[0].fixed[2].known && s.view.unit[0].fixed[2].value == 0, "the main board does not know mute");
    int count = 0;
    uint32_t list;
    check(s.main->settings(1, count, list) && count == 7, "the main board does not know the settings");
    band::Hello h = {};
    s.link.hello(h);
    check(h.kind == band::UNIT_SYNTH && h.channels == 1 && h.voices == 8 && h.sounds == Engine::kSounds,
          "it does not say what it is");
    // CAN_SKIN as unit.cpp adds it
    check(h.abilities == (band::CAN_VOLUME | band::CAN_MUTE | band::CAN_SOUNDS | band::CAN_SETTINGS |
                          band::CAN_SKIN),
          "it says it can something else");

    s.play(0x93, 60, 100);  // any channel
    s.play(0xb3, 64, 127);
    s.play(0xe3, 0, 100);
    s.play(0xb3, 1, 50);
    s.play(0xc3, 9, 0);
    s.pass(50);
    check(g_synth.down[60] && g_synth.pedal && g_synth.bend == (100 << 7) - 8192 && g_synth.cc[1] == 50 && g_synth.sound == 9,
          "what is played does not reach the sound as it is");
    s.play(0x83, 60, 0);
    s.play(0xb3, 64, 0);
    s.play(0xe3, 0, 64);
    s.play(0x93, 62, 100);
    s.play(0x93, 62, 0);  // a key up as a key down without velocity
    s.pass(50);
    check(g_synth.rests(), "a key that is let go goes on");
    check(s.seen_to_play() == band::PLAYED_RADIO, "the main board does not see who plays");
    Member::keyboard_note();
    check(s.seen_to_play() == band::PLAYED_KEYBOARD, "playing on the keyboard here is not seen");
    g_synth.demo = true;
    check(s.seen_to_play() & band::PLAYED_DEMO, "a demo is not seen");
    g_synth.demo = false;
}

void test_removed()
{
    Stage s;
    if (!s.join()) return;
    s.play(0x90, 50, 100);  // let go long ago by the band, and then held at the keyboard here
    s.play(0x80, 50, 0);
    s.pass(100);
    synth::note_on(50, 100);
    synth::note_on(48, 100);  // the keyboard here
    s.play(0x90, 60, 100);
    s.play(0xb0, 64, 127);
    s.play(0xb0, 7, 40);
    s.play(0xb0, 74, 100);
    s.play(0xe0, 0, 100);
    s.pass(100);
    check(g_synth.down[60] && g_synth.cc[7] == 40, "nothing sounds");
    check(s.main->remove(1, sim::g_now) == Result::Ok, "it cannot be removed");
    s.pass(500);
    check(!g_synth.down[60] && !g_synth.pedal && !g_synth.bend, "a note hangs after the synth was removed");
    check(g_synth.cc[7] == 127 && g_synth.cc[74] == 64, "a knob of the band stays where it was after the synth was removed");
    check(g_synth.down[48], "the band lets go of a key of the keyboard here");
    check(g_synth.down[50], "the band lets go of a key that it let go long ago");
    check(s.link.solo && s.link.lefts > 0, "it does not know that it was removed");
    s.play(0x80, 60, 0);
    s.play(0xb0, 64, 0);
    synth::note_off(48);
    synth::note_off(50);
    s.pass(3000);
    s.main->scan(sim::g_now);
    s.pass(3000);
    s.here();
    check(s.view.found_count == 1 && s.view.found[0].free, "a removed synth is not found again");
    if (!s.join()) return;
    s.play(0x90, 62, 100);
    s.pass(100);
    check(g_synth.down[62], "it does not play after it was added again");
    s.play(0x80, 62, 0);
    s.pass(100);
}

// The skin of the band reaches the synth, as unit.cpp keeps it, follows a change, and is none
// once the synth is removed
void test_skin()
{
    Stage s;
    s.main->skin(8, sim::g_now);
    if (!s.join()) return;
    s.pass(500);
    check(s.link.skin == 8, "the synth does not get the skin of the band");
    s.main->skin(12, sim::g_now);
    s.pass(500);
    check(s.link.skin == 12, "the synth does not follow a change of the skin");
    check(s.main->remove(1, sim::g_now) == Result::Ok, "it cannot be removed");
    s.pass(500);
    check(s.link.skin == 0, "a removed synth keeps the skin of the band");
}

void test_restarts()
{
    for (const bool bad : {false, true}) {
        Stage s;
        if (!s.join()) return;
        if (bad) s.bad_radio();
        for (int i = 0; i < 6; i++) {
            for (int n = 0; n < 20 && !g_synth.down[60]; n++) {  // a start can get lost
                s.play(0x80, 60, 0);
                s.play(0x90, 60, 100);
                s.pass(100);
            }
            check(g_synth.down[60], "it does not play");
            if (i % 2) s.main_starts(100 + i);
            else s.synth_restarts();
            s.pass(bad ? 12000 : 5000);
            if (i % 2) check(g_synth.rests(), "a note hangs after the main board has started again");
            s.play(0x80, 60, 0);
            s.pass(1500);
            check(g_synth.rests(), "a note hangs after a restart");
            check(s.here() && s.link.me->state(sim::g_now) == BandUnit::State::In, "it does not come back after a restart");
        }
    }
}

void test_out_of_reach()
{
    Stage s;
    if (!s.join()) return;
    synth::note_on(48, 100);  // the keyboard here
    s.play(0x90, 60, 100);
    s.play(0xb0, 64, 127);
    s.play(0xb0, 1, 90);
    s.play(0xb0, 7, 40);
    s.pass(1000);
    check(g_synth.down[60], "a held key does not last");
    s.nothing_arrives(450);
    check(!g_synth.down[60] && !g_synth.pedal && !g_synth.cc[1] && s.link.rests == 1, "a note hangs when the radio is gone");
    check(g_synth.cc[7] == 40, "a knob of the band is put back when the radio is quiet for a moment");
    check(g_synth.down[48], "the band lets go of a key of the keyboard here");
    synth::note_off(48);
    s.play(0x80, 60, 0);
    s.play(0xb0, 64, 0);
    s.play(0xb0, 1, 0);
    s.nothing_arrives(9000);
    check(!s.here(), "it counts as here without a word");
    s.pass(4000);
    check(s.here(), "it does not come back after silence");
    s.play(0x90, 64, 100);
    s.pass(100);
    check(g_synth.down[64], "it does not play after silence");
    s.play(0x80, 64, 0);
    s.pass(100);

    // The keyboard goes to another unit while a key is down
    s.play(0x90, 66, 100);
    s.pass(100);
    check(g_synth.down[66], "it does not play before another unit is chosen");
    s.another_joins();
    check(s.main->choose(2, sim::g_now) == Result::Ok, "another unit cannot be chosen");
    s.pass(100);
    check(g_synth.rests() && s.link.gones > 0, "a note hangs after another unit was chosen");
    s.play(0x80, 66, 0);
    s.main->choose(1, sim::g_now);
    s.pass(100);

    s.play(0x90, 65, 100);
    s.pass(100);
    s.main->let_go(sim::g_now);
    s.pass(200);
    check(g_synth.rests(), "a note hangs after the keyboard was unplugged");

    // All notes off lifts the pedal of the band too, so a pedal that is down later is not the band's
    const uint8_t kPedal[] = {0xb0, 64, 127}, kAllOff[] = {0xb0, 123, 0};
    s.link.midi(kPedal, 0);
    s.link.midi(kAllOff, 0);
    synth::sustain(true);  // the keyboard here
    s.link.Member::rest();
    check(g_synth.pedal, "the band lifts the pedal of the keyboard here");
    synth::sustain(false);
}

void test_settings()
{
    Stage s;
    if (!s.join()) return;
    s.set(1, 90);
    check(g_synth.volume == 90 && s.shown(1) == 90, "the volume does not arrive");
    s.set(2, 1);
    check(g_synth.muted && g_synth.volume == 90 && s.shown(2) == 1, "mute does not arrive, or moves the volume");
    s.set(2, 0);
    check(!g_synth.muted, "mute does not end");
    s.set(16, 5);
    check(g_synth.sound == 5 && s.shown(16) == 5, "the sound does not arrive");
    s.set(16, Engine::kSounds - 1);
    check(g_synth.sound == Engine::kSounds - 1, "the last sound cannot be chosen");
    s.set(17, 3);
    check(g_synth.voices == 4 && s.shown(17) == 4, "the voices do not arrive");
    s.set(17, 31);
    s.pass(500);
    check(g_synth.voices == 16 && s.shown(17) == 16, "shows another number of voices than it has");
    band::Hello h = {};
    s.link.hello(h);
    check(h.voices == 16, "it does not say how many voices it has now");
    s.set(18, 100);
    check(g_synth.cc[74] == 100, "the brightness does not arrive");
    s.set(19, 1);
    check(g_synth.demo && g_synth.demo_of == g_synth.sound, "the demo does not play");
    s.set(20, 1);
    check(g_synth.stops == 1 && !g_synth.demo, "stop all sound does not stop it");

    // Moved by somebody else: at the console, at the page or by a key of the keyboard here
    synth::volume(30);
    synth::choose(7);
    s.pass(300);
    check(s.shown(1) == 30 && s.shown(16) == 7, "what is changed at the synth is not told");

    // Out of range, or no setting at all. The main board does not send that, another one might
    const Engine before = g_synth;
    for (const uint16_t number : {0, 3, 15, 21, 255, 65535}) s.link.set(number, 1);
    for (const uint16_t number : {1, 2, 16, 17, 18, 19, 20}) {
        for (const uint16_t value : {128, 1000, 32768, 65535}) s.link.set(number, value);
    }
    s.link.set(1, 101);
    s.link.set(2, 2);
    s.link.set(16, Engine::kSounds);
    s.link.set(17, 32);
    check(before == g_synth, "a value out of range is taken");
    // And keys that no keyboard sends
    const uint8_t kOdd[][3] = {{0x90, 128, 100}, {0x90, 60, 128}, {0x80, 200, 0}, {0xb0, 128, 1}, {0xb0, 1, 255},
                               {0xe0, 0, 128}, {0xc0, 200, 0}, {0xc0, 127, 0}, {0xf0, 1, 2}, {0xd0, 1, 0}};
    for (const auto &m : kOdd) s.link.midi(m, 0);
    check(!g_synth.sounding() && !g_synth.nonsense, "takes keys that no keyboard sends");
}

// Only a main board mutes, so a mute ends with the band: a minute after the main board was last
// heard, and at once when the synth is removed or on Solo (decision of 2026-12-20, as the SID)
void test_mute_ends()
{
    Stage s;
    if (!s.join()) return;
    s.set(2, 1);
    s.pass(70000);
    check(g_synth.muted && s.here(), "a mute of the band ends while the synth is in the band");
    s.nothing_arrives(65000);  // it counts as gone after 10 s (kMainGoneMs)
    check(g_synth.muted, "a mute of the band ends before the main board was gone for a minute");
    s.nothing_arrives(7000);
    check(!g_synth.muted, "a mute of the band lasts longer than a minute after the main board is gone");
    s.pass(5000);
    check(s.here(), "it does not come back after a minute alone");

    s.set(2, 0);
    s.set(2, 1);
    check(g_synth.muted, "mute does not arrive again");
    Keeper k;
    k.tick(true, true);
    k.tick(false, true);
    check(g_synth.muted, "a mute of the band ends the moment the main board is not heard");
    k.tick(false, false);
    check(!g_synth.muted, "a mute of the band lasts on Solo");
    s.set(2, 0);
    s.set(2, 1);
    check(s.main->remove(1, sim::g_now) == Result::Ok, "it cannot be removed");
    s.pass(500);
    check(!g_synth.muted, "a mute of the band lasts after the synth was removed");

    // Not muted by the band: nothing to end, and a later mute of the band works as before
    synth::mute(true);
    s.keeper.tick(false, false);
    check(g_synth.muted, "a mute that the band did not make is ended");
    synth::mute(false);
}

// The switch between Solo and Band in flash, and what the housekeeping asks
void test_keeper()
{
    fake_nvs::kept.clear();
    fake_nvs::fresh.clear();
    fake_nvs::broken = false;
    g_synth = Engine();
    Keeper k;
    k.load();
    check(!k.band(), "it is in a band from the factory");
    k.set_band(true);
    check(k.band(), "Band does not count at once");
    k.store_now();
    const int commits = fake_nvs::commits;
    k.store_now();
    Keeper again;
    again.load();
    check(again.band(), "Band is not kept over a restart");
    again.store_now();
    check(fake_nvs::commits == commits, "it writes flash without a change");
    again.set_band(false);
    fake_nvs::broken = true;
    again.store_now();
    fake_nvs::broken = false;
    again.store_now();
    Keeper third;
    third.load();
    check(!third.band(), "Solo is not kept after the flash failed once");

    check(!k.holding() && !k.busy(), "it is busy with nothing");
    synth::note_on(60, 100);
    check(k.holding() && k.busy(), "a held key does not count");
    synth::note_off(60);
    synth::sustain(true);
    check(k.holding(), "the pedal does not count");
    synth::sustain(false);
    g_synth.demo = true;
    check(!k.holding() && k.busy(), "a demo does not count");
    g_synth.demo = false;
}

// Everything at once. What counts is that nothing sounds once all keys are up
void test_random(int rounds)
{
    Stage s;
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
            case 2: s.play(0xb0, 1, random(128)); break;
            case 3: s.main->change(1, 17, random(32), sim::g_now); break;
            case 4: s.main->change(1, 16, random(Engine::kSounds), sim::g_now); break;
            case 9: if (!random(6)) s.nothing_arrives(random(2000)); break;
            case 10: if (!random(12)) s.synth_restarts(); break;
            case 11: if (!random(12)) s.main_starts(1000 + round * 400 + i); break;
            case 13: if (!random(6)) s.main->panic(sim::g_now); break;
            default:
                down[n] = !down[n];
                s.play(down[n] ? 0x90 : 0x80, n, down[n] ? 1 + random(127) : 0);
            }
            s.pass(random(25));
        }
        for (int n = 0; n < 128; n++) {
            if (down[n]) s.play(0x80, n, 0);
        }
        s.play(0xb0, 64, 0);
        s.play(0xe0, 0, 64);
        s.lost = s.twice = 0;
        s.delay = 800;
        s.pass(5000);
        check(g_synth.rests(), "something hangs after a bad evening");
        check(g_synth.nonsense == 0, "a message that is none arrives");
        check(s.here(), "it is not in the band after a bad evening");
        s.play(0x90, 60, 100);
        s.pass(100);
        check(g_synth.down[60], "it does not play after a bad evening");
        s.play(0x80, 60, 0);
        s.pass(1000);
    }
}

}  // namespace

int main(int count, char **)  // with any argument with fewer rounds, for run.py --bugs
{
    test_numbers();
    test_found_and_added();
    test_removed();
    test_skin();
    test_restarts();
    test_out_of_reach();
    test_settings();
    test_mute_ends();
    test_keeper();
    test_random(count > 1 ? 2 : 8);
    printf("band: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
