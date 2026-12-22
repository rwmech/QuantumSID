# resid16

reSID 0.16 by Dag Lem, as changed for SIDKick-pico by Carsten Dachsbacher, with the 20 measured 6581 filter curves.

- Origin: https://github.com/frntc/SIDKick-pico, folder `Source/reSID16`, and `filterLUTs.h` from `Source`
- Commit: 252e91dc97bfb539f042ac0609f3f93936d8d2ac
- reSID files are GPL-2.0-or-later, `filterLUTs.h` is GPL-3.0-or-later. The notices in the files are unchanged. A file that was changed here says so below its notice, with a date.
- `model_dac.h` and `model_wave.h` carry no notice, here or upstream. They are taken to be under the licence of SIDKick-pico's software, GPL version 3.
- `LICENSE.SIDKick-pico` is that project's license file. Its hardware part covers the SIDKick-pico board, and nothing from the board is in here. `COPYING.reSID` and `AUTHORS.reSID` come with reSID.

Compile every `.cc` here. Only `engine/sid_chip.h` includes these headers, because they define short global names such as `Filter` and `Voice`. `engine/engine.h` does not pull them in.

## What was left out

The old combined waveform files (`wave6581_*`, `wave8580_*`), `version.cc`, `exodecr` and `reSID_LUT.h`. None of them is used by this version: the waveform tables are in `model_wave.h`.

## Changes

Each one is marked `QuantumSID` in the code.

- `filter.cc`: includes `stdint.h` instead of the pico-sdk. `evalType3` is switched off: it is not declared anywhere, so the file did not compile outside its own project, and nothing calls it.
- `filter.h`, `filter.cc`: `clock(delta_t)` updates the band pass first and uses the new value for the low pass, and the cutoff limit in that function goes from 4 kHz to 16 kHz. See below.
- `filter.h`, `filter.cc`: in `clock(delta_t)` the steps between two samples get an input between the two. See below.
- `filter.h`: the 6581 distortion path is skipped when the distortion setting is 0, where it gave the same result as the plain path.
- `extfilt.h`: a 64 bit product, because a loud resonant signal could overflow 32 bits.
- `sid.cc`, `sid.h`: the two resampling methods are removed. They were the only code that used the heap.
- `voice.h`, `voice.cc`, `sid.cc`, `sid.h`: the DC offset of a 6581 voice can be switched off with `setVoiceOffset`, and each voice has a gain, `setVoiceGain`. With the offset on and full gain every sample is the same as without these.
- `envelope.h`: two short cuts in `clock(delta_t)`, for a call without an envelope step and for a voice whose steps change nothing but counters. See below.
- `sid.h`: `clock(delta_t)` is marked `noclone`. Without it GCC 14.2 makes a second copy of the whole function for the one `clock(1)` in `settleOutput`, 3 KB of RAM.
- `sid.cc`, `sid.h`: added `envelopeLevel`, `waveformOn`, `prepareAttack`, `prepareRelease`, `startFresh` and `settleOutput`.

## The short cuts of the envelope

A voice that is silent or held at its sustain level still takes its envelope steps, two or three per sample at the fastest rates, and the loop in `clock(delta_t)` goes round once for each. Nothing comes of it but the rate counter and the exponential counter, so `only_counts()` finds these voices and both counters are worked out directly. A call that ends before the next step, usual at slow rates, returns before that.

The state afterwards is the same as after the loop, for every state before, those that no tune can reach included. `sid_envelope_short_cuts` in `tests/test_sid.cpp` compares the two after every call, and `tests/test_golden.cpp` holds hashes of the sound made without the short cuts. Change nothing here without both.

Counted, not timed on a board: the code that GCC 14.2 makes for the Cortex-M33 with the flags of the firmware but without its floating point unit, run in a simulator on the PC. `clock(delta_t)` has 1078 instructions in it and 1087 in the firmware. Cycles are an estimate of 1 per instruction, one more for a load that the next instruction needs, two more for a taken branch and six more for a division. At 150 MHz there are 3401 per sample.

| Per sample, clock and output of the SID only | Instructions before, after | Cycles before, after, estimated |
|---|---|---|
| Idle, 8580 | 648, 531 | 863, 714 |
| Demo tune, 8580 | 619, 585 | 816, 778 |
| Reed Organ, three notes, 8580 | 697, 585 | 919, 774 |
| Bright Piano, three notes, 8580 | 546, 527 | 717, 701 |
| Six real tunes on both chips, average | 766, 655 | 1028, 884 |

Of the six tunes the one that gains least goes from 880 to 848 cycles on the 6581, the one that gains most from 1345 to 1064. On a PC, old and new code in turn over 7 rounds, the same 12 cases took 9% less time in all, from 24% less to 3% more by the best round of each.

What is left is spread evenly over oscillators, filter and mixing. No single place stands out any more.

## Why the filter step changed

reSID has two ways to clock the filter. `clock()` goes one cycle at a time. `clock(delta_t)`, the only one fast enough here, takes steps of 8 cycles, and upstream holds the cutoff under 4 kHz in it. The comment at `w0_ceil_dt` gives the reason: the filter becomes unstable above that. The effect is large. On the 8580 every cutoff setting above about 650 of 2047 gave exactly the same sound, so the top two thirds of a filter sweep did nothing. The 6581 stopped at about 1100.

The limit belongs to the order of the calculation. Upstream works out the new band pass and the new low pass from the old values. Now the band pass goes first and the low pass uses its new value (semi-implicit Euler, the usual form of a digital state variable filter). With `w` the cutoff in radians per second, `dt` the step and `Q` the resonance (0.707 to 1.7 here):

- Old order: stable while `w * dt < 1/Q`. At full resonance that is 0.59, a cutoff of 11.7 kHz with 8 cycle steps. Well below it there is already too much resonance.
- New order: stable while `w * dt < sqrt(4 + 1/Q^2) - 1/Q`. The smallest value is 1.03 at resonance 0, a cutoff of 20.6 kHz with 8 cycle steps. The limit of 16 kHz, the same as in `clock()`, gives 0.80.

So the limit could go up without shorter steps. Raising it with the old order does run away: `tests/mutate.py` plants that bug and the stability test catches it.

### The input between two samples

The filter gets one value per sample, 22 cycles, and takes three steps in that time. Upstream gives all of them the new value. The first two are then too early, against a high pass output that has the new value at the right time, and the high pass is too strong below the cutoff and too weak at it.

Now the steps between the samples use the middle of a curve through the last three samples, `(9*new + 9*last - 2*older)/16`, and only the last step uses the new one. The average of two samples repairs the high pass as well, but loses up to 4.7 dB in the band pass below 12.5 kHz. The third sample brings most of that back.

Worst error against the ideal filter in dB, tones from a quarter of the cutoff to twice the cutoff, on the 8580 (7 curves of the 6581 are within 0.4 dB of these):

| Cutoff | Resonance | Low before, after | Band before, after | High before, after |
|---|---|---|---|---|
| 2 to 4 kHz | 0 | 0.5, 0.7 | 0.4, 0.7 | 2.6, 0.9 |
| 4 to 6.2 kHz | 0 | 0.5, 0.8 | 0.6, 0.8 | 4.8, 1.3 |
| 6.2 to 8.6 kHz | 0 | 0.8, 0.7 | 1.0, 0.7 | 9.5, 1.6 |
| 8.6 to 10.5 kHz | 0 | 1.1, 0.7 | 1.4, 1.4 | 10.7, 1.5 |
| 10.5 to 12.5 kHz | 0 | 1.3, 0.8 | 1.5, 2.2 | 9.6, 1.5 |
| 2 to 4 kHz | 15 | 0.5, 0.6 | 0.3, 0.5 | 1.1, 0.5 |
| 4 to 6.2 kHz | 15 | 0.6, 0.8 | 0.5, 0.7 | 2.5, 0.8 |
| 6.2 to 8.6 kHz | 15 | 0.9, 0.9 | 0.8, 0.8 | 5.0, 1.2 |
| 8.6 to 10.5 kHz | 15 | 1.1, 0.9 | 0.6, 1.1 | 6.5, 1.5 |
| 10.5 to 12.5 kHz | 15 | 1.4, 1.1 | 0.7, 1.5 | 8.2, 1.9 |

The 8580 ends at 12 kHz. Some 6581 curves go on to 16 kHz, and there the high pass gains (10 to 1.5 dB) and the band pass loses (2.7 to 6.1 dB).

It costs about 14 instructions per sample on a Cortex-M33 and 8 bytes of RAM.

### Measured
Tones at half, once and twice the cutoff, on the 8580 and three 6581 curves, for low, band and high pass. Largest difference in dB, measured at the frequency of the tone:

| Cutoff | Resonance | Fast path to `clock()` | Fast path to ideal | `clock()` to ideal |
|---|---|---|---|---|
| up to 2 kHz | 0 | 4.7 | 0.4 | 4.8 |
| 2 to 4 kHz | 0 | 3.8 | 0.8 | 3.4 |
| 4 to 8 kHz | 0 | 12.5 | 1.9 | 10.7 |
| 8 to 12 kHz | 0 | 6.7 | 2.2 | 7.4 |
| 12 to 16 kHz | 0 | 6.7 | 8.3 | 7.0 |
| up to 2 kHz | 15 | 1.3 | 0.2 | 1.4 |
| 2 to 4 kHz | 15 | 1.8 | 0.5 | 1.4 |
| 4 to 8 kHz | 15 | 5.3 | 1.0 | 4.3 |
| 8 to 12 kHz | 15 | 3.7 | 1.5 | 3.2 |
| 12 to 16 kHz | 15 | 5.8 | 4.7 | 4.4 |

- The fast path is the closer one in the 8 rows up to 12 kHz. `clock()` loses accuracy at low cutoffs because it rounds very small products away, and at high ones because its input stands still for 22 steps.
- With the old limit the error above 8 kHz was 11 to 28 dB.

Stability, on the 8580 and all 20 curves of the 6581, at cutoff 2047, resonance 0 and 15, all seven modes, three voices at full level whose harmonics meet at the cutoff, for 3 seconds:

- Nothing runs away, and no mode clips that does not come within 3 dB of it with `clock()`, which is too quiet there.
- The loudest mode peaks no higher than the same signal through `clock()`.
- One second after the gates close the output is perfectly still.

Cost, at 44.1 kHz with a Cortex-M33 build:

- Filter steps per sample: 3 before, 3 after.
- Instructions per step: about 30 before and 23 after on the 8580, about 88 before and 23 after on the 6581. The 6581 gains because the distortion path is skipped at distortion 0.

The tests are in `tests/test_sid.cpp` and print the numbers.
