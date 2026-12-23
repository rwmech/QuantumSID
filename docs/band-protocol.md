# Band protocol, version 1

Status: the messages are in common/band_protocol.h, for both sides and without loops, and pass their PC tests. Not tried between two boards yet. Written 2026-12-20. What the main board and the units say to each other over ESP-NOW. The idea behind it is in [band.md](band.md). The link between an ESP32 and the sound module behind it is another one, see [protocol.md](protocol.md).

## Roles

- Main board: runs the hotspot, owns the clock, picks who gets the keyboard, keeps loops and songs. One in a band.
- Unit: makes sound. Up to 8 in version 1.
- The main board never needs to know what is behind a unit. A unit describes itself.

## Carrier

- The main board's hotspot is named QuantumBand- and four hex digits, as in `^QuantumBand-[0-9A-F]{4}$`. A unit finds it with an ordinary Wi-Fi scan.
- Units join the main board's hotspot as Wi-Fi stations. ESP-NOW uses the same channel, and web pages and updates go over the hotspot.
- To one unit: unicast, which is confirmed and repeated by the radio. To all: broadcast, which is not.
- A message is 250 bytes at most, so that every ESP-NOW version takes it.
- Not encrypted, and neither is the hotspot (the owner left it open 2026-12-19). A unit listens only to the main board it belongs to, and the main board only to units it has accepted. That keeps two bands apart. It does not stop somebody who forges an address.
- The main board sends from the address of its hotspot, a unit from its address as a station. HERE, CALL and BEAT go to all, everything else to one.
- Every byte from the radio is checked before use. Wrong version, length or number: dropped and counted.

## Frame

All numbers little endian.

| Bytes | Field |
|---|---|
| 2 | magic "QB" |
| 1 | version, 1 |
| 1 | type |
| 4 | band number, random, made once by the main board. 0 while looking for one, and in the HELLO of a free unit |
| 2 | sequence number of the sender, for one receiver or for all |
| 0 to 238 | content |
| 2 | CRC-16 as in protocol.md, over all before it |

- A sender counts for each receiver on its own, and once more for what goes to all. It starts at a random number.
- The same number again, or one up to 32 back, was here or comes too late: dropped. Up to 1000 ahead is a gap and counted, for the Stats page. Anything else is a board that started again: taken, and no gap.
- A message of fixed length may be longer than written here. What is behind the known fields is ignored, so a later firmware can add some without a new version.
- Text fields have a fixed length, filled up with 0. Text that fills its field has no 0.

## Finding each other

How a unit gets into a band:

- CALL, main board, to all, every 3 seconds, and 4 times within a second when somebody presses Scan now: which units are free? On its own channel only, since it never leaves it.
- A free unit, on Solo or given up by its band, answers with a HELLO that has the bit for free, in a frame with band number 0. Within 0.3 s, and at most once every 2 s. The main board shows it until it has not answered for 10 s.
- A free unit that hears no CALL looks for hotspots named QuantumBand- now and then and moves its own hotspot to that channel, so it can take a minute to be heard.
- INVITE, main board to one free unit, when somebody adds it: 4 times a second until the radio confirms one, for 10 s at most. The unit stores the main board, changes over to its hotspot and says an ordinary HELLO there with the band number, which is let in at once. That takes some seconds. The same INVITE again changes nothing. A unit that says it is free again a second later has started again in between and is invited again.
- A unit that is not there 30 s after the first INVITE did not come. The page says so, and somebody can try again.
- The place in the HELLO of a free unit is 0, or the one it has in the band that calls. It says the latter only if it belongs to that band, was not set to Solo by hand and is there for good. The main board then invites it without asking anybody, and after one that comes to nothing waits for a minute. So both come together again whichever is switched on first. Nobody can get into a band that way, the main board has to know the address.
- Always connect: a bit in INVITE and in WELCOME. Without it the unit comes back by itself after every start of either side. With it the unit is in the band only until one of the two starts again, and free after that. A short loss of the radio does not count. When somebody changes it, the main board sends WELCOME again.
- Another main board: a unit that is in a band, or waits for its own in the first 15 s after power-up, answers no CALL. After that it is free for all. If another band takes it, it sends BYE with reason 3 once to the old one, if that can be heard, in a frame with the number of the old band. The old main board keeps its place and does not invite it.
- Taken out of the band: BYE with reason 2. The unit is on Solo then and free for all. The main board repeats it for 2 s. A unit that was off is told the next time it says anything, also after a restart of the main board, which keeps the last 8 that have not shown yet that they know. A unit takes it only from the address and with the number of the band it is in.
- A unit can still choose a main board on its own page. It then asks with HELLO without an INVITE, and waits until somebody lets it in.

Once it has a main board:

- HERE, main board, to all, every 250 ms.
- HELLO, unit, to the main board, once a second from the first HERE until it is answered.
- WELCOME, main board: the place 1 to 8. A unit keeps its place. Place 0 means not now: no room, or nobody has allowed it yet. The unit asks again.
- HERE has a number that is made at random when the main board starts. When it changes, the unit says HELLO again.
- A unit that hears HERE, but gets nothing addressed to it for 3 seconds, says HELLO again too. Once a unit is in, it gets a PING 4 times a second, so that silence means the main board counts it as away.
- The numbers of a unit's messages go on over a HELLO, also one that it says in the middle of playing. A HELLO whose number is 1 to 200 after the last one is the same unit still running. Any other means that it has started again and holds no keys. Start with a random number, so that the two can be told apart.
- Before the main board takes its hotspot to another channel, HERE says the new one, every 40 ms for 0.3 s. It can only do so where it knows the channel: somebody has picked a network from the list. Where a home network moves by itself, the hotspot is to announce it in its beacons, as any access point does, and a unit that loses it looks on all channels.
- BYE, either side. A main board that gets something from a unit it does not have answers with BYE, reason 1, and the unit says HELLO again.
- The same for a unit that it has but counts as away, because it was out of reach or a BYE came in its name: anything but HELLO is dropped and answered with BYE, reason 1, at most 5 times a second. So a forged BYE takes a unit away for a moment and not for good.
- To strangers the main board sends at most 5 answers a second, all of them together, be it WELCOME with place 0 or BYE. Anybody can make up addresses, and every answer takes time from the keys. A unit that got none asks again a second later.
- New ones nearby are taken in at most 2 a second, after the first 8, be they free or not. Else made-up ones would push the real ones off the list.
- INVITE is repeated after 0.25, 0.5 and 1 s and then every 2 s, for 10 s. While a key is down only the first one goes out.
- A unit that always belongs to the band and says HELLO with its place and the number of the band is let in, also if somebody has said meanwhile that it is free.
- A HELLO that ends with the name is from firmware of before 2026-12-20. That unit takes no INVITE and goes on asking after a BYE. Taken out of the band, it is told so for 2 s and then treated as one that wants to join: WELCOME with place 0 until somebody adds it.
- The main board keeps up to 16 units that want to join. With more, the one not heard for the longest time goes.
- PING, main board to every unit that is there, 4 times a second. The answer gives the delay and says who plays. A unit that has sent nothing for 5 seconds is gone.
- A unit in Band that hears no HERE for 10 seconds opens its own hotspot again and works alone. It goes back by itself when the main board returns, but never while a key is held or a tune plays.
- Solo and Band: a setting on the unit's page, which INVITE and BYE with reason 2 change too. A slide switch on a pin comes with the hardware.

| HERE | |
|---|---|
| 4 | random number of this start |
| 1 | channel, 1 to 14 |
| 1 | bits: 1 there is room for a new unit |
| 23 | name |
| 32 | hotspot name |

| HELLO | |
|---|---|
| 6 | the unit's own hardware address, so that it is known again |
| 1 | kind: 0 other, 1 SID, 2 sampler, 3 synth |
| 1 | the place it had in this band, 0 for none. From a free unit see above |
| 3 | firmware version |
| 1 | MIDI channels that mean something to it |
| 1 | notes at once |
| 2 | number of sounds |
| 2 | bits: 1 tunes, 2 loops, 4 volume, 8 mutes, 16 sounds can be chosen, 32 has a list of settings, 64 passes on its own USB port (see PORT), 128 takes the band's skin (added 2026-12-21, see Skin) |
| 4 | IPv4 address of its page, first byte first. 0 for none yet |
| 23 | name |
| 1 | bits: 1 it is free. Left out by older boards, then 0 |

| WELCOME | |
|---|---|
| 1 | place, 1 to 8, or 0 |
| 8 | shared clock, microseconds |
| 2 | tempo in 1/100 BPM |
| 1 | beats in a bar |
| 1 | bits: 1 only for now, see Always connect. Left out by older boards, then 0 |

CALL is 32 bytes: the hotspot name.

| INVITE | |
|---|---|
| 6 | address of the hotspot, which the main board also sends from |
| 1 | channel, 1 to 14 |
| 1 | bits: 1 only for now, see Always connect |
| 32 | hotspot name |

BYE is 1 byte: 0 leaving, 1 you are unknown here, 2 somebody took this unit out of the band, 3 another band has this unit now.

| PING | |
|---|---|
| 1 | 0 question, 1 answer |
| 2 | number, comes back |
| 8 | the asker's own timer in microseconds, comes back |
| 4 | answer: microseconds from receiving to sending |
| 8 | shared clock of whoever sends this, 0 if it has none |
| 2 | answer: notes started in the unit by anybody, starts over after 65535 |
| 1 | answer: who played since the last answer. 1 own keyboard, 2 page, 4 radio, 8 tune, 16 demo |

A question and its answer are 38 bytes each. By calculation, not measured: at 1 Mbit/s, the speed ESP-NOW starts with, each takes about 1 ms of air with its confirmation, so 8 units asked 4 times a second take 7 % of the radio. At 6 Mbit/s it is below 2 %, and for one unit a quarter of a percent.

## Notes and knobs

MIDI, main board to the unit that has the keyboard:

| Bytes | Field |
|---|---|
| 1 | bits: 1 first put everything to rest that came by radio |
| 1 | number of messages, 0 to 16 |
| 5 each | a MIDI channel message of 3 bytes, unused ones 0, and its age in 0.1 ms |
| 16 | the keys that are down after these messages, a bit for each |
| 1 | the pedal: last value of controller 64 |
| 1 | the MIDI channel of the pedal, 0 to 15 |

- The keys that are down repair what was lost: a key that sounds and is not in the list is let go. A key in the list that does not sound is not started because of the list. The list has no channel: a key counts as down while it is down on any.
- The pedal is put right both ways, down and up.
- While a key or the pedal is down, or a pitch wheel is off its middle, the list is sent again every 50 ms. When a unit gets no MIDI for 300 ms it lets go of every key, wheel and pedal that came by radio.
- What was not confirmed is sent again in front of newer messages, except the start of a note. One that waited for 100 ms is not sent at all. After a failure the main board waits 5 ms, then 10, 20 and so on up to 320 ms.
- Positions of a wheel, or of a knob that stays on its half and off 0, replace each other while they wait to be sent. A press and its release never do.
- A unit that was out of reach for 300 ms or longer, or has started again, has let go of everything. When its messages are confirmed again, or with its WELCOME, the main board sends the keys that are held at that moment as new notes, with their velocity, and the pedal, wheels and pressure where they are. So here a note does start late, and that is meant: the player still holds it. If that message gets lost the keys are sent once more.
- Starts of notes in a message that was not confirmed are given back the same way, also when the unit comes back within 100 ms of the press. So when only the confirmations are lost for 300 ms or longer, while the messages arrive, every held key is started again: a key sounds anew, nothing hangs.
- When the main board stops its radio to start it again, every message in the air and every one that waits for it counts as not confirmed, for all units at once. So does what waited while the radio could not be started, each time it fails and once more when it starts. Nothing goes out late, the main board sends again what it sends again, and keys come back as after any drop.
- The main board sends no MIDI to a unit before its WELCOME has arrived. A unit drops MIDI that comes before it is in.
- After 3 messages in a row that were not confirmed the main board sends that unit one at a time, every 50 ms to the one that has the keyboard and every 250 ms to any other, until one is confirmed. A message that nobody confirms keeps the radio busy for the longest time, and the keys of all others wait for it.
- Bit 1 goes out when another unit gets the keyboard or it is unplugged, until it is confirmed. Keys, wheels and pedal go to rest as with an unplugged keyboard.
- For the unit the main board is one more player beside its own keyboard and the web pages. Its own keyboard keeps working.

KEYBOARD, main board to unit, when it gets the keyboard and after each WELCOME if it has it: 1 byte plugged in or not, 2 maker, 2 product, 63 name. The unit then loads its own knob map for that keyboard, exactly as if it were plugged into the unit. So knobs follow the instrument: pick the SID and the knob is its filter, pick the drums and it is something else.

## Knobs that stay put

The main board has a list of its own, looked at first. A knob, pad or key in it does one of these, whichever unit has the keyboard:

- choose a unit, next, previous
- volume or mute of a given unit
- any setting of a given unit, for example the SID filter while playing drums
- start, stop, tempo, tap tempo, take over and give back a part

What is not in that list goes on to the chosen unit.

The list names a unit by the 6 bytes it has in its HELLO, never by its place. So its knobs wait for it when it is taken out, and the next unit at that place gets none of them.

## Keys from the port of a unit

Agreed 2026-12-20 for units and the MIDI bridge. The SID carries out PORT and the switch below, the MIDI bridge PORT alone, both tested on a PC. The main board sends PORT and takes MIDI and KEYBOARD from units (lane/main-board), and carries out the switch (lane/switch, 2026-12-21), tested on the PC and against the mock of its page only.

Keyboards and pads can be plugged into the main board, into an instrument, or into a MIDI bridge. Wherever they are, the main board decides what they play. So a unit can pass on what is played on its own USB port.

- PORT, 0x12, main board to unit, 1 byte. Sent until it is confirmed, and again after each WELCOME, 0 included. A unit keeps its use over a WELCOME that repeats while it is in the band, so the main board has to say it each time. A unit takes PORT only while it is in the band, and goes back to 0 when it leaves. The main board sends it only to units with bit 64 in HELLO:
  - 0: the unit keeps it to itself, as it does without a band. From the start, and again when the band is gone.
  - 1: the unit plays it and sends a copy. For a loop that is recorded while somebody plays the unit itself.
  - 2: the unit sends it and does not play it.
- Any change of PORT lets go of what the port holds at that moment: keys, pedal and wheels. While the page of the unit waits for a knob to map, the message still gets there, also with 2.
- MIDI and KEYBOARD then go from the unit to the main board too, with the same content, flags and rules: keys that are down, retries, 300 ms of silence, bit 1 for everything to rest when something is unplugged. KEYBOARD comes after each PORT that is not 0, and when something is plugged in or out.
- A unit tells the main board to let go of everything from its port (bit 1) when its keyboard is pulled out or its stream fails, also when it is plugged in again at once, and when its queue to the radio overflows. Then what waited in that queue is dropped.
- The main board asks for 1 while nothing is known of the port, and while what is plugged in there plays that unit itself (as the one you play or by its id), else for 2. What is plugged into a unit plays that unit from the start, as without a band. With no room for another device (3 besides its own keyboard) it asks for 0, and for 1 again once there is room. A unit that says HELLO without bit 64 loses its device on the main board.
- The messages are as the device sends them, with its channels and before any map of the unit. Clock, active sensing and exclusive messages are left out.
- The time of a key is when the message arrived, less its age.
- A new bit in HELLO, 64, says that a unit can do this.
- The main board never sends back to a unit, as keys, what came from it. A piano that sounds by itself would play each key twice, and gear that echoes would never stop.
- Limit: a unit has one port. What comes from an adapter with several sockets is one stream, so a key that two of them hold counts as one.

### The switch of the instrument

Decided by the owner 2026-12-21: a keyboard plugged into an instrument is used by the band from the start, as a device of the mapper, and a switch on the instrument's page and on its card on the main board turns that off, so it plays only its own instrument. The main session picked: on means PORT 1, off means PORT 0. The last change on either side counts.

The switch is setting 6 of the unit (see Settings), kind 2, 1 is on. No new message, no new bit and no new version.

The unit:

- Lists setting 6 in SETTINGS if it has CAN_PORT and a switch for it. The SID has, 1 from the factory and stored over restarts. The MIDI bridge has CAN_PORT and no switch yet, so it always counts as on. Its page shows the same switch, and CHANGED tells every change, whoever made it, as for any setting.
- Answers every SETTING 6 with CHANGED and the switch as it is then, also when that is what it told before (since 2026-12-22, as for SETTING 7). Compared only with what it told, a switch that went 1, 0, 1 within one look at its values (every 40 ms) after a SETTING 0 told nothing, and the main board kept 0. A CHANGED of it that gets lost goes again.
- Remembers the last PORT that came, and uses it only while 6 is 1. While 6 is 0 it uses 0, whatever PORT says: it plays the keyboard itself and sends nothing of it, no MIDI and no KEYBOARD.
- When 6 goes to 1 the last PORT counts at once, with KEYBOARD if that is not 0. When it goes to 0 the port is 0 at once, its MIDI stops, and the main board lets go of it after 300 ms without MIDI, as after any drop.
- Out of the band the last PORT is forgotten, as before, and the switch stays as it is.

What the main board does, built 2026-12-21 (`Conductor::switched()` in host/esp32-web/main_board/conductor.cpp):

- Reads setting 6 from the SETTINGS of each unit with CAN_PORT. A unit that has CAN_PORT and does not list it, such as the MIDI bridge or a SID from before 2026-12-21, counts as on, and its card shows no switch.
- Shows it as the switch on the card. A move sends SETTING 6 with 0 or 1, with the usual rules of SETTING. The main board stores it nowhere and never sends it by itself, also not after a WELCOME: the instrument keeps it, so whichever side moved it last counts. While the unit is not there the switch cannot be moved.
- With 6 at 1 it sends PORT 1, or what the mapping works out: 2 when the keys of that keyboard play another instrument. With 6 at 0 it sends PORT 0. It sends PORT again after every CHANGED of 6, and after each WELCOME as before.
- When 6 goes to 0 it lets go at once of what that port holds, instead of waiting the 300 ms, and drops MIDI and KEYBOARD from that unit that were still on their way.
- A move on its card counts at once, and PORT goes out in the same call. A knob mapped to 6 counts at the next values() or settle() from that unit, because the knob comes in the middle of what a device sends, and letting go of that device there is not safe.
- While the list of a unit is asked for again, after a restart of either side, the switch stays as it was known until the list is in.
- A unit without CAN_PORT that lists 6 gets no switch on its card and no PORT.

Older boards together:

- New instrument, main board from before: it sends no PORT, so the port stays 0 and the keyboard plays only its own instrument, whatever the switch says. Such a main board shows setting 6 among the others where it shows the settings, and a move there is kept by the instrument and does nothing until a newer main board asks for the port.
- Older instrument, new main board: no setting 6, so it counts as on, as above. To keep its keyboard to itself the main board sends PORT 0.

The MIDI bridge is a unit of kind 4, MIDI gear. A main board that does not know that kind shows it like 0.

- Channels in HELLO are 1 if what is plugged in takes notes, so if it has an endpoint for them, and 0 if it only sends or nothing is there. With 0 the page has nothing to play and shows the bridge only with the devices. An adapter always looks as if it takes notes.
- It says HELLO again when that changes. If channels go to 0 for a moment, the keyboard stays with that unit and nobody else gets it.
- Its name is that of the gear.

Several devices that play one unit are one player for it. The main board puts them together, with the loops: a key ends when the last one that holds it lets go, the pedal is down while anybody's is, and of wheels the last one moved counts. So MIDI has no number of a device. If it ever needs one, it can grow at the end, and a bit in HELLO says who knows it. KEYBOARD names the first device that plays the unit, and the unit's own map counts for that one only.

## Settings

- A value on the radio is steps above the lowest one, 0 to 16383. So it is never negative, and no step gets lost.
- SETTINGS, question: a 0 and 2 bytes, the place in the list to start from.
- SETTINGS, answer: a 1, 2 bytes length of the list, 2 bytes place of the first one, 1 byte how many are in here, then for each: 2 number, 1 kind, 2 lowest, 2 highest (both signed), 2 value now, 1 length of the name, the name with up to 31 bytes.
- The main board asks for the next page from where this one ended, and asks again for one that does not come: every 0.3 s, 8 times in a row, then after a rest of 5 s, for as long as the unit is in the band.
- A value must lie in its row's span, 0 to highest minus lowest. In a page of SETTINGS the main board reads a value above the span as the highest and takes the rest of the page as it is. A value below its lowest wraps when it is put into 2 bytes, 2 below is 65534, so it is read as the highest too: a volume of 0 to 255 that is 2 below its lowest is listed as 255 of 255. A row whose highest is below its lowest, whose span is above 16383, or whose kind is not known is left out, and the main board reads the rest of the list as if it was not there; it still counts as a place in the list. Before lane ph-settings-list (2026-12-23) such a row made the whole page bad, so a unit with one had no list on the main board and was asked for it for ever. Before lane listfix (2026-12-22) a value above the span made the page bad too, so a unit with one, such as a test unit with a value nobody had kept in range, had no list for ever (`decode()` in common/band_protocol.cpp).
- In CHANGED a value above the span is read as the highest too, whatever it is, and the others in the message count as they are. Before lane ph-settings-list (2026-12-23) one above 16383 made the main board refuse the whole message, up to 56 values, the good ones too, and main boards with that firmware still do. In SETTING a value above 16383 refuses the whole message, as before. A value below its lowest gets there easily, since 2 below is 65534. 1 below is 65535, which `BandUnit` takes for no value, so that one is not told at all.
- SETTING, main board to unit, and CHANGED, unit to main board: 1 byte how many, up to 56, then for each 2 bytes number and 2 bytes value. CHANGED is sent for every change, whoever made it, also for one made by SETTING.
- Kinds: 0 value, 1 choice, 2 switch, 3 press (set it to 1 and it does something once), 4 level (like a wheel: not stored and not told back).
- The number of a setting never changes in later firmware, because main boards store it.
- A song on the main board keeps the values of a unit's settings that belong to it, `band::in_song()` in common/band_song.h, with the lowest value each had. On Open, and when the song is played from its start, the main board sends them as SETTING, one message in flight per unit, keys first, as it does for knobs, and only numbers in the unit's list with a value in its range now. Nothing new on the radio (lane songset, 2026-12-22).

| Number | Setting, the same in every kind of unit |
|---|---|
| 1 | volume |
| 2 | mute, 1 is silent |
| 3 to 5 | voices 1 to 3 of a SID tune, 1 is heard |
| 6 | the keyboard on the unit's own USB port plays for the band too, 1 yes. Only from units with CAN_PORT, see "The switch of the instrument" |
| 7 | skin of the web pages, see Skin |
| 8 to 15 | reserved |
| 16 and up | the unit's own |

A unit lists only those it has. Those of the SID unit are in host/esp32-web/main/offers.cpp, 254 of them: 1 to 6, 16 to 32 for the whole board, and from 4096 on the sound editor, 256 numbers for each of the three sounds.

A unit offers 256 settings at most (`BandUnit::kMostRows` in host/esp32-web/main/band_unit.h), and a main board keeps 512 of one unit (`Conductor::kMostRows`). A unit with more than 256 gives 256 as the length of the list and only the first 256 in it, and sends no CHANGED at all, since it has room for no more values than that. SETTING still reaches all of its own. The SID has 2 to spare: a test fails once its list grows past 256 (`the_settings_of_the_sid_fit_into_a_unit` in host/esp32-web/tests/board_test.cpp), so a new setting of the SID needs that limit raised first, on the unit, which costs 5 bytes of RAM for each setting.


## Skin

Built 2026-12-21 on both sides (lane/skinpush), tested on a PC and not yet on the boards. The main board keeps the band's skin in its setting `skin` and shows it in its state, the SID in `settings.skin` of its state, the synth and the MIDI bridge in `skin` of theirs.

- The band's skin is the look of the web page of every instrument, picked on the page of the main board with "Use this skin on every instrument". 0 is none: then each instrument's page shows what its browser picked.
- It travels as a SETTING (0x22) of the common list, number 7 (`SET_SKIN` in common/band_protocol.h), from the main board to each unit: 2 bytes number 7, 2 bytes value, the skin's number from the table below. No new type of message. Number 6 was planned first, and is the switch of the instrument's keyboard.
- A unit that can take it says so with bit 128 in the abilities of its HELLO (`CAN_SKIN`, added 2026-12-21). The main board sends it only to those, so an older unit gets no SETTING 7 at all. Every unit built on host/esp32-web/main/unit.cpp says it: the SID, the synth and the MIDI bridge.
- The main board sends it after each WELCOME that has arrived, and to every unit in the band whenever it changes, 0 included. The unit answers with CHANGED, number 7 and the skin it keeps now. Until a CHANGED with the skin that was sent comes, the main board sends it again every 0.3 s, 8 times at most, then not before the next WELCOME or change. So a unit that never answers is not asked for ever. A try counts also when the radio of the main board refuses the frame. A CHANGED with another skin after the tries have ended starts them again, once until the next WELCOME or change: a late answer to an older SETTING may have ended them while the unit still had another skin on its way. A unit that always answers with another skin, such as one that knows fewer skins, so gets 16 at most. It is a SETTING of its own, never together with the rows of the unit.
- The unit answers every SETTING 7, also one with the skin it has already, and sends its CHANGED again by itself when that one was lost. A number above 63 counts as 0. The radio carries 16383 at most, as for every value.
- A skin set on the unit itself, such as `skin` in `/api/settings` of the SID, goes to the main board in a CHANGED 7 too (since 2026-12-22), so that it knows what the instrument shows. One that is not the band's starts the tries of the main board again as above, so the band's skin comes back.
- Invited again by the main board it has, the unit keeps the skin until the WELCOME and the next SETTING 7 (since 2026-12-22). Before, it went to 0 in between, a short flicker of its page and one more write.
- The unit keeps it over a restart, 0 from the factory: the SID in its setting `skin` (`settings.skin` of `/api/state`), the synth and the MIDI bridge in the flash of unit.cpp (`skin` of `/api/state`), written once it has been the same for 2 s. While it is not 0, the unit's page shows that skin and not what the browser picked. Out of the band for good it goes back to 0: removed, at the end of a band that was for now only, and when it leaves by itself for Solo or another band.
- A unit or a page that does not know a skin number, one that came in a later firmware, does as with 0: each page shows what its browser picked. The main board's sheet says so. Number 7 is not offered in the unit's SETTINGS list, so no knob is mapped to it.

| Number | Skin | Number | Skin |
|---|---|---|---|
| 0 | none, the browser's pick | 7 | C64 blue |
| 1 | Default | 8 | Dune |
| 2 | Light | 9 | Engage |
| 3 | Dark | 10 | Tendo |
| 4 | Amber CRT | 11 | Bleton |
| 5 | Synthwave | 12 | Fruit Fun |
| 6 | High contrast | 13 | Quantum |
| 14 | Red-green, red weak | 15 | Red-green, green weak |
| 16 | Blue-yellow, blue weak | 17 | No colour at all |

The numbers never change, because boards store them. A new skin takes the next one. The list is in host/esp32-web/web/skin.js.

## Time

- The clock is the hotspot's own (TSF): every station keeps a copy in step with the beacons, in microseconds. ESP-IDF reads it with esp_wifi_get_tsf_time(). How exact it is has to be measured on the boards.
- A unit that is not joined reads 0 there. It then may play live, and does not start loops.
- Time of day, planned 2026-12-20, for dates on songs and loops: no music depends on it. A page that is opened on the main board tells its date, time and offset from UTC, and the newest one counts. The board keeps what the time of day was when the shared clock was 0, so it stays right by itself. It is gone at power off, and not to know it is normal.
  - HERE gets 10 bytes more at its end: 8 microseconds since 1970 in UTC when the shared clock was 0, or 0 for unknown, and 2 minutes ahead of UTC, signed. Older boards ignore them, and a unit that joins later has it within 250 ms.
  - Taken only from 2025 to 2099 and with an offset of 14 hours at most. Anything else is unknown.
  - A unit that is alone, or whose main board does not know it, takes it from its own page in the same way. What the band says goes first.
- BEAT, main board, to all, 4 times a beat and on every change. A lost one does no harm, each says everything: 1 byte running or not, 8 clock time of a beat, 4 number of that beat from 0, 2 tempo in 1/100 BPM (1000 to 50000), 1 beats in a bar (1 to 32).
- Bars are counted from beat 0. So the beats in a bar change only while stopped.
- A unit works out bar lines from the last BEAT and adds its own timing offset, -500 to +500 ms, kept in the unit.

## Tunes

A SID tune has its own speed and knows nothing of beats.

- TUNE, main board to unit: 1 byte what to do (0 play, 1 stop, 2 pause, 3 go on), 1 song from 1 or 0 for the first one of the file, 4 number of the tune or 0 for the one chosen last, 8 clock time to play at or 0 for now.
- TUNE STATE, unit to main board, on every change and once a second while it plays: 1 phase (0 nothing, 1 loading, 2 playing, 3 paused, 4 waits for its time), 1 song, 1 songs in the file, 1 bits of the voices that are heard, 4 number of the tune, 4 milliseconds played, 4 length in milliseconds or 0 if unknown, 39 name.
- Each of the 3 voices of a tune can be switched off, so that another unit can play that part. This is remembered with the tune, for each of its songs. They are settings 3 to 5, so knobs and pads reach them.
- Tempo and first beat of a tune are stored with it, typed or tapped in, so that drums can run along.

## Loops

Second step, after live playing works. The numbers are reserved, nothing reads or sends them yet.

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
| 0x06 | CALL | 0x32 | TUNE STATE |
| 0x07 | INVITE | 0x40 to 0x44 | loops: OFFER, ASK, PART, DONE, RUN |
| 0x10 | MIDI | | |
| 0x11 | KEYBOARD | 0x12 | PORT |

## To be measured on the boards

- Key on the main board to sound of the unit: average and worst, with the web page open and with a tune uploading.
- Messages lost in a thousand, in one room and through a wall.
- How far the clock of a unit is off, over 10 minutes.
