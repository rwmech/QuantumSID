# common

Code that several boards share. The `qsid_` files are for both ends of the serial link: the RP2350 module of the SID and any host. The `band_` files are for the radio between a main board and its units. Plain C++17, no libraries, no heap, no exceptions, no RTTI. Compile every `.cpp` here into your firmware and add this folder to the include path.

- `qsid_protocol.h`: command, reply, result, state, event and CONFIG numbers, the limits, and encode/decode helpers for INFO, STATUS and MONITOR.
- `qsid_crc.h`: CRC-16/CCITT-FALSE for frames, CRC-32 for tune files. Both can be continued over several buffers.
- `qsid_frame.h`: `encode_frame()` and `FrameDecoder`. Feed the decoder every received byte; it drops and counts anything that is not a whole valid frame.
- `qsid_instrument.h`: the 100 byte instrument blob, the 8 byte part blob, their field tables, checks and defaults.
- `qsid_presets.h`: the factory sounds. The module boots with preset N in instrument slot N, so MIDI program change N plays it. There are 128 slots and at most 112 presets, so 12 stay free. A host may use the last 4 slots, for the sounds it edits and for a demo. New presets go to the end: the numbers of the others are stored on boards and in keyboards. A new preset or a new setting also needs its text in `host/esp32-web/web/help.js`, a test there checks it.
- `band_protocol.h`: what a main board and its units say to each other by radio. Frames, all messages, lost and repeated ones, `KeySender` and `KeyReceiver` for held keys, `BarClock` for bars and beats. It needs `qsid_crc.cpp` and nothing else. Spec: [docs/band-protocol.md](../docs/band-protocol.md).
- `band_pattern.h`: a pattern, at most 1024 notes, knob and wheel values with times in 1/960 of a beat, 1 to 64 bars long, 8 KB. Quantise, transpose, cut, copy and double. The looper and the tracker use the same ones.
- `band_looper.h`: plays and records patterns. `Part` plays one track and needs only `band_protocol.h` and `band_pattern.h`, so an instrument can use it to play its own loops. `Looper` has 12 tracks of 16 patterns, recording, undo, mute and solo. See below.
- `band_song.h`: a song. Scenes say which pattern each track plays, the order says which scene plays for how many bars. The notes stay in the patterns of the looper, which plays the song. See below.
- `band_midi_file.h`: a song as a standard MIDI file of type 1, and any other MIDI file as a song. See below.

The spec of the serial link is [docs/protocol.md](../docs/protocol.md).

## Building an editor from the field table

- Loop with `for (const Field &f : instrument_fields())`. Fields of one `group` are next to each other.
- `control` says which input suits the field. If `names` is set, show `names[value - min]` instead of the number.
- Otherwise show `value / 10^decimals` and then `unit`.
- `field_get` and `field_set` read and write a blob at any alignment. `field_set` clamps.
- `name` is the only text field. Use `set_instrument_name`.

## Things to know

- A blob inside a received payload sits at an odd address. Copy it into an `Instrument` with `memcpy`, never cast the pointer. Cortex-M33 and Xtensa can both fault on it.
- The module refuses a blob with any field out of range (result 3). Call `clamp_instrument` before you send one from an old file.
- `format` is the first byte of an instrument and is 1. It goes up if the layout ever changes.
- Waveform values are the SID's own bits, so 3, 5, 6 and 7 are the combined waveforms. Noise plus another waveform is not offered, because it locks up a real SID's noise generator.
- Ring and sync listen to the previous oscillator: 2 listens to 1, 3 to 2, and 1 to 3. They do nothing in poly mode.
- The preset cutoffs are set for the 8580 filter. On a 6581 the same numbers sound darker.

## Making sounds

Learned while building the presets, all measured on the emulated chips:

- On the 8580 the cutoff is about 6 Hz per step. On the 6581 (curve 0) it stays near 220 Hz up to a value of about 400, so a low pass takes 15 dB off a note at key 72 and 27 dB off one at key 84, whatever the cutoff says. Sounds for high keys need a voice that does not go through the filter, or one of the next two.
- Low, band and high pass together (`kPeak` in `qsid_presets.cpp`) let everything through and lift what is near the cutoff, by 4.6 dB at resonance 15. That is a formant, and it works at every key on both chips. At resonance 5 it does nothing.
- Low and band pass together lift more, up to 7 dB, and fall by 6 dB per octave above.
- Key speed: `touch()` in `qsid_presets.cpp` sets it. Around 60 to 70 percent loudness suits what is struck or plucked, 35 to 45 what is blown or bowed. Keep brightness at 0 for sounds with a high pass, where a lower cutoff makes a soft note fuller, and for formants, which have to stay put.
- Key tracking does not help high notes on a 6581 while the cutoff is below about 400: the curve is flat there.
- There is no level setting for an oscillator. Sustain sets the level of a held note, but every attack reaches full level. The loudness of a plucked sound depends on its waveform, its filter and its decay only.
- A chord sound has one voice for each note, so nothing beats against anything. What makes it full is pulse width that moves (`pwm`), a slow filter, and short steps at the start. The pulse width of every voice runs by itself, which is what makes a chord of them wide. See Poly synths.
- A triangle has no second harmonic. Give it a second voice or a formant filter, or it sounds like every other triangle.
- A voice an octave below the key with a triangle has nothing at the key's own pitch.
- The table's pitch steps are whole semitones: 12 is twice the frequency, 19 three times, 24 four times, 32 is 6.3 times.

## Playing and recording loops

- `Looper` has no clock, radio or memory of its own. Give it a `LoopStore` (1.9 MB, so PSRAM on an ESP32) and a `Host` that sends messages and starts the clock. Call `beat()` for each BEAT and every change of the clock, `tick()` at the time `next()` says, `key()` for what is played by hand.
- All calls have to come from one task, or behind one lock. A web request that edits a pattern while it plays is fine between two calls of `tick()`.
- The task that gets the live keys never takes that lock, not even to ask `recording()`. It puts each key with the time it was pressed into a queue and wakes the task that calls `tick()`, which hands it to `key()`. An edit of a full pattern in PSRAM takes milliseconds, and no key may wait for that.
- The queue is emptied before anything else that somebody asks for, so that keys played before Stop are in the loop. If it is full, the end of a note is never what gets lost, and the live key goes to its instrument in any case.
- After a change of the clock or of the shared time, `beat()` comes before any other call.
- `send()` and `run_clock()` are called inside the lock and must not wait for anything. Copy what a page wants to know inside the lock, and make text of it outside.
- When the clock was stopped and starts again, all loops begin at their own start, together. That is how it is meant: a loop that had begun at bar 2 of a longer one is not put back there.
- One call of `tick()` sends about 64 messages per track at most and goes on with the next call. At most 24 notes and 32 knob values of a track can start on the same tick, the rest is left out, but a pedal always comes up. One `edit()` has at most 256 changes. A pattern from a file can ask for more than that.
- Times are microseconds of the clock that all boards share. `send()` gets the time at which a message is to sound, `lead` microseconds ahead at most. `early` is how much earlier an instrument needs its notes, and is already in that time.
- Where a loop is comes from the clock each time and is never added up, so it does not drift. A change of tempo moves what is still to come and nothing else. If the clock moves by more than 8 beats at once, all notes end and it goes on from there.
- A note is one event with a length. Its end is remembered by the track and not looked up in the pattern, so editing, deleting or changing the pattern never leaves a note hanging.
- Each track has a recording of its own, so several people can record at the same time. `key()` wants to know the track and not the device.
- What is recorded goes into the pattern once the track has played past it. Otherwise an instrument that needs its notes early would play a key again right behind the finger.
- A loop without a set length ends at the nearest bar line. Stop a little late, and what was played after the line is left out. What the first repeat has missed by then is played at once, late and with its full length, but only what is less than a sixteenth late: more of them would come as one chord. The same goes for beat 1, where nothing is left out, when the clock has started a moment ago, as it does with a first key, or when the instrument needs its notes early.
- A key just before beat 1 of a new loop counts as beat 1. When playing over a loop it stays where it was played, at the end of the round.
- `stop_at_once()` ends the recording and puts what was played into the loop at once. `empty()` stops a track and gives it to another instrument without its past. `put()` loads a pattern from a file without a step for undo, and `changes()` is a number that is another one whenever any pattern of the track changes.
- `record()` with a lead of 1 to `kMostLeadIn` (4) bars starts the take that many bars after the next bar line, and with the clock standing still it starts the clock and counts as a lead of 1. A take with a lead does not wait for the first key. `take_starts()` and `take_lead()` say where the take begins and how long it leads in, so that a page can click, and `waits_for_key()` that it waits for a key. The looper makes no click itself: the page does, see host/esp32-web/main_board/loops/README.md.
- `retry()` ends a take that has begun, throws away what it played, so that the loop is as before it, from a copy in `LoopStore::before`, one for each track. The copy is taken when the take begins, after its lead-in, or with its first key a little before that, so that what was changed or taken back in the lead-in stays. An undo or redo of a step from before the take changes the copy too, and the steps of the past after it are those of the take. The past cannot do it: in a take of more than about 100 rounds its oldest steps go, and a later copy holds part of the take. A Looper without a LoopStore refuses it. It records again from the same bar of the loop: the first round of its length that is far enough off, with the lead again if it had one. Before the take has begun it is refused. A take and all its retries are one step of undo, and a take thrown away leaves no step.
- `edit()` and `transpose()` with `more` go on with the last step for undo, if nothing else changed in between, so that a key held down on a page is one step.
- Undo is of the whole song: one past for all tracks, of at most `kSteps` (100) steps, the oldest goes first. A step is a round with a new note, an edit, quantise, a change of length, clear, a copy, mute and solo of a track, and through a `Keeper` of the owner what else the song has, such as the tempo, the beats in a bar and the name. A copy of a loop is a whole pattern in `LoopStore::past`, a step of the head is mute and solo of all tracks plus what the keeper gives, at most `kHeadBytes`. Undo and redo swap the copy with what is there, so redo is the same as undo. Undo of a step of the head sets back only what that step is about: the mute of that one track, or the part of the keeper that `restore()` is told, so that what changed since without a step (a knob that turns the tempo, a track that was emptied) stays. A new step drops the steps that were undone. Before undo or redo chooses its step, what was played on the track of the step it would take goes into the loop: if that is a step of its own, such as a key a little before a take begins, undo takes back that newest one, and redo finds nothing left to bring back. `empty()` drops the steps of the loops of that track and keeps those of the head. `past_changes()` is another number after every step, undo and redo, so that a page that is behind can be refused.

## Songs and MIDI files

- A scene says for each track which pattern plays, that the track is silent (`kNothing`) or that it goes on with what it plays (`kGoesOn`). The order is a list of scenes with a length in bars each, at most 128. A shorter pattern repeats, a longer one is cut off at the end of the entry, and a cut-off pattern lets go of its pedal and wheel.
- `play_song()` starts at an entry, at the next bar line of the band or with the clock. All tracks follow the song. Whoever plays, stops or records a track meanwhile has it until the next entry that says something about that track. `song_changed()` after an edit of the scenes or the order keeps the place.
- A song is kept as a MIDI file, there is no second format. `write_midi()` makes a type 1 file with 960 ticks a beat: one track with the tempo and one for each instrument, with all it plays from the first bar to the last, so that any program can open it. The scenes, the order and the patterns go into a chunk of our own type, `QBnd`, after all tracks: a version byte, then records of a length in 4 bytes and a letter. The number of tracks in the header counts the MTrk chunks only and ours comes after all of them, because a strict reader takes exactly that many chunks and may refuse one of another type among them (mido does, as a reviewer remembers it, not checked). A record that names a chunk past the 256 that are kept makes the file one of another program. Its length is checked before any byte of it is read, since the last record can end the file. A reader of files from outside is tested with the file put just before memory that cannot be read (`Fenced` in tests/test_song.cpp): a read of 2 bytes past the end of a file was not found by an earlier run of 1.35 million random files. The Standard MIDI File text says readers have to skip chunk types they do not know ("Your programs should EXPECT alien chunks and treat them as if they weren't there"). That was checked in a transcription, David Back's SMF 1.1 text on midimusic.github.io, because the original of the MIDI Association is behind a login. Files written before 2026-12-21 have the same records as FF 7F events behind 7D `QBand` 1 in the first track. They are still read, never written: 7D is meant for non-commercial use that is not made public.
- Read again, the patterns come back as they were, if a CRC over our events says that nothing changed and all of the head is in range. Otherwise the file is read like any other: the notes count. `load()` of our own returns false, and changes nothing, if the file was not ours.
- Any other file: `open()`, then `propose()` says which part (a channel of a track) goes to which instrument: our own ones to their track, channel 10 to drums, then by name, then the parts with the most notes. `load()` cuts the music into sections of 4 to 64 bars and makes one pattern of pieces that are the same. What does not fit is counted in `Left`, so that the page can say it: notes and knob values without room, bars at the end, parts that went nowhere, notes that end early for want of voices, changes of tempo and of the beats in a bar (the song keeps those of its first note), and programs that were not asked for.
- Running status goes on over a meta event, as many files expect, and ends at a sysex. A meta event or sysex that says it is longer than its track ends the track there.
- At most 256 tracks are read, the rest is left out and the file counts as cut short. A track lets go of the keys that it struck, and only of those, so that many short tracks take little time.
- A wait longer than the 4 bytes of a MIDI length can say, 2^28 ticks, goes out as several, with an empty text event (FF 01 00) between them, and the next event has its status again. A song can be that long: 128 entries of 255 bars of 9 beats.
- `play_through()` that is told it is enough still ends what it struck, with the pedal and the bend, at the tick where it stopped.
- Every number in a file is checked, files are 512 KB at most, and nothing allocates. `load()` needs a `Work` of 481 KB that the caller hands in, PSRAM on an ESP32.
