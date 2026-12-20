/*
 * hands.h
 * Description: what the player holds down at the moment, so that an instrument that has missed
 *              some of it can be told again
 * Status: complete, tested on a PC by main_board/tests
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "band_protocol.h"

class Hands {
public:
    // One channel message of the keyboard, as it goes to the instrument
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
    void empty() { *this = Hands(); }

    // before: keys that were pressed later are on their way anyway
    void give(band::KeySender &to, int64_t now, int64_t before) const
    {
        int room = kMost;
        const auto add = [&](int status, int d1, int d2) {
            const uint8_t msg[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
            if (room-- > 0) {
                to.add(msg, sizeof msg, now);
            }
        };
        for (int i = 0; i < count_; i++) {
            if (key_[i].at > before) {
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
    static constexpr int kMost = 40;  // KeySender has room for 48
    static constexpr uint16_t kMiddle = 0x2000;

    void lift(uint8_t channel, uint8_t note)
    {
        for (int i = 0; i < count_; i++) {
            if (key_[i].channel == channel && key_[i].note == note) {
                count_--;
                memmove(key_ + i, key_ + i + 1, static_cast<size_t>(count_ - i) * sizeof key_[0]);
                return;
            }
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
