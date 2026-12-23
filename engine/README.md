# engine

The sound engine of the SID, which runs on its RP2350 module: SID emulation, tune player, keyboard synth and all commands of [docs/protocol.md](../docs/protocol.md). Portable C++17, no board code, no heap, no exceptions, no RTTI. The firmware only needs `engine.h`.

Build every `.cpp` here, every `.cpp` in `common/` and every `.cc` in `third_party/resid16/`, with those three folders on the include path.

- `engine.h`, `engine.cpp`: the API, the commands, volume, and who owns the SID.
- `synth.h`, `synth.cpp`: parts, voices, modulation and the filter for keyboard playing.
- `player.h`, `player.cpp`: loads a tune into the C64 and calls its routines.
- `tune_length.h`, `tune_length.cpp`: finds out how long a tune is, without sound. For the ESP32, see below.
- `silent_sid.h`, `silent_sid.cpp`: stands in for the SID during that.
- `psid.h`, `psid.cpp`: checks a file and reads its header. `file_fault.h` has the reasons for refusing one.
- `c64.h`, `c64.cpp`: memory, timers, raster, interrupts, and the SID's place in the time line.
- `cpu6502.h`: the 6502 with its undocumented opcodes.
- `sid_chip.h`, `sid_chip.cpp`: one emulated SID with a register shadow, muting and a clean reset.
- `demo_tune.h`, `demo_tune.cpp`: the tune that PLAY_DEMO plays. Generated, see below.

## Using it from firmware

- Call `init()` with the sample rate the I2S clock really gives. Everything is tuned from it.
- All calls come from the core that renders, between two blocks. Only `busy()`, `state()` and `light()` may come from elsewhere.
- After each block: `poll_event()` until it returns false, `poll_monitor()` once.
- `tune_init_done()` tells if a tune is still unpacking, and `file_fault()` why a file was refused. Neither is on the link.
- `set_health()` takes the numbers that only the firmware knows. Measure the time of `render()` against the length of the block for the CPU load.

## Size

Cortex-M33, GCC 14.2, `-O2`, with `common/` and reSID. Every file compiled on its own and added up with `arm-none-eabi-size` (2026-12-19), so code that a linker would drop is counted:

- Flash: 185,350 bytes.
- Static RAM: 170,728 bytes. No heap.

- The big flash items are the 6581 filter curves (80 KB), the waveform tables (32 KB) and the 6502 (21 KB).
- The big RAM items are the C64's memory (64 KB), the tune file (64 KB), the filter tables (24 KB) and 128 instruments (12.8 KB).
- The deepest single stack frame is 272 bytes.
- Keep every default member value in `Player`, `C64` and `Synth` at zero and set the real ones in `reset()` or `init()`. One value that is not zero moves the whole object, with its 64 KB, into the initialised data, which is stored in flash as well. A test checks this.

## Cost

Timed on a board before the short cuts in reSID's envelope, in percent of the time there is: silence 27, the demo tune 31, poly synths with three notes 27 to 31, and the costliest of 22 real tunes 76. See [the firmware](../firmware/README.md#measured-on-a-board). The limit is 4 ms for one call to `command()` or `render()`. On a PC, with the time for one sample of the demo tune as the unit:

- The slowest of the 112 factory sounds with three notes held: 1.3 for each sample, average against average. That is the Reed Organ at keys 72, 76 and 79. Organ and Church Organ are within 2 percent of it, and the order can differ on a board.
- The first samples of a tune, while the C64 memory is built: 0.2.
- A tune whose play routine never ends but leaves the SID alone: 1.3 to 1.6. That is the 6502 at full speed.
- A tune that does nothing but hit the SID in a loop: 1.7 to 2.0. No tune found costs more.
- The slowest command, a full TUNE_DATA piece: 17. Then a new 6581 curve, 11, and a full RAW batch, 9. The others: 4 or less.

At 48 kHz one sample is 21 microseconds, so if rendering keeps up at all, every command should stay under half a millisecond. Time both calls on the board to be sure: flash reads may change the picture.

The short cuts should take about 4 points off silence, 1 off the demo tune and 4 off three held organ notes. That is counted from the machine code and not timed yet, see [third_party/resid16](../third_party/resid16/README.md#the-short-cuts-of-the-envelope).

To compare two versions on a PC, build `tools/render_bench.cpp` like the tests, without `tests/*.cpp`. It times `render()` for a few cases and for .sid files. Alternate the two programs several times: single runs differ by more than small gains. A PC also predicts branches and a Cortex-M33 does not, so it can be wrong about which version is faster on the board.

On the RP2350 the waveform and filter tables are read for every sample. If `render()` is too slow from flash, try those tables and the reSID code in RAM first.

## Choices worth knowing

Who owns the SID:

- There is one owner at a time: the keyboard or a tune. Each change resets the SID, so nothing of one is left in the other.
- A reset also sets the oscillators to a fixed phase, which a real SID does not do. The same tune then gives the same samples every time.
- Start, stop, pause and a key that stops a tune do not click: the step between the old and the new sound is taken out and faded over a few milliseconds.
- RAW marks the SID as used, and the next note starts from a clean one. STOP also ends what RAW plays. STATUS does not see it: it shows idle, and controllers 120 and 123 only reach notes.
- A voice of a real 6581 has a DC offset. When a note takes it into the filter or out of it, the output jumps by a sixth of its range. Tunes and RAW have that thump, the keyboard does not. The rest of the 6581's sound is the same with and without: the difference is more than 100 dB down.
- The chip is the CONFIG choice if there is one. Otherwise the keyboard uses the 8580, and a tune uses the 8580 only if its header asks for that chip alone.

Envelopes:

- The SID's envelope has two faults that tunes rely on. After a change of rate a note can start or fade up to 33 ms late, and the level can turn over between 0 and 255: a slow sound tapped for a few milliseconds then comes out as a ghost note at full volume.
- Tunes get the real behaviour. For the keyboard, `prepare_attack()` and `prepare_release()` reset the counters whenever a gate opens or closes. The usual trick on a C64, a hard restart, costs 20 to 40 ms per note, so it is not used.
- The SID lets a note fade to nothing if its sustain is raised above the level it has. An edit that does this to a held note gives it a new attack from that level.
- An attack starts from the level the voice has, not from 0. A key that takes over a sounding voice with sustain 15 therefore has no new attack to hear.

Voices:

- Poly takes, in this order: the voice that already plays the key, a free one, the one that was let go first, the oldest that only the pedal holds, the oldest.
- A stack uses the first N oscillators, where N is the smaller of the stack size and the number of voices the part may use.
- Stacks, and parts with one voice, play the latest key and go back to the one before when it is let go. A note keeps to the rule of its own sound if a program change comes while it is held.
- Ring modulation and sync come from the voice before, so a stack is placed on voices that follow each other. Oscillator 1 has a source only in a stack of 3. Elsewhere its ring and sync bits are ignored.
- Glide: in a stack only between keys that overlap, without a new attack. In poly from the last note.
- Notes above 3.8 kHz, the top of the SID, play an octave lower.
- Velocity makes a soft note quieter, darker or both, as the sound asks. The fastest key always gives the sound as it is.
- At 100 percent, velocity 100 is 4 dB down, 64 is 11 dB and 1 is 30 dB. For the cutoff, the softest key is 3 octaves down. With a high pass a lower cutoff lets more through, so there a soft note is fuller.
- The SID has no volume per voice, and its attack always goes to the top, so a lower sustain would do nothing for a piano. The emulator therefore has a gain for each voice that a real SID has not. Tunes and RAW do not use it.
- A loud key that takes over a softer voice brings the level up over about the attack time of the sound, at least 5 ms and at most 46. It is then not later than a note from silence, or by 3 ms at most. A faster change moves the DC of a 6581 voice, which is a thump.
- A soft key that takes over a louder voice brings the level down in 5 ms on the 8580. That adds up to 2.8 dB below 60 Hz with Strings, Violin, Solo Voice, Synth Horn and Cello, where it stays under that of the loudest sounds. On the 6581 it takes as long as the way up, for the same reason, so a soft note of a slow sound starts too loud there. A fall of 23 ms instead of 46 would take 1.5 dB off the start of the slowest sounds, and add up to 3.3 dB to what is below 60 Hz.
- On the 6581 the peak can be higher than with the same sound without velocity. Measured with the factory sounds as they are, on all 20 filter curves: by up to 4.3 dB with Tremolo Strings, 2.9 dB with Brass, 2.5 dB with Violin and 2.2 dB with the others. These are all from a loud key after a soft one. On the 8580 it is 0.1 dB.
- There is one filter, so the latest note that goes through it decides about its brightness. A stack has one velocity, and goes back to that of the older key together with its pitch.
- An edit that brings a sounding note into the filter, or takes the sound out that sets it, looks for that latest note again. An envelope that has run for a note is not started a second time.

Control rate:

- Pitch, pulse width and the filter envelope move 500 times a second. The cutoff also moves in small steps on every sample in between, because steps of 2 ms can be heard as a buzz in a resonant sweep.
- A note-on writes the SID at once and does not wait for the next control step.

MIDI controllers:

- 1 adds vibrato, up to half a semitone.
- 7 is the volume of the whole keyboard, for all parts.
- 64 is the pedal.
- 71 and 74 move resonance and cutoff up and down from the sound's own value, with 64 in the middle.
- 120 cuts all notes, 123 lets them fade.
- Pitch bend covers 2 semitones each way.
- A part that is off still follows pitch bend and controllers 1, 71 and 74, so that it is right when it comes back on.

## Tunes

- PSID version 1 to 4, and RSID as far as this C64 goes. There are no ROMs. The KERNAL's interrupt path is there, a call to any other KERNAL routine returns without doing anything, and the BASIC area is plain RAM.
- Not emulated: the time of day clock, the colour RAM, the character ROM, sprites, and the cycles the video chip steals.
- Only the first SID of a 2SID or 3SID tune is heard. Writes to the others go nowhere.
- A tune ends with EVENT 2 if the CPU reaches a BRK that the tune does not handle or an opcode that stops it, or if a play routine runs for 3 seconds without a write to the SID. An init routine may take as long as it likes, since some unpack for seconds.

What a tune may cost:

- Each write to the SID, and each read of OSC3 or ENV3, stops the SID at that cycle. One stop costs about as much as a whole sample, so there is a limit: 32 in a row, and then 32 for every 64 samples, 22,050 a second at 44.1 kHz.
- What a tune asks for above that is still done, in order, but at the edge of a sample instead of at its own cycle.
- Exact to the cycle are: all 25 registers written 16 times a frame, samples at 15.6 kHz together with a play routine, and the demo. The tests check these.
- Not exact any more: more than 22,050 writes a second for longer than a moment, and loops that poll OSC3 or ENV3 without a pause. Such a tune still plays, with up to 23 microseconds of jitter.
- How fast samples may be depends on the writes each one takes. With one write, as in volume samples, they are exact up to 22 kHz. With three, as in pulse width samples, only up to 7.3 kHz. At 8 kHz 6 percent of their writes are moved, and the error is 28 to 32 dB below the signal. At 11 kHz it is 32 percent.
- A longer burst does not help there, because the rate is what is too high: with 1024 in a row, 8 kHz still has 5.6 percent moved, and the worst 64 samples cost three times as much.
- The limit is one number, `kExactPer64Samples` in `c64.h`. Once the load on a board is known it can go up: 35 makes pulse width samples exact at 8 kHz, and 48 at 11 kHz. The most a tune can cost then goes from 1.5 SID clocks a sample to 1.55 or 1.75.
- Timers cost nothing unless they interrupt or call the play routine. Others are worked out when the tune reads them.
- A play routine is started once per sample at most.

## The length of a tune

A .sid file does not say how long it plays. `TuneLengthScan` runs the tune without reSID, as fast as it goes, and writes down what can be heard after every call of the play routine. The ESP32 uses it for the lengths in the tune list. The module does not.

- Loops: the length is the intro and one pass. Found when the whole state is the same again and the next pass then sounds the same, or when the registers that can be heard repeat for 90 seconds and for a whole pass.
- The state is all 64 KB, the SID's registers, and what a tune can keep in the VIC and the CIAs. A tune that keeps the number of its pass in page 1 or in $D020 is not taken for a shorter one. Timers that count cycles are not in it, since they are in another place every time.
- A play routine that does not return is looked at once a frame, like a tune with its own interrupts.
- `advance()` counts everything it does as C64 cycles, also the comparisons, and stops within one piece of work after what it was asked for. No piece is larger than 20,000 cycles.
- Loops, rough: the same from the notes alone, for tunes where the pulse width or a vibrato runs on for ever. Looked for only when the time is up.
- Stops: the length is up to the last sound, if 20 seconds of silence follow.
- Not found: none of these in the time given. Failed: the file was refused, or the tune crashed.
- Tunes that play samples through the volume have no frames their repeats line up with. Their writes to $D418 are cut into chunks where the values themselves say so, and the chunks are compared.
- If the same notes come several times within a loop, the shorter loop is the one given.
- Known to go wrong: a tune that plays the same part three times and then stops or goes on is given as one pass. An intro is too long if the first pass differs from the later ones in its notes.
- The work area for 900 seconds is 1.2 MB, and nothing else is allocated.
- `tools/tune_length_tool.cpp` prints the lengths for .sid files. Build it with the same files and include paths as the tests, without `tests/*.cpp`.

## The demo tune

`tools/make_demo.py` holds the song, and `tools/demo_player.asm` the 6502 player. The script has its own small assembler and needs only Python:

```
python3 engine/tools/make_demo.py
```

- It writes `demo_tune.cpp`. `--sid demo.sid` also writes a file for other players.
- The tune is 54 seconds long and then loops to its third part. It is original, and shows a filter sweep, pulse width modulation, arpeggios, and drums that share a voice with chords.

## Known limits

- Waveforms are sampled once per audio sample, without a filter before it. High notes of the saw and pulse have aliases, as in other small SID projects.
- With the cutoff above 12 kHz, which only some 6581 curves reach, the band pass output is up to 8 dB too weak. Up to there the filter is within 2.6 dB of an ideal one, see [third_party/resid16](../third_party/resid16/README.md).
