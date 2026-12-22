/*
 * File: test_sid.cpp
 * Description: Tests for the changes to reSID: the fast filter path against
 *   clocking it one cycle at a time, its stability on every model and curve,
 *   the short cuts of the envelope against the loop they skip, and the helpers
 *   added for the engine.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <complex>
#include <initializer_list>

#include "sid_chip.h"
#include "test.h"

using namespace qsid;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kStep = 22;  // cycles per sample

// reSID's filter with its state opened up.
struct OpenFilter : Filter {
  OpenFilter() { distortionStrength = 0; }
  int w0_fast() const { return w0_ceil_dt; }
  int w0_one() const { return w0_ceil_1; }
  int div_q() const { return _1024_div_Q; }
  int hp() const { return Vhp; }
  int bp() const { return Vbp; }
  int lp() const { return Vlp; }
  void set_fc(int fc_value) {
    writeFC_LO(static_cast<reg8>(fc_value & 7));
    writeFC_HI(static_cast<reg8>(fc_value >> 3));
  }
  // The cutoff frequency at a 1 MHz clock.
  double hertz() const { return w0_one() / (2 * kPi * 1.048576); }
};
struct OpenSid : SID16 {
  int voice_out(int v) { return voice[v].output(); }
};

// The filter clocked one cycle at a time, with the equations of reSID's own
// one-cycle Filter::clock(). That one multiplies in 32 bits and overflows on
// loud signals, so this copy uses 64. The first test ties the two together.
struct OneCycle {
  int64_t hp = 0, bp = 0, lp = 0;
  void clock(int64_t in, int w0, int div_q) {
    const int64_t dbp = w0 * hp >> 20;
    const int64_t dlp = w0 * bp >> 20;
    bp -= dbp;
    lp -= dlp;
    hp = (bp * div_q >> 10) - lp - in;
  }
};

// Sum of the outputs that the mode bits select.
template <class T>
int64_t mixed(T hp, T bp, T lp, int mode) {
  return ((mode & 1) != 0 ? lp : 0) + ((mode & 2) != 0 ? bp : 0) +
         ((mode & 4) != 0 ? hp : 0);
}

// The cutoff tables are shared by all filters, so a SidChip loads them.
// Curve -1 is the 8580.
void use_curve(SidChip &chip, OpenFilter &filter, int curve) {
  if (curve >= 0) chip.set_curve(static_cast<uint8_t>(curve));
  filter.set_chip_model(curve >= 0 ? MOS6581 : MOS8580);
}

double db(double ratio) { return 20 * log10(ratio); }

SidChip chip;

}  // namespace

TEST(filter_reference_is_resids_one_cycle_clock) {
  chip.init();
  OpenFilter filter;
  use_curve(chip, filter, -1);
  test::Random random(5);
  for (int res = 0; res < 16; res += 5) {
    filter.reset();
    filter.writeRES_FILT(static_cast<reg8>(res << 4 | 1));
    OneCycle reference;
    for (int i = 0; i < 20000; i++) {
      if (i % 500 == 0) filter.set_fc(static_cast<int>(random.below(2048)));
      const int in = static_cast<int>(random.below(2000)) - 1000;
      filter.clock(in * 128, 0, 0, 0);
      reference.clock(in, filter.w0_one(), filter.div_q());
      if (!CHECK(filter.hp() == reference.hp && filter.bp() == reference.bp &&
                 filter.lp() == reference.lp)) {
        return;
      }
    }
  }
}

// Gain of the fast path, of one-cycle steps and of an ideal filter for a sine
// wave, in the order low, band and high pass. Only the test frequency counts,
// so the images that come from holding the input for a sample do not.
struct Gains {
  double fast[3];
  double slow[3];
  double ideal[3];
};

Gains measure_gains(OpenFilter &filter, double hertz) {
  using Complex = std::complex<double>;
  OneCycle reference;
  Complex in_sum = 0;
  Complex fast_sum[3] = {};
  Complex slow_sum[3] = {};
  for (int i = 0; i < 8000; i++) {
    const double phase = 2 * kPi * hertz * 1e-6 * kStep * i;
    const int in = static_cast<int>(3000 * sin(phase));
    filter.clock(kStep, in * 128, 0, 0, 0);
    for (int c = 0; c < kStep; c++) {
      reference.clock(in, filter.w0_one(), filter.div_q());
    }
    if (i < 2000) continue;
    const Complex turn(cos(phase), -sin(phase));
    const int fast[3] = {filter.lp(), filter.bp(), filter.hp()};
    const int64_t slow[3] = {reference.lp, reference.bp, reference.hp};
    in_sum += turn * double(in);
    for (int n = 0; n < 3; n++) {
      fast_sum[n] += turn * double(fast[n]);
      slow_sum[n] += turn * double(slow[n]);
    }
  }
  const Complex s(0, hertz / filter.hertz());
  const Complex below = s * s + s * (filter.div_q() / 1024.0) + 1.0;
  const Complex ideal[3] = {1.0 / below, s / below, s * s / below};
  Gains gains;
  for (int n = 0; n < 3; n++) {
    gains.fast[n] = std::abs(fast_sum[n] / in_sum);
    gains.slow[n] = std::abs(slow_sum[n] / in_sum);
    gains.ideal[n] = std::abs(ideal[n]);
  }
  return gains;
}

TEST(filter_fast_path_matches_one_cycle_steps) {
  // Tones at half, once and twice the cutoff, for cutoffs over the whole range.
  chip.init();
  const double kBands[] = {2000, 4000, 8000, 12100, 16100};
  // The most the two may be apart, and the fast path from the ideal, in dB.
  // These are the measured values in the README of third_party/resid16, rounded
  // up. One-cycle steps are the less exact ones: they round small products away,
  // and here each sample holds still for 22 of them, which bends the high pass.
  const double kApart[] = {5, 4, 13, 7, 7};
  const double kOff[] = {0.6, 1.0, 2.1, 2.5, 8.5};
  for (int res : {0, 15}) {
    double apart[5] = {};
    double fast_off[5] = {};
    double slow_off[5] = {};
    for (int curve : {-1, 0, 5, 12}) {
      OpenFilter filter;
      use_curve(chip, filter, curve);
      for (int fc = 64; fc < 2048; fc += 64) {
        filter.set_fc(fc);
        const double cutoff = filter.hertz();
        int band = 0;
        while (cutoff > kBands[band]) band++;
        for (double ratio : {0.5, 1.0, 2.0}) {
          const double hertz = cutoff * ratio;
          if (hertz < 100 || hertz > 16000) continue;
          filter.reset();
          filter.writeRES_FILT(static_cast<reg8>(res << 4 | 1));
          filter.set_fc(fc);
          const Gains gains = measure_gains(filter, hertz);
          for (int n = 0; n < 3; n++) {
            const double a = fabs(db(gains.fast[n] / gains.slow[n]));
            const double f = fabs(db(gains.fast[n] / gains.ideal[n]));
            const double s = fabs(db(gains.slow[n] / gains.ideal[n]));
            if (a > apart[band]) apart[band] = a;
            if (f > fast_off[band]) fast_off[band] = f;
            if (s > slow_off[band]) slow_off[band] = s;
          }
        }
      }
    }
    for (int band = 0; band < 5; band++) {
      printf("  note: resonance %2d, cutoff to %5.0f Hz: %.1f dB apart; from the "
             "ideal: fast %.1f, one-cycle %.1f\n",
             res, kBands[band], apart[band], fast_off[band], slow_off[band]);
      CHECK(apart[band] <= kApart[band]);
      CHECK(fast_off[band] <= kOff[band]);
      CHECK(fast_off[band] <= slow_off[band] + 1.5);
    }
  }
}

TEST(filter_is_stable_at_the_highest_cutoff) {
  // Every model and curve, with all voices at full level through the filter.
  // Their third, fifth and seventh harmonics fall on the cutoff together, which
  // is the worst case for the resonance. All seven modes are judged at once,
  // since the mode only chooses which of the three outputs are mixed.
  //
  // The output of the chip clips here, at volume 15.
  const int64_t kClip = 24466;
  chip.init();
  double worst_loudest = -100;
  int64_t worst_rest = 0;
  for (int curve = -1; curve < kFilterCurves; curve++) {
    for (int res : {0, 15}) {
      OpenSid sid;
      sid.set_chip_model(curve >= 0 ? MOS6581 : MOS8580);
      sid.reset();
      sid.startFresh();
      OpenFilter filter;
      use_curve(chip, filter, curve);
      filter.writeRES_FILT(static_cast<reg8>(res << 4 | 7));
      filter.set_fc(2047);
      for (int v = 0; v < 3; v++) {
        const int harmonic = 3 + 2 * v;
        double freq = filter.hertz() / harmonic * 16.777216;
        while (freq > 65535) freq /= 3;
        const int reg = v * 7;
        sid.write(static_cast<reg8>(reg), static_cast<reg8>(static_cast<int>(freq) & 255));
        sid.write(static_cast<reg8>(reg + 1), static_cast<reg8>(static_cast<int>(freq) >> 8));
        sid.write(static_cast<reg8>(reg + 3), 8);
        sid.write(static_cast<reg8>(reg + 6), 0xF0);
        sid.write(static_cast<reg8>(reg + 4), 0x41);
      }
      OneCycle reference;
      int64_t fast_peak[8] = {};
      int64_t slow_peak[8] = {};
      int64_t low[8] = {};
      int64_t high[8] = {};
      const int second = 1000000 / kStep;
      const int held = 3 * second;
      const int rest = held + second;
      bool bounded = true;
      for (int i = 0; i < rest + second / 10 && bounded; i++) {
        if (i == held) {
          for (int v = 0; v < 3; v++) {
            sid.write(static_cast<reg8>(v * 7 + 4), 0x40);
          }
        }
        sid.clock(kStep);
        const int a = sid.voice_out(0);
        const int b = sid.voice_out(1);
        const int c = sid.voice_out(2);
        filter.clock(kStep, a, b, c, 0);
        for (int n = 0; n < kStep; n++) {
          reference.clock((a + b + c) >> 7, filter.w0_one(), filter.div_q());
        }
        for (int mode = 1; mode < 8; mode++) {
          const int64_t fast =
              mixed<int64_t>(filter.hp(), filter.bp(), filter.lp(), mode);
          const int64_t slow =
              mixed<int64_t>(reference.hp, reference.bp, reference.lp, mode);
          if (llabs(fast) > 200000) bounded = false;
          if (i < held) {
            if (llabs(fast) > fast_peak[mode]) fast_peak[mode] = llabs(fast);
            if (llabs(slow) > slow_peak[mode]) slow_peak[mode] = llabs(slow);
          } else if (i == rest) {
            low[mode] = high[mode] = fast;
          } else if (i > rest) {
            if (fast < low[mode]) low[mode] = fast;
            if (fast > high[mode]) high[mode] = fast;
          }
        }
      }
      if (!CHECK(bounded)) {
        printf("    curve %d resonance %d runs away\n", curve, res);
        continue;
      }
      int64_t fast_loudest = 0;
      int64_t slow_loudest = 0;
      for (int mode = 1; mode < 8; mode++) {
        if (fast_peak[mode] > fast_loudest) fast_loudest = fast_peak[mode];
        if (slow_peak[mode] > slow_loudest) slow_loudest = slow_peak[mode];
        // One-cycle steps lose up to 4 dB around the highest cutoffs, so the
        // fast path may clip where they come within 3 dB of it.
        if (!CHECK(fast_peak[mode] <= kClip || slow_peak[mode] * 141 > kClip * 100)) {
          printf("    curve %d resonance %d mode %d clips at %d, stock gives %d\n",
                 curve, res, mode, static_cast<int>(fast_peak[mode]),
                 static_cast<int>(slow_peak[mode]));
        }
        if (high[mode] - low[mode] > worst_rest) worst_rest = high[mode] - low[mode];
      }
      const double loudest = db(double(fast_loudest) / double(slow_loudest));
      if (loudest > worst_loudest) worst_loudest = loudest;
    }
  }
  printf("  note: loudest mode at most %.2f dB over one-cycle steps, ripple at "
         "rest %d\n",
         worst_loudest, static_cast<int>(worst_rest));
  CHECK(worst_loudest <= 2.5);
  // One voice swings over about 8000 steps, so this is 72 dB below it.
  CHECK(worst_rest <= 2);
}

TEST(filter_cutoff_moves_the_sound_over_its_whole_range) {
  // The bug this guards against: every cutoff above a third of the range gave
  // the same sound. Noise through the low pass must keep getting louder.
  chip.init();
  for (uint8_t model : {CHIP_6581, CHIP_8580}) {
    chip.set_model(model);
    double last = 1;
    const int top = model == CHIP_6581 ? 1300 : 1900;
    for (int fc = 500; fc <= top; fc += 200) {
      chip.reset(0x1F);
      chip.write(0x01, 0xFF);
      chip.write(0x06, 0xF0);
      chip.write(0x15, static_cast<uint8_t>(fc & 7));
      chip.write(0x16, static_cast<uint8_t>(fc >> 3));
      chip.write(0x17, 0x01);
      chip.write(0x04, 0x81);
      double sum = 0;
      for (int i = 0; i < 44000; i++) {
        chip.clock(kStep);
        const double out = chip.output();
        if (i >= 4000) sum += out * out;
      }
      const double level = sqrt(sum / 40000);
      if (!CHECK(level > last * 1.01)) {
        printf("    model %d, cutoff %d: %.0f after %.0f\n", model, fc, level, last);
      }
      last = level;
    }
  }
}

TEST(sid_prepared_attack_starts_at_once) {
  // Whatever the envelope did before, a prepared attack of 2 ms is done after
  // 3 ms. Without it the rate counter may first have to run round, 33 ms.
  chip.init();
  test::Random random(33);
  for (int i = 0; i < 300; i++) {
    chip.write(0x05, random.byte());
    chip.write(0x06, random.byte());
    chip.write(0x04, 0x41);
    const int on = static_cast<int>(random.below(4000));
    for (int n = 0; n < on; n++) chip.clock(kStep);
    if (random.below(2) == 0) chip.write(0x04, 0x40);
    const int off = static_cast<int>(random.below(2000));
    for (int n = 0; n < off; n++) chip.clock(kStep);

    chip.write(0x04, 0x40);
    chip.write(0x05, 0x0F);
    chip.write(0x06, 0xF0);
    chip.prepare_attack(0);
    chip.write(0x04, 0x41);
    for (int n = 0; n < 3 * 985 / kStep; n++) chip.clock(kStep);
    if (!CHECK(chip.envelope(0) >= 0xFE)) return;
  }
}

TEST(sid_reset_is_silent) {
  // After a reset nothing may be left to hear, not even a thump.
  chip.init();
  for (uint8_t model : {CHIP_6581, CHIP_8580}) {
    chip.set_model(model);
    chip.write(0x01, 0x20);
    chip.write(0x06, 0xFF);
    chip.write(0x17, 0xF1);
    chip.write(0x18, 0x1F);
    chip.write(0x04, 0x21);
    for (int n = 0; n < 5000; n++) chip.clock(kStep);
    chip.reset(15);
    int peak = 0;
    for (int n = 0; n < 20000; n++) {
      chip.clock(kStep);
      const int out = abs(chip.output());
      if (out > peak) peak = out;
    }
    if (!CHECK(peak <= 2)) printf("    model %d peak %d\n", model, peak);
    CHECK_EQ(chip.envelope(0), 0);
  }
}

TEST(sid_mute_keeps_the_registers) {
  chip.init();
  chip.write(0x06, 0xF0);
  chip.write(0x04, 0x21);
  chip.set_mute(1);
  CHECK_EQ(chip.regs()[4], 0x21);
  CHECK(!chip.waveform_on(0));
  chip.write(0x04, 0x41);  // the tune goes on writing
  CHECK(!chip.waveform_on(0));
  chip.set_mute(0);
  CHECK(chip.waveform_on(0));
  CHECK_EQ(chip.regs()[4], 0x41);
}

namespace {

// reSID's envelope with its state opened up, and clock(delta_t) as it is without
// the short cuts of QuantumSID: the loop of reSID 0.16 as SIDKick-pico has it.
struct OpenEnvelope : EnvelopeGenerator {
  void slow_clock(cycle_count delta_t) {
    if (state_pipeline) {
      if (next_state == ATTACK) {
        state = ATTACK;
        hold_zero = 0;
        rate_period = rate_counter_period[attack];
      } else if (next_state == RELEASE) {
        state = RELEASE;
        rate_period = rate_counter_period[release];
      } else if (next_state == FREEZED) {
        hold_zero = 1;
      }
      state_pipeline = 0;
    }
    int rate_step = rate_period - rate_counter;
    if (rate_step <= 0) rate_step += 0x7fff;
    int rc = rate_counter;
    int dt = delta_t;
    while (dt) {
      env3 = envelope_counter;
      if (dt < rate_step) {
        rc += dt;
        if (rc & 0x8000) ++rc &= 0x7fff;
        rate_counter = rc;
        return;
      }
      rc = 0;
      dt -= rate_step;
      if (state == ATTACK || ++exponential_counter == exponential_counter_period) {
        exponential_counter = 0;
        if (hold_zero) {
          rate_step = rate_period;
          continue;
        }
        switch (state) {
          case ATTACK:
            ++envelope_counter &= 0xff;
            if (envelope_counter == 0xff) {
              state = DECAY_SUSTAIN;
              rate_period = rate_counter_period[decay];
            }
            break;
          case DECAY_SUSTAIN:
            if (envelope_counter != sustain_level[sustain]) --envelope_counter;
            break;
          case RELEASE:
            --envelope_counter &= 0xff;
            break;
          case FREEZED:
            break;
        }
        set_exponential_counter();
        if (new_exponential_counter_period > 0) {
          exponential_counter_period = new_exponential_counter_period;
          new_exponential_counter_period = 0;
          if (next_state == FREEZED) hold_zero = 1;
        }
      }
      rate_step = rate_period;
    }
    rate_counter = rc;
  }

  bool same(const OpenEnvelope &o) const {
    return rate_counter == o.rate_counter && rate_period == o.rate_period &&
           exponential_counter == o.exponential_counter &&
           exponential_counter_period == o.exponential_counter_period &&
           new_exponential_counter_period == o.new_exponential_counter_period &&
           envelope_counter == o.envelope_counter && env3 == o.env3 &&
           envelope_pipeline == o.envelope_pipeline &&
           exponential_pipeline == o.exponential_pipeline &&
           state_pipeline == o.state_pipeline && hold_zero == o.hold_zero &&
           reset_rate_counter == o.reset_rate_counter && attack == o.attack &&
           decay == o.decay && sustain == o.sustain && release == o.release &&
           gate == o.gate && state == o.state && next_state == o.next_state;
  }
  void print(const char *name) const {
    printf("    %s: rate %d of %d, exp %d of %d, new %d, env %d, env3 %d, pipe %d, "
           "hold %d, sustain %d, state %d, next %d\n",
           name, static_cast<int>(rate_counter), static_cast<int>(rate_period),
           static_cast<int>(exponential_counter),
           static_cast<int>(exponential_counter_period),
           static_cast<int>(new_exponential_counter_period),
           static_cast<int>(envelope_counter), static_cast<int>(env3), state_pipeline,
           static_cast<int>(hold_zero), static_cast<int>(sustain), state, next_state);
  }

  // Any state, also those that no tune can reach. The level, the sustain level,
  // the state and the pending freeze come from outside, so that every
  // combination of them has its turn.
  void scramble(test::Random &random, int level, int sustain_now, int state_now,
                bool freeze) {
    static const reg8 periods[] = {1, 2, 4, 8, 16, 30};
    attack = random.below(16);
    decay = random.below(16);
    sustain = static_cast<reg4>(sustain_now);
    release = random.below(16);
    gate = random.below(2);
    envelope_counter = static_cast<reg8>(level);
    env3 = random.byte();
    state = static_cast<State>(state_now);
    next_state = freeze ? FREEZED : static_cast<State>(random.below(3));
    state_pipeline = random.below(4) == 0 ? static_cast<int>(1 + random.below(2)) : 0;
    hold_zero = random.below(3) == 0;
    rate_period = rate_counter_period[random.below(16)];
    // Often close under the period or the wrap at 0x7fff, or on them.
    const reg16 back = random.below(40);
    switch (random.below(4)) {
      case 0: rate_counter = random.below(0x8000); break;
      case 1: rate_counter = rate_period > back ? rate_period - back : 0; break;
      case 2: rate_counter = 0x7fff - back; break;
      default: rate_counter = random.below(rate_period + 1); break;
    }
    exponential_counter_period = periods[random.below(6)];
    // Above the period when it has just become shorter.
    exponential_counter = random.below(4) == 0 ? random.below(31)
                                               : random.below(exponential_counter_period);
    new_exponential_counter_period = random.below(6) == 0 ? periods[random.below(6)] : 0;
    envelope_pipeline = random.below(3);
    exponential_pipeline = random.below(3);
    reset_rate_counter = random.below(2);
  }

  // Cycles for a call: like the engine's, on and next to an envelope step, some
  // steps at once, or long.
  int cycles(test::Random &random) const {
    int step = static_cast<int>(rate_period) - static_cast<int>(rate_counter);
    if (step <= 0) step += 0x7fff;
    const int near = static_cast<int>(random.below(3)) - 1;
    switch (random.below(6)) {
      case 0: return step + near;
      case 1: return step + near + static_cast<int>(random.below(40) * rate_period);
      case 2: return static_cast<int>(random.below(4));
      case 3: return static_cast<int>(random.below(random.below(8) == 0 ? 100000 : 300));
      default: return static_cast<int>(1 + random.below(40));
    }
  }
};

// Clocks a copy with the loop. False, and a few lines of print, on a difference.
bool envelopes_agree(OpenEnvelope &fast, int cycles, int &printed) {
  const OpenEnvelope before = fast;
  OpenEnvelope slow = fast;
  fast.clock(cycles);
  slow.slow_clock(cycles);
  if (fast.same(slow)) return true;
  if (printed++ < 3) {
    printf("    %d cycles\n", cycles);
    before.print("before");
    slow.print("loop  ");
    fast.print("fast  ");
  }
  return false;
}

}  // namespace

// The short cuts give the state that the loop gives, whatever the state before.
TEST(sid_envelope_short_cuts_in_any_state) {
  test::Random random(20261222);
  OpenEnvelope envelope;
  int different = 0, printed = 0;
  for (int level = 0; level < 256; level++) {
    for (int sustain = 0; sustain < 16; sustain++) {
      // A level that is held is rare by chance, so it has as many turns as the
      // others together.
      const int held = sustain * 0x11;
      for (int state = 0; state < 4; state++) {
        for (int freeze = 0; freeze < 2; freeze++) {
          for (int now : {level, held}) {
            for (int turn = 0; turn < 4; turn++) {
              envelope.scramble(random, now, sustain, state, freeze != 0);
              // Twice: the second call starts from what the first one left.
              for (int call = 0; call < 2; call++) {
                if (!envelopes_agree(envelope, envelope.cycles(random), printed)) different++;
              }
            }
          }
        }
      }
    }
  }
  CHECK_EQ(different, 0);
}

// The same along the way that tunes go: registers written between the calls,
// from a reset on.
TEST(sid_envelope_short_cuts_while_registers_change) {
  test::Random random(4711);
  int different = 0, printed = 0;
  for (int run = 0; run < 200; run++) {
    OpenEnvelope envelope;
    envelope.reset();
    const bool fast_rates = run % 2 == 0;
    for (int call = 0; call < 5000; call++) {
      const uint32_t what = random.below(fast_rates ? 60 : 300);
      const int mask = fast_rates ? 0x33 : 0xff;
      if (what == 0) envelope.writeATTACK_DECAY(random.byte() & mask);
      if (what == 1) envelope.writeSUSTAIN_RELEASE(random.byte() & (mask | 0xf0));
      if (what == 2 || what == 3) envelope.writeCONTROL_REG(random.byte());
      const int cycles = random.below(200) == 0 ? envelope.cycles(random)
                                                : static_cast<int>(1 + random.below(23));
      if (!envelopes_agree(envelope, cycles, printed)) different++;
    }
  }
  CHECK_EQ(different, 0);
}
