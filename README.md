# QuantumSID

A low-cost C64 SID sound module for maker projects. Plug it into an ESP32, Arduino, Raspberry Pi or anything with I2C or a serial port and get real Commodore 64 sound: full SID tunes, sound effects and filter sweeps, played by the module itself.

Status: early prototype. First firmware is being written, nothing has run on hardware yet.

## First steps: the test module

Before any custom board, we prove the core on a breadboard with two off-the-shelf parts:

- RP2350-Zero (Waveshare-style, RP2350A, 4 MB flash)
- MAX98357A I2S amp breakout and a 4 or 8 ohm speaker

Wiring, five jumpers:

- Zero 5V to amp VIN
- Zero GND to amp GND
- Zero GP9 to amp BCLK
- Zero GP10 to amp LRC (must be the pin right after BCLK)
- Zero GP11 to amp DIN
- Amp GAIN and SD left unconnected (9 dB, mono)
- Speaker on the amp's screw terminal

To drive it from an ESP32-S3 (web player and USB MIDI keyboard), follow the full jumper diagram in `hardware/test_module/README.md`.

Goals for the test module, in order: a clean test tone over I2S, then the emulated SID making sound, then a .sid tune playing from flash, then commands from a host over I2C or UART.

## The full device (not carved out yet)

The complete module design is still open. `hardware/` holds a v0.1 draft board (socketed Zero and amp, Qwiic, host header) as a starting point; it will change once the test module shows what the firmware and hardware actually need.

## How it works

- An RP2350-Zero emulates the SID chip (6581 and 8580) and runs a 6502 player for .sid files.
- A MAX98357A I2S class-D amp breakout drives a 4 or 8 ohm speaker directly.
- Tunes and sound effects live in the module's flash; copy them over USB like a thumb drive.
- The host sends short commands over I2C (Qwiic) or UART: play, pause, resume, stop, play a sound effect, set volume, or write raw SID registers just like a C64 POKE.

Pictures of what runs on which chip, and how a tune or a key press gets to the speaker: [docs/architecture.md](docs/architecture.md).

## Repository layout

- `hardware/` board design (schematic, PCB, library, BOM, generator scripts). Licensed CERN-OHL-S-2.0.
- `firmware/` RP2350 firmware (not started).
- `host/` host-side libraries for ESP32, Arduino and others (not started).
- `docs/` protocol and design notes.

## Licensing

This project uses two licenses:

- Firmware, host libraries, tools and everything outside `hardware/`: GNU GPL version 3 or (at your option) any later version, see `LICENSE`.
- Everything in `hardware/`: CERN Open Hardware Licence version 2, strongly reciprocal (CERN-OHL-S-2.0), see `hardware/LICENSE`.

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
