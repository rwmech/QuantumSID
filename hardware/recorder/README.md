# Wiring and parts of the recorder

Copyright (C) 2026 Robert Mech. Licensed CERN-OHL-S-2.0, see `../LICENSE`.

The recorder is an instrument that records loops from a guitar, a voice or any line source and plays them in the band. Its design is in [docs/recorder.md](../../docs/recorder.md). Nothing of it is built: there is no firmware yet, and the wiring below has not been on a bench. Prices were looked up on 2026-12-21 and change often.

![Wiring of the recorder](wiring.png)

Drawn by `hardware/tools/gen_recorder_wiring.py`. Parts: an ESP32-S3 N16R8 dev board (two USB-C ports), a PCM1808 ADC module, a PCM5102A DAC module, a 3.5 mm jack breakout and 15 female-to-female jumpers.

## Wires

| Wire | From | To | What it does |
|---|---|---|---|
| 1 | ESP32 5V | ADC 5V | analog supply of the ADC |
| 2 | ESP32 3V3 | ADC 3.3V | digital supply of the ADC |
| 3 | ESP32 G | ADC GND | ground |
| 4 | ESP32 41 | ADC SCK | master clock, 256 times the sample rate |
| 5 | ESP32 1 | ADC BCK | bit clock |
| 6 | ESP32 42 | ADC LRC | left and right clock |
| 7 | ADC OUT | ESP32 2 | the recorded samples |
| 8 | ESP32 3V3 | DAC VIN | supply of the DAC |
| 9 | ESP32 G | DAC GND | ground |
| 10 | ESP32 6 | DAC BCK | bit clock |
| 11 | ESP32 4 | DAC LCK | left and right clock |
| 12 | ESP32 5 | DAC DIN | the samples to play |
| 13 | jack TIP | ADC L | left input |
| 14 | jack RING1 | ADC R | right input |
| 15 | jack SLEEVE | ADC G | ground of the input |

Before the wires go on:

- Plug in the port marked COM with no wire on the board and measure the 5V pin against GND: about 5 V. Some boards feed that pin only after a jumper is closed.
- On the back of the DAC set the four pads: FLT to L, DEMP to L, XSMT to H, FMT to L. Many modules come set like this, check with a meter that XSMT is at 3.3 V once powered, or the DAC stays muted.
- Close the solder pad next to the DAC's SCK pin, which ties SCK to GND: the DAC then makes its own clock. A module without that pad gets a jumper from SCK to a free G of the ESP32 instead.
- The ADC's FMT, MD0 and MD1 stay without a wire. The module holds them low, which is I2S and slave mode, as the ESP32 needs it. Read from the documentation of a project that uses this module, not checked on a module here.
- Pin order differs between makes of both modules and of jack breakouts. Wire by the printed names.

## Why these pins

- Two I2S ports, I2S0 for the DAC on GPIO 4, 5 and 6, and I2S1 for the ADC on GPIO 41, 1, 42 and 2. So every pin takes one jumper and nothing has to be split. Both ports are clocked from the same 160 MHz PLL of the chip, so they run at the same rate.
- The PCM1808 needs a master clock of 256, 384 or 512 times the sample rate on SCK, also as a slave, and 64 bit clocks a frame in slave mode (TI's datasheet, as quoted by a search, the PDF was not opened here). So I2S1 sends MCLK and uses 32-bit slots. On the ESP32-S3 the master clock can go to any GPIO through the GPIO matrix (ESP-IDF 5.4, `i2s_common.c`). On a stock ESP32 it is only GPIO 0, 1 or 3.
- The PCM5102A needs no master clock: its PLL makes one from BCK (TI's product page).
- Left alone, as Espressif's design guidelines for the ESP32-S3 say: 0, 3, 45 and 46, which decide how the chip starts; 19 and 20, the USB port; 33 to 37, taken by the octal PSRAM of an N16R8; 43 and 44, the console. 48 is the light on the board.
- 39 to 42 are the chip's JTAG pins. They are free while the board is debugged over its USB port, as ours are, and may change state for a moment at power-up, which does the ADC no harm.

## Line levels

- The line in takes line level only: phone, keyboard, piano out, a mixer, the line out of another instrument. Full scale of the PCM1808 is 3 V peak to peak, about 1.06 V RMS (TI). Its input impedance was not found on TI's product page.
- A guitar or a microphone needs something in front, see below.
- The line out is the 3.5 mm jack on the DAC module. 2.1 V RMS at full scale, for loads of 1 kOhm and more (TI). It cannot drive headphones.

## Parts

Each with what it is for, where, the price on 2026-12-21, and whether the page was opened or the price came from a search listing.

The pick, about 30 USD:

| Part | Why | Where | Price |
|---|---|---|---|
| ESP32-S3-DevKitC-1-N16R8 | the board of every instrument: 8 MB PSRAM for about 80 s of audio, 16 MB flash | [Mouser 356-ESP32S3DKC1N16R8](https://www.mouser.com/ProductDetail/356-ESP32S3DKC1N16R8), Espressif's board. Clones from marketplaces work as well, as on the bench now | 13.24 USD, on backorder (search listing). Marketplace clones about 12 USD |
| PCM1808 ADC module | line in, 24 bits, 99 dB (TI) | [marketplace listing](https://www.walmart.com/ip/PCM1808-Audio-Decoder-Module-24-bit-ADC-Board-for-Audio-Signal-Development/20564312909). The chip alone: [TI PCM1808](https://www.ti.com/product/PCM1808) | 9.18 USD (search listing) |
| PCM5102A DAC module, the purple one with a jack | line out, 112 dB (TI) | [marketplace listing](https://www.walmart.com/ip/High-Fidelitys-PCM5102-I2S-DAC-Decoder-Module-Board-For-Raspberry-Arduino-Projects-With-Losslessly-Audios-Conversion/17539373801) | 8.07 USD (search listing) |
| or the Adafruit PCM5102 board | the same chip from a maker, with nothing to solder: the control pins default to normal filter, no de-emphasis, not muted, I2S. Its pins are named VIN, GND, BCK, WSEL (for LCK), DIN and MCK (for SCK, may stay empty) | [Adafruit 6250](https://www.adafruit.com/product/6250) | 4.95 USD (search listing, the guide showed it out of stock) |
| 3.5 mm jack breakout | the line in socket | [SparkFun BOB-11570](https://www.sparkfun.com/sparkfun-trrs-3-5mm-jack-breakout.html) | 4.50 USD (search listing). A stereo plug in this four-contact socket: TIP left, RING1 right, SLEEVE ground, RING2 stays empty |
| Female-to-female jumpers, 15 cm | the wires | [Adafruit 266](https://www.adafruit.com/product/266), 40 pieces | 3.95 USD (search listing) |

The other two ways to the recorder, see docs/recorder.md for what each costs:

| Part | Why | Where | Price |
|---|---|---|---|
| AI-Thinker ESP32-Audio-Kit (ESP32-A1S) | one board with codec, microphones, headphone and speaker outputs, line in and an SD slot, no wiring. A classic ESP32: less memory, no USB host. Its codec is an ES8388 or an AC101 depending on the revision, check before buying | [LaskaKit](https://www.laskakit.cz/ai-thinker-esp32-audio-kit). Seeed lists it as discontinued: [Seeed 107990093](https://www.seeedstudio.com/Ai-Thinker-A1S-Wi-Fi-BT-Audio-Development-Kit-p-3160.html) | 28.67 EUR without VAT at LaskaKit, 16.90 USD at Seeed when it sold it (search listings) |
| Behringer U-Phoria UM2 | a USB audio interface that fits the S3's port on paper: USB 1.1, 44.1 and 48 kHz, instrument input of 1 MOhm, XLR with 48 V, direct monitor switch, class compliant (maker's page, opened) | [Behringer](https://www.behringer.com/en/products/0805-AAL), [Sweetwater](https://www.sweetwater.com/store/detail/UM2usb--behringer-u-phoria-um2-usb-audio-interface) | 43.90 USD (search listing) |

The UM2 on the recorder's USB port is untried: Espressif's driver handles USB Audio 1.0 only, and the port powers the interface. Its analog outputs into the line in work without any of that.

## Guitar and microphone

- Guitar: a DI box, or the line or headphone out of an amp or a pedal, into the line in. The [Behringer Ultra-DI DI100](https://www.sweetwater.com/store/detail/DI100--behringer-ultra-di-di100-1-channel-active-microphone-instrument-direct-box), an active DI box, 45.90 USD (search listing), takes the guitar and gives a microphone level signal for a mixer's microphone input.
- Microphone: a small mixer with microphone preamps and phantom power, its output into the line in. The mixer below has two. A microphone straight into the line in is far too quiet.
- So the usual chain for a voice: microphone into the mixer, the mixer's output into the recorder. For a guitar: guitar into the DI box, the DI box into the mixer, or the guitar amp's line out straight into the recorder.

## Cables and the mixer for recording the band

The band is recorded from the mixer's output (decided by the owner 2026-12-21). The line outs of the other instruments are in [../line_out/README.md](../line_out/README.md).

| Part | Why | Where | Price |
|---|---|---|---|
| Behringer Xenyx 802S | small mixer with two microphone preamps and phantom power, and a USB stream of the mix, 48 kHz 16 bits, which a PC records without a driver (a retailer's page says UAC2 class compliant). How many of its inputs take a 6.35 mm jack was not checked: four sources (SID, synth, piano, recorder) need four line inputs | [Sweetwater](https://www.sweetwater.com/store/detail/802S--behringer-xenyx-802s-8-channel-analog-streaming-mixer) | 98.88 USD (search listing) |
| Hosa CMP-153 | from a 3.5 mm line out to two 6.35 mm inputs of the mixer | [Sweetwater](https://www.sweetwater.com/store/detail/CMP153--hosa-cmp-153-stereo-breakout-3.5mm-trs-to-dual-1-4-inch-ts-3-foot) | 8.95 USD (an old search listing) |
| A 3.5 mm stereo cable, plug to plug | the loopback test, from the recorder's line out to its line in, and a phone into the line in | any shop | not looked up |
| A cable from the mixer's main or record out to a 3.5 mm plug | the mix into the recorder, later | depends on the mixer's sockets, not checked | not looked up |

## What was checked and what not

- Checked on primary sources: the TI product pages of both chips (resolution, SNR, full scale, clocks), Espressif's design guidelines for the pins of the ESP32-S3, ESP-IDF 5.4's I2S driver for where MCLK may go and for the shared clocks in full duplex, Behringer's page of the UM2, Adafruit's guide to its PCM5102 board.
- From the documentation of other projects or retailers, not checked on a part: the pin names of the PCM1808 module and that its mode pins default low, the pins and pads of the purple PCM5102A module and its defaults, the 802S's USB stream, the Audio Kit's codec and memory.
- Prices are from search results of 2026-12-21. Pages were not opened for most of them, and several were older snapshots.
- Not tried: any of this wiring. The first step on the bench is the recorder alone, see "In this order" in docs/recorder.md.
