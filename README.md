# QuantumSID

Small instruments that are to play together as a band. Each one is a low-cost board with its own sound, speaker and web page, and works alone. A main board with one USB MIDI keyboard plays them all by radio. Firmware and hardware are open source.

The first instrument is the SID, the sound of the Commodore 64 in software. It plays .sid tunes and turns a MIDI keyboard into a SID synth. It works today. The band around it is being built.

Want to add an instrument of your own? [Make an instrument](docs/make-an-instrument.md) says how, for you and for the coding tool you use.

![The main board on the left, the instruments on the right, and what connects them](docs/band.png)

## What exists today

State of 2026-12-20:

| Part | What it is | State |
|---|---|---|
| SID | C64 tunes and a synth with 112 sounds, on an RP2350-Zero and an ESP32-S3 | Works on real boards: tunes, web page, MIDI keyboard |
| Main board | ESP32-S3 without a sound of its own. Keyboard, knobs and clock for the whole band | First version. It starts on a real board and its page answers. It has played a SID only in tests on a PC |
| Synth | FM, analog and piano sounds on one ESP32-S3, with the [AMY](https://github.com/shorepine/amy) engine | Passes its tests on a PC, has never run on a board. The code is not in this branch yet |
| MIDI bridge | An ESP32-S3 without a sound. It is to pass the notes of the band on to other gear, such as a digital piano in another room | Being built |
| Drums and samples, looper, tracker, line out | | Planned, not started |

So the SID is the one to build now, and the band is for those who want to try unfinished things. How long a key takes by radio has not been measured yet. You would be among the first, so expect to find faults.

![The web page of the SID: three voices on scopes, the filter curve, a list of tunes and the player keys](docs/web-player.png)

The web page of the SID, running against a stand-in for the boards on a PC. All tunes, authors and groups in the picture are made up.

## Build the SID

You need:

- RP2350-Zero (Waveshare or a clone)
- MAX98357A I2S amp breakout and a 4 or 8 ohm speaker
- ESP32-S3 N16R8 dev board with two USB-C ports
- 9 female-to-female jumper wires and two USB-C cables that carry data. No breadboard, resistors or diodes.
- Pin headers on all three boards, because the jumpers plug onto them. Many boards come with the headers loose, then you need a soldering iron.
- For a MIDI keyboard: a USB-C OTG adapter. Many boards also need a solder bridge before they power the keyboard, see the wiring page.

On the PC you need Python 3.7 or later, git and PlatformIO. The firmware page says how to get PlatformIO and the one command that installs the compiler for the Zero. There are no ready-made firmware files yet, you build them from source.

Then, in this order:

- Get the code with `git clone https://github.com/rwmech/QuantumSID.git`. GitHub's ZIP file will not do: it leaves out the submodules, two outside projects that the builds need. The pages below give the commands that fetch them.
- Wire the boards: [wiring](hardware/test_module/README.md), with a diagram. Leave wires 7, 8 and 9 off until the Zero has made its first sound.
- Flash the Zero and hear the first sound: [firmware](firmware/README.md). The ESP32 stays unplugged for this.
- Unplug the Zero, add wires 7, 8 and 9, and power both boards at about the same time. Flash the ESP32 and open its web page: [web player](host/esp32-web/README.md).

To try the main board you need a second ESP32-S3 N16R8 and nothing else: [main board](host/esp32-web/main_board/README.md). The keyboard then goes into that one.

## What the SID does

- Emulates one SID, as a 6581 or an 8580, with three voices and the filter. There are 20 measured filter curves for the 6581.
- Runs .sid files on a small C64 in software. PSID tunes are what it is made for. RSID tunes are tried, but many need a whole C64.
- Keeps up to 2000 tunes and works out how long most of them are, which the files do not say.
- Plays 112 factory sounds and your own, one sound across up to three voices, or three sounds at once. A SID has three voices, so three notes at once is the most.
- Has a web page with a player, a list of sounds with a search and a demo of each, a sound editor, MIDI setup and a live view of the three voices.
- Takes knobs, buttons, pads and aftertouch: click the small knob beside any control on the page, then turn yours. Each keyboard has its own profile, which comes back when you plug it in.
- Shows on a light what plays. Its brightness goes from 0 to 100.

The sound module behind it, the RP2350-Zero with the amp, also works without the ESP32. Any board with a serial port can drive it: play, pause, stop, volume, notes, sounds, and raw SID register writes like a C64 POKE. All commands are in [docs/protocol.md](docs/protocol.md). It has a demo tune and a test console over USB.

## How the band works

An instrument joins like this. It is being built right now:

- Power it up and open the Live page of the main board. The page looks for instruments by itself, and Scan now looks at once.
- Press Add to the band. There is no password and nothing to set on the instrument.
- It comes back by itself after every power-up. Switch off Always connect this instrument on its card, and it stays only until it or the main board is switched off or restarts.
- Remove from the band makes it play by itself again.

The firmware in this repository still has the first version: you choose the band on the page of the instrument, then add it on the page of the main board.

What happens then:

- You pick an instrument on the main board, and your keyboard and knobs play that one.
- Someone else can play an instrument directly while it is in the band.
- An instrument also works alone, with its own keyboard and page.

The whole plan, with pictures: [docs/band.md](docs/band.md).

## Before you put it on your network

- Anyone on your network can open the web pages and install new firmware through them. There is no login and no password. Do not forward them to the internet.
- Each board also has an open network of its own. The SID uses it for setup and when your Wi-Fi is gone. The one of the main board is always on. Anyone in range can join it and install firmware: [what that means](host/esp32-web/README.md#what-an-open-network-means).
- Anyone with a main board in range can add an instrument that is free.

## Planned, not built

- Looper on every instrument and on the main board, and a tracker for whole songs
- Drums and samples from WAV files
- Line out for a mixer
- For the SID module: commands over I2C, tunes stored in the module itself and copied over USB, sound effects over a playing tune

The whole list is in [docs/plan.md](docs/plan.md).

## Inside the SID

[![The ESP32 on the left, the sound module on the right, and the serial link that joins them](docs/architecture/overview.png)](docs/architecture.md)

More pictures, and how a tune or a key press gets to the speaker: [docs/architecture.md](docs/architecture.md).

A circuit board of its own comes later. `hardware/` holds a v0.1 draft of the sound module (socketed Zero and amp, Qwiic, host header). It is not routed and will change, so do not order it.

## Repository layout

- [firmware/](firmware/README.md) RP2350 firmware of the SID: sound output, serial link, console, status light.
- [engine/](engine/README.md) the SID sound engine: SID, .sid player, keyboard synth. Also builds on a PC.
- [common/](common/README.md) messages, sound tables and factory sounds, shared by the boards.
- [host/](host/README.md) the ESP32-S3 side: web player of the SID, and the main board.
- [tests/](tests/README.md) PC tests for `engine/` and `common/`.
- [hardware/](hardware/README.md) wiring and the draft board. Licensed CERN-OHL-S-2.0.
- [third_party/resid16/](third_party/resid16/README.md) the imported SID emulation.
- `docs/` the [band](docs/band.md), how its boards [talk](docs/band-protocol.md), the [protocol](docs/protocol.md) of the SID module, [plan](docs/plan.md) and [architecture](docs/architecture.md).

## Licensing

This project uses two licenses:

- Firmware, host libraries, tools and everything outside `hardware/`: GNU GPL version 3 or (at your option) any later version, see `LICENSE`.
- Everything in `hardware/`: CERN Open Hardware Licence version 2, strongly reciprocal (CERN-OHL-S-2.0), see `hardware/LICENSE`.

The SID emulation in `third_party/resid16/` is reSID 0.16 by Dag Lem (GPL version 2 or later), as changed for [SIDKick-pico](https://github.com/frntc/SIDKick-pico) by Carsten Dachsbacher. Its 6581 filter curves (GPL version 3 or later) are derived from measurements by Antti S. Lankila.

The finished firmware also contains code that is not ours. On the Zero: pico-sdk (BSD-3-Clause) and TinyUSB (MIT). On the ESP32: ESP-IDF (Apache-2.0, some parts under other licences) and esp_littlefs (MIT) with littlefs (BSD-3-Clause).

### What you need to do, in plain words

Using it for yourself: nothing. Build it, flash it, hack it.

If you share or sell the firmware, or devices with the firmware on them:
- Include a copy of the GPLv3 license.
- Give everyone who gets it the complete source code for the exact version they got, or a written offer to provide it.
- Keep the existing copyright and license notices.
- Any changes you make to the firmware must also be released under GPLv3 or later.

If you make or sell boards built from the hardware design:
- Tell everyone who gets a board where the design files are (a link to this repository is fine), or give them the files.
- Keep the existing copyright and license notices.
- If you change the design, or include it in a bigger board of your own, publish your complete design under CERN-OHL-S-2.0 too.

Using a finished QuantumSID module as a part inside your own product does not by itself require you to open up your product's design. See `hardware/README.md` for details.

This is a plain summary, not legal advice. The license files are what count.

Copyright (C) 2026 Robert Mech
