# The band: one main board, many instruments

Status: approved by the owner 2026-12-20, being built. Started with the SID unit on the network and the main board. How the boards talk: [band-protocol.md](band-protocol.md). Today's test module becomes the SID unit.

![The main board, the units and how they connect](band.png)

## The idea

- Each unit is an instrument with its own ESP32-S3, its own web page, its own looper, a speaker and a line out.
- The main board is the one man band: one keyboard, plugged in there, plays and records every unit by radio. It makes no sound.
- A unit also works alone, with its own keyboard or pads. A second person can play it while the band runs.
- The main board knows nothing about SID voices or samples. It sends MIDI to an instrument. A new kind of unit does not change the main board.

## What happens when you play

![Six activities on the same map](activities.png)

## Units

| Unit | Sound | Notes |
|---|---|---|
| Main board | none | Picks the instrument, records and loops, takes over, holds the tracker and the clock, runs the hotspot |
| SID unit | SID emulation | Today's tunes, sounds and filter. Tunes stay a feature of this unit only |
| Drum unit | WAV player with a drum kit | One sound for each key or pad |
| Sample unit | WAV player with a piano, bass and so on | Same firmware as the drum unit, samples pitched across the keys |
| Synth unit | DX7 style FM, Juno style analog and more, with the AMY engine (MIT) | Wanted by the owner, with full control of the sound on its page. Try AMY on an ESP32-S3 first: how many notes |

All units share one base: radio, clock, looper, USB MIDI, web page, updates, settings. Only the sound part differs. The SID unit is today's build. The drum and sample units need no RP2350: their ESP32-S3 plays the samples itself.

## Solo and Band

A slide switch on each unit, read by the firmware.

- Solo: own hotspot, own clock. The unit is an instrument by itself.
- Band: joins the main board's hotspot and follows its clock. The main board can play it, record it and run its loops.
- The unit's own USB keyboard works in both. Proposed, because switching it off in Band would stop a drummer from joining in.
- If both play one unit at once, both are heard until its voices run out, then the newest note wins. Proposed.

## Looper

- Every unit has one: record, play over it, undo, stop, clear. It works alone and from the main board.
- A loop is MIDI events, not sound, so the sound can be changed afterwards.
- The main board keeps the song and every loop in it. Each unit plays its own copy of its part, so the band goes on if the radio drops out for a moment.
- Loops go both ways. One recorded on the main board is copied to a unit. One recorded on a unit, with the keys or pads plugged into it, is offered to the main board.
- Lengths are whole bars. In Band all loops start on the main board's bar line.
- Taking over: a pad or key pauses the loop so that the part can be played live. The same pad brings it back on the next bar.
- A loop and live playing on one SID unit share its 3 voices. More emulated SIDs in the unit would give each its own.

## Radio and time

- ESP-NOW carries notes and clock. The hotspot carries web pages and updates. Both run on the same radio and channel.
- Limits from ESP-IDF 5.4: 20 paired units for ESP-NOW, 15 devices on a hotspot. Ours is set to 4 today.
- Each note message also says which keys are down, so the next one repairs a lost one.
- The main board sends the time again and again, since the clocks of two boards drift apart.
- Each unit has a timing offset in milliseconds, set by ear against a click. Loops start that much early. It cannot help live playing, or a delay that changes from one note to the next.

## Hardware to settle

- A board with one USB-C port cannot take its power and a keyboard on that port without more parts. Either two ports, or a separate 5 V input that also feeds the keyboard.
- Line out: a DAC such as the PCM5102A on the same three I2S wires as the amp. The MAX98357A drives a speaker and must not go into a mixer. The jack tells the board that a plug is in, and the speaker goes off.
- Flash: 16-bit mono samples at 44.1 kHz take 88 KB a second. About 2 MB free on a 4 MB board is 24 seconds, enough for a drum kit. Melodic samples want 16 MB.
- One inner board for every shell, with the ports, speaker and screw holes in fixed places.
- Several units on one supply and one mixer may hum. Audio isolation transformers are the known cure.

## To measure before anything is bought

- Can an ESP32-S3 make SID sound alone, and how many SIDs? If not, the SID unit keeps its RP2350.
- How many SIDs the RP2350 manages at 150 and 300 MHz.
- Time from a key on the main board to the sound of a unit, average and worst, with the web page in use.
- How far two loops are apart after 10 minutes.

## SID tunes with a band

- A SID tune can play beside the other units. Each of its 3 voices can be switched off, so that the lead or the drums of a tune can be played by another unit. Remembered with the tune, for each of its songs. Built, passes its PC tests (2026-12-20).
- Knobs on the main board act on the unit that is chosen, with the map that unit has for that keyboard. Some can be fixed to one unit or to the main board. No mode to switch.

## Set aside

- An ESP32-P4 with a touch display as main board or panel: set aside by the owner 2026-12-20, the web page covers it.

## Order

- SID unit on the network, main board with live playing, knobs, unit choice and volumes. Measure delay and loss.
- Clock, then the looper, on units and main board.
- WAV player with a drum kit.
- Speed tests: SIDs on the RP2350 at 150 and 300 MHz, SID and AMY on an ESP32-S3.
- Synth unit.
- Tracker on the main board.
