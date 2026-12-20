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

#include "band_protocol.h"

class BandUnit {
public:
    static constexpr int kMostRows = 256;         // settings a main board keeps of one unit
    static constexpr uint16_t kNoValue = 0xffff;  // of a press, or of something that is not kept

    // The main board this unit belongs to, kept over a restart
    struct Home {
        static constexpr uint32_t kMagic = 0x31425551;  // "QUB1"
        uint32_t magic;
        uint32_t band;    // 0 until the first HERE
        uint8_t main[6];  // the address of its hotspot, 0 until the first HERE
        uint8_t channel;
        uint8_t place;
        char ssid[band::kSsidSize];
        char name[band::kNameSize];
    };
    static bool good(const Home &h);  // for what comes from storage

    // What the unit itself is and does. midi(), rest() and gone() are from KeyReceiver::Out.
    class Host : public band::KeyReceiver::Out {
    public:
        virtual bool send(const uint8_t to[6], const uint8_t *frame, size_t len) = 0;  // then sent() follows
        virtual uint64_t clock() = 0;                        // the shared one, 0 for none
        virtual void describe(band::Hello &hello) = 0;       // all but the place
        virtual void keyboard(const band::Keyboard &k) = 0;  // the one at the main board plays this unit
        virtual void left() = 0;  // not in the band any more. Comes after gone(), if that comes
        // The settings, always the same rows in the same order
        virtual int rows() = 0;
        virtual void row(int index, band::SettingRow &out) = 0;
        virtual void values(uint16_t *out) = 0;  // of all rows, as in the row, or kNoValue
        virtual void set(uint16_t number, uint16_t value) = 0;
        virtual void tune(const band::Tune &t) = 0;
        virtual void tune_state(band::TuneState &out) = 0;
        virtual void played(uint16_t &notes, uint8_t &who) = 0;  // see Ping. Who: since the last call
    };

    enum class State : uint8_t {
        Off,      // no main board was chosen, or the unit works alone
        Looking,  // it is not heard
        Waiting,  // it is there and has not let us in
        In
    };

    explicit BandUnit(Host &host) : host_(host) {}

    // A main board was chosen or remembered. seed is random, another one with every start.
    void start(const Home &home, uint32_t seed, int64_t now);
    void stop();  // says so to the main board, if it is there
    bool on() const { return on_; }

    // at: when it came in, now: the time now
    void received(const uint8_t from[6], bool to_all, const uint8_t *data, size_t len, int64_t at, int64_t now);
    void sent(const uint8_t to[6], bool arrived);
    void tick(int64_t now);  // every 10 ms or so
    void introduce() { renew_ = true; }  // describe() says something else now, so HELLO again

    State state(int64_t now) const;
    const Home &home() const { return home_; }
    bool take_changed()  // home() is to be kept
    {
        const bool c = changed_;
        changed_ = false;
        return c;
    }
    int64_t heard() const { return heard_; }  // the last HERE, 0 for never
    bool holding() const { return keys_.holding(); }  // a key that came by radio is down
    bool removed() const { return removed_; }  // somebody took this unit out of the band
    const band::BarClock &bars() const { return bars_; }

    struct Figures {
        uint32_t received, bad, lost, repeated, repaired, timeouts;
    };
    Figures figures() const;

private:
    static constexpr int64_t kValuesEvery = 40000;
    static constexpr int64_t kHelloEvery = band::kHelloEveryMs * 1000LL;
    static constexpr int64_t kSoonest = 100000;  // between two HELLOs, whatever somebody sends us
    static constexpr int kFlights = 12;

    void here(const uint8_t from[6], const band::Frame &f, int64_t now);
    void message(const band::Frame &f, int64_t at, int64_t now);
    void lose();  // not in the band any more, for now
    void hello(int64_t now);
    void hurry_hello(int64_t now);
    void answer_settings(uint16_t first);
    void tell_values();
    void tell_tune(int64_t now);
    uint8_t *content() { return frame_ + band::kHeaderSize; }
    bool post(uint8_t type, size_t len);
    bool flies(uint8_t type) const;

    Host &host_;
    Home home_ = {};
    bool on_ = false, in_ = false, removed_ = false, changed_ = false, renew_ = false;
    bool knows_run_ = false;
    uint32_t run_ = 0;
    int64_t heard_ = 0, hello_at_ = 0, values_at_ = 0, tune_at_ = 0;
    band::Numbers numbers_;
    band::Arrivals ours_, all_;
    band::KeyReceiver keys_;
    band::BarClock bars_;
    uint32_t bad_ = 0;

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

    band::TuneState tune_told_ = {}, tune_flying_ = {};
    bool knows_tune_ = false;

    band::SettingsPage page_ = {};
    uint8_t frame_[band::kMaxFrame] = {};
};
