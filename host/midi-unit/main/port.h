/*
 * port.h
 * Description: one way out to the gear: what waits to be sent, what is thinned out when there is no
 *              time for it, and how every key that went down comes up again
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: none. No ESP-IDF in here
 *
 * The gear has no timeout of its own, so one rule stands above the others: there is always room
 * left for what brings it to rest. A key or a pedal only goes down if its way up still fits behind
 * it. So a full queue costs new notes and never the end of one.
 *
 * Behind a USB MIDI adapter there is a wire with 31250 baud, and an adapter may throw away what is
 * too much for it without a word. So no more is handed out than such a wire could have sent by now
 * plus kAhead. What is too much waits in here, where a wheel can be thinned out. Gear that hangs on
 * USB itself does not notice: ten keys at once still go out at once.
 *
 * Not safe across tasks, gear.cpp has the lock. Times are microseconds of any clock that goes on.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <bitset>

// Whole, with its status byte. Nothing in here ever leaves one out, as running status would
struct Message {
    static constexpr int kMost = 6;
    uint8_t data[kMost];
    uint8_t size;
    uint8_t cable;
};

class Port {
public:
    static constexpr int kRoom = 256;         // messages that wait
    static constexpr uint32_t kByte = 320;     // on the wire behind an adapter, 10 bits
    static constexpr uint32_t kAhead = 10000;
    static constexpr uint32_t kAheadWheel = 2000;  // so that a wheel never keeps a key waiting for long
    static constexpr uint32_t kLate = 100000;  // a note that waited longer does not start any more

    // The gear is there. Nobody knows what it still holds from before, so it is swept first
    void open(uint32_t now);
    void close();  // it is gone, with everything that waited
    bool is_open() const { return open_; }

    // Values out of range must not get here
    void note_on(uint8_t note, uint8_t velocity, uint32_t now);
    void note_off(uint8_t note, uint8_t velocity, uint32_t now);
    void controller(uint8_t number, uint8_t value, uint32_t now);
    void bend(uint16_t value, uint32_t now);  // 0 to 16383
    void pressure(uint8_t value, uint32_t now);
    void program(uint8_t number, uint32_t now);

    void aim(uint8_t channel, uint8_t cable, uint32_t now);  // 0 to 15 each. Lets go where it was before
    void release(uint32_t now);  // real ends for all keys, all notes off, pedals up, wheels back
    void panic(uint32_t now);    // the same at once, and then an end for every key there is
    void realtime(uint8_t byte);  // goes in front of everything else
    void ask() { ask_ = open_; }  // who are you? Some gear answers, see packets.h

    bool next(Message &out, uint32_t now);  // false if nothing waits, or not yet
    static constexpr uint32_t kNothing = 0xffffffff;
    uint32_t pause(uint32_t now) const;  // until next() has something again, or kNothing

    int waiting() const { return count_; }
    int sounding() const { return sounding_; }  // after everything that waits

    // Channels of a cable, cable << 4 | channel. On used() anything went out that may still be held
    // on the gear, and they are swept at the next open(). On sounded() a note or a pedal went out,
    // which matters after a power cut. may_hold() adds to used(), such as those of before one
    using Places = std::bitset<256>;
    const Places &used() const { return used_; }
    const Places &sounded() const { return sounded_; }
    void may_hold(const Places &places) { used_ |= places; }

    struct Figures {
        uint32_t notes, others;  // sent: keys down, and all the rest but realtime
        uint32_t thinned;        // positions of a wheel that a newer one replaced
        uint32_t refused;        // no room. Never the end of a note
        uint32_t late;           // notes that waited too long to start
        uint32_t slowest;        // the longest wait of a note since take_slowest()
    };
    const Figures &figures() const { return figures_; }
    void take_slowest() { figures_.slowest = 0; }

private:
    // What has a place where it rests. The order is the one in which they are put there
    struct Rest {
        uint8_t kind, number;
        uint16_t value;
    };
    static constexpr int kRests = 11;
    static const Rest kRest[kRests];  // the sustain pedal is the first
    static constexpr int kHead = kRests + 2;  // what a sweep sends before the keys

    struct Item {
        uint8_t status, d1, d2, cable;
        uint32_t at;
    };

    // A channel of a cable, 0 to 255
    static uint8_t where(uint8_t status, uint8_t cable) { return cable << 4 | (status & 15); }
    int free() const { return kRoom - count_; }
    // Room for what brings everything to rest, from the state after all that waits
    int owed() const;
    static int rest_of(uint8_t status, uint8_t d1);
    static uint16_t position(uint8_t status, uint8_t d1, uint8_t d2);
    void append(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now) { append(status, d1, d2, cable_, now); }
    void append(uint8_t status, uint8_t d1, uint8_t d2, uint8_t cable, uint32_t now);
    void remove(int index);
    int replaceable(uint8_t status, uint8_t d1, uint8_t d2) const;
    bool put(uint8_t status, uint8_t d1, uint8_t d2, uint32_t now);
    void put_to_rest(uint32_t now);
    void end_notes(uint32_t now);
    void sweep(bool hard);
    void sweep_at(int where);
    void swept();
    bool unswept(int where, int note) const;
    bool next_of_sweep(Message &out, bool head);
    void sent(const Item &i, uint32_t now);
    uint32_t behind(uint32_t now) const;  // how long such a wire would still be busy
    uint32_t too_early(int bytes, uint32_t most, uint32_t now) const;
    void on_wire(int bytes, uint32_t now);

    bool open_ = false, ask_ = false;
    uint8_t channel_ = 0, cable_ = 0;
    Item items_[kRoom] = {};
    int count_ = 0;

    uint8_t last_[128] = {};  // 1: the key is down after all that waits
    int sounding_ = 0;
    uint16_t held_[128] = {};  // what the gear has down by now: where() + 1, or 0
    uint16_t value_[kRests] = {};  // after all that waits
    uint16_t wire_[kRests] = {};   // by now

    int sweep_ = -1;  // where it is: kHead messages and then 128 keys. -1 for none
    uint8_t sweep_where_ = 0;
    bool hard_ = false;
    // Where something was sent to, which may still sound there: kept while the gear is away, also if
    // the channel changes meanwhile. And of those the ones that are still to be swept
    std::bitset<256> used_, todo_, sounded_;
    int ended_ = -1;  // where() << 8 | note of the last end that was put in front of a start

    static constexpr int kRealtime = 8;
    uint8_t realtime_[kRealtime] = {};
    int realtimes_ = 0;

    uint32_t behind_ = 0, behind_at_ = 0;

    Figures figures_ = {};
};
