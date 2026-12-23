/*
 * File: test_length.cpp
 * Description: Tests for finding the length of a tune without sound, with small
 *   tunes whose length is known.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <vector>

#include "player.h"
#include "silent_sid.h"
#include "test.h"
#include "tune_builder.h"
#include "tune_length.h"

using namespace qsid;
using test::TuneFile;
using Moment = TuneLengthScan::Moment;

namespace {

TuneLengthScan scan;
std::vector<uint8_t> area;

TuneLength length_of(const TuneFile &file, unsigned seconds = 300, unsigned song = 1,
                     uint32_t slice = 20000) {
  area.assign(TuneLengthScan::area_size(seconds), 0xA5);
  if (!CHECK(scan.begin(area.data(), area.size(), seconds, file.bytes, file.size,
                        song))) {
    return TuneLength{};
  }
  while (!scan.advance(slice)) {
  }
  return scan.result();
}

// A PAL frame in ms.
constexpr double kFrame = 63 * 312 / 985.248;

// One voice with a triangle that never goes quiet. The play routine moves the
// step in $02 on every 8 calls, sets it back to `again` after step `last`, and
// plays note (step * 3) from it, so that every step is another pitch.
void melody(TuneFile &file, int last, int again) {
  file.at(0x1000, {0xA9, 0x0F, 0x8D, 0x18, 0xD4,    // volume 15
                   0xA9, 0xF0, 0x8D, 0x06, 0xD4,    // sustain 15
                   0xA9, 0x11, 0x8D, 0x04, 0xD4,    // triangle, gate on
                   0xA9, 0x08, 0x85, 0x03,          // 8 calls for a step
                   0xA9, 0x10, 0x8D, 0x01, 0xD4, 0x60});
  file.at(0x1040, {0xC6, 0x03, 0xD0, 0x17,          // not yet: to the RTS
                   0xA9, 0x08, 0x85, 0x03,
                   0xE6, 0x02, 0xA5, 0x02,          // the next step
                   0xC9, last + 1, 0xD0, 0x04,
                   0xA9, again, 0x85, 0x02,
                   0x0A, 0x18, 0x69, 0x10,          // step * 2 + $10
                   0x8D, 0x01, 0xD4, 0x60, 0x60});
}

}  // namespace

TEST(length_of_a_loop) {
  TuneFile file;
  melody(file, 99, 0);  // 100 steps of 8 calls
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.length_ms, 800 * kFrame, 100);
  CHECK_NEAR(r.loop_ms, 800 * kFrame, 1);

  // The memory proves a short one, with no need to hear it for 45 seconds.
  TuneFile brief;
  melody(brief, 9, 0);
  const TuneLength b = length_of(brief);
  CHECK_EQ(b.end, TUNE_LOOPS);
  CHECK_NEAR(b.loop_ms, 80 * kFrame, 1);
  CHECK(b.emulated_ms < 15000);
}

TEST(length_with_an_intro) {
  TuneFile file;
  melody(file, 99, 40);  // 40 steps once, then 60 again and again
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.length_ms, 800 * kFrame, 100);
  CHECK_NEAR(r.loop_ms, 480 * kFrame, 1);
}

TEST(length_with_a_counter) {
  // A counter that never repeats keeps the memory from ever being the same, so
  // only the registers are left to go by.
  TuneFile file;
  melody(file, 99, 40);
  file.at(0x1080, {0xE6, 0x10, 0xD0, 0x06, 0xE6, 0x11, 0xD0, 0x02, 0xE6, 0x12,
                   0x4C, 0x40, 0x10});
  file.play(0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK(!r.rough);
  CHECK_NEAR(r.length_ms, 800 * kFrame, 100);
  CHECK_NEAR(r.loop_ms, 480 * kFrame, 1);
}

TEST(length_of_a_loop_that_ends_with_the_time) {
  // The second pass of 139 seconds is over at 278, after the last look but one at
  // the registers, and the time is up at 290, before the next.
  TuneFile file;
  melody(file, 78, 0);
  file.at(0x1040, {0xC6, 0x03, 0xD0, 0x17, 0xA9, 0x58});  // 88 calls for a step
  file.at(0x1080, {0xE6, 0x10, 0xD0, 0x06, 0xE6, 0x11, 0xD0, 0x02, 0xE6, 0x12,
                   0x4C, 0x40, 0x10});
  file.play(0x1080);
  const TuneLength r = length_of(file, 290);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK(!r.rough);
  CHECK_NEAR(r.loop_ms, 79 * 88 * kFrame, 1);
  CHECK_NEAR(r.length_ms, 79 * 88 * kFrame, 100);
}

TEST(length_not_fooled_by_a_verse) {
  // Steps 0 to 49 come 3 times, 24 seconds, before step 50 to 99 follow. The
  // counter at $12 keeps the memory out of it.
  TuneFile file;
  melody(file, 49, 0);
  file.at(0x1060, {0xA5, 0x02, 0xD0, 0x08,                    // step 0 again?
                   0xA5, 0x03, 0xC9, 0x08, 0xD0, 0x02,        // just now?
                   0xE6, 0x04, 0x60});
  file.at(0x1080, {0xE6, 0x10, 0xD0, 0x06, 0xE6, 0x11, 0xD0, 0x02, 0xE6, 0x12,
                   0x20, 0x40, 0x10, 0x20, 0x60, 0x10,
                   0xA5, 0x04, 0xC9, 0x03, 0x90, 0x09,        // passes under 3
                   0xC9, 0x04, 0xD0, 0x06,
                   0xA9, 0x00, 0x85, 0x04, 0x60, 0x60,
                   // The fourth pass is an octave or so higher.
                   0xA5, 0x02, 0x09, 0x80, 0x8D, 0x01, 0xD4, 0x60});
  // BCC above lands on the last RTS before the fourth pass.
  file.play(0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.loop_ms, 4 * 400 * kFrame, 200);
}

TEST(length_hears_the_shorter_loop) {
  // The notes repeat every 100 steps, but the pulse width needs three times as
  // long to be the same again.
  TuneFile file;
  melody(file, 99, 0);
  file.at(0x100B, {0x41});  // pulse in place of triangle
  file.at(0x1080, {0xE6, 0x05, 0xD0, 0x02, 0xE6, 0x06,        // calls, 16 bits
                   0xA5, 0x06, 0xC9, 0x09, 0xD0, 0x0C,        // 2400 = $0960
                   0xA5, 0x05, 0xC9, 0x60, 0xD0, 0x06,
                   0xA9, 0x00, 0x85, 0x05, 0x85, 0x06,
                   0xA5, 0x05, 0x8D, 0x02, 0xD4,
                   0xA5, 0x06, 0x8D, 0x03, 0xD4,
                   0x4C, 0x40, 0x10});
  file.play(0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.loop_ms, 800 * kFrame, 1);
  CHECK_NEAR(r.length_ms, 800 * kFrame, 100);
}

TEST(length_of_a_sweep_into_a_note) {
  // The pitch rises a little on every call for 600 calls and then stays. Each
  // moment is like the one before it, but the sweep is no loop.
  TuneFile file;
  melody(file, 99, 0);
  file.at(0x1040, {0xA5, 0x11, 0xC9, 0x02, 0xD0, 0x07, 0xA5, 0x10, 0xC9, 0x58,
                   0xD0, 0x01, 0x60,
                   0xE6, 0x10, 0xD0, 0x02, 0xE6, 0x11,
                   0xA5, 0x10, 0x8D, 0x00, 0xD4,
                   0xA5, 0x11, 0x09, 0x20, 0x8D, 0x01, 0xD4, 0x60});
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.length_ms, 600 * kFrame, 100);
}

TEST(length_of_notes_alone) {
  // The pulse width comes from a 16 bit counter that is never set back, so no
  // moment is ever the same in all registers within the time there is.
  TuneFile file;
  melody(file, 99, 40);
  file.at(0x100B, {0x41});
  file.at(0x1080, {0xE6, 0x05, 0xD0, 0x02, 0xE6, 0x06, 0xA5, 0x05, 0x8D, 0x02, 0xD4,
                   0xA5, 0x06, 0x29, 0x0F, 0x8D, 0x03, 0xD4, 0x4C, 0x40, 0x10});
  file.play(0x1080);
  const TuneLength r = length_of(file, 60);  // too short to be sure
  CHECK_EQ(r.end, TUNE_NOT_FOUND);
  const TuneLength b = length_of(file, 200);
  CHECK_EQ(b.end, TUNE_LOOPS);
  CHECK(b.rough);
  CHECK_NEAR(b.length_ms, 800 * kFrame, 200);
  CHECK_NEAR(b.loop_ms, 480 * kFrame, 1);

  // A note that only wobbles is no loop. The width repeats after 82 seconds, so
  // the time has to be too short to see that twice.
  file.at(0x1092, {0x60});
  const TuneLength w = length_of(file, 165);
  CHECK_EQ(w.end, TUNE_NOT_FOUND);
  CHECK(!w.rough);
}

TEST(length_until_silence) {
  // At step 50 the gate closes, with a release of 300 ms, and the rest of the
  // steps are silent.
  TuneFile file;
  melody(file, 200, 199);
  file.at(0x1005, {0xA9, 0xF8});
  file.at(0x1080, {0x20, 0x40, 0x10, 0xA5, 0x02, 0xC9, 0x32, 0x90, 0x05,
                   0xA9, 0x10, 0x8D, 0x04, 0xD4, 0x60});
  file.play(0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_STOPS);
  CHECK_EQ(r.loop_ms, 0);
  CHECK_NEAR(r.length_ms, 400 * kFrame + 200, 150);
  CHECK(r.emulated_ms < r.length_ms + 25000);

  // The same with the volume.
  file.at(0x1089, {0xA9, 0x00, 0x8D, 0x18, 0xD4});
  const TuneLength v = length_of(file);
  CHECK_EQ(v.end, TUNE_STOPS);
  CHECK_NEAR(v.length_ms, 400 * kFrame, 50);
}

TEST(length_of_a_fading_note) {
  // After 50 calls the gate closes and the tune does nothing any more, while the
  // note takes another second or so to fade. Its memory says it loops from there.
  TuneFile file;
  melody(file, 99, 0);
  file.at(0x1005, {0xA9, 0xFA});
  file.at(0x1040, {0xA5, 0x10, 0xC9, 0x32, 0xF0, 0x07, 0xE6, 0x10, 0xA9, 0x11,
                   0x8D, 0x04, 0xD4, 0xC9, 0x32, 0xD0, 0x05, 0xA9, 0x10, 0x8D, 0x04,
                   0xD4, 0x60});
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_STOPS);
  CHECK_NEAR(r.length_ms, 50 * kFrame + 1100, 300);
}

TEST(length_not_found) {
  // The pitch comes from a 24 bit counter of calls, so nothing repeats.
  TuneFile file;
  melody(file, 99, 0);
  file.at(0x1040, {0xE6, 0x10, 0xD0, 0x06, 0xE6, 0x11, 0xD0, 0x02, 0xE6, 0x12,
                   0xA5, 0x10, 0x8D, 0x00, 0xD4, 0xA5, 0x11, 0x8D, 0x01, 0xD4,
                   0x60});
  const TuneLength r = length_of(file, 200);
  CHECK_EQ(r.end, TUNE_NOT_FOUND);
  CHECK_EQ(r.length_ms, 0);
  CHECK_NEAR(r.emulated_ms, 200000, 100);

  // A tune that makes no sound has no length either.
  TuneFile mute;
  mute.at(0x1000, {0x60}).at(0x1040, {0x60});
  const TuneLength m = length_of(mute);
  CHECK_EQ(m.end, TUNE_NOT_FOUND);
  CHECK_EQ(m.length_ms, 0);
}

TEST(length_of_a_crash) {
  TuneFile file;
  melody(file, 99, 0);
  file.at(0x1080, {0x20, 0x40, 0x10, 0xA5, 0x02, 0xC9, 0x14, 0xD0, 0x01, 0x02,
                   0x60});  // JAM at step 20
  file.play(0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_FAILED);
  CHECK_EQ(r.length_ms, 0);
}

TEST(length_with_own_interrupts) {
  // Play address 0: the tune puts the same play routine on the raster interrupt.
  for (bool rsid : {false, true}) {
    TuneFile file(rsid);
    melody(file, 99, 40);
    file.play(0);
    file.at(0x1080, {0x20, 0x00, 0x10, 0x78,                  // init, SEI
                     0xA9, 0xA0, 0x8D, 0x14, 0x03,
                     0xA9, 0x10, 0x8D, 0x15, 0x03,            // $0314 = $10A0
                     0xA9, 0x7F, 0x8D, 0x0D, 0xDC,
                     0xA9, 0x01, 0x8D, 0x1A, 0xD0, 0x58, 0x60});
    file.at(0x10A0, {0xA9, 0xFF, 0x8D, 0x19, 0xD0,
                     0x20, 0x40, 0x10, 0x4C, 0x81, 0xEA});
    file.set16(10, 0x1080);
    const TuneLength r = length_of(file);
    CHECK_EQ(r.end, TUNE_LOOPS);
    CHECK_NEAR(r.length_ms, 800 * kFrame, 100);
    CHECK_NEAR(r.loop_ms, 480 * kFrame, 1);
  }
}

TEST(length_of_a_fast_play_routine) {
  // Called by the timer, four times a frame.
  TuneFile file;
  melody(file, 99, 0);
  file.cia();
  file.at(0x1080, {0x20, 0x00, 0x10, 0xA9, 0x31, 0x8D, 0x04, 0xDC,
                   0xA9, 0x13, 0x8D, 0x05, 0xDC, 0x60});      // 4914 cycles
  file.set16(10, 0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.loop_ms, 800 * 4914 / 985.248, 20);
  CHECK_NEAR(r.length_ms, 800 * 4914 / 985.248, 100);
  // Four calls make one moment, or the log would fill up four times as fast.
  CHECK(scan.moments() < 1.2 * r.emulated_ms / kFrame);
}

TEST(length_of_samples) {
  // An NMI every 200 cycles plays 4 bit samples from $2000 to $A000, two to a
  // byte, and then starts again. 65536 * 200 cycles are 13.3 s, which is not a
  // whole number of frames.
  static TuneFile file(true);
  file.at(0x1000, {0x78, 0xA9, 0x60, 0x8D, 0x18, 0x03,
                   0xA9, 0x10, 0x8D, 0x19, 0x03,              // $0318 = $1060
                   0xA9, 0xC7, 0x8D, 0x04, 0xDD,
                   0xA9, 0x00, 0x8D, 0x05, 0xDD,
                   0xA9, 0x00, 0x85, 0x10, 0xA9, 0x20, 0x85, 0x11,
                   0xA0, 0x00, 0x84, 0x12,
                   0xA9, 0x81, 0x8D, 0x0D, 0xDD,
                   0xA9, 0x11, 0x8D, 0x0E, 0xDD,
                   0x4C, 0x2B, 0x10});
  file.at(0x1060, {0x48, 0xAD, 0x0D, 0xDD, 0xA0, 0x00,
                   0xA5, 0x12, 0x49, 0x01, 0x85, 0x12, 0xF0, 0x08,
                   0xB1, 0x10, 0x8D, 0x18, 0xD4, 0x68, 0x40, 0xEA,  // low half
                   0xB1, 0x10, 0x4A, 0x4A, 0x4A, 0x4A, 0x8D, 0x18, 0xD4,
                   0xE6, 0x10, 0xD0, 0x0C, 0xE6, 0x11,
                   0xA5, 0x11, 0xC9, 0xA0, 0xD0, 0x04,
                   0xA9, 0x20, 0x85, 0x11, 0x68, 0x40});
  test::Random random(99);
  for (int i = 0; i < 0x8000; i++) {
    file.at(static_cast<uint16_t>(0x2000 + i), {random.byte()});
  }
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.loop_ms, 65536 * 200 / 985.248, 30);
  CHECK_NEAR(r.length_ms, 65536 * 200 / 985.248, 200);
}

TEST(length_slices_do_not_matter) {
  TuneFile file;
  melody(file, 99, 40);
  const TuneLength whole = length_of(file, 300, 1, 0xFFFFFFFF);
  const TuneLength small = length_of(file, 300, 1, 1);
  CHECK_EQ(whole.end, TUNE_LOOPS);
  CHECK_EQ(small.end, TUNE_LOOPS);
  CHECK_EQ(small.length_ms, whole.length_ms);
  CHECK_EQ(small.emulated_ms, whole.emulated_ms);
}

TEST(length_refuses) {
  TuneFile file;
  melody(file, 99, 0);
  const size_t size = TuneLengthScan::area_size(60);
  area.assign(size, 0);
  CHECK(!scan.begin(area.data(), size - 1, 60, file.bytes, file.size, 1));
  CHECK(!scan.begin(nullptr, size, 60, file.bytes, file.size, 1));
  CHECK(!scan.begin(area.data(), size, 0, file.bytes, file.size, 1));
  CHECK(scan.advance(1000));
  // A song that is not there, and a file that is not a tune.
  for (unsigned song : {0u, 2u, 0xFFFFu}) {
    CHECK(scan.begin(area.data(), size, 60, file.bytes, file.size, song));
    CHECK(scan.advance(1000));
    CHECK_EQ(scan.result().end, TUNE_FAILED);
  }
  CHECK(scan.begin(area.data(), size, 60, file.bytes, 50, 1));
  CHECK(scan.advance(1000));
  CHECK_EQ(scan.result().end, TUNE_FAILED);
}

TEST(length_stays_in_its_area) {
  // Files of noise, a tune with damaged code, and damaged headers, with guards on both sides of the area.
  // What the tunes do is up to them, but it has to end in time.
  constexpr unsigned kSeconds = 4;
  constexpr size_t kGuard = 4096;
  const size_t size = TuneLengthScan::area_size(kSeconds);
  std::vector<uint8_t> guarded(size + 2 * kGuard, 0x5C);
  test::Random random(815);
  static TuneFile file;
  unsigned ran = 0;
  for (int round = 0; round < 300; round++) {
    file = TuneFile(random.below(2) == 0);
    const bool noise = random.below(2) == 0;
    if (!noise) melody(file, random.byte() & 0x7F, 0);
    for (unsigned i = 0; i < (noise ? 3000u : 3u); i++) {
      const unsigned at = noise ? i : random.below(0x64);
      file.at(static_cast<uint16_t>(0x1000 + at), {random.byte()});
    }
    if (random.below(3) == 0) file.bytes[4 + random.below(0x78)] = random.byte();
    const unsigned shift = random.below(16);  // any alignment will do
    if (!CHECK(scan.begin(guarded.data() + kGuard + shift, size, kSeconds, file.bytes,
                          file.size, 1))) {
      return;
    }
    uint32_t slices = 0;
    while (!scan.advance(10000) && slices < 2000) slices++;
    if (!CHECK(slices < 2000)) return;
    if (scan.moments() > 0) ran++;
    for (size_t i = 0; i < kGuard; i++) {
      if (!CHECK(guarded[i] == 0x5C && guarded[kGuard + shift + size + i - 16] == 0x5C)) {
        return;
      }
    }
  }
  CHECK(ran > 100);
}

TEST(length_log_cannot_overflow) {
  // The pitch is a counter, so nothing repeats. After 72 seconds the timer gets so
  // fast that the log fills up, in the very slice in which a search is due.
  TuneFile file;
  file.cia();
  file.at(0x1000, {0xA9, 0x0F, 0x8D, 0x18, 0xD4, 0xA9, 0xF0, 0x8D, 0x06, 0xD4,
                   0xA9, 0x11, 0x8D, 0x04, 0xD4,
                   0xA9, 0xC7, 0x8D, 0x04, 0xDC, 0xA9, 0x4C, 0x8D, 0x05, 0xDC, 0x60});
  constexpr int kCalls = 3623;
  constexpr int kSlowCalls = 22;
  file.at(0x1040, {0xE6, 0x10, 0xD0, 0x02, 0xE6, 0x11,
                   0xA5, 0x10, 0x8D, 0x00, 0xD4, 0xA5, 0x11, 0x8D, 0x01, 0xD4,
                   0xA5, 0x12, 0xD0, 0x1C,                    // fast already
                   0xA5, 0x11, 0xC9, kCalls >> 8, 0xD0, 0x15,
                   0xA5, 0x10, 0xC9, kCalls & 255, 0xD0, 0x0F,
                   0xE6, 0x12, 0xA9, 0x50, 0x8D, 0x04, 0xDC,
                   0xA9, 0x00, 0x8D, 0x05, 0xDC, 0xEA, 0xEA, 0xEA, 0x60,
                   0xA5, 0x13, 0xC9, kSlowCalls, 0xF0, 0x07,  // some slow calls
                   0xE6, 0x13, 0xA2, 55, 0xCA, 0xD0, 0xFD, 0x60});
  constexpr unsigned kSeconds = 900;
  const size_t size = TuneLengthScan::area_size(kSeconds);
  area.assign(size + 64, 0x5C);
  if (!CHECK(scan.begin(area.data(), size, kSeconds, file.bytes, file.size, 1))) return;
  while (!scan.advance(20000)) {
  }
  CHECK_EQ(scan.moments(), kSeconds * 75);  // it did fill up
  // Where the log ends inside the area depends on its alignment.
  const Moment *const end = &scan.moment(scan.moments());
  const uint8_t *const bytes = reinterpret_cast<const uint8_t *>(end);
  for (const uint8_t *b = bytes; b < area.data() + size + 64; b++) {
    if (!CHECK_EQ(*b, 0x5C)) return;
  }
}

TEST(length_looks_at_all_of_the_state) {
  // Steps 0 to 49 come three times and then once higher, 4 * 8 seconds. The number
  // of the pass is kept where it is easy to forget: in page 1, in the VIC and in
  // a timer that stands still.
  for (int at : {0x0004, 0x0150, 0xD020, 0xDD06}) {
    const int low = at & 255;
    const int high = at >> 8;
    TuneFile file;
    melody(file, 49, 0);
    file.at(0x1018, {0xA9, 0, 0x8D, low, high, 0xA9, 0, 0x8D, 0x07, 0xDD, 0x60});
    file.at(0x1040, {0xC6, 0x03, 0xF0, 0x01, 0x60, 0xA9, 8, 0x85, 0x03,
                     0xE6, 0x02, 0xA5, 0x02, 0xC9, 50, 0xD0, 0x11,
                     0xA9, 0, 0x85, 0x02,                      // the next pass
                     0xAD, low, high, 0x18, 0x69, 1, 0x29, 3, 0x8D, low, high,
                     0xEA, 0xEA,
                     0xAD, low, high, 0x29, 3, 0xC9, 3, 0xF0, 0x08,
                     0xA5, 0x02, 0x0A, 0x18, 0x69, 0x10, 0xD0, 0x05,
                     0xA5, 0x02, 0x09, 0x80, 0xEA, 0x8D, 0x01, 0xD4, 0x60});
    if (at == 0xDD06) {
      // The counter holds the number. The latch only gets it there, and is 0 again.
      file.at(0x1018, {0xA9, 0, 0x8D, 0x07, 0xDD, 0x8D, 0x06, 0xDD,
                       0xA9, 0x10, 0x8D, 0x0F, 0xDD, 0x60});
      file.at(0x1055, {0x4C, 0x90, 0x10});
      file.at(0x1090, {0xAD, 0x06, 0xDD, 0x18, 0x69, 1, 0x29, 3, 0x8D, 0x06, 0xDD,
                       0xA9, 0x10, 0x8D, 0x0F, 0xDD, 0xA9, 0, 0x8D, 0x06, 0xDD,
                       0x4C, 0x60, 0x10});
    }
    const TuneLength r = length_of(file);
    CHECK_EQ(r.end, TUNE_LOOPS);
    CHECK_NEAR(r.loop_ms, 4 * 400 * kFrame, 50);
    CHECK_NEAR(r.length_ms, 4 * 400 * kFrame, 100);
  }
}

TEST(length_of_a_play_routine_that_stays) {
  // It never returns, but waits for a raster line and then plays.
  TuneFile file;
  melody(file, 99, 0);
  file.at(0x1080, {0xAD, 0x12, 0xD0, 0xC9, 0x40, 0xD0, 0xF9,
                   0xAD, 0x12, 0xD0, 0xC9, 0x40, 0xF0, 0xF9,
                   0x20, 0x40, 0x10, 0x4C, 0x80, 0x10});
  file.play(0x1080);
  const TuneLength r = length_of(file);
  CHECK_EQ(r.end, TUNE_LOOPS);
  CHECK_NEAR(r.loop_ms, 800 * kFrame, 1);
  CHECK_NEAR(r.length_ms, 800 * kFrame, 200);

  // Only the first call takes long, about 26 frames. After it, calls count again,
  // which the memory needs to prove a loop of 1.6 seconds early.
  TuneFile late;
  melody(late, 9, 0);
  late.at(0x1080, {0xA5, 0x20, 0xD0, 0x11, 0xE6, 0x20, 0xA0, 0x00, 0xA2, 0x00,
                   0xE8, 0xD0, 0xFD, 0xEE, 0x20, 0xD0, 0xC8, 0xD0, 0xF5, 0xEA, 0xEA,
                   0x4C, 0x40, 0x10});
  late.play(0x1080);
  const TuneLength b = length_of(late);
  CHECK_EQ(b.end, TUNE_LOOPS);
  CHECK_NEAR(b.loop_ms, 80 * kFrame, 1);
  CHECK(b.emulated_ms < 20000);
}

TEST(length_work_is_counted) {
  // A one moves down from $BFFF, a byte a call. So the byte that made the last
  // comparison of the memory stop is the same again in the next, which goes on to
  // the one after it. The code changes its own addresses at $C000 and is never the
  // same. After 40 calls the timer gets fast, which gives a moment, and with it a
  // comparison, in every slice.
  static TuneFile file;
  melody(file, 99, 0);
  file.cia();
  file.at(0xC000, {0xCE, 0xFF, 0xBF,                           // DEC the old place
                   0xAD, 0x01, 0xC0, 0xD0, 0x03, 0xCE, 0x02, 0xC0, 0xCE, 0x01, 0xC0,
                   0xAD, 0x01, 0xC0, 0x8D, 0x1B, 0xC0,
                   0xAD, 0x02, 0xC0, 0x8D, 0x1C, 0xC0,
                   0xEE, 0xFF, 0xBF,                           // INC the new one
                   0xAD, 0x01, 0xC0, 0xC9, 0xD7, 0xD0, 0x0A,
                   0xA9, 0xA0, 0x8D, 0x04, 0xDC, 0xA9, 0x00, 0x8D, 0x05, 0xDC, 0x60});
  file.play(0xC000);
  constexpr unsigned kSeconds = 60;
  area.assign(TuneLengthScan::area_size(kSeconds), 0);
  if (!CHECK(scan.begin(area.data(), area.size(), kSeconds, file.bytes, file.size, 1))) {
    return;
  }
  uint64_t asked = 0;
  while (!scan.advance(20000)) asked += 20000;
  CHECK(asked > 3 * uint64_t{scan.result().emulated_ms} * 985);

  // However long the log, one piece of work stays below a typical slice.
  CHECK(scan.largest_piece() < 20000);
  TuneFile longer;
  melody(longer, 99, 40);
  length_of(longer, 900);
  CHECK(scan.largest_piece() < 20000);
}

TEST(silent_sid_follows_the_envelope) {
  // Against the emulated SID, where its envelope has no faults to show.
  SidChip chip;
  chip.init();
  SilentSid silent;
  for (int adsr : {0x00A8, 0x35C9, 0x8888, 0x0F0F, 0x290A}) {
    chip.reset(15);
    silent.reset();
    const uint8_t ad = static_cast<uint8_t>(adsr >> 8);
    const uint8_t sr = static_cast<uint8_t>(adsr);
    for (int v = 0; v < 3; v++) {
      const uint8_t at = static_cast<uint8_t>(v * 7);
      chip.write(at + 5, ad);
      chip.write(at + 6, sr);
      chip.write(at + 4, 0x11);
      silent.write(at + 5, ad);
      silent.write(at + 6, sr);
      silent.write(at + 4, 0x11);
    }
    for (int i = 0; i < 60000; i++) {
      if (i == 30000) {
        chip.write(4, 0x10);
        silent.write(4, 0x10);
      }
      chip.clock(22);
      silent.clock(22);
      if (i % 500 == 499) {
        if (!CHECK_NEAR(silent.envelope(0), chip.envelope(0), 6)) break;
      }
    }
  }
}
