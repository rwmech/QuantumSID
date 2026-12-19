# CLAUDE.md: QuantumSID

Instructions and state for Claude Code sessions working in this repo. Read this first, keep it current: every decision and change of state goes in here, in the same commit as the change, with an absolute date.

## What this is

QuantumSID is a low-cost C64 SID "soundcard" module for maker projects. Any host (ESP32, Arduino, Pi, PC over USB-serial) gets authentic C64 sound by sending simple commands over I2C or UART. The module stores tunes and sound effects in its own flash and plays them standalone, or takes raw C64-style SID register writes.

Goals, in priority order:
- C64 SID sound, including filter sweeps (the owner's favorite part; they must sound right, 6581 character included)
- Least parts, low cost, easy to drop into any project
- Standalone player: play, pause, resume, stop, sound effects over music, volume
- FOSS: firmware and host code GPLv3, hardware CERN-OHL-S-2.0

## Status (2026-12-19)

- First step is the test module: RP2350-Zero plus MAX98357A breakout on a breadboard (wiring below). All firmware work starts here.
- The full device is not carved out yet. The v0.1 board in `hardware/` is a draft starting point, generated and checked but not routed or fabricated; expect it to change after the test module.
- Firmware: not started. No code exists yet.
- Host library: not started.

## First steps: test module milestones

- Bring-up: clean I2S test tone from the Zero through the amp.
- SID engine making sound (single emulated SID, 6581 and 8580 modes, filter sweeps audible and right).
- 6502 PSID player: a .sid tune from flash plays start to finish.
- Host control: a command over I2C or UART starts and stops a tune.
Only after these does the full device design get carved out.

## Decisions log

- 2026-12-09: Emulated SID on an RP2350 instead of a real 6581/8580 socket. Real chips need 9V/12V rails, a 1 MHz bus and a scarce part; emulation keeps the module 3.3V/5V only and cheap.
- 2026-12-09: Core is a Waveshare-style RP2350-Zero (RP2350A, 4 MB flash) in female header sockets. Chosen over Pico 2 for size, over RP2040-Zero for headroom (6581 filter models).
- 2026-12-09: Overclock to about 300 MHz in software is expected and acceptable; no heatsink.
- 2026-12-09: No SD card. Tunes and effects live in the onboard flash, loaded as a USB mass-storage drive.
- 2026-12-09: Audio out is a MAX98357A I2S class-D amp breakout (Adafruit-pattern clone) in a 1x7 socket. No bare amp chip on the PCB; the breakout carries its own bypass caps, SD 1M (mono L+R) and speaker terminal.
- 2026-12-09: Host interface is I2C (Qwiic connector plus header) and UART, with a BUSY/IRQ line.
- 2026-12-09: Schematics are drawn with real wires (see Working rules).
- 2026-12-19: License: repo is GPLv3 (root LICENSE). Everything under `hardware/` is CERN-OHL-S-2.0 (hardware/LICENSE). Publish as the owner, not as Claude.
- 2026-12-19: Repo shell created: README, this file, folder layout, licenses, hardware v0.1 files.
- 2026-12-19: Code is GPL-3.0-or-later (SPDX `GPL-3.0-or-later`), chosen over GPL-3.0-only.
- 2026-12-19: Work is split: first steps are the breadboard test module (Zero plus amp breakout); the full device design is not carved out yet and the v0.1 board is a draft.
- 2026-12-19: Test module gains an ESP32-S3 N16R8 dev board as host (web player, USB MIDI). Link is UART plus BUSY, because I2C needs pull-up resistors and this build has none: Zero GP0 to ESP32 16, GP1 to 17, GP2 to 18. Diagram in hardware/test_module/.
- 2026-12-19: On the test module each board has its own USB supply and there is no 5V wire between them, since D1 is not fitted.

## Hardware v0.1 draft board (see hardware/README.md)

Draft only, not the final device. The pin map below is what the test module uses too.

Pin map, RP2350-Zero GPIO:
- GP0 UART TX (module transmit), GP1 UART RX
- GP2 BUSY/IRQ to host
- GP4 I2C0 SDA, GP5 I2C0 SCL (4.7k pull-ups to 3V3 on the board)
- GP9 I2S BCLK, GP10 I2S LRCLK, GP11 I2S DIN to the amp. LRCLK must be BCLK + 1 for the PIO I2S program.
- GP16 onboard WS2812 status LED
- Free: GP3, GP6 to GP8, GP12 to GP15, GP26 to GP29 (GP26 to GP29 are ADC capable; a volume pot was discussed, not decided)

Power:
- 5V from the Zero's USB-C, or from the host header through a B5819W Schottky (D1) so host 5V cannot back-feed USB.
- The amp breakout runs from 5V. A 4 ohm speaker at full output pulls roughly 0.7 A from 5V.
- Qwiic 3V3 goes through solder jumper SJ1, open by default, so the host's 3V3 is not tied to the Zero's regulator.

Breadboard wiring (first bring-up): Zero 5V to amp VIN, GND to GND, GP9 to BCLK, GP10 to LRC, GP11 to DIN. GAIN and SD open (9 dB, mono). Speaker on the breakout terminal.

The board files are generated: edit `hardware/tools/gen_quantumsid.py`, run it, then run `preview.py` and `sch_preview.py` and look at both PNGs before committing. Never hand-edit the .sch/.brd/.lbr.

## Firmware plan (not started, propose before building)

- Toolchain: Raspberry Pi pico-sdk (BSD-3), pico-extras pico_audio_i2s (BSD-3), TinyUSB (MIT) for USB mass storage.
- SID engine: either fork the SIDKick-pico engine (GPLv3, extended reSID 0.16 plus parts of reSID 1.0, measured 6581 filter curves) or build on reSID / reSIDfp (GPL-2+). Decision open; SIDKick is the leading option because of the 6581 filter work.
- Player: 6502 emulation plus a PSID loader running each tune's init and play routines on the correct timer. RSID tunes that need full C64 timing are out of scope for v1.
- Audio: I2S at 44.1 or 48 kHz. The MAX98357A does not support 11.025, 12, 22.05 or 24 kHz.
- Music plus effects: single emulated SID by default, effects steal voice 3 the way C64 games did; a second emulated SID dedicated to effects is an option if CPU allows.
- Pause/resume restores shadowed registers; a tiny envelope glitch on resume is accepted (same limitation as real hardware).
- Volume in firmware (sample scaling) plus the SID's own $D418 master volume.
- Host commands over I2C slave and UART, same command set on both. Draft in docs/protocol.md.

## Open items and unverified facts

- RP2350-Zero 5V pin is USB VBUS: confirmed from Waveshare's schematic 2026-12-19 (genuine board; clones not checked).
- Flash size: Waveshare's schematic shows a W25Q16 (2 MB), this file says 4 MB. Read the real chip before sizing the tune storage; assume 2 MB until then.
- Check the clone amp breakout pin order (assumed LRC, BCLK, DIN, GAIN, SD, GND, VIN from the top) and its outline (drawn at Adafruit's 17.8 x 19.4 mm).
- Check the RP2350-Zero clone pinout against Waveshare's before ordering boards.
- Board is not routed yet: autoroute or hand-route in Fusion, then DRC against JLCPCB 2-layer rules.
- Source Location URL on the silkscreen: suggested, not decided.
- USBSID-Pico firmware is GPL-2.0; if that is 2.0-only it cannot be merged with GPLv3 code. Take ideas from it, not code, unless confirmed.

## Licensing rules for contributors (including Claude)

- New firmware, host and tool code: GPLv3 or later, header `SPDX-License-Identifier: GPL-3.0-or-later`.
- Anything under `hardware/` (design files and the generator that produces them): CERN-OHL-S-2.0, header `SPDX-License-Identifier: CERN-OHL-S-2.0`.
- Never copy SIDKick-pico or USBSID-Pico PCB designs: their hardware is CC BY-NC-ND 4.0 (USBSID v1.5) or similar non-commercial, no-derivatives terms.
- Keep upstream license lines and notices exactly as they are in any imported code.

## Working rules (owner's standing rules, apply in every session)

Git and identity:
- Commit as `Robert Mech <QuantumGithub@pm.me>`, set in the repo's local git config. No co-author trailer, no "Generated with" line, in commits or PRs.
- Stage files by name, never `git commit -a`. Check `git status` before every commit.
- The owner decides each time on pushing, tagging, force pushing and history rewrites.
- Tags: x.0.0 breaking, x.y.0 features, x.y.z fixes. Every tag gets a changelog entry and the README points at it.
- This repo is public: no real IPs, MACs, host names, local paths or names of services the owner uses. Use placeholders (192.168.1.x, example.com).

Process:
- A question gets an answer (options, cost, your pick), not code. "Do it", "go", "build it" get built.
- Propose before writing new code; build after a go. Queue new feature ideas here and ask before starting them.
- Read existing code and prior art (SIDKick-pico, USBSID-Pico, pico-extras examples) before writing a module. When hardware or a library misbehaves, copy how the vendor's working examples drive it.
- Measure, don't assume: memory, stack, timing and sizes before and after a change.
- Treat every host command as hostile: check every length and index, bound every buffer and loop.
- Test your own work and run a code review on every change before handing it over. Builds and host-side tests run without asking; flashing hardware needs the owner's OK.
- Update README files in the same change as the code.

Style:
- No em dashes anywhere (code, comments, docs, commits). No bold in docs. Bullets over numbered lists. Metric units first.
- Code listings and files get a header: filename, description, complete/partial status, required libraries, copyright and SPDX line.
- Schematics must be human-readable: every connection a visible wire, junction dots at joins, standard GND/+5V/+3V3 supply symbols, symbol pins ordered so wires run straight, short notes for non-obvious choices, never label-only wiring. Render the preview and look at it before delivering.
- Communication with the owner: shortest answer that works, conversational, no recaps, no mansplaining. Check technical claims against a primary source before stating them; mark anything unverified.
