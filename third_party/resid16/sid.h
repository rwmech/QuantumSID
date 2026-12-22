//  ---------------------------------------------------------------------------
//  This file is part of reSID, a MOS6581 SID emulator engine.
//  Copyright (C) 2004  Dag Lem <resid@nimrod.no>
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation; either version 2 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program; if not, write to the Free Software
//  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
//  ---------------------------------------------------------------------------

// Changed for QuantumSID by Robert Mech, 2026-12-19: resampling removed, functions for the keyboard synth added.
// 2026-12-22: clock(delta_t) is noclone.
// Each change is marked QuantumSID, see README.md.

// please note that modifications have been made to this source code 
// for the use in the SIDKick pico firmware!

#ifndef __SID16_H__
#define __SID16_H__

#include "siddefs.h"
#include "voice.h"
#include "filter.h"
#include "extfilt.h"
#include "pot.h"

class SID16
{
public:
  SID16();
  ~SID16();

  void set_chip_model(chip_model model);
  //void enable_filter(bool enable);
  void enable_external_filter(bool enable);
  bool set_sampling_parameters(float clock_freq, sampling_method method,
			       float sample_freq, float pass_freq = -1,
			       float filter_scale = 0.97);
  void adjust_sampling_frequency(float sample_freq);

  //void fc_default(const fc_point*& points, int& count);
  //PointPlotter<sound_sample> fc_plotter();

  void clock();
  // QuantumSID: noclone, or GCC makes a second one just for clock(1), 3 KB of RAM.
  __attribute__((noclone)) void clock(cycle_count delta_t);
  int clock(cycle_count& delta_t, short* buf, int n, int interleave = 1);
  void reset();
  
  // Read/write registers.
  reg8 read(reg8 offset);
  void write(reg8 offset, reg8 value);
  void readRegisters( unsigned char *p );

  Filter filter;
  ExternalFilter extfilt;

  // Read/write state.
  class State
  {
  public:
    State();

    char sid_register[0x20];

    reg8 bus_value;
    cycle_count bus_value_ttl;

    reg24 accumulator[3];
    reg24 shift_register[3];
    reg16 rate_counter[3];
    reg16 rate_counter_period[3];
    reg16 exponential_counter[3];
    reg16 exponential_counter_period[3];
    reg8 envelope_counter[3];
    EnvelopeGenerator::State envelope_state[3];
    bool hold_zero[3];
  };
    
  //State read_state();
  //void write_state(const State& state);

  // 16-bit input (EXT IN).
  void input(int sample);

  // 16-bit output (AUDIO OUT).
  int output();
  // n-bit output.
  int output(int bits);

  void forceDigiOutput( int voice, int value );

  // QuantumSID additions, see README.md.
  // Level of a voice's envelope, 0 to 255.
  int envelopeLevel(int v) const { return (int)voice[v].envelope.envelope_counter; }
  // True if the voice has a waveform selected.
  bool waveformOn(int v) const { return voice[v].wave.waveform != 0; }
  // Lets the next gate-on of this voice start at once. Without it, the attack
  // can wait up to 33 ms (the ADSR delay bug of the real chip), or lock the
  // voice at zero if its envelope is at exactly 255.
  void prepareAttack(int v);
  // The same for the next gate-off. Without it, the release can be 33 ms late,
  // and a gate shorter than the first envelope step jumps from zero to full.
  void prepareRelease(int v);
  // For after a reset: all envelopes at zero, as if released long ago, and the
  // oscillators at their power-on phase, which reset() leaves alone. The same
  // tune then gives the same sound every time.
  void startFresh();
  // Takes the present DC level as settled, so that the output starts at 0.
  void settleOutput();
  // Adds or removes the DC offset that each voice of a 6581 has. Selecting a
  // chip model puts the offset back. With `move`, the filters go to where they
  // would be if it had always been so, and nothing is heard of the change.
  void setVoiceOffset(bool on, bool move);
  // The gain of a voice, 0 to 1 << VOICE_GAIN_BITS.
  void setVoiceGain(int i, int gain) { voice[i].gain = gain; }
  int voiceGain(int i) const { return voice[i].gain; }

  #ifdef USE_RGB_LED
  int voiceOut[ 3 ];
  #endif

protected:
  RESID_INLINE int clock_fast(cycle_count& delta_t, short* buf, int n,
			      int interleave);
  RESID_INLINE int clock_interpolate(cycle_count& delta_t, short* buf, int n,
				     int interleave);

  Voice voice[3];
  //Potentiometer potx;
  //Potentiometer poty;

  reg8 bus_value;
  cycle_count bus_value_ttl;

  float clock_frequency;

  // External audio input.
  int ext_in;

  // QuantumSID: the resampling constants, buffers and methods are removed.

  // Fixpoint constants (16.16 bits).
  static const int FIXP_SHIFT = 16;
  static const int FIXP_MASK = 0xffff;

  // Sampling variables.
  sampling_method sampling;
  cycle_count cycles_per_sample;
  cycle_count sample_offset;
  int sample_index;
  short sample_prev;

  int v0p;
  int forceOutput[ 3 ];
};

#endif // not __SID_H__
