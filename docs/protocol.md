# QuantumSID host protocol, version 1

Applies to versions: protocol 1. Status: spec for the first build, UART only. I2C is planned and will carry the same messages.

The code for both ends lives in `common/`. If this page and that code disagree, that is a bug: fix both in one change.

## Link

- UART, 1,000,000 baud, 8N1, 3.3 V. Module TX is GP0, RX is GP1.
- BUSY (GP2, module output): high while a tune is playing or paused, low otherwise.
- All multi-byte values are little-endian.

## Frame

`type (1) | seq (1) | payload (0 to 240) | crc16 (2)`, COBS encoded, then a 0x00 delimiter.

- CRC is CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over type, seq and payload.
- A receiver drops any frame that is too long, fails COBS or fails the CRC, and resumes at the next 0x00.
- `seq` is chosen by the host. The module copies it into the reply. Module events use seq 0.

## Host to module

Every command gets one reply, ACK unless another is named, except MIDI and PANIC, which get none.

| Type | Name | Payload |
|---|---|---|
| 0x01 | HELLO | none. Reply INFO |
| 0x02 | STATUS | none. Reply STATUS |
| 0x10 | TUNE_BEGIN | size u32. Stops the current tune |
| 0x11 | TUNE_DATA | offset u32, 1 to 236 bytes. Offsets must be in order |
| 0x12 | TUNE_END | crc32 u32 (IEEE) of the whole file. Module parses the file before it answers |
| 0x13 | PLAY | subtune u8, 1-based, 0 for the file's default |
| 0x14 | PAUSE | none |
| 0x15 | RESUME | none |
| 0x16 | STOP | none |
| 0x17 | PLAY_DEMO | none. Plays the tune built into the firmware |
| 0x20 | MIDI | sid u8, status u8, data1 u8, data2 u8 |
| 0x21 | PANIC | none. All notes off, stop the tune, silence |
| 0x30 | INSTR_WRITE | slot u8, instrument blob |
| 0x31 | INSTR_READ | slot u8. Reply INSTR |
| 0x32 | PART_WRITE | part u8, part blob |
| 0x40 | CONFIG | id u8, value u16 |
| 0x41 | RAW | sid u8, then 1 to 100 pairs of reg u8 (0 to 24), value u8 |
| 0x42 | MONITOR | rate u8 in Hz, 0 to 50, 0 is off. Module sends MONITOR events |

## Module to host

| Type | Name | Payload |
|---|---|---|
| 0x80 | ACK | result u8 |
| 0x81 | INFO | protocol u8, firmware major, minor, patch u8, SID count u8, instrument slots u8, part count u8, instrument blob size u8, part blob size u8, max tune size u32, flash size u32 |
| 0x82 | STATUS | state u8 (0 idle, 1 tune, 2 paused, 3 keyboard), subtune u8, subtune count u8, chip model u8 in use, play time u32 ms, CPU load u8 percent, audio underruns u32, dropped frames u32 |
| 0x83 | INSTR | slot u8, instrument blob |
| 0x90 | MONITOR | sid u8, registers 25 bytes, envelope levels 3 bytes |
| 0x91 | EVENT | code u8 (1 tune stopped by a key, 2 tune error, 3 module started) |

Result codes: 0 ok, 1 unknown command, 2 bad length, 3 bad value, 4 wrong state, 5 file rejected, 6 busy, 7 sound off.

## CONFIG ids

| Id | Meaning | Range |
|---|---|---|
| 1 | Output volume | 0 to 255 |
| 2 | Chip model | 0 from the tune, 1 6581, 2 8580 |
| 3 | 6581 filter curve | 0 to 19 |
| 4 | 8580 digi boost | 0 or 1 |
| 5 | Muted tune voices | bit mask 0 to 7 |

## Behaviour

- A note-on stops a playing or paused tune, then plays. The module sends EVENT 1.
- PLAY answers at once. The tune starts after about 5 ms of silence plus its own setup, which can take seconds for a tune that unpacks itself.
- MIDI handled: note on and off, pitch bend, program change, and controllers 1 (vibrato), 7 (volume of the whole keyboard, all parts), 64 (sustain), 71 (resonance), 74 (cutoff), 120 and 123 (all off).
- RAW returns result 4 while a tune is playing or paused, and works in every other state.
- Repeating the last TUNE_DATA, TUNE_END, PAUSE or RESUME exactly gives the same result again, 5 for a file that was refused, so a retry after a lost reply is safe.
- STOP ends a tune and any RAW sound. Keys that are held keep sounding, PANIC silences everything.
- STATUS gives 0 for subtune and subtune count when no tune is active.
- After three bad starts in a row the module keeps the sound engine off. It then answers HELLO with INFO as usual and every other command that gets a reply with ACK 7. The host should say that the module is there but its sound is off, and that unplugging it starts it again.
- The host should send HELLO until it gets INFO, then send all its instruments and parts. It repeats this after EVENT 3.
- Host timeout: 200 ms per command, then up to 3 tries. Never retry RAW.

## Instruments and parts

`common/` holds one field table for the instrument blob and one for the part blob: key, label, byte offset, type, minimum, maximum, group. The module checks blobs against it and the web page builds its editor from it, so there is one definition.

Instrument:
- Name, voice mode: poly (1 voice per note, 3 notes), stack 2, stack 3 (2 or 3 voices per note, one note).
- Three oscillators, the first used alone in poly mode. Each has waveform bits, ring, sync, pulse width, ADSR, semitone and cent offsets, pulse-width LFO depth and rate, and route to filter.
- Filter: cutoff, resonance, low/band/high pass, envelope (attack, decay, sustain, release, signed amount), LFO depth and rate, key tracking.
- Vibrato depth, rate and delay. Glide time. Arpeggio pattern and rate. A short attack table (up to 8 steps of waveform and pitch offset) for drums and SID-style hits.

Parts let three instruments play at once. There are 3 parts. Each has: enabled, SID index, MIDI channel (0 for any), instrument slot, voices it may use (bit mask), lowest and highest key, transpose.

- One sound across the keyboard: part 1 with all 3 voices.
- Three instruments: three parts with one voice each, split by key range or MIDI channel.
- A stack uses the first N oscillators, where N is the smaller of the stack size and the number of voices the part may use. With one voice, oscillator 1 plays alone.
- The SID has one filter. The part that played the latest note using the filter controls it.
