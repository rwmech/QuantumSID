# QuantumSID hardware

Copyright (C) 2026 Robert Mech

This directory describes Open Hardware and is licensed under the CERN Open Hardware Licence version 2, strongly reciprocal (CERN-OHL-S-2.0). The full text is in `LICENSE` in this directory. The rest of the repository (firmware, host code) is GPLv3; see the `LICENSE` file in the repository root.

Source Location: https://github.com/rwmech/QuantumSID

This design is distributed WITHOUT ANY EXPRESS OR IMPLIED WARRANTY, INCLUDING OF MERCHANTABILITY, SATISFACTORY QUALITY AND FITNESS FOR A PARTICULAR PURPOSE. See CERN-OHL-S-2.0 for the applicable conditions.

## What you need to do, in plain words

Building boards for yourself: nothing.

If you make boards from this design and give or sell them to anyone:
- Tell every person who gets a board where the design files are. A link to this repository in your documentation, listing or README is enough. You may instead hand them the files.
- Keep the copyright notice and this license.

If you change the design, or copy it into a bigger board of your own:
- That changed or bigger design counts as a modification, and you must publish all of it under CERN-OHL-S-2.0, in an editable form, so others can build it.
- Mark what you changed and when.

If you just buy or build a finished QuantumSID module and plug it into your own product as a part:
- Your product's own design generally stays yours. CERN-OHL-S-2.0 treats a readily available finished part, with enough information to source and use it, as an "Available Component" (section 1.7). You still pass on where the QuantumSID design files are.

This is a plain summary, not legal advice. The license text in `LICENSE` is what counts.

## What is in here

- The SID on jumper wires, three boards: [its wiring page](test_module/README.md). This is what works today.
- The synth on jumper wires, two boards: [below](#synth). Its firmware has not run on a board yet.
- The recorder on jumper wires, an ESP32-S3 with an ADC and a DAC: [its wiring page](recorder/README.md). A design, not built.
- Line outs with a PCM5102A for the SID and the synth: [their wiring page](line_out/README.md). Not built.
- A draft of a circuit board for the sound module of the SID. Not routed and never made, so do not order it.

Every other instrument with a MAX98357A on an ESP32-S3 can be wired like the synth.

## Synth

![The synth: the amp on the left, the ESP32-S3 on the right, and five wires between them](synth_unit/wiring.png)

Parts: an ESP32-S3 N16R8 dev board with two USB-C ports, a MAX98357A I2S amp breakout, a 4 or 8 ohm speaker and 5 female-to-female jumper wires. The same picture as vector graphics: [wiring.svg](synth_unit/wiring.svg).

| Wire | ESP32-S3 | Amp | Colour in the picture |
|---|---|---|---|
| 1 | 5V | VIN | red |
| 2 | 4 | BCLK | yellow |
| 3 | 5 | LRC | green |
| 4 | 6 | DIN | blue |
| 5 | GND | GND | black |

- Measure before wiring. Plug in the port marked COM with no wire on the board, and measure the 5V pin against GND: about 5 V. Some boards feed that pin only after a jumper is closed.
- Then unplug USB and connect the five wires.
- The speaker goes on the terminal of the amp. Neither of its wires may touch GND, because both are driven.
- GAIN and SD stay empty.
- The order of the pins on the amp differs between makes. Go by the printed names.
- A computer or charger goes on the port marked COM, the MIDI keyboard on the one marked USB. That port often gives no power by itself. [The page of the SID](test_module/README.md#midi-keyboard) says what to do about it.
- If you bridged the USB-OTG pads for the keyboard, never plug a computer or charger into the port marked USB.

The firmware of the synth is not in this branch yet, see [docs/plan.md](../docs/plan.md).

## Files

- `quantumsid_v0_1.sch` schematic (EAGLE format, opens in Autodesk Fusion Electronics)
- `quantumsid_v0_1.brd` board, parts placed, not yet routed
- `quantumsid.lbr` part library used by both
- `quantumsid_v0_1_jlc_bom.csv` JLCPCB assembly BOM (SMD parts only)
- `quantumsid_v0_1_schematic.png` and `quantumsid_v0_1_preview.png` rendered previews
- `test_module/` jumper wiring of the SID, drawn by `tools/gen_test_wiring.py`
- `synth_unit/` jumper wiring of the synth, drawn by `tools/gen_synth_wiring.py`
- `recorder/` jumper wiring and parts of the recorder, drawn by `tools/gen_recorder_wiring.py`
- `line_out/` line outs for the SID and the synth, drawn by `tools/gen_line_out_wiring.py`
- `tools/wiring_kit.py` shared drawing code of the two generators above
- `tools/gen_quantumsid.py` generator for the schematic, board, library and BOM above, the editable source of the design
- `tools/sch_preview.py` and `tools/preview.py` render the previews

Regenerate after any change:

```
python3 tools/gen_quantumsid.py
python3 tools/sch_preview.py
python3 tools/preview.py
python3 tools/gen_test_wiring.py
python3 tools/gen_synth_wiring.py
```

Look at every picture before you commit it.

The generator checks pad clearances, board edges, mounting holes and that every schematic wire lands on the right pins, and stops on the first failure.

## Board v0.1 (draft)

This is a draft for the sound module of the SID. It is older than the band and has no ESP32 on it, so it will change. The circuit boards come after the instruments work on jumper wires.

- 42 x 30 mm, 2 layers, ground pour both sides, two M2.5 holes.
- U1: RP2350-Zero in female header sockets (9 left, 9 right, 5 bottom).
- U2: MAX98357A I2S amp breakout in a 1x7 female socket. Speaker connects to the breakout's own terminal.
- J1: Qwiic / STEMMA QT connector (I2C). Its 3V3 pin goes through SJ1, open by default.
- J2: 1x7 host header: 5V, GND, TX, RX, SDA, SCL, BUSY.
- D1: B5819W, stops host 5V back-feeding USB.
- R2, R3: 4.7k I2C pull-ups to 3V3.

Pin map: GP0 TX, GP1 RX, GP2 BUSY, GP4 SDA, GP5 SCL, GP9 BCLK, GP10 LRCLK, GP11 DIN, GP16 status LED (onboard).

## Before ordering

- Check your RP2350-Zero clone's pinout and your amp breakout's pin order and outline against the footprints.
- Confirm the Zero's 5V pin carries USB VBUS.
- Route the board and run DRC against your fab's rules.
