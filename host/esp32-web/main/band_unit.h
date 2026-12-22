/*
 * band_unit.h
 * Description: a unit's side of the band: finding its main board again, what it is asked and
 *              told, and what it tells by itself. For every kind of unit
 * Status: complete for live playing, without loops. Tested on a PC by tests/band_unit_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it
 *
 * Nothing in here waits, locks or allocates. band.cpp owns the one BandUnit and the radio.
 * Times are in microseconds of this board's own timer.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_free.h"
#include "band_protocol.h"

class BandUnit {
public:
    // Settings a unit offers at most. One with more offers the first of them and tells no change
    // by itself, see tell_values(). The SID offers 254, which a test holds
    static constexpr int kMostRows = 256;
    static constexpr uint16_t kNoValue = 0xffff;  // of a press, or of something that is not kept

    static constexpr int64_t kGap = 1000000;
    static constexpr int64_t kOwnFirst = 15000000;  // so long it looks for its own main board, or waits for it

    using Home = BandHome;
    static bool good(const Home &h);  // for what comes from storage

    // What the unit itself is and does. midi(), rest() and gone() are from KeyReceiver::Out.
    class Host : public band::KeyReceiver::Out {
    public:
        virtual bool send(const uint8_t to[6], const uint8_t *frame, size_t len) = 0;  // then sent() follows
        virtual uint64_t clock() = 0;                        // the shared one, 0 for none
        virtual void new_clock() {}  // the main board has started again, and its clock with it
        virtual void describe(band::Hello &hello) = 0;       // all but the place
        virtual void keyboard(const band::Keyboard &k) = 0;  // the one at the main board plays this unit
        virtual void left() = 0;  // not in the band any more. Comes after gone(), if that comes
        // The settings, always the same rows in the same order
        virtual int rows() = 0;
        virtual void row(int index, band::SettingRow &out) = 0;
        virtual void values(uint16_t *out) = 0;  // of all rows, as in the row, or kNoValue
        virtual void set(uint16_t number, uint16_t value) = 0;
        // Both are for units that play tunes, see CAN_TUNES
        virtual void tune(const band::Tune &) {}  // now. One with a time comes when it is due
        virtual void tune_state(band::TuneState &) {}  // starts out empty, which is no tune
        virtual void played(uint16_t &notes, uint8_t &who) = 0;  // see Ping. Who: since the last call
        // What is played on the unit's own USB port, for units with CAN_PORT. See band::PortUse.
        // port() comes with each change, and with 0 when the band is gone. A change lets go of
        // everything the port holds, there and here
        virtual void port(uint8_t /*use*/) {}
        // Whether the band may have what is played there at all: the switch of the instrument,
        // setting band::SET_SHARES_PORT. Asked in every tick(), from the task of the radio. While it
        // is false, port() is 0 whatever the main board asks for
        virtual bool shares_port() { return true; }
        // The band's skin, setting band::SET_SKIN, for units that say CAN_SKIN in HELLO. A number
        // from 0 to band::kMostSkin, 0 for none, kept over a restart. False from one that does not
        // keep it, which then gets no answer. Out of the band for good it goes back to 0
        virtual bool set_skin(uint8_t /*number*/) { return false; }
        virtual uint8_t skin() { return 0; }
        enum class Next : uint8_t {
            Nothing,
            Message,  // a channel message of 3 bytes, unused ones 0, and when it came in
            LetGo     // everything played so far is to rest: keys, pedals and wheels
        };
        virtual Next next(uint8_t /*msg*/[3], int64_t & /*at*/) { return Next::Nothing; }  // the oldest first
        virtual void plugged(band::Keyboard &k) { k = {}; }  // what is on the port now
    };

    enum class State : uint8_t {
        Off,      // no main board was chosen, or the unit works alone
        Looking,  // it is not heard
        Waiting,  // it is there and has not let us in
        In
    };

    explicit BandUnit(Host &host) : host_(host) {}

    // Why it is out of the band for good. Then nothing goes out any more, until stop()
    enum class Over : uint8_t {
        No,
        Removed,  // somebody took it out on the main board's page
        Ended     // it was there only for now, and the main board has started again
    };

    // A main board was chosen or remembered. seed is random, another one with every start.
    // former: the one that had this unit before, which is told so when it is heard
    // A start with the main board it has now, as after an INVITE of it, keeps the band's skin
    void start(const Home &home, uint32_t seed, int64_t now, const Home &former = {});
    // Says so to the main board, if it is there. again: it starts again at once with the same main
    // board, so the band's skin stays and the page does not flicker to none and back
    void stop(bool again = false);
    bool on() const { return on_; }

    // at: when it came in, now: the time now
    void received(const uint8_t from[6], bool to_all, const uint8_t *data, size_t len, int64_t at, int64_t now);
    void sent(const uint8_t to[6], bool arrived);
    void tick(int64_t now);  // every 10 ms or so
    void radio_restarted();  // what was on its way is gone, and no sent() follows for it
    void introduce() { news_++; }  // describe() says something else now: HELLO until it has arrived

    State state(int64_t now) const;
    const Home &home() const { return home_; }
    // home() is to be kept. The first change after the start at once, then at most once a minute.
    // What is lost with the power in between, the main board says again
    bool take_changed()
    {
        const bool c = changed_;
        changed_ = false;
        return c;
    }
    int64_t heard() const { return heard_; }  // the last HERE, 0 for never
    bool holding() const { return keys_.holding(); }  // a key that came by radio is down
    bool waits() const { return order_.clock != 0; }  // for the time to start a tune
    void cancel_tune() { order_.clock = 0; }  // somebody here does not want that one
    Over over() const { return over_; }
    bool removed() const { return over_ == Over::Removed; }
    // Its main board was not there after the start, or is there and does not let it in, for
    // example because it has forgotten this unit. Then any other one may take it
    bool free(int64_t now) const
    {
        if (!on_ || over_ != Over::No) {
            return false;
        }
        return heard_ == 0 ? now - started_ >= kOwnFirst : state(now) == State::Waiting && now - waits_from_ >= kOwnFirst;
    }
    bool take_invite(Home &out) { return free_.take_invite(out); }  // one did. start() follows
    int64_t called() const { return free_.called(); }                  // the last CALL of any, 0 for none
    const band::BarClock &bars() const { return bars_; }
    uint8_t port() const { return port_; }  // band::PortUse, as the main board wants it and shares_port() allows

    struct Figures {
        uint32_t received, bad, lost, repeated, repaired, timeouts;
        // Times without a HERE for more than kGap while the main board was on, and the longest.
        // One counts once it is over
        uint32_t gaps;
        int64_t longest_gap;
    };
    Figures figures() const;

private:
    static constexpr int64_t kValuesEvery = 40000;
    static constexpr int64_t kHelloEvery = band::kHelloEveryMs * 1000LL;
    static constexpr int64_t kSoonest = 100000;  // between two HELLOs while in the band
    static constexpr int64_t kKeepEvery = 60000000;  // each time is a write to flash
    static constexpr int64_t kKeepSoon = 2000000;    // to which band it belongs
    static constexpr int64_t kSilence = 3000000;   // HERE and nothing else for so long: it has dropped us
    static constexpr int64_t kMostGap = 10000000;  // between two HELLOs about that
    static constexpr int64_t kNoClock = 5000000;   // a tune waits so long for the shared clock to come back
    static constexpr int kFlights = 12;
    static constexpr int kMostTaken = 64;  // messages from the port in one tick()

    void here(const uint8_t from[6], const band::Frame &f, int64_t now);
    void message(const band::Frame &f, int64_t at, int64_t now);
    void lose();  // not in the band any more, for now
    void end(Over why);
    void tell_former();
    void answer_call(int64_t now);
    void hello(int64_t now);
    void hurry_hello(int64_t now);
    void answer_settings(uint16_t first);
    void tell_values();
    int listed_row(uint16_t number);  // the row of that setting in the list we sent, -1 for none
    void tell_tune(int64_t now);
    void start_tune(int64_t now);
    void keep(int64_t now);
    uint8_t *content() { return frame_ + band::kHeaderSize; }
    bool post(uint8_t type, size_t len);
    bool flies(uint8_t type) const;
    void use_port(uint8_t use);
    void allow_port();
    void pass_on(int64_t now);

    Host &host_;
    Home home_ = {};
    Home kept_ = {};
    int64_t kept_at_ = 0;
    bool on_ = false, in_ = false, changed_ = false;
    Over over_ = Over::No;
    int64_t started_ = 0;
    int64_t waits_from_ = 0;  // for its main board to let it in, which is there
    FreeUnit free_;
    Home former_ = {};     // empty once it knows
    bool telling_ = false;  // a BYE to it is on its way
    // For HELLO: goes up with introduce(), what the last one said, and what has arrived
    uint8_t news_ = 0, said_news_ = 0, told_news_ = 0;
    bool knows_run_ = false;
    uint32_t run_ = 0;
    int64_t spoken_ = 0;  // the last message to us alone
    int64_t gap_ = kHelloEvery;
    int64_t heard_ = 0, hello_at_ = 0, values_at_ = 0, tune_at_ = 0;
    band::Numbers numbers_;
    band::Arrivals ours_, all_;
    band::KeyReceiver keys_;
    band::BarClock bars_;
    uint32_t bad_ = 0;
    uint32_t gaps_ = 0;
    int64_t longest_gap_ = 0;

    uint8_t flight_[kFlights] = {};  // types on their way, the oldest first
    int flights_ = 0;

    // What the main board knows of the settings. A row counts once it was in a list we sent.
    uint16_t told_[kMostRows] = {};
    bool listed_[kMostRows] = {};
    uint16_t now_[kMostRows] = {};
    struct {
        uint16_t row, value;
    } flying_[band::kMaxValues] = {};
    int flying_count_ = 0;
    // A SETTING of the skin came, or it was set here: CHANGED tells what is kept now, also when it
    // was so before, so that the main board stops sending it or sends the band's again
    bool skin_answer_ = false, skin_flying_ = false;
    uint8_t skin_seen_ = 0;  // as the main board was told or set it last, see tell_values()
    // A SETTING of the switch came: CHANGED tells it in any case, as for the skin. Compared with
    // what was told, a switch that went back within a poll would tell nothing. Rows, -1 for none
    int switch_answer_ = -1, switch_flying_ = -1;

    band::TuneState tune_told_ = {}, tune_flying_ = {};
    bool knows_tune_ = false;

    band::Tune order_ = {};  // waits for its time, with a clock of 0 for none
    int64_t clock_at_ = 0;   // when the shared clock was last there meanwhile

    // The own port, while the main board wants it: what it asked for, and what is used
    uint8_t asked_ = band::PORT_KEEP;
    uint8_t port_ = band::PORT_KEEP;
    band::KeySender out_;
    band::Keyboard plugged_ = {};  // as last seen
    bool tell_plugged_ = false;    // KEYBOARD is to go out

    band::SettingsPage page_ = {};
    uint8_t frame_[band::kMaxFrame] = {};
};
