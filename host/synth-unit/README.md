# Synth unit

An ESP32-S3 as a synth of its own: DX7 style FM, analog style sounds, a piano, a plucked string and drums, played from a USB MIDI keyboard. The sound comes from [AMY](https://github.com/shorepine/amy). It also builds for an original ESP32 without PSRAM, with fewer piano voices and no keyboard of its own, see [On an original ESP32](#on-an-original-esp32).

Status: prototype, to hear whether it is good enough and to measure how many notes it holds. It builds and its sounds pass the PC tests. It joins a band by radio ([docs/band.md](../../docs/band.md)) and has a small page for updates over the air, tested on a PC against the code of the main board. It has not run on a board yet.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../LICENSE`.

## Wiring

ESP32-S3 N16R8 board with two USB-C ports, and a MAX98357A amplifier breakout. Wire with USB unplugged.

| Amplifier | ESP32-S3 |
|---|---|
| VIN | 5V |
| GND | GND |
| BCLK | GPIO 4 |
| LRC | GPIO 5 |
| DIN | GPIO 6 |
| GAIN, SD | open |

- Before the amplifier goes on it, plug in the COM port and measure the 5V pin against GND: about 5 V. Some boards feed that pin only after a jumper is closed.
- Speaker, 4 ohm, on the terminal of the breakout. Neither of its wires may touch GND.
- The computer goes on the port marked COM, the keyboard on the one marked USB, through a USB-C to USB-A OTG adapter.
- Both channels carry the same signal, 44.1 kHz.
- The light on GPIO 48 is dim blue when idle. It flashes with every note and glows as loud as it sounds: low keys amber, the middle green, high ones blue. Red is for errors.

The keyboard needs 5 V, and on the common two-port boards the port marked USB does not give it any: a diode on the board blocks it. Source: the YD-ESP32-S3 V1.4 schematic. Other makes may differ.

- If the back of the board has pads marked USB-OTG, bridge them with solder. After that, never plug a computer or charger into the port marked USB.
- Or use an OTG Y-cable with its own 5V input. This follows from the schematic and has not been tested.
- If your board has no such pads, stop and check its schematic first.
- Either way, measure about 5 V on the keyboard side before plugging it in.
- Plug the keyboard in directly. Keyboards with a built-in hub, or a hub in between, are not supported.

## Build

Needs PlatformIO and the AMY submodule: `git submodule update --init third_party/amy`.

    cd host/synth-unit
    pio run                 the image with our own sounds, for the ESP32-S3
    pio run -e esp32        the same for an original ESP32 with 4 MB flash
    pio run -e bench        ESP32-S3 with AMY's own sounds too, to compare. Never publish this one, see Licences

What both chips share is in `sdkconfig.defaults`, what only one of them needs in `sdkconfig.defaults.esp32s3` and `sdkconfig.defaults.esp32`. ESP-IDF reads the one of the chip by itself.

After a change to a `CMakeLists.txt` in `components/`, delete `.pio/build`: PlatformIO does not notice it.

`tools/check_config.py` stops every run, every build and every upload when the generated `sdkconfig.esp32`, `sdkconfig.esp32s3` or `sdkconfig.bench` has another value than the defaults of its chip. ESP-IDF takes the defaults only for what that file does not have yet, so one from an older build keeps its old values: no rollback of updates, a smaller main stack, short headers for the page, or PSRAM where there is none. It names each difference. The cure is to delete that file and build again.

Skin, at the foot of the page, opens to the same skins as on the SID, by their names. Each browser keeps its own pick. A skin of the band from `skin` in `/api/state` goes first: the main board sends it, unit.cpp keeps it over a restart, and it is 0 again once the instrument is out of the band. The colours of the page are the same as in `host/esp32-web/web/skins.css`, and `check_skins.py` stops the build of the SID when they are not.

Every build starts with `host/esp32-web/tools/build_id.py`, which writes the commit into `main/generated/build_id.h`. The page shows it beside the version in its header, such as `0.1.0 1229761`, with `-dirty` for a build with changes that are not committed. Its head says more.

Every build ends with `tools/check_image.py`, which fails it if a path of your computer is in the image. Such a path has your user name in it. The `.elf` file beside the image still has some, so do not publish that one.

Sizes, built 2026-12-20 with ESP-IDF 5.4.0, with the radio, the Wi-Fi and the page. `bench` was not built again since they came in, and was 775 KB before:

| | `esp32s3` | `esp32` |
|---|---|---|
| Image | 1160 KB of 2048 | 1099 KB of 1920 |
| Internal RAM for variables | 58 KB, besides 106 KB of code | 54 KB, besides 105 KB of code |
| PSRAM for code and tables | 1014 KB | none, they run from flash |

On top of that come the stacks and what AMY and the Wi-Fi allocate while they run. For the `esp32` that is counted under [On an original ESP32](#on-an-original-esp32). On a board `status` shows what is left.

## Console

COM port, 115200 baud, one command a line.

| Command | What it does |
|---|---|
| `help` | the list |
| `list` | all sounds with their numbers |
| `sound N` | choose one. A program change from the keyboard does the same |
| `demo [N]` | play the piece of a sound |
| `stop` | silence at once. Also ends a demo or a load test |
| `volume N` | 0 to 100, 64 after the start. 0 is true silence |
| `voices N` | notes at once, 1 to 32 |
| `load [N or all] [most]` | load test of one sound or all of them, up to `most` notes |
| `status` | load of each core, missed blocks, free memory, keyboard. Also how often AMY got no memory, if it did |
| `patch N` | `bench` only: one of AMY's own, 0 to 127 Juno, 128 to 255 DX7, 256 piano |

A line may have 80 characters. Every number is checked, and a wrong one changes nothing.

The load test holds 1, 2, 3 and so on notes for half a second each, until a block comes too late. Every step starts from silence and strikes all its keys anew, each a different one, so the notes of a step are all that sounds. It works at `volume 0`. For each step it prints the load of both cores, the average and the worst time of a block against the 5804 us there are, the blocks missed while the notes were held, and those missed as they started. With all 16 sounds and 32 notes it takes up to 6 minutes. Drums fade within the half second, so their figures are lower than a busy beat.

## In a band

The synth is on Solo from the factory, with a hotspot of its own. To play it from the main board: power it up, open the Live page of the main board and press Add to the band, as for every instrument. Remove from the band puts it back on Solo.

- It shows up as Synth, kind 3 of `docs/band-protocol.md`. All MIDI channels play the same sound, so it says it has one.
- The keys, the pedal, the bend and the knobs of the band are its own. When the radio goes quiet for a moment or the keyboard of the main board goes to another instrument, the synth lets go of the keys, the pedal and the wheels that came from there. When it leaves the band, it also puts back controllers 7, 11 and 74 if the band moved them. A keyboard plugged in here plays on through all of that. Where both hold the same key, letting go of it ends it for both, since one engine plays both.
- A program change from the band chooses a sound, as one from the keyboard here does.
- Its name on the network of a main board is `quantumsynth-` and four characters, its hotspot `QuantumSynth-` and four. Chosen so by the coordinator, open for the owner to change: `QSID_HOST_NAME` and `QSID_HOTSPOT_PREFIX` in `main/CMakeLists.txt`, and `CONFIG_LWIP_LOCAL_HOSTNAME`.

What the main board can set, by number. The numbers never change, main boards store them, and `tests/band_test.cpp` holds them:

| Number | Setting | Range |
|---|---|---|
| 1 | Volume | 0 to 100, as `volume` on the console |
| 2 | Mute | on or off. The volume stays where it is. Only a main board mutes, so the mute ends with the band, as on the SID: a minute after the main board was last heard, which it counts as gone after 10 s, and within half a second when the synth is removed or goes to Solo |
| 16 | Sound | 0 to the last one of `list` |
| 17 | Voices | 1 to 32, fewer if the sound does not fit that often. The main board is told how many it got |
| 18 | Brightness | 0 to 127, as controller 74. Not kept, like a wheel |
| 19 | Play the demo of the sound | a press |
| 20 | Stop all sound | a press |

A change made here, at the console or by a key, is told to the main board.

The page, at the address of the hotspot or at `quantumsynth.local`, shows the sound, the voices, the volume, where the synth belongs and its firmware, and installs a new firmware from a `.bin` file. An image for the other chip or another project is refused. A new firmware is kept once it has run for 30 s with the Wi-Fi up. Until then a restart goes back to the one before. As on the SID, anybody on the network may install firmware, with no password.

A guided tour explains the page: Guide at the top, or the signpost beside each part. Its text and the manual to print, [docs/manuals/synth.pdf](../../docs/manuals/synth.pdf), come from one source, [docs/manuals/synth.md](../../docs/manuals/synth.md). `docs/manuals/tools/manual.py tours` writes `main/guide_files.h` from it, with the engine of the SID's page (`host/esp32-web/web/guide.js` and `guide.css`), gzipped. Change the source and run it, never the header.

The page has one server task, so nothing may hold it long. An update gets 15 s and 1 s for every 20 KB of it, which a slow Wi-Fi passes easily, and once one is installed no second one is taken until the restart. An answer that leaves part of a request unread closes the connection, since ESP-IDF would otherwise read the rest without any limit. One hole stays: a request whose head comes one byte at a time holds the task for up to some hours, because ESP-IDF gives each read 5 s and has no limit for the whole head. The page is gone for that long, but the sound and the band are not, they run on other tasks.

## On an original ESP32

The `esp32` image is for the usual boards with an ESP32-WROOM-32, 4 MB flash and no PSRAM, with 30 or 38 pins. It has not run on a board yet.

| Amplifier | ESP32 |
|---|---|
| VIN | 5V, also marked VIN |
| GND | GND |
| LRC | GPIO 25 |
| BCLK | GPIO 26 |
| DIN | GPIO 27 |
| GAIN, SD | open |

- The three pins lie side by side on both kinds of board. They were chosen away from the flash (6 to 11), the pins that decide how the chip starts (0, 2, 5, 12, 15), the console (1, 3), the inputs only (34 to 39) and 16 and 17, which a WROVER needs for its PSRAM.
- There is no RGB light on these boards, so the image drives none.
- The flash is read in QIO mode at 80 MHz, as the modules of Espressif can. A board that does not start with it may need DIO: `board_build.flash_mode = dio` in `platformio.ini` and `CONFIG_ESPTOOLPY_FLASHMODE_DIO=y` in `sdkconfig.defaults.esp32`.
- The chip has no USB host, so a keyboard cannot be plugged in. It plays from the console and from the band.
- The flash has two slots of 1920 KB, for updates from the page, 64 KB for settings, and 128 KB at the end that nothing uses yet.
- The bootloader takes 27,712 of the 28,672 bytes it has before the partition table at 0x8000, with the rollback of updates. An option that makes it larger, such as more logging or secure boot, needs `CONFIG_PARTITION_TABLE_OFFSET` moved up, and the partitions with it.

Memory is what limits it. Code and tables stay in flash, and everything else shares the internal RAM. Read from the image of 2026-12-20 (`_heap_start` against the regions of ESP-IDF's `memory_layout.c`): 270 KB of it are free at the start, after 54 KB of variables. Another 23 KB in the code RAM take only 32-bit words, so neither AMY nor a stack can use them. What then takes the 270 KB, counted from the code and the options, not measured on a board:

| What | KB |
|---|---|
| Stacks of our tasks: main 16, audio 12 and 16, player 16, console 4, band 5, page 6, names 3.5 | 78.5 |
| Stacks of ESP-IDF's tasks: Wi-Fi about 6.5 (inside Espressif's library, inferred), timers 5.5, idle 3, lwIP 3, events 2.3, IPC 2 | 22.3 |
| AMY at the start, measured on a PC | 64 |
| The delay lines of AMY's chorus, from the start since 2026-12-20, measured on a PC | 5.2 |
| Received frames of the Wi-Fi, 10 of 1.6 KB, from the start | 16 |
| The oscillators of a sound, at most | 42 |
| Left for the rest of the Wi-Fi and lwIP, the page and the band | about 42 |

The 42 KB left are not a measurement. Before the chorus came with the start, its lines came with the first sound that has one and were in no sum: AMY frees them only when it stops. The table leaves out what grows while the board runs: `BandUnit`, 3.5 KB, which falls back to internal memory without PSRAM; lwIP, about 11 KB for each TCP connection that is busy, as during an update; what the web server allocates, with a 4 KB block for each update and a text for each `/api/state`; the dynamic buffers of the Wi-Fi, up to 32 of 1.6 KB for sending, and more with the hotspot and a home network at once; ESP-NOW and mDNS. So the 42 KB of the oscillators have to be checked on a board, with `heap_caps_get_minimum_free_size()` after a while of playing in a band with the page open and an update installed.

Until then two things hold. The oscillators get 42 KB at most, down from 64 before the radio was in: a sound gets as many voices as fit, and 10 at most. FM 6, pads 10, analog 10, the plucked string 10, the piano 2. And before a sound is loaded, `engine.cpp` looks at what is free in internal memory: the sound may leave no less than 32 KB free and one block of 8 KB, both a reasoned guess until that measurement. It counts what each sound really takes, a part that comes with the sound and one for each voice, measured on the PC (`tools/sizes.txt`, see below). If the sound would leave less, it gets fewer voices, or none and does not play. The console then says `memory is short` with the numbers, and the page shows the voices as, say, "3 of at most 6, memory is short". The main board is told the lower number of voices, as always, but not why: the protocol has no place for that.

What the sounds really allocate, summed in `tests/memory_test.cpp` from every allocation AMY makes, on a PC and with the blocks of the oscillators counted at their size on the chip, rounded to 32 and 32 more for header and alignment. From a start with nothing loaded before but FM Bass, which has no chorus, with all voices played: the piano 40.9 KB of the 42, the plucked string 39.3, pads 34.9, FM 33.5, analog 28.0, the drums 11.7 (KB of 1024 bytes). A voice is more than its oscillators: one of the plucked string takes 3.8 KB, most of it a buffer of its own, against 840 bytes for its one oscillator, and the drums 11.7 KB against 9.8 for their 12. `tools/sizes.txt` has the part for each voice and the part that comes with the sound, measured 1.3 to 1.9 KB, each with a margin: 128 bytes more for the part of the sound and 2 % more for a voice. More would cost the piano its second voice and the plucked string its tenth, and the test fails when a sound comes within 1 % of the table. Keys of every pitch from 21 to 108, at velocity 1, 64 and 127 with all voices held, take no more than the keys of the measurement: the piano also stays at 40.9 KB. The 5.2 KB of the delay lines of the chorus are not in a sound: `engine.cpp` makes AMY allocate them at the start, so that they are there before any guard looks, and a reset does not free them. `run.py --sizes` writes it and `tools/gen_sounds.py` puts it into `main/sound_table.cpp`. The test fails when a sound takes more than the table says, for any number of voices, and tries every sound against the 32 KB. If the board shows more free memory than the 32 KB, the budget can go up again in `engine.cpp`. If AMY still gets no memory while it loads a sound, the sound from before comes back, or none if that does not fit either, never half of one. If it gets none for a key, that key is left out. Nothing crashes, and `status` says how often. `tests/memory_test.cpp` checks both on the PC.

Speed is not known yet, the load test tells. From the datasheets: one core of the ESP32 makes 504.85 CoreMark at 240 MHz, one of the S3 613.86. The oscillators lie in the faster internal RAM here, but the code comes from flash through a smaller cache.

A write to the flash stops both cores for as long as it takes, because code runs from the flash. Erasing takes tens of ms, more than the 17 ms that wait in front of the amplifier, so the sound drops out then: when settings are saved, which nothing does yet, and for the whole time an update installs. `CONFIG_I2S_ISR_IRAM_SAFE` makes that gap silence. Without it the I2S DMA, a ring of three blocks, would play its last 17 ms over and over. On the S3 code and tables run from PSRAM, so writes are not heard there.

An ESP32-WROVER has 4 MB of PSRAM, which would give the piano its 8 voices. Not built: it needs its own options, and with PSRAM the code in internal RAM grew to 120 of 128 KB.

## Playing

- Notes with velocity, pitch bend over two semitones, sustain pedal (controller 64).
- Mod wheel: vibrato. Controller 74: brightness, for the analog sounds and the plucked string. Controllers 7 and 11: volume.
- A sound change keeps all of them where they are, and the pedal and the bend too. Unplugging the keyboard puts them back.
- If keys come faster than the unit can take them, for instance while a sound loads, it lets go of everything so that no note hangs.
- All channels play the same sound. A key ends a demo.
- The lowest key of MIDI, number 0, does not exist in AMY. Keys under 33 play an octave up with the plucked string, which AMY cannot tune lower.

Loudness: 8 voices at full velocity stay below full scale with every sound, tried with 6 different chords. Beyond that, a sound can get too loud for AMY's 16-bit output, which first rounds off the peaks (from -0.9 dB) and then cuts them flat. It distorts, it does not wrap around. With 16 voices at full velocity on a PC only Wooden Mallets did, in 16 samples. The price of the headroom: the five sounds with the highest peaks (FM Bass, Round Bass, Rubber Bass, Nylon String, Wooden Mallets) are 2 to 6 dB quieter than the rest.

## How it is built

- `main/synth.h` is the interface: notes, bend, controllers, sustain, sounds, voices, volume, demo, load. Radio, page and looper need no other file. Calls are safe from any task and return at once.
- `main/synth.cpp` is the one task that talks to the engine. It also plays the demos, runs the load test and moves the light.
- `main/engine.cpp` is everything that knows AMY. It runs on a PC too.
- `main/audio.cpp` renders on both cores, like AMY's own loop, and measures. Three blocks wait in front of the amplifier, 17 ms.
- `tools/gen_sounds.py` has the sounds in readable units and writes `main/sound_table.cpp`.
- `main/member.cpp` is the synth in a band, the way of a key from the radio to `synth.h` and the settings of the main board. `main/keeper.cpp` keeps Solo or Band in flash and tells the housekeeping whether a key is held. `main/synth_web.cpp` is the page and the updates. All three are made like `member.cpp`, `keeper.cpp` and `bridge_web.cpp` of the MIDI bridge, so that the two stay alike until both move to the framework of `docs/plan.md`.
- `main/main.cpp` starts it all and does the housekeeping every 200 ms, as the bridge does.
- `main/midi_in.cpp` connects the USB MIDI host.
- Built from `../esp32-web/main` as they are: the code of a unit (`unit.cpp`, `band_*.cpp`), the Wi-Fi with its hotspot and names (`wifi.cpp`, `portal.cpp`, `name_service.cpp`), `text.cpp`, `util.cpp`, `status_light.cpp`, and `usb_midi.cpp` on the S3. They need from us `app::changed()` and `app::change_count()` (in `main.cpp`), the four functions of `web.h` (in `synth_web.cpp`), three of `midi.h` (in `midi_in.cpp`), and on the S3 the three of `sid_unit.h` that `usb_midi.cpp` asks before it plays a key (in `port.cpp`: the keyboard here plays the synth only, not the band as on a SID). If those change there, this build breaks, as it did when the keyboard of the SID learned to play the band. The task of the band takes its place from `../esp32-web/main/board.h`: priority 18 on core 1, under the audio.

Found on the way:

- AMY loads a sound in some 50 to 70 ms on this chip, says its source. The output is muted for that long.
- AMY gives each voice as many oscillators as the highest one its patch names. The piano named only oscillator 0 and used 25, so every key of a chord took the oscillators of the others. Its patch names oscillator 24 now. The test for it plays a chord and each of its keys alone.
- AMY's `RESET_ALL_NOTES` silences at once, but afterwards the piano and the plucked string stay silent on the voices it cut off. `stop` loads the sound again for that reason.
- AMY deals its voices to both cores only when its `multicore` setting is on when a sound is loaded. Otherwise all notes land on one core.
- PlatformIO drops an `-include` that is set for a single file, which is why `patches_empty.c` exists.
- AMY's chorus plays 12 ms of the old sound after a new one is loaded, so the output stays muted for 20 ms more.
- `__FILE__` in AMY's asserts put the full path of the source into the image. ESP-IDF shortens only paths inside the project and its own, so `components/amy/CMakeLists.txt` does it for AMY.
- A main board shows the value it has set for a while, also when the unit never tells one back. A test of a setting has to look at a value that differs from the one that was set, such as voices that do not all fit, or a broken setting passes.
- `synth::state()` is updated when a message is done. A stop waits 35 ms for the fade first, so what it lets go of counts as held until then.
- `release()` of a unit comes when the main board has not been heard for 10 s too, not only when the unit leaves. Whatever is to last a minute after the main board is gone, such as a mute, cannot end there.
- The mute that ends a minute later and a new mute from the main board come from two tasks. `member.cpp` sets both under one lock, so the one that comes last is what is heard. Reasoned, no test can show the order.
- AMY 1.2.226 marks the voices of a load as taken before it makes the instrument, and when that gets no memory nothing gives them back. Measured on the PC: after 5 loads in a row in which every allocation failed the next load still worked, after 6 it got 1 voice and played nothing, for every sound and also with memory again. Read in `patches.c`, not proven there. So after a load fails, `engine.cpp` resets AMY completely, which also frees every oscillator, and when AMY gives fewer voices than asked for it resets and tries once more.
- AMY's structs hold pointers, 8 bytes on a PC and 4 on the chip, so an oscillator takes 64 bytes more on the PC. The memory test counts them at their size on the chip, read from what the compiler of ESP-IDF makes of `amy.h`.
- A test with a planted bug can run for ever, as one of the upload test did. `run.py` stops each test after 30 minutes and counts that as found.
- After a crash the I2S DMA goes on by itself and would repeat the last 17 ms until the restart. Shutdown handlers do not run on a crash, so `audio.cpp` stops I2S from `qsid_before_panic()`, which `crash_trace.cpp` of `../esp32-web/main` calls first in a crash. Checked in the finished program, not tried on a board.
- A crash also leaves where both cores were, over the restart. `/api/stats` has it, and [tools/crash](../../tools/crash/README.md) makes functions and lines of it. On the S3 the wait of ESP-IDF for the temperature sensor of the chip has a time limit, `chip_sensor.cpp` says why. The ESP32 has another sensor and no such wait.

## Tests

    python host/synth-unit/tests/run.py OUTPUT [--upstream] [--bugs] [--levels] [--sizes]

Needs gcc and g++. It plays the demo of every sound into `OUTPUT/wav` with the engine of the firmware, and then checks every key from 24 to 96 for silence and clipping, the pitch from 36 to 84, that no key of a chord gets lost, the pedal, 8 voices at full velocity, that all notes end, that stop stops, and that a sound change keeps the controllers. A second build of the engine, as it is without PSRAM, checks the voices of each sound, sums what each one really allocates, makes loads and stops run out of memory at every point, and checks that a sound leaves room for the Wi-Fi. The player task in `synth.cpp` runs with a stand-in for the engine and for ESP-IDF (`tests/stub/`): lost messages, load test, demos, stop, overload, the keys held and mute. `tests/band_test.cpp` lets the real code of the main board play `member.cpp` over a radio that loses, repeats and delays, with restarts of both boards, with a stand-in for `synth.h` and for ESP-IDF (`tests/band_stub/`, taken from the MIDI bridge): finding and adding, removing, keys that hang, a key that the band let go long ago, the keyboard here, every setting and its number, values out of range and odd bytes, the end of a mute, and `keeper.cpp`. The time limit of an update (`main/upload.h`, taken from the bridge's) gets senders that drip, stay silent, come quickly or come twice. The console parser gets right lines, wrong ones and 300000 random ones. The check for paths gets made-up images with and without one, the check of `sdkconfig` made-up generated files with each of the values that matter wrong. `--bugs` plants a bug for the checks and wants to see each found. `--levels` evens out the loudness, `--sizes` measures what the sounds take without PSRAM. Run `tools/gen_sounds.py` after either.

`--upstream` adds the sounds of the `bench` image and fails with them: three of AMY's Juno patches and its 808 samples clip with 8 voices, and two of the Juno ones never fall quite silent. They are there to compare, so they stay as they are.

The tests say that nothing is broken, not that it sounds good. That takes ears.

## Licences

| Part | Licence | In our repository and image |
|---|---|---|
| AMY, the code | MIT, Copyright (c) 2022 Brian Whitman and Daniel PW Ellis. A published image needs this notice and the licence text with it: `third_party/amy/LICENSE` | yes, as a submodule at release 1.2.226, unmodified |
| AMY's piano | made from the piano recordings of the University of Iowa Electronic Music Studios, which may be used "for any projects, without restrictions" | yes |
| Our 15 other sounds, the demos | GPL-3.0-or-later, made for this project | yes |
| AMY's Juno patches, 0 to 127 | none stated. Factory patches of the Roland Juno-106 | no, `bench` only |
| AMY's DX7 patches, 128 to 255 | none stated. Names of the Yamaha factory voices | no, `bench` only |
| AMY's 808 samples and wavetables | none stated | no, `bench` only |
| AMY's gamma9001 drum banks | none stated, some taken from commercial products | no, in neither image |

The submodule is a pointer to AMY's own repository, so none of the doubtful files are copied into ours. The default build leaves them out with AMY's `AMY_NO_BUILTIN_PCM` and with `components/amy/patches_empty.c`.
