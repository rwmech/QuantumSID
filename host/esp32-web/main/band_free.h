/*
 * band_free.h
 * Description: to which band a unit belongs, when nobody has it, and how a main board finds and
 *              takes it then. For every kind of unit
 * Status: complete, tested on a PC by tests/band_free_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it. Times are in us
 *
 * The rule for taking a unit: in a band it stays until it is taken out there, is set to Solo or
 * starts again. After a start it looks for its own main board first.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <algorithm>

#include "band_protocol.h"

// The main board a unit belongs to, kept over a restart
struct BandHome {
    static constexpr uint32_t kMagic = 0x31425551;  // "QUB1"
    uint32_t magic;
    uint32_t band;    // 0 until the first HERE
    uint8_t main[6];  // the address of its hotspot, which it also sends from. Its name can be copied
    uint8_t channel;
    uint8_t place;
    char ssid[band::kSsidSize];
    char name[band::kNameSize];
    // JoinFlag, and the same upside down. Earlier firmware stored nothing of use in these two
    uint8_t flags, flags_again;

    bool set() const { return ssid[0] != 0; }
    bool for_now() const
    {
        return flags_again == static_cast<uint8_t>(~flags) && (flags & band::JOIN_FOR_NOW) != 0;
    }
    void join(uint8_t f)
    {
        flags = f & band::JOIN_FOR_NOW;
        flags_again = static_cast<uint8_t>(~flags);
    }
    bool is(const uint8_t from[6], uint32_t number) const
    {
        return set() && band == number && memcmp(main, from, 6) == 0;
    }
};
static_assert(sizeof(BandHome) == 76, "boards have it stored");

// What the unit remembers of that, and what changes it. The setting Solo or Band is kept by
// somebody else and goes in and out here
class BandLife {
public:
    explicit BandLife(const BandHome &stored = {}) : home_(stored) {}

    // After power-up. False if the unit is to be on Solo
    bool begin()
    {
        if (!home_.for_now()) {
            return true;
        }
        release();
        return false;
    }
    void choose(const BandHome &h)  // somebody did on the unit's page, or wants none
    {
        move(h);
    }
    // A main board has taken this unit, which is to be on Band now
    void invited(const BandHome &h)
    {
        BandHome to = h;
        if (home_.is(h.main, h.band)) {
            to.place = home_.place;
            memcpy(to.name, home_.name, sizeof to.name);
        }
        move(to);
    }
    // Not in that band any more. Its main board stays chosen, so that the way back is one press,
    // but the unit has no place there. It is to be on Solo now
    void over(bool removed)
    {
        release();
        removed_ = removed;
    }
    void update(const BandHome &h) { home_ = h; }  // what BandUnit has learned of it

    const BandHome &home() const { return home_; }
    const BandHome &former() const { return former_; }  // had us before, see BandUnit::start()
    uint32_t choice() const { return choice_; }  // another number when the main board was chosen again
    bool removed() const { return removed_; }    // somebody took us out, and nobody in again

private:
    void move(const BandHome &to)
    {
        if (home_.place && home_.band && !home_.is(to.main, to.band)) {
            former_ = home_;
        }
        if (former_.is(to.main, to.band)) {
            former_ = {};
        }
        home_ = to;
        removed_ = false;
        choice_++;
    }
    void release()
    {
        home_.band = 0;
        home_.place = 0;
        home_.flags = home_.flags_again = 0;
    }

    BandHome home_ = {};
    BandHome former_ = {};
    uint32_t choice_ = 1;
    bool removed_ = false;
};

// When the main board and the setting Solo or Band go to flash. Both go together: one without the
// other is a unit that comes back on Solo, or in a band that has taken it out. At once, as the
// power may go off any moment, but a write can hold up a key. So while somebody plays it waits as
// long as every other setting does
class BandKeep {
public:
    static constexpr int64_t kLatest = 2000000;

    void want(int64_t now)
    {
        since_ = wants_ ? since_ : now;
        wants_ = true;
    }
    bool due(int64_t now, bool quiet)  // and then it has to be done
    {
        if (!wants_ || (!quiet && now - since_ < kLatest)) {
            return false;
        }
        wants_ = false;
        return true;
    }

private:
    bool wants_ = false;
    int64_t since_ = 0;
};

// The ears of a unit that nobody has. It hears CALL and INVITE, and nothing else
class FreeUnit {
public:
    static constexpr int64_t kEvery = 2000000;     // between two answers, to whomever
    static constexpr uint32_t kSpread = 100000;    // several units hear the same CALL
    static constexpr int64_t kForgotten = 8000000;  // an answer that has waited this long
    static constexpr int kCallers = 4;

    void start(uint32_t seed)
    {
        random_ = seed | 1;
        count_ = 0;
        called_ = 0;
        answered_ = -kEvery;
        asked_ = false;
    }

    // True if it was one of those two and made sense
    bool received(const uint8_t from[6], bool to_all, const band::Frame &f, int64_t now)
    {
        if (f.band == band::kNoBand) {
            return false;
        }
        if (f.type == band::MSG_CALL && to_all) {
            band::Call c;
            if (!band::decode(f.content, f.len, c)) {
                return false;
            }
            called_ = now;
            wait(from, f.band, now);
            return true;
        }
        BandHome h;
        if (f.type == band::MSG_INVITE && !to_all && read_invite(from, f, h)) {
            invite_ = h;
            asked_ = true;
            return true;
        }
        return false;
    }

    // Whom to answer now
    bool due(int64_t now, uint8_t to[6], uint32_t &number)
    {
        while (count_ && now - caller_[0].at > kForgotten) {
            drop();
        }
        if (!count_ || now < due_) {
            return false;
        }
        memcpy(to, caller_[0].from, 6);
        number = caller_[0].band;
        drop();
        answered_ = now;
        due_ = now + kEvery + spread();
        return true;
    }
    // The answer. hello says all about the unit but this
    static size_t answer(band::Hello &hello, uint8_t place, uint16_t seq, uint8_t frame[band::kMaxFrame])
    {
        hello.place = place;
        hello.flags = band::HELLO_FREE;
        const size_t len = band::encode(hello, frame + band::kHeaderSize);
        return band::encode_frame(band::MSG_HELLO, band::kNoBand, seq, frame + band::kHeaderSize, len, frame);
    }

    bool take_invite(BandHome &out)
    {
        if (!asked_) {
            return false;
        }
        asked_ = false;
        out = invite_;
        return true;
    }
    int64_t called() const { return called_; }  // the last CALL, 0 for none

private:
    static bool read_invite(const uint8_t from[6], const band::Frame &f, BandHome &out)
    {
        band::Invite i;
        if (!band::decode(f.content, f.len, i) || memcmp(from, i.main, 6) != 0) {
            return false;  // it speaks for itself only
        }
        out = {};
        out.magic = BandHome::kMagic;
        out.band = f.band;
        memcpy(out.main, i.main, 6);
        out.channel = i.channel;
        memcpy(out.ssid, i.ssid, sizeof out.ssid);
        out.join(i.flags);
        return true;
    }
    void wait(const uint8_t from[6], uint32_t number, int64_t now)
    {
        for (int i = 0; i < count_; i++) {
            if (memcmp(caller_[i].from, from, 6) == 0) {
                caller_[i].band = number;
                caller_[i].at = now;
                return;
            }
        }
        if (count_ == kCallers) {
            return;  // it calls again
        }
        if (count_ == 0) {
            due_ = std::max(now, answered_ + kEvery) + spread();
        }
        Caller &c = caller_[count_++];
        memcpy(c.from, from, 6);
        c.band = number;
        c.at = now;
    }
    void drop() { std::copy(caller_ + 1, caller_ + count_, caller_), count_--; }
    uint32_t spread()
    {
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return random_ % kSpread;
    }

    struct Caller {
        uint8_t from[6];
        uint32_t band;
        int64_t at;
    } caller_[kCallers] = {};
    int count_ = 0;
    int64_t due_ = 0, answered_ = -kEvery, called_ = 0;
    uint32_t random_ = 1;
    BandHome invite_ = {};
    bool asked_ = false;
};
