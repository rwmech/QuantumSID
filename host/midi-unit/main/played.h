/*
 * played.h
 * Description: what is played on the gear, on its way to the band: without what the gear only gives
 *              back, and in a queue that never loses the end of a note
 * Status: complete, tested on a PC by tests/played_test.cpp. The radio does not take it yet
 * Required: none
 *
 * Some gear sends back whatever it is sent. Then the notes of the band would come in as if somebody
 * had played them. So each message that goes out is remembered for a moment, and the same one coming
 * in is not handed on, once. The end of a note belongs to its start: if the start was played by
 * somebody, his end is never taken for one of ours.
 *
 * Times are in microseconds and may start over.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

class Played {
public:
    static constexpr int kRoom = 128;             // messages that wait for the radio
    static constexpr uint32_t kBack = 300000;     // so long after it went out it can come back
    static constexpr int kOut = 384;              // a wire carries about 300 in that time

    struct Message {
        uint8_t data[3];  // a channel message, unused bytes 0
        int64_t at;
    };
    enum class Next {
        Nothing,
        LetGo,  // everything that was played so far: keys, pedals, wheels
        Message
    };

    // Whether the band wants it. Off from the start, and a change lets go. While off next() gives nothing
    void pass_on(bool on);
    bool on() const { return on_; }
    Next next(Message &out);

    void sent(const uint8_t *data, int length, uint32_t now);  // to the gear
    // From the gear, a whole message. True if somebody played it
    bool came(const uint8_t *data, int length, int64_t at);
    void gone();  // the gear, or what it sent may have got lost

    struct Figures {
        uint32_t echoes;   // that came back
        uint32_t refused;  // no room. Never the end of a note
        uint32_t broken;   // not even for that, so everything was let go
    };
    const Figures &figures() const { return figures_; }

private:
    struct Sent {
        uint8_t status, d1, d2;
        bool back;  // it was
        uint32_t at;
    };

    Sent *find(uint8_t kind, uint8_t d1, int d2);  // the oldest one that has not come back
    void take(Sent &s);
    void expire(uint32_t now);
    void forget_oldest();
    bool back_key(uint8_t status, uint8_t key, uint8_t velocity);
    bool back_other(uint8_t status, uint8_t d1, uint8_t d2);
    bool gives_all_back() const { return in_row_ >= 4; }
    uint16_t *place(uint8_t status, uint8_t d1);  // of a pedal, knob or wheel, as it was played last
    void put(const uint8_t *data, int length, int64_t at, bool ends);
    void let_go();

    bool on_ = false;
    Message queue_[kRoom] = {};
    int first_ = 0, count_ = 0;
    bool let_go_ = false;
    bool any_ = false;  // something was handed on since the last LetGo

    Sent out_[kOut] = {};
    int out_first_ = 0, out_count_ = 0;
    int in_row_ = 0;            // so many came back, without one that did not
    uint8_t owed_[128] = {};    // starts that came back, and their ends have not yet
    uint16_t down_[128] = {};   // by somebody, a bit for each channel
    uint16_t knob_[128] = {}, bend_ = 0, pressure_ = 0;  // how far from where it rests

    Figures figures_ = {};
};
