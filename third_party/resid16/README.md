# resid16

reSID 0.16 by Dag Lem, as changed for SIDKick-pico by Carsten Dachsbacher, with the 20 measured 6581 filter curves.

- Origin: https://github.com/frntc/SIDKick-pico, folder `Source/reSID16`, and `filterLUTs.h` from `Source`
- Commit: 252e91dc97bfb539f042ac0609f3f93936d8d2ac
- reSID files are GPL-2.0-or-later, `filterLUTs.h` is GPL-3.0-or-later. The notices in the files are unchanged.
- `LICENSE.SIDKick-pico` is that project's license file. Its hardware part covers the SIDKick-pico board, and nothing from the board is in here. `COPYING.reSID` and `AUTHORS.reSID` come with reSID.

Compile every `.cc` here. Only `engine/sid_chip.h` includes these headers, because they define short global names such as `Filter` and `Voice`. `engine/engine.h` does not pull them in.

## What was left out

The old combined waveform files (`wave6581_*`, `wave8580_*`), `version.cc`, `exodecr` and `reSID_LUT.h`. None of them is used by this version: the waveform tables are in `model_wave.h`.

## Changes

Each one is marked `QuantumSID` in the code.

- `filter.cc`: includes `stdint.h` instead of the pico-sdk. `evalType3` is switched off: it is not declared anywhere, so the file did not compile outside its own project, and nothing calls it.
- `filter.h`, `filter.cc`: `clock(delta_t)` updates the band pass first and uses the new value for the low pass, and the cutoff limit in that function goes from 4 kHz to 16 kHz. See below.
- `filter.h`: the 6581 distortion path is skipped when the distortion setting is 0, where it gave the same result as the plain path.
- `extfilt.h`: a 64 bit product, because a loud resonant signal could overflow 32 bits.
- `sid.cc`, `sid.h`: the two resampling methods are removed. They were the only code that used the heap.
- `sid.cc`, `sid.h`: added `envelopeLevel`, `waveformOn`, `prepareAttack`, `prepareRelease`, `startFresh` and `settleOutput`.

## Why the filter step changed

reSID has two ways to clock the filter. `clock()` goes one cycle at a time. `clock(delta_t)`, the only one fast enough here, takes steps of 8 cycles, and upstream holds the cutoff under 4 kHz in it. The comment at `w0_ceil_dt` gives the reason: the filter becomes unstable above that. The effect is large. On the 8580 every cutoff setting above about 650 of 2047 gave exactly the same sound, so the top two thirds of a filter sweep did nothing. The 6581 stopped at about 1100.

The limit belongs to the order of the calculation. Upstream works out the new band pass and the new low pass from the old values. Now the band pass goes first and the low pass uses its new value (semi-implicit Euler, the usual form of a digital state variable filter). With `w` the cutoff in radians per second, `dt` the step and `Q` the resonance (0.707 to 1.7 here):

- Old order: stable while `w * dt < 1/Q`. At full resonance that is 0.59, a cutoff of 11.7 kHz with 8 cycle steps. Well below it there is already too much resonance.
- New order: stable while `w * dt < sqrt(4 + 1/Q^2) - 1/Q`. The smallest value is 1.03 at resonance 0, a cutoff of 20.6 kHz with 8 cycle steps. The limit of 16 kHz, the same as in `clock()`, gives 0.80.

So the limit could go up without shorter steps. Raising it with the old order does run away: `tests/mutate.py` plants that bug and the stability test catches it.

### Measured

Tones at half, once and twice the cutoff, on the 8580 and three 6581 curves, for low, band and high pass. Largest difference in dB, measured at the frequency of the tone:

| Cutoff | Resonance | Fast path to `clock()` | Fast path to ideal | `clock()` to ideal |
|---|---|---|---|---|
| up to 2 kHz | 0 | 4.6 | 1.0 | 4.8 |
| 2 to 4 kHz | 0 | 1.6 | 2.5 | 3.4 |
| 4 to 8 kHz | 0 | 2.3 | 8.9 | 10.7 |
| 8 to 12 kHz | 0 | 3.1 | 7.2 | 7.4 |
| 12 to 16 kHz | 0 | 4.2 | 3.7 | 7.0 |
| up to 2 kHz | 15 | 1.3 | 0.4 | 1.4 |
| 2 to 4 kHz | 15 | 1.0 | 1.0 | 1.4 |
| 4 to 8 kHz | 15 | 2.5 | 2.6 | 4.3 |
| 8 to 12 kHz | 15 | 1.7 | 4.5 | 3.2 |
| 12 to 16 kHz | 15 | 3.9 | 4.9 | 4.4 |

- The fast path is the closer one in 8 of the 10 rows. `clock()` loses accuracy at low cutoffs because it rounds very small products away.
- The larger errors above 4 kHz are in both. They come from feeding the filter one voice value per sample, 22 cycles, and are largest for the high pass.
- With the old limit the error above 8 kHz was 11 to 28 dB.
- Steps of 4 cycles instead of 8 change these numbers by up to 3 dB, some for the better and some for the worse, and would double the work.

Stability, on the 8580 and all 20 curves of the 6581, at cutoff 2047, resonance 0 and 15, all seven modes, three voices at full level whose harmonics meet at the cutoff, for 3 seconds:

- Nothing runs away, and no mode clips that does not also clip with `clock()`.
- The loudest mode peaks at most 1.3 dB above the same signal through `clock()`. Quiet modes can differ more, up to 4.7 dB for the high pass at 12 kHz, where the peak stays below the input's own.
- One second after the gates close the output is perfectly still.

Cost, at 44.1 kHz with a Cortex-M33 build:

- Filter steps per sample: 3 before, 3 after.
- Instructions per step: about 30 before and 21 after on the 8580, about 88 before and 21 after on the 6581. The 6581 gains because the distortion path is skipped at distortion 0.

The tests are in `tests/test_sid.cpp` and print the numbers.
