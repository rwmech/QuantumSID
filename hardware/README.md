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

## Files

- `quantumsid_v0_1.sch` schematic (EAGLE format, opens in Autodesk Fusion Electronics)
- `quantumsid_v0_1.brd` board, parts placed, not yet routed
- `quantumsid.lbr` part library used by both
- `quantumsid_v0_1_jlc_bom.csv` JLCPCB assembly BOM (SMD parts only)
- `quantumsid_v0_1_schematic.png` and `quantumsid_v0_1_preview.png` rendered previews
- `test_module/` jumper wiring for the test module, drawn by `tools/gen_test_wiring.py`
- `tools/gen_quantumsid.py` generator for the schematic, board, library and BOM above, the editable source of the design
- `tools/sch_preview.py` and `tools/preview.py` render the previews

Regenerate after any change:

```
python3 tools/gen_quantumsid.py
python3 tools/sch_preview.py
python3 tools/preview.py
```

The generator checks pad clearances, board edges, mounting holes and that every schematic wire lands on the right pins, and stops on the first failure.

## Board v0.1 (draft)

This is a draft starting point for the full device, which is not carved out yet. The first step is the test module, three boards joined by jumper wires, see [its wiring page](test_module/README.md). This board will change once that works.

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
