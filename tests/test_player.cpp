/*
 * File: test_player.cpp
 * Description: Tests for the PSID loader and the C64: what is rejected, how
 *   often play routines and interrupts run, and what happens to broken tunes.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "player.h"
#include "synth.h"
#include "test.h"
#include "tune_builder.h"

using namespace qsid;
using test::TuneFile;

namespace {

Player player;
SidChip sid;

bool parses(const TuneFile &file) {
  Tune tune;
  return parse_tune(file.bytes, file.size, tune);
}

// Starts a file and runs past the memory build. Returns false if it does not
// parse.
bool begin(const TuneFile &file, unsigned song = 1, uint8_t model = CHIP_8580) {
  static bool ready = false;
  if (!ready) sid.init();
  ready = true;
  Tune tune;
  if (!parse_tune(file.bytes, file.size, tune)) return false;
  sid.set_model(model);
  sid.reset(15);
  player.start(tune, song, &sid);
  for (int i = 0; i < 256; i++) player.run(22);
  return true;
}

// Runs for a number of cycles in samples of 22. False once the tune crashes.
bool run_cycles(uint32_t cycles) {
  for (uint32_t done = 0; done < cycles; done += 22) {
    if (!player.run(22)) return false;
  }
  return true;
}

uint8_t ram(uint16_t address) {
  return const_cast<C64 &>(player.c64()).ram()[address];
}
unsigned ram16(uint16_t address) {
  return ram(address) | static_cast<unsigned>(ram(static_cast<uint16_t>(address + 1))) << 8;
}

// A play routine that counts its calls at $02/$03.
#define COUNT_CALLS {0xE6, 0x02, 0xD0, 0x02, 0xE6, 0x03, 0x60}

}  // namespace

TEST(psid_accepts_a_plain_file) {
  TuneFile file;
  file.at(0x1000, {0x60}).at(0x1040, {0x60});
  file.set16(14, 3);
  file.set16(16, 2);
  Tune tune;
  if (!CHECK(parse_tune(file.bytes, file.size, tune))) return;
  CHECK_EQ(tune.load, 0x1000);
  CHECK_EQ(tune.init, 0x1000);
  CHECK_EQ(tune.play, 0x1040);
  CHECK_EQ(tune.length, 0x41);
  CHECK_EQ(tune.songs, 3);
  CHECK_EQ(tune.start, 2);
  CHECK_EQ(tune.clock, CLOCK_PAL);
  CHECK_EQ(tune.model, MODEL_8580);
  CHECK(tune.data == file.bytes + 0x7C);

  // Version 1 has the short header and no flags.
  TuneFile old;
  old.at(0x1000, {0x60, 0x60});
  old.set16(4, 1);
  old.set16(6, 0x76);
  if (!CHECK(parse_tune(old.bytes, old.size, tune))) return;
  CHECK_EQ(tune.clock, CLOCK_UNKNOWN);
  CHECK_EQ(tune.length, 2 + 6);

  // Load address 0: it comes from the data, low byte first.
  TuneFile inside;
  inside.set16(8, 0);
  inside.bytes[0x7C] = 0x00;
  inside.bytes[0x7D] = 0x20;
  inside.bytes[0x7E] = 0x60;
  inside.size = 0x7F;
  inside.set16(10, 0);  // init 0 means the load address
  if (!CHECK(parse_tune(inside.bytes, inside.size, tune))) return;
  CHECK_EQ(tune.load, 0x2000);
  CHECK_EQ(tune.init, 0x2000);
  CHECK_EQ(tune.length, 1);
}

TEST(psid_speed_bits) {
  TuneFile file;
  file.at(0x1000, {0x60});
  file.set16(14, 40);
  file.set16(18, 0x8000);
  file.set16(20, 0x0002);
  Tune tune;
  if (!CHECK(parse_tune(file.bytes, file.size, tune))) return;
  CHECK(!tune.cia_timed(1));
  CHECK(tune.cia_timed(2));
  CHECK(!tune.cia_timed(31));
  CHECK(tune.cia_timed(32));
  CHECK(tune.cia_timed(33));
  CHECK(tune.cia_timed(40));
}

TEST(psid_rejects_bad_files) {
  TuneFile good;
  good.at(0x1000, {0x60}).at(0x1040, {0x60});
  CHECK(parses(good));
  Tune tune;
  CHECK(!parse_tune(nullptr, 0, tune));
  for (size_t size = 0; size <= 0x7C; size++) {
    CHECK(!parse_tune(good.bytes, size, tune));
  }

  TuneFile f = good;
  f.bytes[0] = 'M';
  CHECK(!parses(f));
  for (unsigned version : {0u, 5u, 0x0102u, 0xFFFFu}) {
    f = good;
    f.set16(4, version);
    CHECK(!parses(f));
  }
  // A data offset inside the header, or past the end of the file.
  for (unsigned offset : {0u, 0x76u, 0x7Bu, 0xBDu, 0xFFFFu}) {
    f = good;
    f.set16(6, offset);
    CHECK(!parses(f));
  }
  for (unsigned songs : {0u, 257u, 0xFFFFu}) {
    f = good;
    f.set16(14, songs);
    CHECK(!parses(f));
  }
  // More data than fits between the load address and $FFFF.
  f = good;
  f.set16(8, 0xFFC0);
  CHECK(!parses(f));
  f.set16(8, 0xFFBF);
  CHECK(parses(f));
  // Compute's Sidplayer data without its player.
  f = good;
  f.set16(0x76, 1);
  CHECK(!parses(f));
  // An embedded load address needs two bytes and then at least one of data.
  f = good;
  f.set16(8, 0);
  f.size = 0x7E;
  CHECK(!parses(f));
  // A start song out of range is not worth rejecting a file for.
  for (unsigned start : {0u, 2u, 0xFFFFu}) {
    f = good;
    f.set16(16, start);
    if (CHECK(parse_tune(f.bytes, f.size, tune))) CHECK_EQ(tune.start, 1);
  }
}

TEST(rsid_rules) {
  TuneFile good(true);
  good.at(0x1000, {0x60});
  CHECK(parses(good));
  TuneFile f = good;
  f.set16(4, 1);  // RSID starts at version 2
  CHECK(!parses(f));
  f = good;
  f.set16(8, 0x1000);
  CHECK(!parses(f));
  f = good;
  f.play(0x1000);
  CHECK(!parses(f));
  f = good;
  f.set16(20, 1);
  CHECK(!parses(f));
  f = good;
  f.set16(0x76, 2);  // BASIC
  CHECK(!parses(f));
  f = good;
  f.set16(10, 0x1001);  // init past the end
  CHECK(!parses(f));
  f = good;
  f.set16(10, 0x0FFF);  // init before the start
  CHECK(!parses(f));
  for (unsigned load : {0x0400u, 0xA000u, 0xD000u, 0xE000u}) {
    TuneFile other(true, static_cast<uint16_t>(load));
    other.at(static_cast<uint16_t>(load), {0x60});
    CHECK(!parses(other));
  }
}

TEST(psid_header_fuzz) {
  // Whatever the header says, an accepted tune must stay inside the file and
  // inside 64 KB.
  test::Random random(4711);
  TuneFile base;
  base.at(0x1000, {0x60}).at(0x1200, {0x60});
  unsigned accepted = 0;
  for (int i = 0; i < 200000; i++) {
    TuneFile &f = base;
    uint8_t saved[0x7E];
    memcpy(saved, f.bytes, sizeof(saved));
    const unsigned changes = 1 + random.below(4);
    for (unsigned n = 0; n < changes; n++) {
      f.bytes[4 + random.below(0x7A)] = random.byte();
    }
    const size_t size = random.below(4) == 0 ? random.below(0x300) : f.size;
    Tune tune;
    if (parse_tune(f.bytes, size, tune)) {
      accepted++;
      const bool ok = tune.data >= f.bytes && tune.length >= 1 &&
                      tune.data + tune.length <= f.bytes + size &&
                      tune.load + tune.length <= 0x10000 && tune.songs >= 1 &&
                      tune.songs <= 256 && tune.start >= 1 &&
                      tune.start <= tune.songs;
      if (!CHECK(ok)) return;
    }
    memcpy(f.bytes, saved, sizeof(saved));
  }
  CHECK(accepted > 10000);
}

TEST(player_takes_no_flash) {
  // A static object that is all zero costs RAM only. One default value that is
  // not zero puts its 64 KB into flash too.
  static Player fresh;
  static Synth fresh_synth;
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&fresh);
  size_t other = 0;
  for (size_t i = 0; i < sizeof(fresh); i++) other += bytes[i] != 0;
  bytes = reinterpret_cast<const uint8_t *>(&fresh_synth);
  for (size_t i = 0; i < sizeof(fresh_synth); i++) other += bytes[i] != 0;
  CHECK_EQ(other, 0);
}

TEST(player_environment) {
  // Init stores the song number, the bank and the PAL flag.
  TuneFile file;
  file.at(0x1000, {0x8D, 0x00, 0x04, 0xA5, 0x01, 0x8D, 0x01, 0x04, 0xAD, 0xA6,
                   0x02, 0x8D, 0x02, 0x04, 0x60});
  file.at(0x1040, {0xA5, 0x01, 0x8D, 0x03, 0x04, 0x60});
  file.set16(14, 9);
  if (!CHECK(begin(file, 7))) return;
  CHECK(run_cycles(40000));
  CHECK_EQ(ram(0x0400), 6);
  CHECK_EQ(ram(0x0401), 0x37);
  CHECK_EQ(ram(0x0402), 1);
  CHECK_EQ(ram(0x0403), 0x37);

  // The same at other addresses. $34 hides the I/O area, where the tune is.
  const struct {
    uint16_t address;
    uint8_t bank;
  } cases[] = {{0xA000, 0x36}, {0xC000, 0x36}, {0xD000, 0x34}, {0xE000, 0x35}};
  for (const auto &c : cases) {
    TuneFile high(false, c.address);
    high.at(c.address, {0xA5, 0x01, 0x8D, 0x01, 0x04, 0x60});
    high.at(static_cast<uint16_t>(c.address + 64), COUNT_CALLS);
    high.clock_and_model(2, 0);
    if (!CHECK(begin(high))) return;
    CHECK(run_cycles(100000));
    CHECK_EQ(ram(0x0401), c.bank);
    CHECK_EQ(ram(0x02A6), 0);
    CHECK(ram16(2) >= 4);
  }
}

TEST(player_call_rates) {
  const uint32_t kSeconds = 20;
  TuneFile file;
  file.at(0x1000, {0x60}).at(0x1040, COUNT_CALLS);

  // One call per PAL frame: 985248 / (312 * 63) = 50.12 Hz.
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kSeconds * kPalClock));
  CHECK_NEAR(ram16(2), 50.12 * kSeconds, 1.1);

  // One per NTSC frame: 1022727 / (263 * 65) = 59.83 Hz.
  file.clock_and_model(2, 0);
  if (!CHECK(begin(file))) return;
  CHECK_EQ(player.clock(), kNtscClock);
  CHECK(run_cycles(kSeconds * kNtscClock));
  CHECK_NEAR(ram16(2), 59.83 * kSeconds, 1.1);

  // CIA timing without setting the timer: the KERNAL's 60 Hz, on both.
  file.cia();
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kSeconds * kNtscClock));
  CHECK_NEAR(ram16(2), 60.0 * kSeconds, 1.1);
  file.clock_and_model(1, 0);
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kSeconds * kPalClock));
  CHECK_NEAR(ram16(2), 59.99 * kSeconds, 1.1);

  // Init sets the timer to $1332, 200 Hz. The new value applies from the next
  // time the timer runs out.
  file.at(0x1000, {0xA9, 0x32, 0x8D, 0x04, 0xDC, 0xA9, 0x13, 0x8D, 0x05, 0xDC,
                   0x60});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kSeconds * kPalClock));
  CHECK_NEAR(ram16(2), 200.5 * kSeconds, 8);
}

TEST(player_own_raster_interrupt) {
  // Play address 0: init points $0314 at a handler, sets line 100 and returns.
  // The handler counts and leaves through $EA31.
  TuneFile file;
  file.play(0);
  file.at(0x1000, {0x78,                                // SEI
                   0xA9, 0x40, 0x8D, 0x14, 0x03,        // $0314 = $1040
                   0xA9, 0x10, 0x8D, 0x15, 0x03,        //
                   0xA9, 0x7F, 0x8D, 0x0D, 0xDC,        // CIA interrupts off
                   0xA9, 0x01, 0x8D, 0x1A, 0xD0,        // raster interrupt on
                   0xA9, 0x64, 0x8D, 0x12, 0xD0,        // line 100
                   0x58, 0x60});                        // CLI, RTS
  file.at(0x1040, {0xEE, 0x19, 0xD0,                    // INC $D019 clears it
                   0xAD, 0x12, 0xD0, 0x85, 0x04,        // line at $04
                   0xE6, 0x02, 0xD0, 0x02, 0xE6, 0x03,  // count
                   0x4C, 0x31, 0xEA});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(2 * kPalClock));
  CHECK_NEAR(ram16(2), 100.2, 1.5);
  CHECK(ram(0x04) >= 100 && ram(0x04) <= 102);
}

TEST(player_own_interrupt_without_kernal) {
  // The handler sits at $FFFE, with the KERNAL switched off, and is driven by
  // CIA 1 timer A at about 100 Hz. Init never returns.
  TuneFile file(true);
  file.at(0x1000, {0x78, 0xA9, 0x35, 0x85, 0x01,        // SEI, $01 = $35
                   0xA9, 0x40, 0x8D, 0xFE, 0xFF,        // $FFFE = $1040
                   0xA9, 0x10, 0x8D, 0xFF, 0xFF,        //
                   0xA9, 0x7C, 0x8D, 0x04, 0xDC,        // timer $267C
                   0xA9, 0x26, 0x8D, 0x05, 0xDC,        //
                   0xA9, 0x11, 0x8D, 0x0E, 0xDC,        // load and start
                   0x58, 0x4C, 0x1F, 0x10});            // CLI, JMP to itself
  file.at(0x1040, {0x48, 0xAD, 0x0D, 0xDC,              // PHA, LDA $DC0D
                   0xE6, 0x02, 0xD0, 0x02, 0xE6, 0x03,  // count
                   0x68, 0x40});                        // PLA, RTI
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(2 * kPalClock));
  CHECK_NEAR(ram16(2), 2 * 985248.0 / 0x267D, 2);
}

TEST(player_nmi_samples) {
  // A play routine as usual, and CIA 2 timer A giving an NMI every 125 cycles
  // through $0318, as sample players do. Each NMI writes the volume.
  TuneFile file;
  file.at(0x1000, {0xA9, 0x80, 0x8D, 0x18, 0x03,        // $0318 = $1080
                   0xA9, 0x10, 0x8D, 0x19, 0x03,        //
                   0xA9, 0x7C, 0x8D, 0x04, 0xDD,        // timer 124
                   0xA9, 0x00, 0x8D, 0x05, 0xDD,        //
                   0xA9, 0x81, 0x8D, 0x0D, 0xDD,        // NMI on
                   0xA9, 0x01, 0x8D, 0x0E, 0xDD, 0x60});
  file.at(0x1040, COUNT_CALLS);
  file.at(0x1080, {0x48, 0xAD, 0x0D, 0xDD,              // PHA, LDA $DD0D
                   0xE6, 0x04, 0xD0, 0x02, 0xE6, 0x05,  // count
                   0xA5, 0x04, 0x29, 0x0F, 0x8D, 0x18, 0xD4, 0x68, 0x40});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kPalClock));
  CHECK_NEAR(ram16(2), 50, 1.5);
  CHECK_NEAR(ram16(4), 985248 / 125.0, 8);
}

TEST(player_chained_timers) {
  // Timer B of CIA 1 counts 10 runs of timer A with a period of 1000 cycles.
  TuneFile file;
  file.play(0);
  file.cia();  // otherwise the raster interrupt is on as well
  file.at(0x1000, {0x78, 0xA9, 0x40, 0x8D, 0x14, 0x03, 0xA9, 0x10, 0x8D, 0x15, 0x03,
                   0xA9, 0xE7, 0x8D, 0x04, 0xDC, 0xA9, 0x03, 0x8D, 0x05, 0xDC,
                   0xA9, 0x09, 0x8D, 0x06, 0xDC, 0xA9, 0x00, 0x8D, 0x07, 0xDC,
                   0xA9, 0x7F, 0x8D, 0x0D, 0xDC, 0xA9, 0x82, 0x8D, 0x0D, 0xDC,
                   0xA9, 0x11, 0x8D, 0x0E, 0xDC, 0xA9, 0x51, 0x8D, 0x0F, 0xDC,
                   0x58, 0x60});
  file.at(0x1040, {0xE6, 0x02, 0xD0, 0x02, 0xE6, 0x03, 0x4C, 0x31, 0xEA});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kPalClock));
  CHECK_NEAR(ram16(2), 98.5, 1.6);
}

TEST(player_chained_timer_follows_a_new_latch) {
  // Timer A starts with a period of 5000 cycles, and timer B waits for its
  // second run. Before the first is over, A gets a period of 100. B then
  // interrupts after 5100 cycles, not after 10000. The init routine stays in a
  // loop, because its end would bring the timers up to date anyway.
  TuneFile file;
  file.play(0);
  file.cia();
  file.at(0x1000, {0x78, 0xA9, 0x50, 0x8D, 0x14, 0x03, 0xA9, 0x10, 0x8D, 0x15, 0x03,
                   0xA9, 0x87, 0x8D, 0x04, 0xDC, 0xA9, 0x13, 0x8D, 0x05, 0xDC,
                   0xA9, 0x01, 0x8D, 0x06, 0xDC, 0xA9, 0x00, 0x8D, 0x07, 0xDC,
                   0xA9, 0x7F, 0x8D, 0x0D, 0xDC, 0xA9, 0x82, 0x8D, 0x0D, 0xDC,
                   0xA9, 0x11, 0x8D, 0x0E, 0xDC, 0xA9, 0x51, 0x8D, 0x0F, 0xDC,
                   0xA9, 0x63, 0x8D, 0x04, 0xDC, 0xA9, 0x00, 0x8D, 0x05, 0xDC,
                   0x58, 0x4C, 0x3E, 0x10});
  file.at(0x1050, {0xA5, 0x02, 0xD0, 0x05,        // only the first time:
                   0xAD, 0x12, 0xD0, 0x85, 0x02,  // the raster line at $02
                   0x4C, 0x31, 0xEA});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(18000));
  CHECK_NEAR(ram(0x02), 5200 / 63.0, 3);
}

TEST(player_chained_timer_read_at_zero) {
  // Timer A runs every 5000 cycles and timer B waits for its second run. Read
  // after the first run, B is at 0 but has not passed it: no flag yet. Read
  // after the second, it has its latch back and the flag is up.
  TuneFile file;
  file.play(0);
  file.cia();
  file.at(0x1000, {0x78, 0xA9, 0x7F, 0x8D, 0x0D, 0xDC,
                   0xA9, 0x87, 0x8D, 0x04, 0xDC, 0xA9, 0x13, 0x8D, 0x05, 0xDC,
                   0xA9, 0x01, 0x8D, 0x06, 0xDC, 0xA9, 0x00, 0x8D, 0x07, 0xDC,
                   0xA9, 0x11, 0x8D, 0x0E, 0xDC, 0xA9, 0x51, 0x8D, 0x0F, 0xDC,
                   0x20, 0x50, 0x10, 0xAD, 0x06, 0xDC, 0x85, 0x02,
                   0xAD, 0x0D, 0xDC, 0x85, 0x03,
                   0x20, 0x50, 0x10, 0xAD, 0x06, 0xDC, 0x85, 0x04,
                   0xAD, 0x0D, 0xDC, 0x85, 0x05, 0x60});
  // Waits about 6400 cycles.
  file.at(0x1050, {0xA2, 0x05, 0xA0, 0x00, 0x88, 0xD0, 0xFD, 0xCA, 0xD0, 0xF8, 0x60});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(18000));
  CHECK_EQ(ram(0x02), 0);
  CHECK_EQ(ram(0x03) & 3, 1);
  CHECK_EQ(ram(0x04), 1);
  CHECK_EQ(ram(0x05) & 3, 3);
}

TEST(player_chained_timer_is_on_time) {
  // Timer B of CIA 1 interrupts after 17 runs of timer A, every 17000 cycles,
  // while the main loop does something that plans the events anew. That often
  // falls between a run of timer A and the moment the engine takes note of it.
  const std::initializer_list<int> loops[] = {
      {0xEA, 0xEA, 0xEA, 0x4C, 0x60, 0x10},        // nothing
      {0xA9, 0x1B, 0x8D, 0x11, 0xD0, 0x4C, 0x60, 0x10},  // writes $D011
      {0xA9, 0x00, 0x8D, 0x12, 0xD0, 0x4C, 0x60, 0x10},  // writes $D012
      {0xAD, 0x0D, 0xDD, 0x4C, 0x60, 0x10},        // reads $DD0D
      {0x8D, 0x04, 0xDD, 0x4C, 0x60, 0x10},        // writes $DD04
  };
  for (const auto &loop : loops) {
    TuneFile file(true);
    file.at(0x1000, {0x78, 0xA9, 0x40, 0x8D, 0x14, 0x03, 0xA9, 0x10, 0x8D, 0x15, 0x03,
                     0xA9, 0x7F, 0x8D, 0x0D, 0xDC,
                     0xA9, 0xE7, 0x8D, 0x04, 0xDC, 0xA9, 0x03, 0x8D, 0x05, 0xDC,
                     0xA9, 0x10, 0x8D, 0x06, 0xDC, 0xA9, 0x00, 0x8D, 0x07, 0xDC,
                     0xA9, 0x82, 0x8D, 0x0D, 0xDC, 0xA9, 0x11, 0x8D, 0x0E, 0xDC,
                     0xA9, 0x51, 0x8D, 0x0F, 0xDC, 0x58, 0x4C, 0x60, 0x10});
    file.at(0x1040, {0xE6, 0x02, 0xD0, 0x02, 0xE6, 0x03,
                     0xAD, 0x0D, 0xDC, 0x4C, 0x81, 0xEA});
    file.at(0x1060, loop);
    if (!CHECK(begin(file))) return;
    unsigned count = 0;
    int last = 0;
    int worst = 0;
    for (int at = 0; at < int(5 * kPalClock); at += 22) {
      if (!CHECK(player.run(22))) return;
      if (ram16(2) == count) continue;
      count = ram16(2);
      const int off = abs(at - last - 17000);
      if (count > 1 && off > worst) worst = off;
      last = at;
    }
    CHECK_NEAR(count, 5 * 985248 / 17000.0, 1.5);
    CHECK(worst <= 44);  // one step of this loop and one instruction
  }
}

TEST(player_one_shot_timer) {
  // Timer A of CIA 1 in one-shot mode interrupts once, stops, and shows its
  // latch again.
  TuneFile file;
  file.play(0);
  file.cia();
  file.at(0x1000, {0x78, 0xA9, 0x40, 0x8D, 0x14, 0x03, 0xA9, 0x10, 0x8D, 0x15, 0x03,
                   0xA9, 0x34, 0x8D, 0x04, 0xDC, 0xA9, 0x12, 0x8D, 0x05, 0xDC,
                   0xA9, 0x19, 0x8D, 0x0E, 0xDC, 0x58, 0x60});
  file.at(0x1040, {0xE6, 0x02, 0xAD, 0x0E, 0xDC, 0x85, 0x03, 0xAD, 0x04, 0xDC,
                   0x85, 0x04, 0xAD, 0x05, 0xDC, 0x85, 0x05, 0x4C, 0x31, 0xEA});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(0x1000));
  CHECK_EQ(ram(0x02), 0);
  CHECK(run_cycles(kPalClock));
  CHECK_EQ(ram(0x02), 1);
  CHECK_EQ(ram(0x03) & 1, 0);
  CHECK_EQ(ram16(0x04), 0x1234);
}

TEST(player_rsid_raster_line) {
  // An RSID that switches the raster interrupt on without setting a line gets
  // it on line 311, where the KERNAL leaves it.
  TuneFile file(true);
  file.at(0x1000, {0x78, 0xA9, 0x40, 0x8D, 0x14, 0x03, 0xA9, 0x10, 0x8D, 0x15, 0x03,
                   0xA9, 0x7F, 0x8D, 0x0D, 0xDC, 0xA9, 0x01, 0x8D, 0x1A, 0xD0,
                   0x58, 0x60});
  file.at(0x1040, {0xAD, 0x12, 0xD0, 0xAE, 0x11, 0xD0, 0x85, 0x02, 0x86, 0x03,
                   0xEE, 0x19, 0xD0, 0xE6, 0x04, 0x4C, 0x31, 0xEA});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(kPalClock));
  CHECK_NEAR(ram(0x04), 50, 1.5);
  CHECK_EQ(ram(0x02), 311 & 0xFF);
  CHECK_EQ(ram(0x03) & 0x80, 0x80);
}

namespace {

// Runs a tune and gives its cost per sample, as work and not as time: what one
// sample costs is mostly the number of times the SID is clocked.
struct Cost {
  double steps;    // SID clocks a sample
  double events;   // timer and raster updates a sample
  unsigned burst;  // most SID clocks in 64 samples
  uint32_t rounded;
  bool ended;
};
Cost cost_of_running(int samples) {
  player.run(22);  // init starts here, and the counters with it
  C64::Work start = player.c64().work();
  C64::Work last = start;
  Cost cost = {};
  for (int i = 1; i <= samples && !cost.ended; i++) {
    cost.ended = !player.run(22);
    if (i % 64 != 0) continue;
    const C64::Work now = player.c64().work();
    const unsigned steps = now.sid_steps - last.sid_steps;
    if (steps > cost.burst) cost.burst = steps;
    last = now;
  }
  const C64::Work end = player.c64().work();
  cost.steps = double(end.sid_steps - start.sid_steps) / samples;
  cost.events = double(end.events - start.events) / samples;
  cost.rounded = end.rounded - start.rounded;
  return cost;
}

}  // namespace

TEST(player_cost_has_a_limit) {
  // Tunes made to cost as much as they can. Without limits these took up to 2.9
  // SID clocks and 20 events for each sample.
  const std::initializer_list<int> all_timers_at_zero = {
      0xA9, 0x00, 0x8D, 0x04, 0xDC, 0x8D, 0x05, 0xDC, 0x8D, 0x06, 0xDC, 0x8D, 0x07, 0xDC,
      0x8D, 0x04, 0xDD, 0x8D, 0x05, 0xDD, 0x8D, 0x06, 0xDD, 0x8D, 0x07, 0xDD,
      0xA9, 0x11, 0x8D, 0x0E, 0xDC, 0x8D, 0x0F, 0xDC, 0x8D, 0x0E, 0xDD, 0x8D, 0x0F, 0xDD,
      0x60};
  const std::initializer_list<int> just_return = {0x60};
  const struct {
    const char *name;
    std::initializer_list<int> init;
    std::initializer_list<int> play;
    bool own;    // play address 0
    bool cia;
    bool rounds; // asks for more than it gets
  } tunes[] = {
      {"timers at 0, idle", all_timers_at_zero, just_return, true, true, false},
      {"timers at 0, play returns", all_timers_at_zero, just_return, false, true, false},
      {"timers at 0, SID loop", all_timers_at_zero,
       {0xAD, 0x1B, 0xD4, 0x8D, 0x18, 0xD4, 0x4C, 0x80, 0x10}, false, true, true},
      {"STA $D418", just_return, {0x8D, 0x18, 0xD4, 0x4C, 0x80, 0x10}, false, false, true},
      {"LDA $D41B", just_return,
       {0xAD, 0x1B, 0xD4, 0xEE, 0x18, 0x04, 0xAD, 0x1B, 0xD4, 0xAD, 0x1B, 0xD4, 0xAD, 0x1B,
        0xD4, 0x8D, 0x00, 0xD4, 0x4C, 0x80, 0x10}, false, false, true},
      {"DEC $D416", just_return, {0xCE, 0x16, 0xD4, 0x4C, 0x80, 0x10}, false, false, true},
      {"LDA $DC0D", just_return,
       {0xAD, 0x0D, 0xDC, 0xAD, 0x0D, 0xDC, 0xAD, 0x0D, 0xDC, 0xEE, 0x00, 0xD4, 0x4C, 0x80,
        0x10}, false, false, true},
      // An NMI for every run of a timer with a period of 1.
      {"NMI storm", {0xA9, 0x80, 0x8D, 0x18, 0x03, 0xA9, 0x10, 0x8D, 0x19, 0x03, 0xA9, 0x00,
                     0x8D, 0x04, 0xDD, 0x8D, 0x05, 0xDD, 0xA9, 0x81, 0x8D, 0x0D, 0xDD, 0xA9,
                     0x11, 0x8D, 0x0E, 0xDD, 0x60},
       {0x2C, 0x0D, 0xDD, 0x40}, true, true, false},
  };
  for (const auto &tune : tunes) {
    for (uint8_t model : {CHIP_6581, CHIP_8580}) {
      TuneFile file;
      file.at(0x1000, tune.init).at(0x1080, tune.play);
      file.play(tune.own ? 0 : 0x1080);
      if (tune.cia) file.cia();
      if (!CHECK(begin(file, 1, model))) return;
      const Cost cost = cost_of_running(50000);
      bool ok = CHECK(!cost.ended);
      ok = CHECK(cost.steps <= 1.001 + C64::kExactPer64Samples / 64.0) && ok;
      ok = CHECK(cost.events <= 3.3) && ok;
      ok = CHECK(cost.burst <= 64 + C64::kExactPer64Samples + 32) && ok;
      ok = CHECK_EQ(cost.rounded != 0, tune.rounds) && ok;
      if (!ok) {
        printf("    %s: %.2f SID clocks and %.2f events a sample, %u clocks in 64 "
               "samples, %u rounded\n",
               tune.name, cost.steps, cost.events, cost.burst, unsigned(cost.rounded));
      }
    }
  }
}

TEST(player_real_rates_stay_exact) {
  // What real tunes do must stay inside the limit, to the cycle.
  // A play routine that writes all 25 registers as fast as the CPU can:
  // LDX #24, LDA $1100,X, STA $D400,X, DEX, BPL, RTS.
  const std::initializer_list<int> dump = {0xA2, 0x18, 0xBD, 0x00, 0x11, 0x9D, 0x00, 0xD4,
                                           0xCA, 0x10, 0xF7, 0x60};
  // 16 calls a frame.
  TuneFile fast;
  fast.cia();
  fast.at(0x1000, {0xA9, 0xCB, 0x8D, 0x04, 0xDC, 0xA9, 0x04, 0x8D, 0x05, 0xDC, 0x60});
  fast.at(0x1040, dump).at(0x1118, {0x0F});
  if (!CHECK(begin(fast))) return;
  CHECK(run_cycles(22000));
  const uint32_t before = player.c64().sid_writes();
  Cost cost = cost_of_running(44784);  // a second
  CHECK_NEAR(player.c64().sid_writes() - before, 802 * 25, 100);
  CHECK_EQ(cost.rounded, 0);

  // Samples at 15.6 kHz, one for each raster line, with a play routine as well.
  TuneFile samples;
  samples.at(0x1000, {0xA9, 0x80, 0x8D, 0x18, 0x03, 0xA9, 0x10, 0x8D, 0x19, 0x03,
                      0xA9, 0x3E, 0x8D, 0x04, 0xDD, 0xA9, 0x00, 0x8D, 0x05, 0xDD,
                      0xA9, 0x81, 0x8D, 0x0D, 0xDD, 0xA9, 0x11, 0x8D, 0x0E, 0xDD, 0x60});
  samples.at(0x1040, dump).at(0x1118, {0x0F});
  samples.at(0x1080, {0x48, 0xE6, 0x02, 0xA5, 0x02, 0x29, 0x0F, 0x8D, 0x18, 0xD4,
                      0xAD, 0x0D, 0xDD, 0x68, 0x40});
  if (!CHECK(begin(samples))) return;
  CHECK(run_cycles(22000));
  const uint32_t start = player.c64().sid_writes();
  cost = cost_of_running(44784);
  CHECK_NEAR(player.c64().sid_writes() - start, 15639 + 50 * 25, 60);
  CHECK_EQ(cost.rounded, 0);
}

TEST(player_pulse_width_samples) {
  // Samples played with the pulse width take three writes each: test bit, width,
  // pulse. They are exact up to a third of the limit, 7.4 kHz here. Above that
  // every write still arrives, and the tune does not cost more than the limit.
  for (int period : {141, 124, 90}) {  // 7.0, 7.9 and 10.9 kHz
    TuneFile file;
    file.at(0x1000, {0xA9, 0x80, 0x8D, 0x18, 0x03, 0xA9, 0x10, 0x8D, 0x19, 0x03,
                     0xA9, period - 1, 0x8D, 0x04, 0xDD, 0xA9, 0x00, 0x8D, 0x05, 0xDD,
                     0xA9, 0x81, 0x8D, 0x0D, 0xDD, 0xA9, 0x11, 0x8D, 0x0E, 0xDD, 0x60});
    file.at(0x1040, {0x60});
    file.at(0x1080, {0x48, 0x8A, 0x48, 0xE6, 0x02, 0xA5, 0x02,
                     0xA2, 0x49, 0x8E, 0x04, 0xD4, 0x8D, 0x02, 0xD4,
                     0xA2, 0x41, 0x8E, 0x04, 0xD4,
                     0xAD, 0x0D, 0xDD, 0x68, 0xAA, 0x68, 0x40});
    if (!CHECK(begin(file))) return;
    CHECK(run_cycles(22000));
    const uint32_t before = player.c64().sid_writes();
    const int kSamples = 44784;  // a second
    const Cost cost = cost_of_running(kSamples);
    const double writes = 3 * 985248.0 / period;
    const double limit = kSamples * C64::kExactPer64Samples / 64.0;
    CHECK_NEAR(player.c64().sid_writes() - before, writes, 6);
    if (writes < limit) {
      CHECK_EQ(cost.rounded, 0);
    } else {
      CHECK_NEAR(cost.rounded, writes - limit, 40);
    }
    CHECK(cost.steps <= 1.001 + C64::kExactPer64Samples / 64.0);
  }
}

TEST(player_chip_detection) {
  // The usual test: start voice 3 at full speed and read OSC3 four cycles
  // later. A 6581 gives 3, an 8580 gives 2, at any point within a sample.
  for (uint8_t model : {CHIP_6581, CHIP_8580}) {
    for (int delay = 0; delay < 11; delay++) {
      TuneFile file;
      uint16_t at = 0x1000;
      for (int i = 0; i < delay; i++, at++) file.at(at, {0xEA});
      file.at(at, {0xA9, 0x08, 0x8D, 0x12, 0xD4,              // test bit
                   0xA9, 0xFF, 0x8D, 0x0E, 0xD4, 0x8D, 0x0F, 0xD4,
                   0xA9, 0x20, 0x8D, 0x12, 0xD4,              // saw
                   0xAD, 0x1B, 0xD4, 0x85, 0x02, 0x60});
      file.at(0x1060, {0x60});
      file.play(0x1060);
      if (!CHECK(begin(file, 1, model))) return;
      CHECK(run_cycles(2000));
      CHECK_EQ(ram(0x02), model == CHIP_6581 ? 3 : 2);
    }
  }
}

TEST(player_second_sid_is_ignored) {
  TuneFile file;
  file.set16(4, 3);
  file.bytes[0x7A] = 0x42;  // a second SID at $D420
  file.at(0x1000, {0xA9, 0x11, 0x8D, 0x01, 0xD4, 0xA9, 0x22, 0x8D, 0x21, 0xD4,
                   0xA9, 0x33, 0x8D, 0x42, 0xD4, 0x60});
  file.at(0x1040, {0x60});
  if (!CHECK(begin(file))) return;
  CHECK(run_cycles(2000));
  CHECK_EQ(sid.regs()[1], 0x11);  // $D421 did not land on $D401
  CHECK_EQ(sid.regs()[2], 0x33);  // but $D442 is a mirror of $D402
}

TEST(player_broken_tunes_end) {
  // JAM, BRK into nothing, and a play routine that never returns.
  TuneFile jam;
  jam.at(0x1000, {0x60}).at(0x1040, {0x02});
  if (!CHECK(begin(jam))) return;
  CHECK(!run_cycles(100000));

  TuneFile brk;
  brk.at(0x1000, {0x60}).at(0x1040, {0x4C, 0x00, 0x30});
  if (!CHECK(begin(brk))) return;
  CHECK(!run_cycles(100000));

  TuneFile loop;
  loop.at(0x1000, {0x60}).at(0x1040, {0x4C, 0x40, 0x10});
  if (!CHECK(begin(loop))) return;
  CHECK(run_cycles(2 * kPalClock));
  CHECK(!run_cycles(2 * kPalClock));

  // One that loops but keeps playing is left alone.
  TuneFile busy;
  busy.at(0x1000, {0x60});
  busy.at(0x1040, {0xEE, 0x00, 0x04, 0x8D, 0x18, 0xD4, 0x4C, 0x40, 0x10});
  if (!CHECK(begin(busy))) return;
  CHECK(run_cycles(5 * kPalClock));
}

TEST(player_random_code) {
  // Random bytes as code: whatever they do, run() comes back and memory stays
  // intact. The assertions and the overflow trap of the test build look on.
  test::Random random(77);
  static TuneFile file;
  unsigned crashed = 0;
  for (int round = 0; round < 60; round++) {
    file = TuneFile(round % 2 == 0, 0x1000);
    if (round % 2 != 0 && round % 3 == 0) file.play(0);
    const size_t from = TuneFile::kHeader + (round % 2 == 0 ? 2 : 0);
    for (size_t i = from; i < from + 0xC000; i++) file.bytes[i] = random.byte();
    // Half of the rounds cannot jam at once: init is a busy loop of writes to
    // the I/O area with random values.
    if (round % 4 < 2) {
      file.at(0x1000, {0xAD, 0x00, 0x20, 0x9D, 0x00, 0xD0, 0x9D, 0x00, 0xDC, 0x9D,
                       0x00, 0xDD, 0xEE, 0x01, 0x10, 0xE8, 0x58, 0xD0, 0xED, 0x60});
    }
    file.size = from + 0xC000;
    if (!CHECK(begin(file))) return;
    if (!run_cycles(kPalClock / 2)) crashed++;
  }
  CHECK(crashed > 0 && crashed < 60);
}
