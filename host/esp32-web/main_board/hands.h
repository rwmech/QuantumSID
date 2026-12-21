/*
 * hands.h
 * Description: what the players hold down at the moment on each device, and which instruments
 *              each key went to, so that its end goes there too and an instrument that has missed
 *              some of it can be told again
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
#include "devices.h"

class Hands {
public:
    static constexpr int kNotes = 32;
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

    // Wheels, pedal, pressure and all notes off of one device
    void control(uint8_t device, const uint8_t msg[3])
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
                    remove(i);
                }
            }
        }
    }
    bool pedal_down(uint8_t device) const { return device < devices::kDevices && control_[device].pedal; }
    uint8_t pedal_channel(uint8_t device) const { return device < devices::kDevices ? control_[device].pedal_channel : 0; }

    // What one instrument is to hold: the keys that went there and were pressed until `before`
    // (later ones are on their way anyway), and the wheels, pedal and pressure of the devices
    // whose bit is in `devices`
    void give(uint8_t place, uint32_t devices, band::KeySender &to, int64_t now, int64_t before) const
    {
        int room = kMost;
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
    // note) for each it held, once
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
            if (!n.count) {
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
    void empty() { *this = Hands(); }

private:
    static constexpr int kMost = 40;  // KeySender has room for 48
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
