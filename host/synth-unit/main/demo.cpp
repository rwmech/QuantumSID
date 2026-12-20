/*
 * demo.cpp
 * Description: a short piece of music for each kind of sound
 * Status: complete, tested on a PC by tests/
 * Required: demo.h
 *
 * Written for this project, nothing is taken from a song.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "demo.h"

namespace demo {
namespace {

using Step = Player::Step;

// Electric piano, piano, organ: four seventh chords with a line on top
const Step kChords[] = {
    {0, 41, 14, 78},  {0, 57, 12, 62},  {0, 60, 12, 62},  {0, 64, 12, 66},  {4, 72, 4, 84},
    {8, 76, 3, 92},   {11, 74, 4, 80},
    {16, 43, 14, 78}, {16, 59, 12, 62}, {16, 62, 12, 62}, {16, 65, 12, 66}, {18, 71, 6, 88},
    {24, 74, 7, 84},
    {32, 40, 14, 80}, {32, 55, 12, 62}, {32, 59, 12, 62}, {32, 62, 12, 66}, {34, 67, 3, 80},
    {37, 71, 3, 90},  {40, 79, 6, 104},
    {48, 45, 24, 84}, {48, 60, 22, 68}, {48, 64, 22, 68}, {48, 67, 22, 70}, {52, 76, 4, 96},
    {56, 72, 14, 78},
};

const Step kBass[] = {
    {0, 33, 3, 112},  {4, 33, 1, 74},   {6, 45, 2, 100},  {8, 33, 2, 108},  {11, 40, 2, 84},
    {14, 43, 2, 96},  {16, 33, 3, 112}, {20, 33, 1, 72},  {22, 45, 2, 102}, {24, 48, 2, 96},
    {27, 45, 2, 88},  {30, 43, 2, 92},  {32, 29, 3, 112}, {36, 29, 1, 74},  {38, 41, 2, 100},
    {40, 29, 2, 106}, {43, 36, 2, 86},  {46, 41, 2, 96},  {48, 31, 3, 112}, {52, 31, 1, 74},
    {54, 43, 2, 100}, {56, 47, 2, 96},  {59, 43, 2, 90},  {62, 40, 2, 92},  {64, 33, 12, 116},
};

const Step kArpeggio[] = {
    {0, 48, 8, 90},   {2, 60, 6, 76},   {4, 64, 6, 80},   {6, 67, 6, 84},   {8, 72, 8, 100},
    {10, 67, 4, 76},  {12, 76, 6, 96},  {14, 72, 4, 80},  {16, 45, 8, 90},  {18, 60, 6, 76},
    {20, 64, 6, 80},  {22, 69, 6, 84},  {24, 76, 8, 104}, {26, 72, 4, 78},  {28, 69, 4, 80},
    {30, 64, 4, 74},  {32, 41, 8, 90},  {34, 57, 6, 76},  {36, 60, 6, 80},  {38, 65, 6, 84},
    {40, 69, 8, 98},  {42, 72, 6, 88},  {44, 77, 6, 104}, {46, 72, 4, 78},  {48, 43, 8, 92},
    {50, 59, 6, 78},  {52, 62, 6, 82},  {54, 67, 6, 88},  {56, 71, 6, 94},  {58, 74, 6, 100},
    {60, 79, 4, 108}, {64, 48, 16, 92}, {64, 64, 16, 88}, {64, 72, 16, 96}, {64, 84, 16, 104},
};

const Step kBrass[] = {
    {0, 48, 3, 110},  {0, 60, 3, 108},  {0, 64, 3, 108},  {0, 67, 3, 112},  {6, 48, 2, 96},
    {6, 60, 2, 96},   {6, 65, 2, 96},   {6, 69, 2, 100},  {10, 46, 5, 112}, {10, 58, 5, 108},
    {10, 65, 5, 108}, {10, 70, 5, 116}, {16, 72, 2, 100}, {18, 74, 2, 104}, {20, 76, 6, 118},
    {26, 72, 2, 92},  {28, 67, 4, 100}, {32, 41, 14, 104},{32, 57, 14, 100},{32, 60, 14, 100},
    {32, 65, 14, 108},{48, 43, 4, 108}, {48, 59, 4, 106}, {48, 62, 4, 106}, {48, 67, 4, 112},
    {54, 48, 14, 116},{54, 60, 14, 112},{54, 64, 14, 112},{54, 72, 14, 120},
};

const Step kPad[] = {
    {0, 45, 15, 86},  {0, 60, 15, 80},  {0, 64, 15, 80},  {0, 71, 15, 84},
    {16, 41, 15, 86}, {16, 60, 15, 80}, {16, 65, 15, 80}, {16, 69, 15, 84},
    {32, 48, 15, 88}, {32, 60, 15, 82}, {32, 67, 15, 82}, {32, 76, 15, 92},
    {48, 43, 20, 88}, {48, 59, 20, 82}, {48, 62, 20, 82}, {48, 74, 20, 90},
};

const Step kDrums[] = {
    {0, 36, 1, 118},  {0, 42, 1, 96},   {2, 42, 1, 62},   {4, 38, 1, 112},  {4, 42, 1, 96},
    {6, 42, 1, 62},   {7, 36, 1, 88},   {8, 42, 1, 96},   {10, 36, 1, 112}, {10, 42, 1, 64},
    {12, 38, 1, 114}, {12, 42, 1, 96},  {14, 46, 1, 86},  {16, 36, 1, 118}, {16, 42, 1, 96},
    {18, 42, 1, 62},  {19, 37, 1, 90},  {20, 38, 1, 112}, {20, 42, 1, 96},  {22, 37, 1, 84},
    {23, 36, 1, 90},  {24, 42, 1, 96},  {26, 36, 1, 112}, {26, 42, 1, 64},  {28, 39, 1, 112},
    {28, 42, 1, 96},  {30, 46, 1, 88},  {32, 36, 1, 118}, {32, 42, 1, 96},  {34, 42, 1, 62},
    {36, 38, 1, 112}, {36, 39, 1, 84},  {38, 42, 1, 70},  {39, 36, 1, 92},  {40, 50, 1, 112},
    {42, 50, 1, 92},  {43, 48, 1, 104}, {44, 45, 1, 108}, {46, 47, 1, 98},  {47, 41, 1, 112},
    {48, 36, 1, 124}, {48, 49, 4, 112},
};

// When the unit starts: soft, somebody may sit next to the speaker
const Step kHello[] = {
    {0, 48, 10, 44}, {0, 60, 10, 38}, {1, 64, 9, 38}, {2, 67, 8, 40}, {3, 74, 7, 46},
};

struct Piece {
    const Step *steps;
    int count;
    uint16_t sixteenth;  // ms
};

template <int N>
constexpr Piece piece(const Step (&steps)[N], uint16_t sixteenth)
{
    return {steps, N, sixteenth};
}

// In the order of Style
const Piece kPieces[] = {piece(kChords, 150), piece(kBass, 125), piece(kArpeggio, 130),
                         piece(kBrass, 130),  piece(kPad, 165),  piece(kDrums, 130),
                         piece(kHello, 140)};

}  // namespace

void Player::start(Style style, uint32_t now_ms)
{
    const Piece &p = kPieces[static_cast<int>(style)];
    steps_ = p.steps;
    count_ = p.count;
    sixteenth_ = p.sixteenth;
    next_ = held_count_ = 0;
    start_ = now_ms;
}

void Player::stop(Key key)
{
    for (int i = 0; i < held_count_; i++) key(held_[i].note, 0);
    held_count_ = 0;
    steps_ = nullptr;
}

bool Player::tick(uint32_t now_ms, Key key)
{
    if (!steps_) return false;
    const uint32_t t = now_ms - start_;
    for (int i = 0; i < held_count_;) {
        if (t < held_[i].end) {
            i++;
            continue;
        }
        key(held_[i].note, 0);
        held_[i] = held_[--held_count_];
    }
    while (next_ < count_ && t >= steps_[next_].at * sixteenth_ && held_count_ < kMaxHeld) {
        const Step &s = steps_[next_++];
        key(s.note, s.velocity);
        // A little before the next one on the same key, so that it starts again
        held_[held_count_++] = {s.note, (s.at + s.length) * sixteenth_ - 15};
    }
    if (next_ == count_ && held_count_ == 0) steps_ = nullptr;
    return steps_ != nullptr;
}

}  // namespace demo
