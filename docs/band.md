# The band: one main board, many instruments

Updated 2026-12-20. The plan was approved by the owner that day and is being built. Each part below says whether it exists.

New here? [How the band works](../README.md#how-the-band-works) in the README says which hotspot to join, how a key gets to the sound, and where knobs are set up.

An instrument is called a unit in the code, in file names and in [band-protocol.md](band-protocol.md), which says how the boards talk. Both words mean the same.

![The main board, the instruments and how they connect](band.png)

## The idea

- Each instrument has its own ESP32-S3, its own web page and a speaker. Later also a looper and a line out.
- The main board is the one man band: one keyboard, plugged in there, plays every instrument by radio. Later it also records them. It makes no sound.
- An instrument also works alone, with its own keyboard or pads. A second person can play it while the band runs.
- The main board knows nothing about SID voices or samples. It sends MIDI to an instrument, and the instrument tells which settings it has. A new kind of instrument does not change the main board.
- So anybody can build one: [make-an-instrument.md](make-an-instrument.md).

## How an instrument gets into the band

Decided 2026-12-20 and on the boards since that day:

- Power up the instrument.
- Open the Live page of the main board. It scans by itself, and Scan now scans at once. An instrument that is free shows up as what it is: SID, Synth, or SID 2 for a second one.
- Press Add to the band. No dialog, no password, and nothing to set on the instrument.

After that:

- It can be given a name on the main board's page.
- Always connect this instrument is a switch on its card, on from the start. On: the instrument comes back by itself after every power-up, in any order. Off: it belongs to the band only until it or the main board is powered off or restarts. Then it is free again.
- Remove from the band puts it back on Solo, with its own hotspot.
- Another band can claim it only after it was removed or restarted. After a power-up it looks for its own main board for 15 seconds. If that is not there, any main board may add it. Until one does, it still returns to its own.
- Little security is wanted here. Anyone with a main board in range can add an instrument that is free.

There is a second way. On the page of the instrument, under Settings, choose In a band, press Look for main boards and pick one. Then press Add to the band on the page of the main board.

## What happens when you play

![Six activities on the same map](activities.png)

A and B work with the SID on real boards, B since 2026-12-20. C, E and F come with the looper and the tracker, which are being built. D is planned for after that.

## The instruments

| Instrument | Sound | State |
|---|---|---|
| Main board | none. Picks the instrument, has the knobs and the clock, runs the hotspot. Later loops, taking over and the tracker | First version, plays the SID on real boards |
| SID | SID emulation, with tunes, sounds and filter. Tunes stay a feature of this one only | Works on real boards, by itself and in the band |
| Synth | DX7 style FM, analog style sounds and a piano, with the AMY engine (MIT). Wanted: full control of the sound on its page | 15 sounds of our own and the piano pass their PC tests. Builds for an original ESP32 too. Joins the band by radio and has a small page for updates, tested on a PC against the code of the main board. Never ran on a board |
| MIDI bridge | none. Passes the notes on to other MIDI gear over USB. Gear with 5-pin sockets takes a bought USB MIDI adapter | Being built |
| Drums | WAV player with a drum kit, one sound for each key or pad | Not started |
| Samples | WAV player with a piano, bass and so on. Same firmware as the drums, samples pitched across the keys | Not started |

All are to share one base: radio, clock, USB MIDI, web page, updates, settings, light, later the looper. Only the sound part differs. Today that base is part of the firmware of the SID. It gets split out after the current round, see [plan.md](plan.md).

The SID has an RP2350 for its sound. The others need none: their ESP32-S3 makes the sound itself.

## Solo and Band

- Solo: own hotspot, or your home Wi-Fi. The instrument is one by itself. This is how it leaves the factory.
- Band: on the main board's hotspot. The main board can play it, and later record it and run its loops.
- The instrument's own USB keyboard works in both, so that a second person can play (decided 2026-12-20).
- Both players have their own keys, pedal, wheels and pressure. Where the sound has one value for both, the last one moved wins. Who leaves puts back only what he moved last.
- If both play one instrument at once, both are heard until its voices run out. Then the oldest note ends.
- Sound off or notes off from one keyboard (controller 120 or 123) ends what that keyboard holds, and the other one keeps its keys. Accepted: a key the other player still holds on that channel ends later all the same, and that can cut a new note of the same pitch that somebody started in between.
- Stop all sound, from a button of either keyboard, the page or the main board, silences everything at once. Each player's keys are forgotten by the part of the firmware that plays them, in its next round.
- The keyboard plugged into the instrument plays for the band too, from the start, once the main board asks for it. A switch on the instrument's page, and the same one on its card on the main board, turns that off: then it plays only its own instrument and the band gets nothing of it (owner, 2026-12-21). The last change on either side counts, and the instrument keeps it over a restart.
- The first plan had a slide switch for Solo and Band on every instrument. With Add and Remove on the main board nothing has to be set there. Whether a case still gets one is open.

## Several keyboards, pads and knobs

Designed, not built: the main board takes several MIDI devices at once and maps everything that is not a key, n to n, to any instrument or the band, written as `device:channel:control -> instrument:target`. Today it takes one keyboard. The design and its open questions: [mapper.md](mapper.md).

## Radio and time

- ESP-NOW carries notes, knobs and clock. The hotspot of the main board carries web pages and updates. Both run on the same radio and channel.
- A band has room for 8 instruments. ESP-IDF 5.4 allows 20 paired devices for ESP-NOW and 15 on a hotspot. The main board asks for all 15, so some are left for phones and tablets.
- The main board sends the time again and again, since the clocks of two boards drift apart.
- Each instrument has a timing offset in milliseconds, set by ear against a click. Loops start that much early. It cannot help live playing, or a delay that changes from one note to the next. It is in the protocol, but not in the firmware yet.

The radio heals itself. All of this is built and passes its PC tests, with a made-up radio that loses, repeats and delays messages. Nobody has tried it on purpose with real boards yet:

- Each note message also says which keys are down, so the next one repairs a lost one. While a key is held that comes every 50 ms.
- The start of a note that got lost is not sent later, because late is worse than never.
- When nothing comes for 0.3 seconds, an instrument lets go of all keys that came by radio. No note hangs.
- An instrument that the main board does not hear for 5 seconds counts as away. Its card stays, and it comes back by itself.
- An instrument that does not hear the main board for 10 seconds opens its own hotspot and works alone. It returns by itself, but not while somebody plays it.
- If your home Wi-Fi drops, the band goes on. The main board does not look for it while an instrument is there, because looking takes the radio away from the notes.

## SID tunes with a band

- A SID tune can play beside the other instruments. Each of its 3 voices can be switched off, so that the lead or the drums of a tune can be played by another instrument. Remembered with the tune, for each of its songs.
- The main board shows the list of the tunes on a SID, to pick one there (asked for by the owner 2026-12-20): title, author, year, songs and the length where the SID has worked it out or somebody typed it, with a search, and a key for each song of the tune that plays. The list comes over the hotspot through the main board, the choice goes out by radio with TUNE. Built 2026-12-20, song keys and year 2026-12-21. Not tried on boards.
- Knobs on the main board act on the instrument that is chosen, with the map that instrument has for that keyboard. Some can be fixed to one instrument or to the main board. No mode to switch.
- The SID tells the main board 253 settings: volume, voices of the tune, chip and the whole sound editor.

All of this is built and passes its PC tests (2026-12-20). The switches for the voices and the 253 settings have not been tried on a board.

## Looper and tracker

Being built, on the main board first. The order is the owner's (2026-12-20):

- First a simple looper for each instrument: record, play back, edit. It is basically one track of the tracker.
- Then the full tracker: arrange music across all instruments, load and save .mid files.
- Both share one model: a loop and a tracker pattern are the same thing seen in two ways.
- On the page of the main board one song has three views, by how somebody works: Looper to play and record, Arranger to put scenes in order, Tracker to type (owner, 2026-12-22). The Tracker is on lane/tracker-view and not on a board yet (2026-12-23).
- Proposed, not decided: a song is a standard MIDI file. What MIDI cannot say, such as which instrument, sound and pattern, is inside it as events that other programs skip.

How loops are to work:

- Record, play over it, undo, stop, clear. Later an instrument can also loop by itself, without a main board.
- A loop is MIDI events, not sound, so the sound can be changed afterwards.
- The main board keeps the song and every loop in it. Each instrument plays its own copy of its part, so the band goes on if the radio drops out for a moment.
- Loops go both ways. One recorded on the main board is copied to an instrument. One recorded on an instrument, with the keys or pads plugged into it, is offered to the main board.
- Lengths are whole bars. In Band all loops start on the main board's bar line.
- Taking over: a pad or key pauses the loop so that the part can be played live. The same pad brings it back on the next bar.
- A loop and live playing on one SID share its 3 voices. More emulated SIDs in it would give each its own.

## Hardware to settle

- A board with one USB-C port cannot take its power and a keyboard on that port without more parts. Either two ports, or a separate 5 V input that also feeds the keyboard.
- Line out: a DAC such as the PCM5102A on the same three I2S wires as the amp. The MAX98357A drives a speaker and must not go into a mixer. The jack tells the board that a plug is in, and the speaker goes off.
- Flash for samples: 16-bit mono at 44.1 kHz takes 88 KB a second. About 2 MB free on a 4 MB board is 24 seconds, enough for a drum kit. Melodic samples want 16 MB.
- One inner board for every shell, with the ports, speaker and screw holes in fixed places.
- Several instruments on one supply and one mixer may hum. Audio isolation transformers are the known cure.

## To measure

Measured 2026-12-20 with the main board and the SID next to each other, about 1,000 messages: none lost, 1.5 ms on average and 19.6 ms at worst until the radio confirms. The slowest key took 17 ms from USB to the radio.

Not measured yet:

- Time from a key on the main board to the sound of an instrument, average and worst, with the web page in use.
- How many messages get lost across a room, through a wall and at the distance of a stage.
- How far two loops are apart after 10 minutes.
- Can an ESP32-S3 make SID sound alone, and how many SIDs? If not, the SID keeps its RP2350.
- How many SIDs the RP2350 manages at 150 and 300 MHz.
- How many notes AMY holds on an ESP32-S3.

## Set aside

- An ESP32-P4 with a touch display as main board or panel: set aside by the owner 2026-12-20, the web page covers it.

## Order

[plan.md](plan.md) has the order of the work and what is done.
