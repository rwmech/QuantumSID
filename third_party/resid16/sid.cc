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
// Each change is marked QuantumSID, see README.md.

// please note that modifications have been made to this source code 
// for the use in the SIDKick pico firmware!

#include "sid.h"
#include <math.h>

//#pragma GCC optimize( "Ofast", "expensive-optimizations" ) 

// ----------------------------------------------------------------------------
// Constructor.
// ----------------------------------------------------------------------------
__attribute__( ( optimize( "Os" ) ) ) SID16::SID16()
{
  voice[0].set_sync_source(&voice[2]);
  voice[1].set_sync_source(&voice[0]);
  voice[2].set_sync_source(&voice[1]);

  set_sampling_parameters(985248, SAMPLE_FAST, 44100);

  bus_value = 0;
  bus_value_ttl = 0;

  #ifdef USE_RGB_LED
  voiceOut[ 0 ] = voiceOut[ 1 ] = voiceOut[ 2 ] = 0;
  #endif

  ext_in = 0;
}


// ----------------------------------------------------------------------------
// Destructor.
// ----------------------------------------------------------------------------
SID16::~SID16()
{
}


// ----------------------------------------------------------------------------
// Set chip model.
// ----------------------------------------------------------------------------
void __attribute__( ( optimize( "Os" ) ) ) SID16::set_chip_model(chip_model model)
{
  for (int i = 0; i < 3; i++) {
    voice[i].set_chip_model(model);
  }

  filter.set_chip_model(model);
  extfilt.set_chip_model(model);
}


// ----------------------------------------------------------------------------
// SID reset.
// ----------------------------------------------------------------------------
void __attribute__( ( optimize( "Os" ) ) ) SID16::reset()
{
  for (int i = 0; i < 3; i++) {
    voice[i].reset();
    forceOutput[ i ] = 0;
  }
  v0p = 0;

  filter.reset();
  extfilt.reset();

  bus_value = 0;
  bus_value_ttl = 0;
}


// ----------------------------------------------------------------------------
// Write 16-bit sample to audio input.
// NB! The caller is responsible for keeping the value within 16 bits.
// Note that to mix in an external audio signal, the signal should be
// resampled to 1MHz first to avoid sampling noise.
// ----------------------------------------------------------------------------
void SID16::input(int sample)
{
  // Voice outputs are 20 bits. Scale up to match three voices in order
  // to facilitate simulation of the MOS8580 "digi boost" hardware hack.
  ext_in = (sample << 4)*3;
}

void SID16::forceDigiOutput( int voice, int value )
{
  forceOutput[ voice ] = value;
}

// ----------------------------------------------------------------------------
// QuantumSID additions, see README.md.
// ----------------------------------------------------------------------------
void SID16::prepareAttack(int v)
{
  EnvelopeGenerator& e = voice[v].envelope;
  e.rate_counter = 0;
  e.exponential_counter = 0;
  e.hold_zero = 0;
  if (e.envelope_counter == 0xff) {
    e.envelope_counter = 0xfe;
  }
}

void SID16::prepareRelease(int v)
{
  EnvelopeGenerator& e = voice[v].envelope;
  e.rate_counter = 0;
  e.exponential_counter = 0;
  if (e.envelope_counter == 0) {
    e.hold_zero = 1;
  }
}

void SID16::startFresh()
{
  for (int i = 0; i < 3; i++) {
    voice[i].wave.accumulator = 0x555555;
    voice[i].wave.tri_saw_pipeline = 0x555;
    voice[i].wave.osc3 = 0;
    EnvelopeGenerator& e = voice[i].envelope;
    e.envelope_counter = 0;
    e.env3 = 0;
    e.state = EnvelopeGenerator::RELEASE;
    e.next_state = EnvelopeGenerator::FREEZED;
    e.state_pipeline = 0;
    e.rate_counter = 0;
    e.exponential_counter = 0;
    e.exponential_counter_period = 1;
    e.hold_zero = 1;
    voice[i].wave.waveform_output = 0;
    voice[i].wave.floating_output_ttl = 0;
  }
}

void SID16::setVoiceOffset(bool on, bool move)
{
  const sound_sample before = filter.output();
  for (int i = 0; i < 3; i++) {
    const sound_sample offset =
      on && filter.chipModel == MOS6581 ? VOICE_OFFSET_6581 : 0;
    const sound_sample change = (offset - voice[i].voice_DC) >> 7;
    voice[i].voice_DC = offset;
    if (!move) {
      continue;
    }
    if (filter.filt & (1 << i)) {
      // Vhp = Vbp/Q - Vlp - Vi stays as it is.
      filter.Vlp -= change;
      filter.Vi_1 += change;
      filter.Vi_2 += change;
    }
    else if (i != 2 || !filter.voice3off) {
      filter.Vnf += change;
    }
  }
  const sound_sample moved = filter.output() - before;
  extfilt.Vlp += moved;
  extfilt.Vhp += moved;
}

void SID16::settleOutput()
{
  filter.Vhp = filter.Vbp = filter.Vlp = 0;
  clock(1);
  filter.Vi_2 = filter.Vi_1;
  extfilt.Vlp = extfilt.Vhp = filter.output();
  extfilt.Vo = 0;
}

// ----------------------------------------------------------------------------
// Read sample from audio output.
// Both 16-bit and n-bit output is provided.
// ----------------------------------------------------------------------------
int SID16::output()
{
  const int range = 1 << 16;
  const int half = range >> 1;
  int sample = extfilt.output()/((4095*255 >> 7)*3*15*2/range) + (v0p<<0);
  if (sample >= half) {
    return half - 1;
  }
  if (sample < -half) {
    return -half;
  }
  return sample;
}

int SID16::output(int bits)
{
  const int range = 1 << bits;
  const int half = range >> 1;
  int sample = extfilt.output()/((4095*255 >> 7)*3*15*2/range);
  if (sample >= half) {
    return half - 1;
  }
  if (sample < -half) {
    return -half;
  }
  return sample;
}


// ----------------------------------------------------------------------------
// Read registers.
//
// Reading a write only register returns the last byte written to any SID
// register. The individual bits in this value start to fade down towards
// zero after a few cycles. All bits reach zero within approximately
// $2000 - $4000 cycles.
// It has been claimed that this fading happens in an orderly fashion, however
// sampling of write only registers reveals that this is not the case.
// NB! This is not correctly modeled.
// The actual use of write only registers has largely been made in the belief
// that all SID registers are readable. To support this belief the read
// would have to be done immediately after a write to the same register
// (remember that an intermediate write to another register would yield that
// value instead). With this in mind we return the last value written to
// any SID register for $2000 cycles without modeling the bit fading.
// ----------------------------------------------------------------------------
void SID16::readRegisters( unsigned char *p )
{
  p[ 0 ] = voice[2].wave.readOSC();
  p[ 1 ] = voice[2].envelope.readENV();
}

reg8 SID16::read(reg8 offset)
{
  switch (offset) {
  //case 0x19:
    //return potx.readPOT();
  //case 0x1a:
    //return poty.readPOT();
  case 0x1b:
    return voice[2].wave.readOSC();
  case 0x1c:
    return voice[2].envelope.readENV();
  default:
    return bus_value;
  }
}


// ----------------------------------------------------------------------------
// Write registers.
// ----------------------------------------------------------------------------
void SID16::write(reg8 offset, reg8 value)
{
  bus_value = value;
  bus_value_ttl = 0x2000;

  switch (offset) {
  case 0x00:
    voice[0].wave.writeFREQ_LO(value);
    break;
  case 0x01:
    voice[0].wave.writeFREQ_HI(value);
    break;
  case 0x02:
    voice[0].wave.writePW_LO(value);
    break;
  case 0x03:
    voice[0].wave.writePW_HI(value);
    break;
  case 0x04:
    voice[0].writeCONTROL_REG(value);
    break;
  case 0x05:
    voice[0].envelope.writeATTACK_DECAY(value);
    break;
  case 0x06:
    voice[0].envelope.writeSUSTAIN_RELEASE(value);
    break;
  case 0x07:
    voice[1].wave.writeFREQ_LO(value);
    break;
  case 0x08:
    voice[1].wave.writeFREQ_HI(value);
    break;
  case 0x09:
    voice[1].wave.writePW_LO(value);
    break;
  case 0x0a:
    voice[1].wave.writePW_HI(value);
    break;
  case 0x0b:
    voice[1].writeCONTROL_REG(value);
    break;
  case 0x0c:
    voice[1].envelope.writeATTACK_DECAY(value);
    break;
  case 0x0d:
    voice[1].envelope.writeSUSTAIN_RELEASE(value);
    break;
  case 0x0e:
    voice[2].wave.writeFREQ_LO(value);
    break;
  case 0x0f:
    voice[2].wave.writeFREQ_HI(value);
    break;
  case 0x10:
    voice[2].wave.writePW_LO(value);
    break;
  case 0x11:
    voice[2].wave.writePW_HI(value);
    break;
  case 0x12:
    voice[2].writeCONTROL_REG(value);
    break;
  case 0x13:
    voice[2].envelope.writeATTACK_DECAY(value);
    break;
  case 0x14:
    voice[2].envelope.writeSUSTAIN_RELEASE(value);
    break;
  case 0x15:
    filter.writeFC_LO(value);
    break;
  case 0x16:
    filter.writeFC_HI(value);
    break;
  case 0x17:
    filter.writeRES_FILT(value);
    break;
  case 0x18:
    filter.writeMODE_VOL(value);
    break;
  default:
    break;
  }
}


// ----------------------------------------------------------------------------
// Constructor.
// ----------------------------------------------------------------------------
SID16::State::State()
{
  int i;

  for (i = 0; i < 0x20; i++) {
    sid_register[i] = 0;
  }

  bus_value = 0;
  bus_value_ttl = 0;

  for (i = 0; i < 3; i++) {
    accumulator[i] = 0;
    shift_register[i] = 0x7ffff8;
    rate_counter[i] = 0;
    rate_counter_period[i] = 9;
    exponential_counter[i] = 0;
    exponential_counter_period[i] = 1;
    envelope_counter[i] = 0;
    envelope_state[i] = EnvelopeGenerator::RELEASE;
    hold_zero[i] = true;
  }
}


// ----------------------------------------------------------------------------
// Read state.
// ----------------------------------------------------------------------------
/*
SID16::State SID16::read_state()
{
  State state;
  int i, j;

  for (i = 0, j = 0; i < 3; i++, j += 7) {
    WaveformGenerator& wave = voice[i].wave;
    EnvelopeGenerator& envelope = voice[i].envelope;
    state.sid_register[j + 0] = wave.freq & 0xff;
    state.sid_register[j + 1] = wave.freq >> 8;
    state.sid_register[j + 2] = wave.pw & 0xff;
    state.sid_register[j + 3] = wave.pw >> 8;
    state.sid_register[j + 4] =
      (wave.waveform << 4)
      | (wave.test ? 0x08 : 0)
      | (wave.ring_mod ? 0x04 : 0)
      | (wave.sync ? 0x02 : 0)
      | (envelope.gate ? 0x01 : 0);
    state.sid_register[j + 5] = (envelope.attack << 4) | envelope.decay;
    state.sid_register[j + 6] = (envelope.sustain << 4) | envelope.release;
  }

  state.sid_register[j++] = filter.fc & 0x007;
  state.sid_register[j++] = filter.fc >> 3;
  state.sid_register[j++] = (filter.res << 4) | filter.filt;
  state.sid_register[j++] =
    (filter.voice3off ? 0x80 : 0)
    | (filter.hp_bp_lp << 4)
    | filter.vol;

  // These registers are superfluous, but included for completeness.
  for (; j < 0x1d; j++) {
    state.sid_register[j] = read(j);
  }
  for (; j < 0x20; j++) {
    state.sid_register[j] = 0;
  }

  state.bus_value = bus_value;
  state.bus_value_ttl = bus_value_ttl;

  for (i = 0; i < 3; i++) {
    state.accumulator[i] = voice[i].wave.accumulator;
    state.shift_register[i] = voice[i].wave.shift_register;
    state.rate_counter[i] = voice[i].envelope.rate_counter;
    state.rate_counter_period[i] = voice[i].envelope.rate_period;
    state.exponential_counter[i] = voice[i].envelope.exponential_counter;
    state.exponential_counter_period[i] = voice[i].envelope.exponential_counter_period;
    state.envelope_counter[i] = voice[i].envelope.envelope_counter;
    state.envelope_state[i] = voice[i].envelope.state;
    state.hold_zero[i] = voice[i].envelope.hold_zero;
  }

  return state;
}
*/

// ----------------------------------------------------------------------------
// Write state.
// ----------------------------------------------------------------------------
/*
void SID16::write_state(const State& state)
{
  int i;

  for (i = 0; i <= 0x18; i++) {
    write(i, state.sid_register[i]);
  }

  bus_value = state.bus_value;
  bus_value_ttl = state.bus_value_ttl;

  for (i = 0; i < 3; i++) {
    voice[i].wave.accumulator = state.accumulator[i];
    voice[i].wave.shift_register = state.shift_register[i];
    voice[i].envelope.rate_counter = state.rate_counter[i];
    voice[i].envelope.rate_period = state.rate_counter_period[i];
    voice[i].envelope.exponential_counter = state.exponential_counter[i];
    voice[i].envelope.exponential_counter_period = state.exponential_counter_period[i];
    voice[i].envelope.envelope_counter = state.envelope_counter[i];
    voice[i].envelope.state = state.envelope_state[i];
    voice[i].envelope.hold_zero = state.hold_zero[i];
  }
}
*/

// ----------------------------------------------------------------------------
// Enable filter.
// ----------------------------------------------------------------------------
/*void SID16::enable_filter(bool enable)
{
  filter.enable_filter(enable);
}*/


// ----------------------------------------------------------------------------
// Enable external filter.
// ----------------------------------------------------------------------------
void SID16::enable_external_filter(bool enable)
{
  extfilt.enable_filter(enable);
}


// ----------------------------------------------------------------------------
// Setting of SID sampling parameters.
//
// Use a clock freqency of 985248Hz for PAL C64, 1022730Hz for NTSC C64.
// The default end of passband frequency is pass_freq = 0.9*sample_freq/2
// for sample frequencies up to ~ 44.1kHz, and 20kHz for higher sample
// frequencies.
//
// For resampling, the ratio between the clock frequency and the sample
// frequency is limited as follows:
//   125*clock_freq/sample_freq < 16384
// E.g. provided a clock frequency of ~ 1MHz, the sample frequency can not
// be set lower than ~ 8kHz. A lower sample frequency would make the
// resampling code overfill its 16k sample ring buffer.
// 
// The end of passband frequency is also limited:
//   pass_freq <= 0.9*sample_freq/2

// E.g. for a 44.1kHz sampling rate the end of passband frequency is limited
// to slightly below 20kHz. This constraint ensures that the FIR table is
// not overfilled.
// ----------------------------------------------------------------------------
bool SID16::set_sampling_parameters(float clock_freq, sampling_method method,
				  float sample_freq, float pass_freq,
				  float filter_scale)
{
  // QuantumSID: the resampling methods and their FIR tables are removed.
  if (method == SAMPLE_RESAMPLE_INTERPOLATE || method == SAMPLE_RESAMPLE_FAST)
    return false;

  clock_frequency = clock_freq;
  sampling = method;

  cycles_per_sample =
    cycle_count(clock_freq/sample_freq*(1 << FIXP_SHIFT) + 0.5);

  sample_offset = 0;
  sample_prev = 0;

  sample_index = 0;

  return true;
}


// ----------------------------------------------------------------------------
// Adjustment of SID sampling frequency.
//
// In some applications, e.g. a C64 emulator, it can be desirable to
// synchronize sound with a timer source. This is supported by adjustment of
// the SID sampling frequency.
//
// NB! Adjustment of the sampling frequency may lead to noticeable shifts in
// frequency, and should only be used for interactive applications. Note also
// that any adjustment of the sampling frequency will change the
// characteristics of the resampling filter, since the filter is not rebuilt.
// ----------------------------------------------------------------------------
void SID16::adjust_sampling_frequency(float sample_freq)
{
  cycles_per_sample =
    cycle_count(clock_frequency/sample_freq*(1 << FIXP_SHIFT) + 0.5);
}


// ----------------------------------------------------------------------------
// Return array of default spline interpolation points to map FC to
// filter cutoff frequency.
// ----------------------------------------------------------------------------
/*void SID16::fc_default(const fc_point*& points, int& count)
{
  filter.fc_default(points, count);
}*/


// ----------------------------------------------------------------------------
// Return FC spline plotter object.
// ----------------------------------------------------------------------------
/*PointPlotter<sound_sample> SID16::fc_plotter()
{
  return filter.fc_plotter();
}*/

// ----------------------------------------------------------------------------
// SID clocking - 1 cycle.
// ----------------------------------------------------------------------------
void SID16::clock()
{
    clock( 1 );

#if 0
  int i;

  // Age bus value.
  if (--bus_value_ttl <= 0) {
    bus_value = 0;
    bus_value_ttl = 0;
  }

  // Clock amplitude modulators.
  for (i = 0; i < 3; i++) {
    voice[i].envelope.clock();
  }

  // Clock oscillators.
  for (i = 0; i < 3; i++) {
    voice[i].wave.clock();
  }

  // Synchronize oscillators.
  for (i = 0; i < 3; i++) {
    voice[i].wave.synchronize();
  }

  // Clock filter.
  int v0 = voice[0].output();
  int v1 = voice[1].output();
  int v2 = voice[2].output();

  if ( forceOutput[ 0 ] & 2 ) { v0 = voice[ 0 ].output( forceOutput[ 0 ] & ~3 ) + voice[ 0 ].voice_DC; }
  if ( forceOutput[ 1 ] & 2 ) { v1 = voice[ 1 ].output( forceOutput[ 1 ] & ~3 ) + voice[ 1 ].voice_DC; }
  if ( forceOutput[ 2 ] & 2 ) { v2 = voice[ 2 ].output( forceOutput[ 2 ] & ~3 ) + voice[ 2 ].voice_DC; }

  #ifdef USE_RGB_LED
  voiceOut[ 0 ] = v0 - voice[ 0 ].voice_DC;
  voiceOut[ 1 ] = v1 - voice[ 1 ].voice_DC;
  voiceOut[ 2 ] = v2 - voice[ 2 ].voice_DC;
  #endif

  v0p = 0;
  if ( forceOutput[ 0 ] & 1 ) 
  { 
      v0 = 0; v0p += forceOutput[ 0 ] & ~3; 
      #ifdef USE_RGB_LED
      voiceOut[ 0 ] = ((forceOutput[ 0 ] & ~3)-512) << 8;
      #endif
  }
  if ( forceOutput[ 1 ] & 1 ) 
  { 
      v1 = 0; v0p += forceOutput[ 1 ] & ~3; 
      #ifdef USE_RGB_LED
      voiceOut[ 1 ] = ((forceOutput[ 1 ] & ~3)-512) << 8;
      #endif
  }
  if ( forceOutput[ 2 ] & 1 ) 
  { 
      v2 = 0; v0p += forceOutput[ 2 ] & ~3; 
      #ifdef USE_RGB_LED
      voiceOut[ 2 ] = ((forceOutput[ 2 ] & ~3)-512) << 8;
      #endif
  }

  filter.clock( v0, v1, v2, ext_in );

  // Clock external filter.
  extfilt.clock(filter.output());
#endif
}


// ----------------------------------------------------------------------------
// SID clocking - delta_t cycles.
// ----------------------------------------------------------------------------
void SID16::clock(cycle_count delta_t)
{
#if 0
  int i;

  if (delta_t <= 0) {
    return;
  }

  // Age bus value.
  bus_value_ttl -= delta_t;
  if (bus_value_ttl <= 0) {
    bus_value = 0;
    bus_value_ttl = 0;
  }

  // Clock amplitude modulators.
  for (i = 0; i < 3; i++) {
    voice[i].envelope.clock(delta_t);
  }

  // Clock and synchronize oscillators.
  // Loop until we reach the current cycle.
  cycle_count delta_t_osc = delta_t;
  while (delta_t_osc) {
    cycle_count delta_t_min = delta_t_osc;

    // Find minimum number of cycles to an oscillator accumulator MSB toggle.
    // We have to clock on each MSB on / MSB off for hard sync to operate
    // correctly.
    for (i = 0; i < 3; i++) {
      WaveformGenerator& wave = voice[i].wave;

      // It is only necessary to clock on the MSB of an oscillator that is
      // a sync source and has freq != 0.
      if (!(wave.sync_dest->sync && wave.freq)) {
	continue;
      }

      reg16 freq = wave.freq;
      reg24 accumulator = wave.accumulator;

      // Clock on MSB off if MSB is on, clock on MSB on if MSB is off.
      reg24 delta_accumulator =
	(accumulator & 0x800000 ? 0x1000000 : 0x800000) - accumulator;

      cycle_count delta_t_next = delta_accumulator/freq;
      if (delta_accumulator%freq) {
	++delta_t_next;
      }

      if (delta_t_next < delta_t_min) {
	delta_t_min = delta_t_next;
      }
    }

    // Clock oscillators.
    for (i = 0; i < 3; i++) {
      voice[i].wave.clock(delta_t_min);
    }

    // Synchronize oscillators.
    for (i = 0; i < 3; i++) {
      voice[i].wave.synchronize();
    }

    delta_t_osc -= delta_t_min;
  }

  // Clock filter.
  int v0 = voice[ 0 ].output();
  int v1 = voice[ 1 ].output();
  int v2 = voice[ 2 ].output();

  if ( forceOutput[ 0 ] & 2 ) { v0 = voice[ 0 ].output( forceOutput[ 0 ] & ~3 ) + voice[ 0 ].voice_DC; }
  if ( forceOutput[ 1 ] & 2 ) { v1 = voice[ 1 ].output( forceOutput[ 1 ] & ~3 ) + voice[ 1 ].voice_DC; }
  if ( forceOutput[ 2 ] & 2 ) { v2 = voice[ 2 ].output( forceOutput[ 2 ] & ~3 ) + voice[ 2 ].voice_DC; }

  #ifdef USE_RGB_LED
  voiceOut[ 0 ] = v0 - voice[ 0 ].voice_DC;
  voiceOut[ 1 ] = v1 - voice[ 1 ].voice_DC;
  voiceOut[ 2 ] = v2 - voice[ 2 ].voice_DC;
  #endif

  v0p = 0;
  if ( forceOutput[ 0 ] & 1 )
  {
      v0 = 0; v0p += forceOutput[ 0 ] & ~3;
      #ifdef USE_RGB_LED
      voiceOut[ 0 ] = ( ( forceOutput[ 0 ] & ~3 ) - 512 ) << 8;
      #endif
  }
  if ( forceOutput[ 1 ] & 1 )
  {
      v1 = 0; v0p += forceOutput[ 1 ] & ~3;
      #ifdef USE_RGB_LED
      voiceOut[ 1 ] = ( ( forceOutput[ 1 ] & ~3 ) - 512 ) << 8;
      #endif
  }
  if ( forceOutput[ 2 ] & 1 )
  {
      v2 = 0; v0p += forceOutput[ 2 ] & ~3;
      #ifdef USE_RGB_LED
      voiceOut[ 2 ] = ( ( forceOutput[ 2 ] & ~3 ) - 512 ) << 8;
      #endif
  }

  filter.clock(delta_t, v0, v1, v2, ext_in);

  // Clock external filter.
  extfilt.clock(delta_t, filter.output() );
#endif
  int i;

  // Pipelined writes on the MOS8580.
/*  if ( ( write_pipeline ) && ( delta_t > 0 ) ) {
      // Step one cycle by a recursive call to ourselves.
      write_pipeline = 0;
      clock( 1 );
      write();
      delta_t -= 1;
  }*/

#if 0
  if ( ( delta_t <= 0 ) ) {
      return;
  }

  // Age bus value.
  bus_value_ttl -= delta_t;
  if ( ( bus_value_ttl <= 0 ) ) {
      bus_value = 0;
      bus_value_ttl = 0;
  }
#endif

  // Clock amplitude modulators.
  for ( i = 0; i < 3; i++ ) {
      voice[ i ].envelope.clock( delta_t );
  }

  // Clock and synchronize oscillators.
  // Loop until we reach the current cycle.
  cycle_count delta_t_osc = delta_t;
  while ( delta_t_osc ) {
      cycle_count delta_t_min = delta_t_osc;

      // Find minimum number of cycles to an oscillator accumulator MSB toggle.
      // We have to clock on each MSB on / MSB off for hard sync to operate
      // correctly.
      for ( i = 0; i < 3; i++ ) {
          WaveformGenerator &wave = voice[ i ].wave;

          // It is only necessary to clock on the MSB of an oscillator that is
          // a sync source and has freq != 0.
          if ( ( !( wave.sync_dest->sync && wave.freq ) ) ) {
              continue;
          }

          reg16 freq = wave.freq;
          reg24 accumulator = wave.accumulator;

          // Clock on MSB off if MSB is on, clock on MSB on if MSB is off.
          reg24 delta_accumulator =
              ( accumulator & 0x800000 ? 0x1000000 : 0x800000 ) - accumulator;

          cycle_count delta_t_next = delta_accumulator / freq;
          if ( ( delta_accumulator % freq ) ) {
              ++delta_t_next;
          }

          if ( ( delta_t_next < delta_t_min ) ) {
              delta_t_min = delta_t_next;
          }
      }

      // Clock oscillators.
      for ( i = 0; i < 3; i++ ) {
          voice[ i ].wave.clock( delta_t_min );
      }

      // Synchronize oscillators.
      for ( i = 0; i < 3; i++ ) {
          voice[ i ].wave.synchronize();
      }

      delta_t_osc -= delta_t_min;
  }

  // Calculate waveform output.
  for ( i = 0; i < 3; i++ ) {
      voice[ i ].wave.set_waveform_output( delta_t );
  }

  int v0 = voice[ 0 ].output();
  int v1 = voice[ 1 ].output();
  int v2 = voice[ 2 ].output();

#define FUNKY_ADDON
#ifdef FUNKY_ADDON
  if ( forceOutput[ 0 ] & 2 ) { v0 = voice[ 0 ].output( forceOutput[ 0 ] & ~3 ); }
  if ( forceOutput[ 1 ] & 2 ) { v1 = voice[ 1 ].output( forceOutput[ 1 ] & ~3 ); }
  if ( forceOutput[ 2 ] & 2 ) { v2 = voice[ 2 ].output( forceOutput[ 2 ] & ~3 ); }

#ifdef USE_RGB_LED
  // voiceOut[ 0 ] = v0 + voice[ 0 ].wave_zero * voice[ 0 ].envelope.output() - voice[ 0 ].voice_DC;
  // voiceOut[ 1 ] = v1 + voice[ 1 ].wave_zero * voice[ 1 ].envelope.output() - voice[ 1 ].voice_DC;
  // voiceOut[ 2 ] = v2 + voice[ 2 ].wave_zero * voice[ 2 ].envelope.output() - voice[ 2 ].voice_DC;
  voiceOut[ 0 ] = v0 - voice[ 0 ].voice_DC;
  voiceOut[ 1 ] = v1 - voice[ 0 ].voice_DC;
  voiceOut[ 2 ] = v2 - voice[ 0 ].voice_DC;
#endif

  v0p = 0;
  if ( forceOutput[ 0 ] & 1 )
  {
      v0 = 0; v0p += forceOutput[ 0 ] & ~3;
  #ifdef USE_RGB_LED
      voiceOut[ 0 ] = ( ( forceOutput[ 0 ] & ~3 ) - 512 ) << 8;
  #endif
  }
  if ( forceOutput[ 1 ] & 1 )
  {
      v1 = 0; v0p += forceOutput[ 1 ] & ~3;
  #ifdef USE_RGB_LED
      voiceOut[ 1 ] = ( ( forceOutput[ 1 ] & ~3 ) - 512 ) << 8;
  #endif
  }
  if ( forceOutput[ 2 ] & 1 )
  {
      v2 = 0; v0p += forceOutput[ 2 ] & ~3;
  #ifdef USE_RGB_LED
      voiceOut[ 2 ] = ( ( forceOutput[ 2 ] & ~3 ) - 512 ) << 8;
  #endif
  }

#endif

  // Clock filter.
  filter.clock( delta_t, v0, v1, v2, ext_in );
  // Clock external filter.
  extfilt.clock( delta_t, filter.output() );  
}


// ----------------------------------------------------------------------------
// SID clocking with audio sampling.
// Fixpoint arithmetics is used.
//
// The example below shows how to clock the SID a specified amount of cycles
// while producing audio output:
//
// while (delta_t) {
//   bufindex += sid.clock(delta_t, buf + bufindex, buflength - bufindex);
//   write(dsp, buf, bufindex*2);
//   bufindex = 0;
// }
// 
// ----------------------------------------------------------------------------
int SID16::clock(cycle_count& delta_t, short* buf, int n, int interleave)
{
  switch (sampling) {
  default:
  case SAMPLE_FAST:
    return clock_fast(delta_t, buf, n, interleave);
  case SAMPLE_INTERPOLATE:
    return clock_interpolate(delta_t, buf, n, interleave);
  }
}

// ----------------------------------------------------------------------------
// SID clocking with audio sampling - delta clocking picking nearest sample.
// ----------------------------------------------------------------------------
RESID_INLINE
int SID16::clock_fast(cycle_count& delta_t, short* buf, int n,
		    int interleave)
{
  int s = 0;

  for (;;) {
    cycle_count next_sample_offset = sample_offset + cycles_per_sample + (1 << (FIXP_SHIFT - 1));
    cycle_count delta_t_sample = next_sample_offset >> FIXP_SHIFT;
    if (delta_t_sample > delta_t) {
      break;
    }
    if (s >= n) {
      return s;
    }
    clock(delta_t_sample);
    delta_t -= delta_t_sample;
    sample_offset = (next_sample_offset & FIXP_MASK) - (1 << (FIXP_SHIFT - 1));
    buf[s++*interleave] = output();
  }

  clock(delta_t);
  sample_offset -= delta_t << FIXP_SHIFT;
  delta_t = 0;
  return s;
}


// ----------------------------------------------------------------------------
// SID clocking with audio sampling - cycle based with linear sample
// interpolation.
//
// Here the chip is clocked every cycle. This yields higher quality
// sound since the samples are linearly interpolated, and since the
// external filter attenuates frequencies above 16kHz, thus reducing
// sampling noise.
// ----------------------------------------------------------------------------
RESID_INLINE
int SID16::clock_interpolate(cycle_count& delta_t, short* buf, int n,
			   int interleave)
{
  int s = 0;
  int i;

  for (;;) {
    cycle_count next_sample_offset = sample_offset + cycles_per_sample;
    cycle_count delta_t_sample = next_sample_offset >> FIXP_SHIFT;
    if (delta_t_sample > delta_t) {
      break;
    }
    if (s >= n) {
      return s;
    }
    for (i = 0; i < delta_t_sample - 1; i++) {
      clock();
    }
    if (i < delta_t_sample) {
      sample_prev = output();
      clock();
    }

    delta_t -= delta_t_sample;
    sample_offset = next_sample_offset & FIXP_MASK;

    short sample_now = output();
    buf[s++*interleave] =
      sample_prev + (sample_offset*(sample_now - sample_prev) >> FIXP_SHIFT);
    sample_prev = sample_now;
  }

  for (i = 0; i < delta_t - 1; i++) {
    clock();
  }
  if (i < delta_t) {
    sample_prev = output();
    clock();
  }
  sample_offset -= delta_t << FIXP_SHIFT;
  delta_t = 0;
  return s;
}


