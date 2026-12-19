/*
 * File: test_demo.cpp
 * Description: Tests that the demo tune is a valid PSID, runs through its loop
 *   without a crash, and has the sounds it is there to show.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "demo_tune.h"

#include <stdlib.h>
#include <string.h>

#include <array>
#include <vector>

#include "player.h"
#include "test.h"

using namespace qsid;

namespace {

constexpr int kFrameCycles = 312 * 63;
constexpr int kPattern = 32 * 6;  // frames
constexpr int kSongFrames = 14 * kPattern;
constexpr int kLoopFrames = 12 * kPattern;  // it loops to the third pattern

using Frame = std::array<uint8_t, kSidRegisters>;

int frequency(const Frame &f, int v) { return f[size_t(v * 7)] | f[size_t(v * 7 + 1)] << 8; }
int pulse(const Frame &f, int v) { return f[size_t(v * 7 + 2)] | f[size_t(v * 7 + 3)] << 8; }
int control(const Frame &f, int v) { return f[size_t(v * 7 + 4)]; }

}  // namespace

TEST(demo_tune_plays) {
  static Player player;
  static SidChip sid;
  Tune tune;
  if (!CHECK(parse_tune(kDemoTune, kDemoTuneSize, tune))) return;
  CHECK_EQ(tune.songs, 1);
  CHECK_EQ(tune.model, MODEL_8580);
  sid.init();
  sid.set_model(CHIP_8580);
  sid.reset(15);
  player.start(tune, 1, &sid);
  for (int i = 0; i < 400; i++) CHECK(player.run(22));

  // The registers after every frame, for the whole song and a bit of its loop.
  std::vector<Frame> frames;
  for (int i = 0; i < kSongFrames + 2 * kPattern; i++) {
    for (int done = 0; done < kFrameCycles; done += 21) {
      if (!CHECK(player.run(21))) return;
    }
    Frame now;
    memcpy(now.data(), sid.regs(), now.size());
    frames.push_back(now);
  }

  CHECK_EQ(player.c64().work().rounded, 0);

  // It loops, note for note. A voice that rests may keep any pitch.
  for (int i = 2 * kPattern + 20; i < 4 * kPattern - 20; i++) {
    const Frame &a = frames[size_t(i)];
    const Frame &b = frames[size_t(i + kLoopFrames)];
    for (int v = 0; v < 3; v++) {
      CHECK_EQ(control(b, v), control(a, v));
      if ((control(a, v) & 1) != 0) CHECK_EQ(frequency(b, v), frequency(a, v));
    }
  }

  // The filter opens slowly over the first two patterns, with resonance.
  int low = 255;
  int high = 0;
  int jumps = 0;
  for (int i = 10; i < 2 * kPattern - 10; i++) {
    const int now = frames[size_t(i)][0x16];
    low = now < low ? now : low;
    high = now > high ? now : high;
    if (abs(now - frames[size_t(i - 1)][0x16]) > 2) jumps++;
    CHECK_EQ(frames[size_t(i)][0x17] & 0x0F, 2);
    CHECK(frames[size_t(i)][0x17] >= 0xC0);
  }
  CHECK(low < 0x10);
  CHECK(high > 0x60);
  CHECK_EQ(jumps, 0);

  int drums = 0;     // noise that starts on voice 1
  int arpeggio = 0;  // frames of voice 1 in a pattern of three notes
  int sweeps = 0;    // frames of a held lead note with a new pulse width
  int lead = 0;
  for (size_t i = 3; i < size_t(kSongFrames); i++) {
    const Frame &now = frames[i];
    const Frame &before = frames[i - 1];
    if (control(now, 0) == 0x81 && control(before, 0) != 0x81) drums++;
    if (control(now, 0) == 0x41 && frequency(now, 0) == frequency(frames[i - 3], 0) &&
        frequency(now, 0) != frequency(before, 0) &&
        frequency(now, 0) != frequency(frames[i - 2], 0) &&
        frequency(before, 0) != frequency(frames[i - 2], 0)) {
      arpeggio++;
    }
    if (control(now, 2) == 0x41 && control(before, 2) == 0x41) {
      lead++;
      if (pulse(now, 2) != pulse(before, 2)) sweeps++;
    }
  }
  CHECK(drums > 100);
  CHECK(arpeggio > 300);
  CHECK(lead > 1000);
  CHECK(sweeps > lead * 9 / 10);
}
