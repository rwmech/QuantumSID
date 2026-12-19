# QuantumSID firmware

The RP2350 image: SID engine, .sid player, I2S output, UART link to the ESP32, USB serial console and status LED.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../LICENSE`.

Status: builds. Not yet run on hardware. Until `engine/` has its sources, the build warns and links `src/engine_stub.cpp`, a silent stand-in: the chirp, `tone`, `led` and the UART link work, `demo` answers "Not possible right now" and notes are silent.

## Build

```
python firmware/build.py
```

- Works from any folder. The result is `firmware/build/quantumsid.uf2`, followed by a size report. Add `--clean` to start over.
- It uses the ARM GCC, CMake and Ninja that PlatformIO has installed (`~/.platformio/packages`; set `PLATFORMIO_PACKAGES_DIR` if yours are elsewhere) and Python 3.7 or later. It downloads nothing.
- It needs the pico-sdk submodule: `git submodule update --init third_party/pico-sdk`, then `git submodule update --init lib/tinyusb` in that folder.

The PC has no compiler of its own, so the SDK's pioasm and picotool cannot be built. Two small scripts in `tools/` stand in for them:

- `check_pio.py` assembles the source beside each PIO instruction again, compares it with the word in `src/pio_programs.h`, and runs both programs in a model that reads the pins the way the amp and the LED do. The build stops if anything differs. `--self-test` shows which single-bit errors the model misses by itself.
- `uf2.py` refuses an image without a valid boot block (the board would not start) and writes the UF2 as picotool does. `python firmware/tools/uf2.py --self-test firmware/build/quantumsid.bin` shows each check failing on the fault it is for.

## Flash

- Unplug the board, hold BOOT, plug in USB, let go. A drive named RP2350 appears.
- Copy `quantumsid.uf2` onto it. The drive vanishes and the board starts.
- Later on, type `boot` on the console instead of holding the button. Opening the serial port at 1200 baud does the same.

## First bring-up

No ESP32 needed, but keep the ground wires as drawn in `hardware/test_module/README.md`.

- Flash, then listen. Two short quiet notes, the second higher, mean that the board, the I2S wires and the amp all work. The LED goes dim blue.
- Open the board's serial port in a terminal. Any baud rate except 1200 will do. Press Enter, then type `status`.
- `tone` plays a quiet 440 Hz tone until you type it again. It should be clean and steady.
- `led` shows red, green, blue. If green comes first, flip `kLedOrderIsRgb` in `src/board_config.h` and build again.
- `demo` plays the built-in tune, through the whole SID engine.
- `on 60` and `off 60` play middle C with the current sound, `preset 3` picks another.
- Read off the timing, which nobody has measured yet: type `status reset`, let a tune play for a minute, then type `status`. Do the same with three notes held, and once more after the ESP32 has sent a tune.

What `status` tells you:

- `audio`: the true sample rate, the load over the last second, and the underruns. Underruns should stay at 0.
- `render`: how long the engine took for each block of sound, average and worst, against the 1451 us that a block lasts. An average above that cannot work. A single slower block is covered by the three that wait ahead.
- `command`: the same for commands between blocks, and which one was slowest. The design target is under 1000 us.
- `link`: bytes and frames from the ESP32.
- `board`: clock, flash size and ID read from the chip, and the stack that was never touched on core 0 and core 1.
- `start`: why the board last started, with the code address if it crashed. `arm-none-eabi-addr2line -e firmware/build/quantumsid.elf ADDRESS` turns that into a file and line.
- `sound`: what the engine is doing.

## Console commands

| Command | What it does |
|---|---|
| `help` | list the commands |
| `tone` | 440 Hz test tone on or off |
| `demo` | play the built-in tune |
| `stop` | silence everything |
| `vol 0-255` | output volume, 64 after power-up |
| `on 0-127`, `off 0-127` | one note on or off |
| `preset 0-127` | choose the keyboard sound |
| `status` | timing, load, counters, board facts, reason for the last start |
| `status reset` | start the render and command timing again from zero |
| `led` | colour test |
| `boot` | restart as a USB drive |

## LED

- Dim blue: idle.
- Moving colours: a tune or the keyboard. Voice 1 is green, voice 2 blue, voice 3 amber.
- Red for 2 seconds: the tune was refused or failed.
- Red for 5 seconds after a start: the last run crashed. `status` says why.
- Steady red: three bad starts in a row. The sound engine stays off so that the console and `boot` still work. Unplug to try again.

## If something is wrong

No sound at all:
- `status` answers and the LED is blue: check GP9 to BCLK, GP10 to LRC, GP11 to DIN, then 5V and ground at the amp. SD must be open, not tied to ground.
- `tone` works but `demo` does not: the wiring is fine, look at `status` and raise `vol`.
- No LED and no serial port: the image did not start. Flash it again.

Noise or distortion:
- Harsh or very loud noise: BCLK and LRC are swapped, or DIN is loose.
- Hum or crackle that follows USB activity: a missing ground wire. Both ground wires must be fitted, even without the ESP32.
- Clicks or gaps: look at `underruns` in `status`. If it climbs, the load is too high for the clock; see `kSysClockHz` in `src/board_config.h`.
- The sound cuts out or the board resets when loud: the amp can draw about 0.7 A from 5 V. Use a stronger USB supply or a lower volume.

Wrong LED colours:
- Red and green swapped: see `led` above.

Not seen on USB:
- Try another cable. Many carry power only.
- Hold BOOT while plugging in. If the RP2350 drive appears, the board is fine and only the image is not.
- Some terminals do not raise DTR, and the console stays silent without it. PuTTY and the Arduino serial monitor do raise it.

ESP32 link does nothing:
- `status` counts good frames, dropped frames, line errors and lost bytes. All zero means nothing arrives on GP1: check that TX goes to RX both ways.
- Line errors that climb with every byte: the other side runs at another baud rate.

## How it works

- Core 1 does the audio and nothing else: it renders blocks of 64 frames (1.45 ms), up to three ahead, and runs one command between blocks. It never waits for core 0.
- Core 0 does UART, USB, LED and watchdog. The two cores talk through lock-free queues (`src/spsc_queue.h`).
- The whole image runs from RAM, so flash access cannot stall the audio. The price is that code and tables count against the 520 KB.
- One DMA channel sends one block, and its interrupt starts the next. If no block is ready it sends silence and counts an underrun. If core 1 hangs, the clocks stop and the amp goes to standby. It cannot loop over old audio.
- The sample rate after the PIO divider is 44101.43 Hz at 150 MHz. The engine is told the true rate, so pitch is right.
- A crash, a panic or a hung core silences the pins, shows red, stores the cause in the watchdog scratch registers and restarts.

## Worth knowing

- RP2350-E10: step A2 chips mishandle a UF2 unless it starts with one block in the "absolute" family. `uf2.py` writes the same block as picotool 2.1.1, aimed at 0x10FFFF00. If the chip does write it, the address wraps on a small flash and the last 4 KB sector is lost. Keep that sector out of any later tune storage.
- RP2350-E9: the internal pull-downs can latch high. UART RX uses a pull-up, which is also the idle level.
- The SDK's board file says 4 MB flash, Waveshare's schematic shows 2 MB. The image is linked for 2 MB. `status` shows the size read from the chip.
- The comment in pico-extras `audio_i2s.pio` gives the two halves of the FIFO word the wrong way round: the top half goes out as the right channel. It makes no difference here, both carry the same sample.
- A board that is off gets current through its serial pins from one that is on. TX is set to its weakest drive to limit this. The final PCB should have a series resistor in each serial line.
- The amp does not support 11.025, 12, 22.05 or 24 kHz.
