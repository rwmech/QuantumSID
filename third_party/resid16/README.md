# resid16

reSID 0.16 by Dag Lem, as changed for SIDKick-pico by Carsten Dachsbacher, with the 20 measured 6581 filter curves.

- Origin: https://github.com/frntc/SIDKick-pico, folder `Source/reSID16`, and `filterLUTs.h` from `Source`
- Commit: 252e91dc97bfb539f042ac0609f3f93936d8d2ac
- reSID files are GPL-2.0-or-later, `filterLUTs.h` is GPL-3.0-or-later. The notices in the files are unchanged.
- `LICENSE.SIDKick-pico` is that project's license file. Its hardware part covers the SIDKick-pico board, and nothing from the board is in here. `COPYING.reSID` and `AUTHORS.reSID` come with reSID.

Compile every `.cc` here. `sid_chip.cpp` in `engine/` is the only code that should include these headers, since they define short global names such as `Filter` and `Voice`.

## What was left out

The old combined waveform files (`wave6581_*`, `wave8580_*`), `version.cc`, `exodecr` and `reSID_LUT.h`. None of them is used by this version: the waveform tables are in `model_wave.h`.

## Changes

Each one is marked `QuantumSID` in the code.

- `filter.cc`: includes `stdint.h` instead of the pico-sdk. `evalType3` is switched off: it is not declared anywhere, so the file did not compile outside its own project, and nothing calls it.
- `filter.h`, `filter.cc`: `clock(delta_t)` updates the band pass first and uses the new value for the low pass, and the cutoff limit in that function goes from 4 kHz to 16 kHz. See below.
- `filter.h`: the 6581 distortion path is skipped when the distortion setting is 0, where it gave the same result as the plain path.
- `extfilt.h`: a 64 bit product, because a loud resonant signal could overflow 32 bits.
- `sid.cc`, `sid.h`: the two resampling methods are removed. They were the only code that used the heap.
- `sid.cc`, `sid.h`: added `envelopeLevel`, `waveformOn`, `prepareAttack`, `silenceEnvelopes` and `settleOutput`.

## Why the filter step changed

The cheap path steps the filter 8 cycles at a time with a plain Euler step. That is only stable if the cutoff is held under 4 kHz, so upstream clamps it there. Measured on the 8580 with a 1 kHz square wave, every cutoff setting above about 650 of 2047 gave exactly the same sound, and the top two thirds of a filter sweep did nothing. The 6581 stopped moving at about 1100.

Using the new band pass value in the low pass step (semi-implicit Euler) is stable up to 16 kHz at the same step and the same cost. It also removes the extra resonance the old step added as the cutoff went up. After the change the levels are within about 1 dB of an ideal 2 pole filter over the whole range. `tests/test_sid.cpp` keeps it that way.
