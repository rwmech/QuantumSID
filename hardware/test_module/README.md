# Wiring of the SID

Copyright (C) 2026 Robert Mech. Licensed CERN-OHL-S-2.0, see `../LICENSE`.

The first instrument of the band, and the one that works today. It began as the test module, and the picture still has that name.

![Wiring diagram](wiring.png)

Parts: RP2350-Zero, MAX98357A I2S amp breakout, 4 or 8 ohm speaker, ESP32-S3 N16R8 dev board (44 pin, two USB-C), 9 female-to-female jumpers. No breadboard, resistors or diodes.

## Wires

| Wire | From | To | What it does |
|---|---|---|---|
| 1 | Zero 5V | Amp VIN | amp power |
| 2 | Zero GP9 | Amp BCLK | I2S bit clock |
| 3 | Zero GP10 | Amp LRC | I2S left/right clock |
| 4 | Zero GP11 | Amp DIN | I2S data |
| 5 | Zero GND | ESP32 GND | ground |
| 6 | Amp GND | ESP32 G (any other ground pin) | ground |
| 7 | Zero GP0 (TX) | ESP32 16 (RX) | serial, Zero to ESP32 |
| 8 | Zero GP1 (RX) | ESP32 17 (TX) | serial, ESP32 to Zero |
| 9 | Zero GP2 | ESP32 18 | BUSY/IRQ |

Speaker goes on the amp's own screw terminal.

## Before power

- Wire with both USB cables unplugged.
- Go by the names printed on your boards. Amp breakouts from different makers order their pins differently.
- GP9, GP10 and GP11 are on the Zero's short bottom edge, so that 5-pin row needs its header soldered.
- The Zero has one GND pin, so the amp's ground joins through the ESP32's spare ground pins. Keep wires 5 and 6 fitted even when testing without the ESP32.
- Leave amp GAIN and SD empty.
- Do not connect either speaker wire to ground. The amp drives both sides.

## Power

- The Zero and the ESP32 each run from their own USB-C cable. The ESP32 uses the port marked COM or UART.
- Do not add a 5V or 3V3 wire between the two boards. The final PCB has a diode for that; this build does not.
- For the first sound from the Zero alone, leave wires 7, 8 and 9 off and the ESP32 unplugged. Keep both ground wires, 5 and 6: the amp gets its ground through the ESP32 board.
- Once wires 7 to 9 are on, power both boards at about the same time, also when you flash only one of them. Otherwise the board that is on feeds current into the other one through these wires. Unplug both before you add or remove a wire.
- The amp takes 5V from the Zero, whose 5V pin connects directly to USB power (Waveshare RP2350-Zero schematic).

## MIDI keyboard

The keyboard plugs into the ESP32 port marked USB, through a USB-C to USB-A OTG adapter. On the common two-port ESP32-S3 boards that port does not feed 5V out: a diode on the board blocks it, so a keyboard powered over USB stays dead. Source: the YD-ESP32-S3 V1.4 schematic. Other makes may differ.

- If the back of the board has pads marked USB-OTG, bridge them with solder. After that, never plug a computer or charger into the port marked USB.
- Or use an OTG Y-cable with its own 5V input. This follows from the schematic and has not been tested.
- If your board has no such pads, stop and check its schematic first.
- Either way, measure about 5V on the keyboard side before plugging it in.
- The main board of the band takes its keyboard in the same way, so all of this goes for it too.
- Plug the keyboard in directly. Keyboards with a built-in hub, or a hub in between, are not supported yet.

## Why UART

The final board's host header carries both: UART on GP0 and GP1, as here, and I2C on GP4 and GP5. I2C needs pull-up resistors, UART does not, so this build uses UART plus BUSY.

The drawing is generated: edit `../tools/gen_test_wiring.py` and run it.
