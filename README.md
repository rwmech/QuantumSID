# QuantumSID

A low-cost sound module with the sound of the Commodore 64. It emulates the C64's SID chip, plays .sid tunes by itself, and turns a MIDI keyboard into a SID synth. Any board with a serial port can drive it. An ESP32-S3 with a web page is included as a ready-made host.

Status, 2026-12-19: the firmware for both boards builds and passes its tests on a PC. On real boards the module plays its demo tune and .sid files that the ESP32 sends it, and the web page is in use. A MIDI keyboard, and a phone that opens the setup page by itself, have not been tested on them yet. If you build one now, you are among the first, so expect to find faults.

![The web page of the ESP32-S3: three voices on scopes, the filter curve, a list of tunes and the player keys](docs/web-player.png)

The web page, running against a stand-in for the boards on a PC. All tunes, authors and groups in the picture are made up.

## Start here

You need:

- RP2350-Zero (Waveshare or a clone)
- MAX98357A I2S amp breakout and a 4 or 8 ohm speaker
- ESP32-S3 N16R8 dev board with two USB-C ports
- 9 female-to-female jumper wires and two USB-C cables that carry data. No breadboard, resistors or diodes.
- Pin headers on all three boards, because the jumpers plug onto them. Many boards come with the headers loose, then you need a soldering iron.
- For a MIDI keyboard: a USB-C OTG adapter. Many boards also need a solder bridge before they power the keyboard, see the wiring page.

On the PC you need Python 3.7 or later, git and PlatformIO. The firmware page says how to get PlatformIO and the one command that installs the compiler for the Zero.

Then, in this order:

- Get the code with `git clone https://github.com/rwmech/QuantumSID.git`. GitHub's ZIP file will not do: it leaves out the submodules, two outside projects that the builds need. The pages below give the commands that fetch them.
- Wire the boards: [test module wiring](hardware/test_module/README.md), with a diagram. Leave wires 7, 8 and 9 off until the Zero has made its first sound.
- Flash the Zero and hear the first sound: [firmware](firmware/README.md). The ESP32 stays unplugged for this.
- Unplug the Zero, add wires 7, 8 and 9, and power both boards at about the same time. Flash the ESP32 and open its web page: [web player](host/esp32-web/README.md).

There are no ready-made firmware files yet, you build both from source. Those pages say what you need for it.

## What it does

The module (RP2350-Zero and amp):

- Emulates one SID, as a 6581 or an 8580, with three voices and the filter. There are 20 measured filter curves for the 6581.
- Runs .sid files on a small C64 in software. PSID tunes are what it is made for. RSID tunes are tried, but many need a whole C64.
- Works as a keyboard synth: 112 factory sounds in 128 slots, one sound across up to three voices, or three sounds at once. A SID has three voices, so three notes at once is the most.
- Has a demo tune and a test console over USB, so it makes sound without any host.
- Takes commands over a serial link (UART): play, pause, stop, volume, notes, sounds, and raw SID register writes like a C64 POKE. All of them are in [docs/protocol.md](docs/protocol.md).

The web player (ESP32-S3):

- Keeps your .sid files, up to 2000 of them, and sends the one you play to the module over the serial link.
- Has a player, a list of sounds with a search and a demo of each, a sound editor, MIDI setup and a live view of the three voices.
- Reads a USB MIDI keyboard. A key stops a playing tune and plays the sound you picked.
- Takes knobs, buttons, pads and aftertouch: click the small knob beside any control on the page, then turn yours. Each keyboard has its own profile, which comes back when you plug it in.

Anyone on your network can open the web page and install new firmware through it. There is no login and no password. Do not forward it to the internet. The web player's own network, which it uses for setup and when yours is gone, is open too: [what that means](host/esp32-web/README.md#what-an-open-network-means).

Planned, not built: commands over I2C, tunes stored in the module itself and copied over USB, sound effects over a playing tune. The whole list is in [docs/plan.md](docs/plan.md).

## How it fits together

[![The host side on the left, the sound module on the right, and the serial link that joins them](docs/architecture/overview.png)](docs/architecture.md)

More pictures, and how a tune or a key press gets to the speaker: [docs/architecture.md](docs/architecture.md).

## The full device

A board of its own comes after the test module works. `hardware/` holds a v0.1 draft (socketed Zero and amp, Qwiic, host header). It is not routed and will change, so do not order it.

## Repository layout

- [firmware/](firmware/README.md) RP2350 firmware: sound output, serial link, console, status light.
- [engine/](engine/README.md) the sound engine: SID, .sid player, keyboard synth. Also builds on a PC.
- [common/](common/README.md) messages, sound tables and factory sounds, shared by both boards.
- [host/](host/README.md) the ESP32-S3 web player. Libraries for other hosts are not started.
- [tests/](tests/README.md) PC tests for `engine/` and `common/`.
- [hardware/](hardware/README.md) wiring of the test module and the draft board. Licensed CERN-OHL-S-2.0.
- [third_party/resid16/](third_party/resid16/README.md) the imported SID emulation.
- `docs/` protocol, plan and architecture.

## Licensing

This project uses two licenses:

- Firmware, host libraries, tools and everything outside `hardware/`: GNU GPL version 3 or (at your option) any later version, see `LICENSE`.
- Everything in `hardware/`: CERN Open Hardware Licence version 2, strongly reciprocal (CERN-OHL-S-2.0), see `hardware/LICENSE`.

The SID emulation in `third_party/resid16/` is reSID 0.16 by Dag Lem (GPL version 2 or later), as changed for [SIDKick-pico](https://github.com/frntc/SIDKick-pico) by Carsten Dachsbacher. Its 6581 filter curves (GPL version 3 or later) are derived from measurements by Antti S. Lankila.

The finished firmware also contains code that is not ours. On the Zero: pico-sdk (BSD-3-Clause) and TinyUSB (MIT). On the ESP32: ESP-IDF (Apache-2.0, some parts under other licences) and esp_littlefs (MIT) with littlefs (BSD-3-Clause). On the synth unit: ESP-IDF and [AMY](https://github.com/shorepine/amy) (MIT, Copyright (c) 2022 Brian Whitman and Daniel PW Ellis).

Whoever publishes a finished image has to pass on the notices of these parts with it. For AMY that is its copyright line and licence text, `third_party/amy/LICENSE`.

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
