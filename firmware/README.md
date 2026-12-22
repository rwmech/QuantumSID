# QuantumSID firmware

The RP2350 image of the SID: SID engine, .sid player, I2S output, UART link to the ESP32, USB serial console and status LED. No other board of the band has an RP2350.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../LICENSE`.

Status: in use on a board since 2026-12-19. It plays the demo tune, .sid files and a MIDI keyboard. What was measured, and what is still untested, is under "Measured on a board".

## Build

```
python firmware/build.py
```

- The first time, go through the rest of this list before you run it. On macOS and Linux Python may be called `python3`.
- Works from any folder. The result is `firmware/build/quantumsid.uf2`, followed by a size report. Add `--clean` to start over.
- It needs Python 3.7 or later, git, and PlatformIO: the PlatformIO IDE extension for VS Code, or `pip install platformio`, which also answers to `python -m platformio`. If the extension is installed but `pio` is not found, it is `.platformio\penv\Scripts\pio.exe` in your user folder on Windows and `~/.platformio/penv/bin/pio` on macOS and Linux.
- It uses ARM GCC, CMake and Ninja from PlatformIO's packages. A new PlatformIO has none of them, and building for the ESP32 does not bring the right ones. Install them once, about 1.2 GB on disk:

```
pio pkg install -g -t platformio/toolchain-gccarmnoneeabi@1.140201.0 -t platformio/tool-cmake@3.30.2 -t platformio/tool-ninja
```

- Ninja has no version there on purpose: no single one exists for Windows, macOS and Linux. The build has been run on Windows only.
- It looks for them in `~/.platformio/packages`. Set `PLATFORMIO_PACKAGES_DIR` if yours are elsewhere. The build itself downloads nothing.
- It needs two submodules, pico-sdk and the TinyUSB inside it. Once, from the top folder of the repository:

```
git submodule update --init third_party/pico-sdk
git -C third_party/pico-sdk submodule update --init lib/tinyusb
```

- Do not add `--recursive`, it fetches several large libraries that are not used here.

The build does not count on a compiler for the PC itself, so the SDK's pioasm and picotool cannot be built. Two small scripts in `tools/` stand in for them:

- `check_pio.py` assembles the source beside each PIO instruction again, compares it with the word in `src/pio_programs.h`, and runs both programs in a model that reads the pins the way the amp and the LED do. Entry point, wrap, side-set and shift settings come from the calls in `audio_out.cpp` and `status_led.cpp`. The build stops if anything differs, or if one of 17 planted mistakes goes unnoticed. `--self-test` lists them.
- `uf2.py` refuses an image without a valid boot block (the board would not start) and writes the UF2 as picotool does. `python firmware/tools/uf2.py --self-test firmware/build/quantumsid.bin` shows each check failing on the fault it is for.

A third script checks the result: `check_stack.py` works out the deepest stack of both cores from the finished image, see "Stacks" below.

### RAM or flash

Everything runs from RAM by default: code, waveform tables and filter curves are copied there at start. `python firmware/build.py --from-flash` leaves them in flash.

| Build | Flash | RAM |
|---|---|---|
| default | 246,636 bytes | 462,152 of 524,288 bytes, code included |
| `--from-flash` | 246,788 bytes | 223,728 of 524,288 bytes, apart from code |

- RAM is the default because the sound has to be right first. The engine reads a waveform table for every voice and sample, and the 32 KB of tables plus the code do not fit the 16 KB flash cache. A cache miss costs a varying amount of time, and writing to flash later on would stop the sound.
- 60 KB of RAM is left. If that gets tight, move the 80 KB of 6581 filter curves back to flash first: they are read only when the curve changes.
- The two have not been compared on a board yet. `status` says which one is running, next to its render times.

### Tests

`python firmware/tests/run.py` runs the firmware on the PC: both cores' loops with the real engine, the UART link and the console, and stand-ins for the SDK. It then plants bugs and checks that the test for each goes red. It needs a g++, see `--cxx`, and took 17 minutes on a busy PC, nearly all of it for the planted bugs. Nothing in it says how fast the board is.

The temperature is read by core 0, one sample in each turn of its loop and 16 of them once a second. It never waits for the converter, which takes 2 us for each. GP26 to GP29 are the other inputs of the same converter and stay free. A volume pot on one of them would have to share it, see `src/temperature.cpp`.

## Flash and first sound

At the bench you need the board, the amp, a speaker and a USB cable. The ESP32 stays unplugged, with wires 7, 8 and 9 off and both ground wires on, as numbered in [the wiring page](../hardware/test_module/README.md). Once 7 to 9 are on, always power both boards at about the same time. Start with a speaker you can afford to lose, and not at your ear.

Put the image on the board:
- Unplug the board, hold BOOT, plug in USB, let go. A drive named RP2350 appears.
- Copy `firmware/build/quantumsid.uf2` onto it. The drive vanishes and the board starts. Your PC may complain that the drive was removed, which is normal.
- Later on, type `boot` on the console instead of holding the button. Opening the serial port at 1200 baud does the same.

Then go down this list. Stop at the first line that does not match.

| Do | See on the LED | Hear | If not |
|---|---|---|---|
| Let the board start | dim blue | two short quiet notes, the second higher | no LED: hold BOOT and flash again. Blue but silent: see "No sound at all" |
| Open the serial port, any baud rate but 1200, press Enter | dim blue | nothing | see "Not seen on USB" |
| `led` | red, green, blue, a second each | nothing | green first: flip `kLedOrderIsRgb` in `src/board_config.h` and build again |
| `status` | dim blue | nothing | `start` must say "normal start". Note the flash ID and size |
| `tone`, and again to stop | dim blue | a clean steady 440 Hz | see "Noise or distortion" |
| `play organ c4` | green while it sounds | one organ note, 1.5 s | `tone` was fine: the engine is at fault, keep the `status` output |
| `chip 6581`, then `sweep` | dim blue | a low buzz that opens up for 4 s and closes for 4 s, with no steps and no point where it gets stuck | keep the `status` output and say at which second it went wrong |
| `chip 8580`, then `sweep` | dim blue | the same, cleaner and more even | as above |
| `chip auto`, then `demo` | moving green, blue and amber | the demo tune, 54 s and then on from its third part | look at `underruns` and `render` in `status` |
| `vol 64`, `vol 180` while it plays | moving | quieter, loud again, without a click | a harsh sound only when loud: the USB supply is too weak |
| `status` after a minute of `demo` | moving | no gaps | see the numbers below |

Then test the crash handling. Start `demo` before each line of the table: the board is silent after a restart, and without a tune the test would not show that the sound stops. The sound stops at once, the LED turns red for about a second, and the board restarts with a red LED for 5 seconds and without the two notes. USB drops out, so open the port again. Wait ten seconds between two tests: after three bad starts in a row the sound stays off until you unplug the board.

| Type | `status` must then say after `start` |
|---|---|
| `demo`, `break core1` | crash on core 1 at an address |
| `demo`, `break core0` | crash on core 0 at an address |
| `demo`, `break stack` | stack overflow on core 1 |
| `demo`, `break hang` | audio core hung. The sound stops first, the red LED follows a second later |

A buzz that goes on during any of these is a fault. Please note which one it was.

Last, read off the timing. Only about 20 seconds of the demo have been measured so far. Keep the `render` line of `status` from each run:

- The demo: `demo`, `status reset`, wait a minute, `status`.
- The costliest sound, Reed Organ, with three notes held: `play reed organ c4` to choose it, then `on 72`, `on 76`, `on 79`, `status reset`, wait a minute, `status`, `stop`.
- A tune that the ESP32 has sent, timed like the demo.

After an update of the engine compare the old and the new image, with the same chip setting:

- The costliest tune, timed like the demo. This one decides, average and worst block: it was at 76% and 79% with the image of 81975e3. The short cuts in reSID's envelope help voices that are silent or held. A voice in attack, decay or release that takes a step pays for both checks and then for the loop as before, so a busy tune gains less than silence and could even lose.
- Silence: `stop`, `status reset`, wait 20 seconds, `status`. It hardly varies, 396 us on average and 402 us at worst on 2026-12-19, so it shows a small change best. It says nothing about the worst case.

On a PC the worst tune that could be made costs twice as much as the demo, and Reed Organ with three notes 1.3 times as much. So the demo should stay below 50% on average, and Reed Organ below 65%. If Reed Organ costs much more than 1.3 times the demo, the board does not behave like the PC: then time `organ` and `church organ` the same way.

### Measured on a board

On 2026-12-19, one RP2350-Zero with the image of commit bcca9d9, next to an ESP32-S3 with that of cd0f7f4:

- Start: USB comes up, "normal start", 150 MHz, flash 4096 KB, ID 856016.
- Sample rate 44101.43 Hz, underruns 0.
- `render` while idle: average 396 us (27%), worst 402 us.
- `render` with the demo tune on the 8580, about 20 seconds: average 452 us (31%), worst 784 us (54%), of the 1451 us that a block lasts.
- Link, ESP32 to Zero at 1 Mbaud: 150 frames, none dropped, no line errors, no lost bytes. The other way works too: the ESP32 reads "module firmware 0.1.0, protocol 1".
- Stack most used: core 0 936 of 4,096 bytes, core 1 580 of 8,192.
- Heard from the speaker: the test tone, very quiet as it is meant to be, and the demo tune, loud enough at volume 180.

Later the same day, with the image of commit acdf190 and an ESP32-S3 with that of 1cc788a:

- The 8 poly synths with chords of 3 notes: 27 to 31% on average, 36% at worst, on the 8580 and the 6581, no underruns.
- Tunes sent by the host play.

With the image of commit 81975e3, at volume 0 through the web requests:

- 22 of 24 real tunes play, each for 7 s: 76% at most, worst block 79%, no underruns. The other two are RSID files, which are tried but not promised.
- Chip temperature 36 degrees.
- With the band firmware on the ESP32 (2026-12-20): 31% with a tune, no underrun.

Not tested yet: the filter sweeps by ear, the crash handling, the load of Reed Organ, and the demo timed over a full minute.

### The volume after power-up

- It is 180 of 255. 96, the first choice, was very quiet on the first real speaker, and 180 was loud enough.
- Measured on a PC, at 180 the demo tune peaks 3.4 dB below full scale and averages 19 dB below. None of the 112 factory sounds clips, on either chip, with one note or a major triad at full key speed. The highest peak was 2.5 dB below full scale, Combo Organ with a triad.
- The amp adds 9 dB with GAIN open and gives up to 3 W into 4 ohms. So the demo should take about 0.08 W on average and 0.3 W in its loudest moments, with peaks of 2.7 W that last an instant. Held organ chords take about 0.3 W for as long as you hold them. This is worked out, not measured. A speaker of half a watt has little to spare here: use `vol` to go lower.
- The two start-up notes and `tone` peak 24 dB below full scale whatever the volume is.
- At 255 everything is 6 dB louder. The demo tune then clips, and so do 47 of the 112 sounds with a major triad somewhere between keys 48 and 74.

### What `status` tells you

- `audio`: the true sample rate, the load of the audio core over the last second, the underruns, frames dropped on the link, and tunes stopped because they were too slow. Underruns should stay at 0.
- `render`: how long the engine took for each block of sound, average and worst, in microseconds and in percent of the 1451 us that a block lasts. An average above 100% cannot work. A single slower block is covered by the three that wait ahead.
- `command`: the same for commands between blocks, and which one was slowest. The design target is under 1000 us.
- `link`: bytes and frames from the ESP32.
- `board`: clock, flash size and ID read from the chip, and the chip's temperature. The sensor is not calibrated: it compares with the 3.3 V supply, and a supply that is 1% off moves it by 4 degrees. That follows from the formula in the SDK's `hardware/adc.h`.
- `stack`: the most that core 0 and core 1 have used so far. Core 1 is "not running" while the sound is off after three bad starts.
- `start`: why the board last started, with the code address if it crashed. `arm-none-eabi-addr2line -e firmware/build/quantumsid.elf ADDRESS` turns that into a file and line.
- `sound`: what the engine is doing.

## Console commands

| Command | What it does |
|---|---|
| `help` | list the commands |
| `tone` | 440 Hz test tone on or off |
| `demo` | play the built-in tune |
| `stop` | silence everything |
| `vol 0-255` | output volume, 180 after power-up |
| `presets` | list the sounds |
| `play NAME KEY` | one note of a sound, such as `play brass c3`. The start of a name or its number will do, a whole name goes first, and c4 is middle C |
| `sweep` | 8 seconds of filter sweep on two saws |
| `chip 6581`, `chip 8580`, `chip auto` | choose the SID model |
| `on 0-127`, `off 0-127` | one note on or off |
| `preset NUMBER` | choose the keyboard sound by its slot. `help` shows the highest number |
| `status` | timing, load, counters, board facts, reason for the last start |
| `status reset` | start the render and command timing again from zero |
| `led` | colour test |
| `break core0`, `core1`, `hang` or `stack` | crash on purpose, to test the fault handling |
| `boot` | restart as a USB drive |

## LED

- Dim blue: idle.
- Moving colours: a tune or the keyboard. Voice 1 is green, voice 2 blue, voice 3 amber.
- Red for 2 seconds: the tune was refused, failed, or was too slow to play. The console says which and why, also for a file that the ESP32 sent, such as "not a SID file" or "damaged on the way".
- Red for 5 seconds after a start: the last run crashed. `status` says why.
- Steady red: three bad starts in a row. The sound engine stays off so that the console and `boot` still work. The ESP32 still gets INFO, and "sound off" (result 7) for every other command that has a reply. MIDI and PANIC have none, here as always. Unplug to try again.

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
- The whole image runs from RAM, so flash access cannot stall the audio. See "RAM or flash" for the price.
- One DMA channel sends one block once, and its interrupt on core 1 starts the next. Nothing loops, so old audio is never repeated.
- If the render loop is late or hangs, the interrupt still runs: it sends blocks of zeros, the clocks go on, and each such block counts as an underrun. The jump to zero can click.
- If core 1 hangs with interrupts off, the block in progress plays out and then the clocks stop, so the amp gets no more data.
- Either way core 0 sees a hang after a second, sets the three I2S pins low and restarts the module. A crash does that at once.
- The engine fades every start, stop and change of volume, and the firmware adds no fade of its own.
- If rendering stays behind real time for a second while a tune plays, or for 20 seconds while its init routine runs, the firmware stops the tune and sends EVENT 2, as for any tune that fails. Until then there are gaps, and commands still run, one per block.
- Init gets longer because a tune that unpacks itself is late without harm: it costs about 1.5 times as much per block as the demo while it does so (measured on a PC). 20 seconds is enough to write all 64 KB of the C64's memory at 150 cycles a byte on a board that runs at half speed. That is worked out, not tried with real tunes. A few tunes, mostly RSID, never return from init and play from inside it. If one of those is too slow, it stutters for 20 seconds before it is stopped. An init that never ends but keeps up runs until someone stops it. The link, the console and STOP work all the while (`src/tune_watch.h`).
- The sample rate after the PIO divider is 44101.43 Hz at 150 MHz. The engine is told the true rate, so pitch is right.
- A crash, a panic or a hung core silences the pins, shows red, stores the cause in the watchdog scratch registers and restarts. Only the first cause counts. When core 1 crashes, core 0 stops feeding the watchdog and leaves the LED alone.

### Stacks

- The audio core needs 1,000 of its 8,192 bytes at most, core 0 2,024 of its 4,096. `check_stack.py` adds up the frames along the deepest chain of calls in the finished image, plus the interrupts with their FPU registers. The build stops if less than 1 KB is left, at a recursion, at a call through a pointer that the script does not know, and at a new interrupt handler. The tables that GCC makes for a switch are read from the image.
- Core 1 has one interrupt, the DMA. On core 0 two can be nested: the UART's has the highest priority, USB and the timer share the one below.
- The figure for core 0 holds 1,024 bytes that are a guess. The boot ROM is not in the image, so the script takes 512 bytes for a call into it, and here it counts that twice. The real use should be lower: the first run on a board used 936 bytes. `status` shows the most used so far.
- printf is built without %f, %e and %g (`PICO_PRINTF_SUPPORT_FLOAT`), because that code calls itself. Print tenths as whole numbers, as `status` does.
- The stack guard is on for both cores (`PICO_USE_STACK_GUARDS`). The processor's stack limit register stops an overflow at the first byte too far, and `status` then says "stack overflow".

## Worth knowing

- RP2350-E10: step A2 chips mishandle a UF2 unless it starts with one block in the "absolute" family. `uf2.py` writes the same block as picotool 2.1.1, aimed at 0x10FFFF00. If the chip does write it, the address wraps on a small flash and the last 4 KB sector is lost. Keep that sector out of any later tune storage.
- RP2350-E9: the internal pull-downs can latch high. UART RX uses a pull-up, which is also the idle level.
- Waveshare's schematic shows 2 MB of flash, the SDK's board file says 4 MB, and the one board measured has 4 MB. The image is still linked for 2 MB, so it fits either. `status` shows the size read from the chip.
- The comment in pico-extras `audio_i2s.pio` gives the two halves of the FIFO word the wrong way round: the top half goes out as the right channel. It makes no difference here, both carry the same sample.
- A board that is off gets current through its serial pins from one that is on. TX is set to its weakest drive to limit this. The final PCB should have a series resistor in each serial line.
- The amp does not support 11.025, 12, 22.05 or 24 kHz.
- We send 32 bit clocks per frame, 16 for each channel, at 44.1 kHz. That this is allowed still has to be read in the MAX98357A datasheet, in the section on the digital audio interface. Raspberry Pi's own I2S code sends the same.
