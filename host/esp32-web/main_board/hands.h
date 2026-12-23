/*
 * hands.h
 * Description: what the players hold down at the moment on each device, and which instruments
 *              each key went to, so that its end goes there too and an instrument that has missed
 *              some of it can be told again. And what a loop holds on an instrument, so that the
 *              players and the loops do not end what the other holds
 * Status: complete, tested on a PC by main_board/tests
 * Required: common/band_protocol.h, devices.h. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "band_protocol.h"
#include "band_renew.h"
#include "devices.h"

// What the players hold
class Hands {
public:
    static constexpr int kNotes = 32;
    static constexpr int kMost = 40;  // messages of all give() together, Held::give() too. KeySender has room for 48
    struct To {
        uint8_t place;   // in the band
        uint8_t note;    // as it was sent there
        bool chosen;     // it went there because that one was chosen
    };
    struct Note {
        uint8_t device, channel, note, velocity;
        int64_t at;
        uint8_t count;
        To to[devices::kTargets];
        uint8_t own_place, own_note;  // the unit it is plugged into plays it itself, 0 if none
    };

    // A start and where it went. With no room the one that is down for the longest time, which
    // is the least missed, makes room and comes back in `dropped`: it has to be ended
    bool start(const Note &n, Note &dropped)
    {
        Note old = {};
        end(n.device, n.channel, n.note, old);  // a key that is pressed twice is down once
        const bool full = count_ == kNotes;
        if (full) {
            dropped = note_[0];
            remove(0);
        }
        note_[count_++] = n;
        return full;
    }
    // Where its start went, false if nowhere
    bool end(uint8_t device, uint8_t channel, uint8_t note, Note &out)
    {
        for (int i = 0; i < count_; i++) {
            const Note &n = note_[i];
            if (n.device == device && n.channel == channel && n.note == note) {
                out = n;
                remove(i);
                return true;
            }
        }
        return false;
    }
    // Where a key that is down went, false if it is not down
    bool find(uint8_t device, uint8_t channel, uint8_t note, Note &out) const
    {
        for (int i = 0; i < count_; i++) {
            const Note &n = note_[i];
            if (n.device == device && n.channel == channel && n.note == note) {
                out = n;
                return true;
            }
        }
        return false;
    }
    // Some other key still holds that note there
    bool sounds(uint8_t place, uint8_t channel, uint8_t note) const
    {
        for (int i = 0; i < count_; i++) {
            for (int t = 0; t < note_[i].count; t++) {
                if (note_[i].channel == channel && note_[i].to[t].place == place && note_[i].to[t].note == note) {
                    return true;
                }
            }
        }
        return false;
    }
    // A key still holds that note there, also one that the unit it is plugged into plays itself
    bool plays(uint8_t place, uint8_t channel, uint8_t note) const
    {
        if (sounds(place, channel, note)) {
            return true;
        }
        for (int i = 0; i < count_; i++) {
            const Note &n = note_[i];
            if (n.own_place == place && n.channel == channel && n.own_note == note) {
                return true;
            }
        }
        return false;
    }
    bool holds(uint8_t place) const  // a key that went there is down
    {
        for (int i = 0; i < count_; i++) {
            for (int t = 0; t < note_[i].count; t++) {
                if (note_[i].to[t].place == place) {
                    return true;
                }
            }
        }
        return false;
    }

    // Wheels, pedal, pressure and all notes off of one device. ended(note) for each key that all
    // notes off or all sound off takes away, after it is gone, so that its end can go where its
    // start went: the loops do not end notes on 120 and 123 themselves
    template <class Ended>
    void control(uint8_t device, const uint8_t msg[3], Ended ended)
    {
        if (device >= devices::kDevices) {
            return;
        }
        Controls &c = control_[device];
        const uint8_t kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0xe0) {
            c.bend[channel] = static_cast<uint16_t>(msg[1] | msg[2] << 7);
        } else if (kind == 0xd0) {
            c.pressure[channel] = msg[1];
        } else if (kind == 0xb0 && msg[1] == 1) {
            c.wheel[channel] = msg[2];
        } else if (kind == 0xb0 && msg[1] == 64) {
            c.pedal = msg[2];
            c.pedal_channel = channel;
        } else if (kind == 0xb0 && (msg[1] == 120 || msg[1] == 123)) {
            // All sound off and all notes off end the keys of that channel, as in KeyReceiver
            for (int i = count_ - 1; i >= 0; i--) {
                if (note_[i].device == device && note_[i].channel == channel) {
                    const Note n = note_[i];
                    remove(i);
                    ended(n);
                }
            }
        }
    }
    bool pedal_down(uint8_t device) const { return device < devices::kDevices && control_[device].pedal; }
    uint8_t pedal_channel(uint8_t device) const { return device < devices::kDevices ? control_[device].pedal_channel : 0; }

    // A loop plays that instrument and this is from it. `devices` are those that play there. False
    // if it would end what a player holds there. A wheel that it lets go of goes to where the first
    // of those devices has it
    bool share(uint8_t place, uint32_t devices, uint8_t msg[3]) const
    {
        const uint8_t kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0x80 || (kind == 0x90 && !msg[2])) {
            return !sounds(place, channel, msg[1]);
        }
        for (int d = 0; d < devices::kDevices; d++) {
            if (!(devices >> d & 1)) {
                continue;
            }
            const Controls &c = control_[d];
            if (kind == 0xb0 && msg[1] == 64 && !msg[2] && c.pedal && c.pedal_channel == channel) {
                return false;
            }
            if (kind == 0xe0 && (msg[1] | msg[2] << 7) == kMiddle && c.bend[channel] != kMiddle) {
                msg[1] = static_cast<uint8_t>(c.bend[channel] & 127);
                msg[2] = static_cast<uint8_t>(c.bend[channel] >> 7);
            } else if (kind == 0xb0 && msg[1] == 1 && !msg[2] && c.wheel[channel]) {
                msg[2] = c.wheel[channel];
            } else if (kind == 0xd0 && !msg[1] && c.pressure[channel]) {
                msg[1] = c.pressure[channel];
            }
        }
        return true;
    }

    // Calls f with each message that puts the pedal, the wheels and the pressure of a device back.
    // Not the keys
    template <typename F>
    void rest(uint8_t device, F f) const
    {
        if (device >= devices::kDevices) {
            return;
        }
        const Controls &c = control_[device];
        if (c.pedal) {
            f(0xb0 | c.pedal_channel, 64, 0);
        }
        for (int ch = 0; ch < 16; ch++) {
            if (c.bend[ch] != kMiddle) {
                f(0xe0 | ch, kMiddle & 127, kMiddle >> 7);
            }
            if (c.wheel[ch]) {
                f(0xb0 | ch, 1, 0);
            }
            if (c.pressure[ch]) {
                f(0xd0 | ch, 0, 0);
            }
        }
    }

    // What one instrument is to hold: the keys that went there and were pressed until `before`
    // (later ones are on their way anyway), and the wheels, pedal and pressure of the devices
    // whose bit is in `devices`. room: how many more may go, from kMost down
    void give(uint8_t place, uint32_t devices, band::KeySender &to, int64_t now, int64_t before, int &room) const
    {
        const auto add = [&](int status, int d1, int d2) {
            const uint8_t msg[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
            if (room-- > 0) {
                to.add(msg, sizeof msg, now);
            }
        };
        for (int i = 0; i < count_; i++) {
            if (note_[i].at > before) {
                continue;
            }
            for (int t = 0; t < note_[i].count; t++) {
                if (note_[i].to[t].place == place) {
                    add(0x90 | note_[i].channel, note_[i].to[t].note, note_[i].velocity);
                }
            }
        }
        for (int d = 0; d < devices::kDevices; d++) {
            if (!(devices >> d & 1)) {
                continue;
            }
            const Controls &c = control_[d];
            if (c.pedal) {
                add(0xb0 | c.pedal_channel, 64, c.pedal);
            }
            for (int ch = 0; ch < 16; ch++) {
                if (c.bend[ch] != kMiddle) {
                    add(0xe0 | ch, c.bend[ch] & 127, c.bend[ch] >> 7);
                }
                if (c.wheel[ch]) {
                    add(0xb0 | ch, 1, c.wheel[ch]);
                }
                if (c.pressure[ch]) {
                    add(0xd0 | ch, c.pressure[ch], 0);
                }
            }
        }
    }

    // Takes one instrument out of every key, or only where it was the chosen one. ended(channel,
    // note) for each it held, once. A key that the instrument it is plugged into plays itself stays
    // while that one is in the band, also when no other plays it: its end goes to the loop there.
    // Only when that instrument goes, chosen_only false, it ends with ended() too
    template <class Ended>
    void forget(uint8_t place, bool chosen_only, Ended ended)
    {
        for (int i = count_ - 1; i >= 0; i--) {
            Note &n = note_[i];
            for (int t = n.count - 1; t >= 0; t--) {
                if (n.to[t].place != place || (chosen_only && !n.to[t].chosen)) {
                    continue;
                }
                const uint8_t note = n.to[t].note;
                n.count--;
                memmove(n.to + t, n.to + t + 1, static_cast<size_t>(n.count - t) * sizeof n.to[0]);
                if (!sounds(place, n.channel, note)) {
                    ended(n.channel, note);
                }
            }
            if (!chosen_only && n.own_place == place) {
                n.own_place = 0;
                ended(n.channel, n.own_note);
            }
            if (!n.count && !n.own_place) {
                remove(i);
            }
        }
    }
    // A device is gone: everything it held, with ended(note) for each
    template <class Ended>
    void forget_device(uint8_t device, Ended ended)
    {
        for (int i = count_ - 1; i >= 0; i--) {
            if (note_[i].device == device) {
                const Note n = note_[i];
                remove(i);
                ended(n);
            }
        }
        if (device < devices::kDevices) {
            control_[device] = Controls();
        }
    }
    void empty() { band::renew(*this); }

private:
    static constexpr uint16_t kMiddle = 0x2000;

    void remove(int i)
    {
        count_--;
        memmove(note_ + i, note_ + i + 1, static_cast<size_t>(count_ - i) * sizeof note_[0]);
    }

    struct Controls {
        uint16_t bend[16] = {kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle,
                             kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle};
        uint8_t wheel[16] = {}, pressure[16] = {};
        uint8_t pedal = 0, pedal_channel = 0;
    };
    Note note_[kNotes] = {};
    int count_ = 0;
    Controls control_[devices::kDevices];
};

// What the loops hold on one instrument
class Held {
public:
    // One channel message, as it goes to the instrument
    void take(const uint8_t msg[3], int64_t now)
    {
        const uint8_t kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0x80 || kind == 0x90) {
            lift(channel, msg[1]);
            if (kind == 0x90 && msg[2]) {
                if (count_ == kKeys) {  // the one that is down for the longest time is the least missed
                    lift(key_[0].channel, key_[0].note);
                }
                key_[count_++] = {channel, msg[1], msg[2], now};
            }
        } else if (kind == 0xe0) {
            bend_[channel] = static_cast<uint16_t>(msg[1] | msg[2] << 7);
        } else if (kind == 0xd0) {
            pressure_[channel] = msg[1];
        } else if (kind == 0xb0 && msg[1] == 1) {
            wheel_[channel] = msg[2];
        } else if (kind == 0xb0 && msg[1] == 64) {
            pedal_ = msg[2];
            pedal_channel_ = channel;
        } else if (kind == 0xb0 && (msg[1] == 120 || msg[1] == 123)) {
            // All sound off and all notes off end the keys of that channel, as in KeyReceiver
            for (int i = count_ - 1; i >= 0; i--) {
                if (key_[i].channel == channel) {
                    lift(channel, key_[i].note);
                }
            }
        }
    }
    void empty() { band::renew(*this); }

    bool holding() const { return count_ || pedal_; }
    bool any() const  // or a wheel is not where it rests
    {
        bool moved = holding();
        for (int c = 0; c < 16 && !moved; c++) {
            moved = bend_[c] != kMiddle || wheel_[c] || pressure_[c];
        }
        return moved;
    }
    bool holds(uint8_t channel, uint8_t note) const { return find(channel, note) >= 0; }

    // A player plays the same instrument and this is from him. False if it would end what is
    // held here. A wheel that he lets go of goes to where it is here
    bool share(uint8_t msg[3]) const
    {
        const uint8_t kind = msg[0] & 0xf0, channel = msg[0] & 15;
        if (kind == 0x80 || (kind == 0x90 && !msg[2])) {
            return !holds(channel, msg[1]);
        }
        if (kind == 0xb0 && msg[1] == 64 && !msg[2]) {
            return !(pedal_ && pedal_channel_ == channel);
        }
        if (kind == 0xe0 && (msg[1] | msg[2] << 7) == kMiddle) {
            msg[1] = static_cast<uint8_t>(bend_[channel] & 127);
            msg[2] = static_cast<uint8_t>(bend_[channel] >> 7);
        } else if (kind == 0xb0 && msg[1] == 1 && !msg[2]) {
            msg[2] = wheel_[channel];
        } else if (kind == 0xd0 && !msg[1]) {
            msg[1] = pressure_[channel];
        }
        return true;
    }

    // Calls f with each message that puts the pedal, the wheels and the pressure back. Not the keys
    template <typename F>
    void rest(F f) const
    {
        if (pedal_) {
            f(0xb0 | pedal_channel_, 64, 0);
        }
        for (int c = 0; c < 16; c++) {
            if (bend_[c] != kMiddle) {
                f(0xe0 | c, kMiddle & 127, kMiddle >> 7);
            }
            if (wheel_[c]) {
                f(0xb0 | c, 1, 0);
            }
            if (pressure_[c]) {
                f(0xd0 | c, 0, 0);
            }
        }
    }

    // before: keys that were pressed later are on their way anyway. room: how many more may go,
    // from Hands::kMost down. besides(channel, note): somebody else gives that key there too, so it
    // need not go twice
    template <typename Besides>
    void give(band::KeySender &to, int64_t now, int64_t before, int &room, Besides besides) const
    {
        const auto add = [&](int status, int d1, int d2) {
            const uint8_t msg[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
            if (room-- > 0) {
                to.add(msg, sizeof msg, now);
            }
        };
        for (int i = 0; i < count_; i++) {
            if (key_[i].at > before || besides(key_[i].channel, key_[i].note)) {
                continue;
            }
            add(0x90 | key_[i].channel, key_[i].note, key_[i].velocity);
        }
        if (pedal_) {
            add(0xb0 | pedal_channel_, 64, pedal_);
        }
        for (int c = 0; c < 16; c++) {
            if (bend_[c] != kMiddle) {
                add(0xe0 | c, bend_[c] & 127, bend_[c] >> 7);
            }
            if (wheel_[c]) {
                add(0xb0 | c, 1, wheel_[c]);
            }
            if (pressure_[c]) {
                add(0xd0 | c, pressure_[c], 0);
            }
        }
    }

private:
    static constexpr int kKeys = 24;
    static constexpr uint16_t kMiddle = 0x2000;

    int find(uint8_t channel, uint8_t note) const
    {
        for (int i = 0; i < count_; i++) {
            if (key_[i].channel == channel && key_[i].note == note) {
                return i;
            }
        }
        return -1;
    }
    void lift(uint8_t channel, uint8_t note)
    {
        const int i = find(channel, note);
        if (i >= 0) {
            count_--;
            memmove(key_ + i, key_ + i + 1, static_cast<size_t>(count_ - i) * sizeof key_[0]);
        }
    }

    struct Key {
        uint8_t channel, note, velocity;
        int64_t at;
    };
    Key key_[kKeys] = {};
    int count_ = 0;
    uint16_t bend_[16] = {kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle,
                          kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle, kMiddle};
    uint8_t wheel_[16] = {}, pressure_[16] = {};
    uint8_t pedal_ = 0, pedal_channel_ = 0;
};
