# Band protocol, version 1

Status: draft, nothing built. Written 2026-12-20. What the main board and the units say to each other over ESP-NOW. The idea behind it is in [band.md](band.md). The link between an ESP32 and the sound module behind it is another one, see [protocol.md](protocol.md).

## Roles

- Main board: runs the hotspot, owns the clock, picks who gets the keyboard, keeps loops and songs. One in a band.
- Unit: makes sound. Up to 8 in version 1.
- The main board never needs to know what is behind a unit. A unit describes itself.

## Carrier

- Units join the main board's hotspot as Wi-Fi stations. ESP-NOW uses the same channel, and web pages and updates go over the hotspot.
- To one unit: unicast, which is confirmed and repeated by the radio. To all: broadcast, which is not.
- A message is 250 bytes at most, so that every ESP-NOW version takes it.
- Not encrypted, and neither is the hotspot (the owner left it open 2026-12-19). A unit listens only to the main board it belongs to, and the main board only to units it has accepted. That keeps two bands apart. It does not stop somebody who forges an address.
- Every byte from the radio is checked before use. Wrong version, length or number: dropped and counted.

## Frame

All numbers little endian.

| Bytes | Field |
|---|---|
| 2 | magic "QB" |
| 1 | version, 1 |
| 1 | type |
| 4 | band number, random, made once by the main board. 0 while looking for one |
| 2 | sequence number of the sender, for one receiver or for all |
| 0 to 238 | content |
| 2 | CRC-16 as in protocol.md, over all before it |

A repeated sequence number is dropped. A gap is counted, for the Stats page.

## Finding each other

- HERE, main board, broadcast, every 250 ms: name, hotspot name, channel.
- HELLO, unit, to the main board, when it hears HERE and once a second until it is answered: unit number from its chip, name, kind (SID, sampler, synth, other), firmware and version, number of sounds, channels or voices, what it can do (bits: tunes, loops, volume, mutes, sounds list).
- WELCOME, main board: the place 1 to 8, the clock, the tempo. A unit keeps its place.
- A unit in Band that hears no HERE for 10 seconds opens its own hotspot again and works alone. It goes back by itself when the main board returns, but never while a key is held or a tune plays.
- Solo and Band: a setting on the unit's page for now. A slide switch on a pin comes with the hardware.

## Notes and knobs

- MIDI, main board to the unit that has the keyboard: up to 16 MIDI messages, each with its age in 0.1 ms, followed by the keys that are down (128 bits) and the pedal.
- The keys that are down repair what was lost: a key that sounds and is not in the list is let go. A key in the list that does not sound is not started late.
- While a key is held the list is sent again every 50 ms. When a unit hears nothing for 300 ms it lets go of every key that came by radio.
- For the unit the main board is one more player beside its own keyboard and the web pages. Its own keyboard keeps working.
- KEYBOARD, main board to unit: maker and product number and name of the keyboard plugged in there. The unit then loads its own knob map for that keyboard, exactly as if it were plugged into the unit. So knobs follow the instrument: pick the SID and the knob is its filter, pick the drums and it is something else.
- Choosing another unit first lets go of all keys on the old one, pedal and pitch bend too.

## Knobs that stay put

The main board has a list of its own, looked at first. A knob, pad or key in it does one of these, whichever unit has the keyboard:

- choose a unit, next, previous
- volume or mute of a given unit
- any setting of a given unit, for example the SID filter while playing drums
- start, stop, tempo, tap tempo, take over and give back a part

What is not in that list goes on to the chosen unit.

SETTING, main board to unit, and CHANGED, unit to main board: setting number, value 0 to 16383. SETTINGS lists those a unit has: number, name, kind, lowest, highest. The unit answers in pages, and the main board asks for a page again if it is missing.

## Time

- The clock is the hotspot's own (TSF): every station keeps a copy in step with the beacons, in microseconds. ESP-IDF reads it with esp_wifi_get_tsf_time(). How exact it is has to be measured on the boards.
- A unit that is not joined reads 0 there. It then may play live, and does not start loops.
- BEAT, main board, broadcast, 4 times a beat and on every change: running or stopped, clock time of a beat, number of that beat, tempo in 1/100 BPM, beats in a bar. A lost one does no harm, each says everything.
- A unit works out bar lines from the last BEAT and adds its own timing offset, -500 to +500 ms, kept in the unit.

## Tunes

A SID tune has its own speed and knows nothing of beats.

- TUNE, main board to unit: play a tune and song at a clock time, stop, pause. TUNE STATE, unit to main board: which tune, how far, length.
- Each of the 3 voices of a tune can be switched off, so that another unit can play that part. This is remembered with the tune. It is a setting like any other, so knobs and pads reach it.
- Tempo and first beat of a tune are stored with it, typed or tapped in, so that drums can run along.

## Loops

Second step, after live playing works.

- A loop is a list of MIDI events with a time in 1/960 of a beat and a length in bars, 8 KB at most.
- LOOP OFFER, LOOP ASK, LOOP PART, LOOP DONE: sent in numbered parts in either direction, with a CRC over the whole. A missing part is asked for again. A loop counts only once it is complete.
- LOOP RUN, main board to unit: loop, start at bar, stop at bar, pause for a take over, go on at the next bar.

## Type numbers

| Number | Message | Number | Message |
|---|---|---|---|
| 0x01 | HERE | 0x21 | SETTINGS ask and answer |
| 0x02 | HELLO | 0x22 | SETTING |
| 0x03 | WELCOME | 0x23 | CHANGED |
| 0x04 | BYE | 0x30 | BEAT |
| 0x05 | PING and its answer, for the delay | 0x31 | TUNE |
| 0x10 | MIDI | 0x32 | TUNE STATE |
| 0x11 | KEYBOARD | 0x40 to 0x44 | loops |

## To be measured on the boards

- Key on the main board to sound of the unit: average and worst, with the web page open and with a tune uploading.
- Messages lost in a thousand, in one room and through a wall.
- How far the clock of a unit is off, over 10 minutes.
