# Line outs of the instruments

Copyright (C) 2026 Robert Mech. Licensed CERN-OHL-S-2.0, see `../LICENSE`.

The band is recorded from a mixer: every instrument's line out into it, and the mix into a PC (decided by the owner 2026-12-21, see [docs/recorder.md](../../docs/recorder.md)). Today the instruments have only their MAX98357A amp, which drives a speaker and must not go into a mixer. So each one gets a PCM5102A DAC module on the same three I2S wires as its amp, as [docs/band.md](../../docs/band.md) plans under "Hardware to settle". Nothing of it has been on a bench yet. Prices were looked up on 2026-12-21 and change often.

All three pictures are drawn by `hardware/tools/gen_line_out_wiring.py`.

## What is the same for all

- The three I2S pins of the board already have a jumper to the amp. The DAC hangs on a split of each, a dot in the pictures: a Y jumper (one female to two female), or three female-to-male jumpers into one row of a small breadboard and two more from that row to the amp and the DAC.
- The DAC takes the same signals as the amp: bit clock, left and right clock, data. Nothing in the firmware changes for it. That it plays the format our boards send is inferred from both chips taking standard I2S, not tried.
- Its power: 3.3 to 5 V on VIN (module documentation), from a 3V3 or 5V pin that is still free.
- On the back of the purple module set the four pads: FLT to L (normal filter), DEMP to L (no de-emphasis), XSMT to H (not muted), FMT to L (I2S). Many modules come set like this. Once powered, XSMT must read 3.3 V, or the DAC stays muted. What the four pins do is from TI's datasheet as quoted by module documentation.
- Close the solder pad next to SCK, which ties it to GND, so that the DAC makes its own clock from BCK. A module without that pad gets a jumper from SCK to a free GND. A floating SCK gives noise or silence (module documentation).
- The Adafruit PCM5102 board (below) needs neither: its control pins default to the right values, and its MCK pin may stay empty. Its pins are named VIN, GND, BCK, WSEL (for LCK) and DIN.
- Speaker and line out sound together. Unplug the speaker while the line out is recorded. A jack that switches the speaker off when a plug is in is planned, not built.
- The output is 2.1 V RMS at full scale into 1 kOhm or more (TI). It goes into a line input of the mixer, never into a speaker or a microphone input, and it cannot drive headphones. The sound is mono: the same on left and right, so one channel into a mono line input is enough.

## The SID

![The SID with a line out](sid.png)

The test module of [../test_module/README.md](../test_module/README.md), wires 1 to 9 unchanged, plus:

| Wire | From | To | What it does |
|---|---|---|---|
| 10 | split of 2 (Zero GP9) | DAC BCK | bit clock |
| 11 | split of 3 (Zero GP10) | DAC LCK | left and right clock |
| 12 | split of 4 (Zero GP11) | DAC DIN | the samples |
| 13 | ESP32 5V | DAC VIN | supply, from the ESP32's USB |
| 14 | ESP32 G | DAC GND | ground |

- The Zero's 5V and GND pins already carry wires 1 and 5, so the DAC takes its power from the ESP32's free 5V and G pins. All grounds are joined already through wires 5 and 6.

## The synth on a stock ESP32

![The synth on an ESP32-DevKitC with a line out](synth.png)

An ESP32-DevKitC V4 with 38 pins, the pin names as in Espressif's user guide. The amp on LRC IO25, BCLK IO26, DIN IO27 as in [host/synth-unit/README.md](../../host/synth-unit/README.md). Boards with 30 pins name them D25, D26 and D27 and have them in another place: go by the names.

| Wire | From | To | What it does |
|---|---|---|---|
| 1 | ESP32 5V | Amp VIN | amp power |
| 2 | ESP32 IO26 | Amp BCLK | bit clock |
| 3 | ESP32 IO25 | Amp LRC | left and right clock |
| 4 | ESP32 IO27 | Amp DIN | the samples |
| 5 | ESP32 GND | Amp GND | ground |
| 6 | split of 2 | DAC BCK | bit clock |
| 7 | split of 3 | DAC LCK | left and right clock |
| 8 | split of 4 | DAC DIN | the samples |
| 9 | ESP32 3V3 | DAC VIN | supply |
| 10 | ESP32 GND | DAC GND | ground |

- Wires 1 to 5 are the amp as the synth's README gives its pins. It has no picture of its own for this board, so this one is it.

## The synth on an ESP32-S3

![The synth on an ESP32-S3 with a line out](synth_s3.png)

Wires 1 to 5 as in [../synth_unit/wiring.png](../synth_unit/wiring.png): BCLK 4, LRC 5, DIN 6. Then 6 to 8 are the splits to the DAC, 9 the ESP32's 3V3 to DAC VIN and 10 a G of the ESP32 to DAC GND.

## Parts

For each instrument, with the price on 2026-12-21 and whether it came from a search listing:

| Part | Why | Where | Price |
|---|---|---|---|
| PCM5102A DAC module, the purple one with a jack | the line out, 112 dB (TI) | [marketplace listing](https://www.walmart.com/ip/High-Fidelitys-PCM5102-I2S-DAC-Decoder-Module-Board-For-Raspberry-Arduino-Projects-With-Losslessly-Audios-Conversion/17539373801). The chip: [TI PCM5102A](https://www.ti.com/product/PCM5102A) | 8.07 USD (search listing) |
| or the Adafruit PCM5102 board | the same from a maker, nothing to solder | [Adafruit 6250](https://www.adafruit.com/product/6250) | 4.95 USD (search listing, the guide showed it out of stock) |
| Half-size breadboard | the three splits, one row each | [Adafruit 64](https://www.adafruit.com/product/64) | 4.95 USD (search listing, shown out of stock) |
| Female-to-male jumpers | from the board's pins into the breadboard and out to the amp and DAC | [Adafruit 826](https://www.adafruit.com/product/826), 40 pieces | 3.95 USD (search listing) |
| Female-to-female jumpers | power and ground of the DAC | [Adafruit 266](https://www.adafruit.com/product/266), 40 pieces | 3.95 USD (search listing) |
| Hosa CMP-153 | the DAC's 3.5 mm jack to two 6.35 mm line inputs of the mixer | [Sweetwater](https://www.sweetwater.com/store/detail/CMP153--hosa-cmp-153-stereo-breakout-3.5mm-trs-to-dual-1-4-inch-ts-3-foot) | 8.95 USD (an old search listing) |

Once for the band:

| Part | Why | Where | Price |
|---|---|---|---|
| Behringer Xenyx 802S | the mixer: line inputs for the instruments, two microphone preamps with phantom power, and the mix over USB into a PC, 48 kHz 16 bits (a retailer's page). How many inputs take a 6.35 mm jack was not checked: SID, synth, the piano behind the MIDI bridge and the recorder are four sources | [Sweetwater](https://www.sweetwater.com/store/detail/802S--behringer-xenyx-802s-8-channel-analog-streaming-mixer) | 98.88 USD (search listing) |

Several boards on several USB supplies into one mixer may hum. [docs/band.md](../../docs/band.md) names audio isolation transformers as the cure, none is listed here because none has been needed yet.

## What was checked and what not

- Checked on primary sources: TI's product page of the PCM5102A (no master clock needed, 2.1 V RMS, 1 kOhm), Adafruit's guide to its board, Espressif's user guide of the DevKitC V4 for its pin names, the synth's README and the test module's README for the pins in use.
- From module documentation and search summaries, not checked on a module: the pin names and pads of the purple module and their defaults, that SCK has to be tied to GND there.
- Prices are from search results of 2026-12-21. Most pages were not opened, several were older snapshots.
- Not tried: any of this wiring, and whether the DAC plays what our boards send without a change.
