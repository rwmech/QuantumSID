# The main board of the band

Firmware for a second ESP32-S3 N16R8 board, without a sound module. One keyboard plugged in here plays every instrument of the band by radio. It makes no sound itself.

The page says instrument. Code, file names and the radio say unit, and both mean the same board.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../../LICENSE`.

Status, 2026-12-20: builds without warnings and passes its tests on a PC, where the radio is made up. On two boards a keyboard at the main board plays the SID unit by radio (2026-12-20, with the firmware before this one): about 1,000 messages in 110 minutes, none lost, 1.5 ms delay on average and 19.6 ms at worst. Adding a unit from the page has not been tried on boards yet. The looper is joined to the firmware and passes its PC tests with the real conductor, the real looper and the real code of a unit, over the lossy radio. It has not run on a board yet. Songs as MIDI files can be opened, loaded, played, stopped and saved on the Looper page, tried against the mock only. Scenes and the order of a song are not edited on the page yet, and the tracker page is not started.

What the band is: [docs/band.md](../../../docs/band.md). What the boards say to each other: [docs/band-protocol.md](../../../docs/band-protocol.md).

## Build and flash

In `host/esp32-web`, see [the README there](../README.md#build-and-flash) for PlatformIO and for telling the boards apart:

```
pio run -e mainboard
pio run -e mainboard -t upload --upload-port PORT
```

- `pio run` without `-e` builds the SID unit, as before.
- Later updates go in on the page, under Settings: `.pio/build/mainboard/firmware.bin`. A file for a unit is refused here, and one for the main board is refused by the SID unit. Both say which board the file is for.
- `sdkconfig.mainboard` is made by the first build. After a change in `sdkconfig.defaults` here or above, delete it.
- 1.14 MB of firmware and 52.7 KB of fixed RAM, with the looper (measured 2026-12-20, 1.05 MB and 46 KB before it).

## First start

- Join the network `QuantumBand-` and four characters. It is open, like that of the SID unit: [what that means](../README.md#what-an-open-network-means). Here it never goes off, because the units are on it.
- The page opens by itself or at `http://192.168.4.1`. Choose your own Wi-Fi or go on without it. On your own network the page is at `http://quantumband.local`.
- Switch on an instrument. It appears on the Live page under Instruments nearby, with nothing to do on the instrument.
- Press Add to the band. A few seconds later it is in. It gets a number from 1 to 8 and keeps it, also after a restart.
- Plug the keyboard into the port marked USB and play. With one instrument in the band it plays that one. With more, press Play this.

### Instruments nearby

- What is switched on, near and in no band is shown, and goes off the list 10 seconds after it was last heard. This board asks every 3 seconds. Scan now asks at once and says after 2 seconds if nobody answered. You can press it while you play.
- With this board on your home Wi-Fi it can take up to a minute until an instrument shows up, because it first has to find the channel. Scan now cannot speed that up.
- One that does not come within 30 seconds says so on its card, with a key to try again.
- Always connect this instrument, on each card: on, and it comes back by itself whenever both boards are on, in any order. Off, and it stays until one of the two is switched off, and then waits under Instruments nearby. Place, name and knobs are kept.
- The band uses the keyboard plugged into it, on the card of an instrument that offers it (setting 6, the SID): on, a keyboard or pads in its USB port are a device of the band under Keyboards and pads, and still play the instrument. Off, they play only there, and what they held on other instruments ends at once. The instrument keeps it, and the last change on either side counts. Not tried on a board yet.
- Remove from the band: the instrument plays on its own again and shows up as nearby. One that is off is told when it is back. The last 8 such are kept.
- An instrument that is in another band does not show up here. Remove it there, or switch it off and on: it waits 15 seconds for its own band, and then any band can take it. The band it had shows it as in another band.
- An instrument can also choose this band on its own page. Then it stands under Wants to join until you add it.
- Anybody near can press these keys, and anybody near can take an instrument that is free. Nothing here is a lock.

The hotspot asks for room for 15 devices, 8 of them units. The Settings page shows how many the chip really gives.

### Networks and playing

The board has one radio. While it looks for other networks it is away from the channel of the units for a few seconds, and they hear nothing.

- So this board never looks by itself, not on the first start either. Press Look for networks.
- While a unit plays, or did in the last 5 seconds, looking and joining are refused. Stop it first.
- A home Wi-Fi that goes away is not looked for while a unit is in the band. The page then says so, with a key under Settings to try at once. While a unit plays that key is refused. The board tries again by itself once no unit is there.
- A search for networks that has to wait is called off if a unit starts playing first, and the page says that too.
- Your home network must not use 192.168.4.x, because the hotspot does. With both on, the board cannot tell which side an address is on. Change the range in the router, for example to 192.168.1.x.

## The page

- Live: run, stop, tempo, tap and the bar counter. Below it one card for each unit with who plays it, volume, mute, its tune with the 3 voices, and Settings with everything else the unit offers.
- Play this on a card gives that instrument the keyboard: keys, velocity, pedal, wheels, pressure, and the knobs as they are set there for this keyboard. Keys 1 to 8 on a computer do the same, from anywhere on Live or, set under Assistance, only while the focus is in the list of instruments, and so does a pad or key with the small knob beside Play this, Previous or Next. Held keys, the pedal and the bend are let go on the old one.
- The name is by its kind, the second one with a 2. Click it to type another, up to 23 letters. It is stored on this board. The four characters below it are those of its own network.
- Set up its knobs, on each card, opens the knobs of that instrument on its own page. What you set there goes with your keyboard and works the same from here.
- Click the name of the tune on the card of a SID and the tunes stored on it are listed, with author, year, lengths and a search. A length shows only where the SID says it is known, about or typed. Click one and it plays from its start. Under the one that plays there is a key for each of its songs, up to 255. With more than one song in the file, two keys beside the voices go through them too. Next tune, Previous tune and Next song are under Settings of the instrument, where a pad or button can be mapped to them.
- The list comes over Wi-Fi from the instrument, through this board, so it also works on your home network. An instrument that is in the band but not on the hotspot yet shows no list and says why. One that answers 404, such as one of somebody else that sets the bit for tunes without a list, gives "This instrument cannot list its tunes", and the page asks again only when the list is opened again. Play then starts the tune that was chosen last.
- Open its page shows the page of the unit itself. That only works for a device on the hotspot, because nothing passes it on to your own network.
- A unit that goes away keeps its card and comes back by itself, see below. Previous and Next skip it.
- Not every unit tells settings. One without them has no volume, mute or Settings here, and its own page has them.
- What the page asks of a unit names that unit, so a page left open cannot change another one that has got the same place.
- Keyboards and pads, below the cards, lists the MIDI devices that are plugged in, today only the one on the USB of this board. Its keys play the one you play. Split the keys, move the split, give a part a fixed instrument or a second one, and transpose each by up to 48 semitones. The same instrument can be in a part twice, an octave apart. A keyboard or pads on the USB of an instrument that can pass them on (PORT in docs/band-protocol.md) is listed too. It plays that instrument from the start, as without a band, and can be given others like any device. Its keys never come back to the instrument they came from, so gear that sounds by itself does not play each key twice, but a loop on that instrument records them. Up to 3 of them fit besides the keyboard of this board; a fourth stays with its instrument until there is room. Not tried on a board yet. It is stored for each keyboard, for the last 8 of them.
- Knobs: what stays put on this board. Click the small knob beside any control and turn yours. It then moves that one thing, whichever unit the keyboard plays. All other knobs go to the chosen unit and do what is set there for this keyboard.
- The knobs are kept for each keyboard, for the last 8 of them.
- A knob belongs to its unit, not to the place. Remove the unit, and another one at that place gets none of its knobs. They stay in the list as not in the band, and work again when it comes back at any place.
- Remove the knob of a pad while you hold the pad, and what it held goes back as if you had let go.
- Settings: Wi-Fi, light, update, Assistance for screen readers and for the keyboard alone, which each browser remembers, and the radio in numbers: delay, lost messages and drops for each unit.
- Skin, at the top right, picks the look of this page, kept by the browser, as on the SID. "Use this skin on every instrument" in the same sheet makes it the skin of the band, and "Let each instrument keep its own" ends that. It is the setting `skin` of this board, 0 for none. The radio takes it to every instrument that can show it, after it joins and at every change, see Skin in docs/band-protocol.md. Tested on a PC, not yet between two boards.

### The looper

Under Looper in the menu, with three views of the same song: Looper, a loop for each instrument to record and to play by hand, Arranger, which puts them in order, and Tracker, which shows the song as rows of steps, see the next two chapters. The switch is at the top left, and the browser remembers it.

- The loop you see and edit is that of the instrument the keyboard plays. Record and Take over on another row choose that instrument first.
- Record, play four bars, and it loops. Record again plays over it. Undo and Redo are of the whole song, for all instruments: a round, an edit, clear, mute, solo, the tempo and beats set on the page, the name of the song, 100 steps back. The key says what it takes back. A tempo turned by a knob or tapped is no step. Undo waits while the loops of an instrument are read or stored, and a page that is behind is told to look again. Stop, mute, solo, take over: the loop goes silent and you play, Give back and it plays again.
- Notes can be typed and changed on the page, with the keys of the computer, a mouse or a finger with Select.
- A loop longer than the bars that fit beside each other is shown through a window, which is marked on the roll above. While the loop plays the window goes with it a bar at a time, with the bar that plays last but one so that the next one is in sight: at bar 5 of 8 with 4 shown, bars 3 to 6. At the end it starts again at bar 1. Earlier bars and Later bars move it while the loop is stopped or Follow the loop is off, and are off while the window goes with the loop. Stopped, the window also goes with the cursor, and that leaves Follow on, so the next Play follows again. Only the Follow key, or moving the cursor out of the window while the loop plays, turns it off. Escape leaves it as it is. Typing a note while the loop plays and the cursor is out of the window can turn it off too. A selection made while the loop plays is lost at Stop. When the loop stops, the cursor comes into the window where it stopped, so that nothing jumps when the page draws it again.
- Each instrument has 16 patterns, under Pattern above the notes. A click shows one, to look at and edit, and changes nothing on the board. The one with a line under it is open: what records and plays by itself. Use this one opens the one that is shown, and so do Record and Play.
- Pads and knobs can record, stop, mute, take over and undo, for one instrument or for the one you play. Click the small knob beside the key.
- A loop records every device that plays its instrument: the keyboard of this board, split or layered parts of other devices, and what is plugged into that instrument itself. A player and a loop never end a note, pedal or wheel that the other holds.
- The loops are stored on this board, a few seconds after the last change, and come back after a restart, stopped. If they cannot be stored the page says so.
- Songs are kept on this board, up to 64: all loops of all instruments as one MIDI file each. The File key at the top of the page has the name of the open song beside it, Untitled without one, and a * while it is not saved. It opens a sheet with New, Save, Save as, Import MIDI and Export MIDI for the open song, and under Open a song a row for each with Open, Rename, Duplicate, Export and Delete. Before New, another song or a MIDI file takes the place of one that is not saved, the sheet asks: Save, Don't save or Cancel. Delete asks too. Loops, scenes or an order without a name count as not saved, also those that come back with their instruments after a restart, unless they are those of the song that was open: then it is open again and saved. A song that is not saved is copied to the board every 30 s after a change, and after a restart the page offers it: Open or Throw away. What New, Open, Import or Open of a copy drops without saving is kept in the same way. There are two places for copies, so one can wait for an answer while the open song still has its own. When both wait, the page says which one the next copy takes the place of, and without room for a copy the question says that the song would be lost. A save that would leave less room than two more copies of the song is refused. When a song has loops of an instrument that is not here, Open says so, and Save asks before it drops them from the song.
- A song keeps the sounds of its instruments (lane songset, 2026-12-22, not tried on a board): Save and Save as take what each instrument in the band is set to, as this board holds it, one set for each place, and put it into the file, an `S` record of our chunk, see [../../../common/README.md](../../../common/README.md). What belongs to a song is `band::in_song()`: of the SID 241 of its 254 settings, the sound and its settings, chip model, filter curve, transpose and volume, and not silent, Shares port, the skin or the tune voices. Open, a recovery copy, an import of our own file and Play song from the first entry set them again on the instruments at those places, the ones that get the loops of the song. Play song from another entry does not. The sheet says how many instruments the song keeps the sounds of. Picks of the developer, open for the owner:
  - An instrument that is away when the song is opened, or whose list of settings is not known yet, gets them once it is back, while that song is open. One that joins later, or is of another kind than the one in the file, gets nothing. Every value must be one the instrument offers now and in its range, else it is left out.
  - All values are sent, not only those that differ, so that a sound arrives before its settings. Measured on the PC: 241 values in 5 SETTING messages, all there 42 ms after Open, a key in between after 2 ms.
  - They are watched until the radio has delivered all of them and 3 s more have gone by. An instrument that went away, was switched off or started again before that gets all of them again once it is back and has told its list, 4 times at most for one Open or Play. Measured on the PC: one that started again in the middle got all of them 430 ms later, one that was off at Open 110 ms after it was on again. After that they are not sent again: what a player changes afterwards is his.
  - A sound changed on an instrument after Open is kept in the song only by Save. Open again, or Play song from its start, and the song's own sounds come back.
  - A song saved before, or a MIDI file of another program, sets nothing, and an instrument with no known list at Save keeps the sounds the song had for it.
  - A sound or a setting that the song keeps, changed after Open, marks it as not saved (*), wherever it was changed (owner, 2026-12-22; lane song-edit, not tried on a board). What the song sets itself does not, nor what a loop turns. The rules are in [loops/README.md](loops/README.md), under "Songs kept on the board".
  - The scenes and the order of a song can be changed, each change a step of undo, also while it plays (lane song-edit, 2026-12-22, not tried on a board). How it is done on the page: the next chapter. The requests are in [loops/README.md](loops/README.md), "Scenes and the order".
  - A unit whose list is not all in, after a start or while it tells a new one, is not saved from: the song keeps what it had for it, and the sounds wait until the list is complete.
- A loop belongs to its instrument. Remove it from the band and its loops are stored and go off the page. Add it again, at any place, and they are back. One that is only out of reach keeps playing its loop and gets its notes back.
- Without the board, nothing can be changed on the page, rather than notes that vanish later.
- Recording starts on the next bar line, at least a beat away, or with the first key. With the clock standing still Record starts it and gives one bar to get ready, with a click.
- Lead-in, beside Record: records after 1 to 4 bars, picked beside it and kept on the board, counted from the next bar line, with a click on each beat of them. Shift F9 on the computer. It takes the place of the count-in of before.
- Retry ends the take, throws it away so that the loop is as before it, and records again from the same bar of the loop, with the lead-in again if it had one. A take and its retries are one step of undo. Not during the lead-in. Ctrl F9 on the computer.
- Metronome, beside the other options: off from the start and kept on the board. On, the page clicks on every beat while the clock runs, recording or not. Off, it clicks only during a lead-in. The click sounds in the browser, two pings the page makes itself, the first beat of a bar higher and louder, and is never recorded. No instrument gives up a voice for it. How it is kept on the beat, and how far it was measured from it: `loops/README.md`. Picks of the developer, open for the owner: the page clicks on every screen of the page while its tab is in front, not only on the Looper screen; plain Record with the clock standing still counts as a lead-in of 1; a retry of a new loop waits for the same bar of the next round of its length, so with 4 bars it can wait up to 4 bars more than the lead-in.

### The Arranger

The same song over time (lane arranger, 2026-12-22, tried against the mock server, which has the real looper in it, not on a board). The pictures are in [the manual](../../../docs/manuals/band.md), chapter Arranger. Words: a scene says what each instrument plays at the same time, a block is one entry of the order, a pattern is one of the 16 loops of an instrument.

- Begin: From loops makes a scene of the patterns that are open on the Looper now, + Scene an empty one. With no scenes yet the page offers both.
- What an instrument plays in a scene: click its cell in the table, then Silent, Goes on or 1 to 16 below it. Dashed numbers have no notes yet.
- Name: type it below the table. Copy and Delete are beside it. Delete takes the blocks of that scene out of the order too, one Undo brings all of it back.
- Into the order: drag the scene onto it, or press To the order, which puts it behind the block that is picked. + Block puts it at the end. It gets the length of its longest pattern.
- Move a block: drag it, or Earlier and Later. Length: drag its right edge, or minus and plus. Both in whole bars. Copy, Delete and another scene for it are in the same row. With a finger, hold a block or a scene for a moment, then drag. The edge drags at once.
- With the keys of the computer on a block: arrows go along, Alt and an arrow moves it, + and - change the bars, Delete takes it out, Enter picks it. A key that is held down is one step of undo, and Delete takes one block each time it is pressed. In the table the arrows go from cell to cell. On the ruler the arrows, Page Up, Page Down, Home and End pick a bar, and Enter plays from it.
- Edit the notes: click a block, a pattern in a lane or a cell, and they are below, in the same steps and roll as on the Looper. That opens nothing on the board, is no step of undo and does not mark the song as changed. What is picked stays while the song plays on.
- Play: Play song from the start, a click on the numbers of the bars from there, Play from here from the block that is picked. All three run the clock if it stands still. Repeat is kept in the song. The counter at the top counts from Run, the bar of the song is beside Stop song.
- See more: minus and plus at Zoom, 10, 30 and 64 pixels for a bar. Follow scrolls with the line that plays, until somebody scrolls.
- An instrument that is out of reach keeps its lane and says Away. A place without an instrument has one while a scene has a pattern for it.
- What becomes of the open song without this page is told on every screen, one message after the other (`tellNews()` in loops.js): another page opened one, or the board has restarted. Which of the two it is goes by the number of the open song, see `followSong()`. `/__number` of mock_loops.py sets that number for the next restart, and `/__restart?bare` is one before the first copy of the open song is written.
- After a loss, or with another song, the Tracker has the notes before it has the song. Until the song is read no note is changed there (`notYet()`), or it would go into a pattern that does not play at that place. In every view nothing of the song is changed, no note, bar, block or scene and no step of undo, from the moment another page has opened a song until a second after that was told and after the last key that was refused (`strange`). Tempo, Beats in a bar, Mute and Only are not held, nor is Save, nor Record when it ends a take. Play is not held either: with another pattern picked it opens that one in the new song, which the board does not count as a change to be saved. A page that is hidden tells its news when it is seen again, and holds until then. After a restart that goes only for a song of another name. One without a name takes notes at once, since nobody can tell yet which it is.
- A song that comes while a request of this page to open one has no answer may be of another page. `opensHere()` holds the changes until the answer is here, 30 s at most. The answer has the name and not the number of the song: if another page opened one too, this page's own can be told as that of another, never the other way round, unless both have the same name. An own Open whose answer is lost on the way is told as one of another page too.
- A refusal goes through `refuse()`, and not `toast()`: errors wait for each other for a second, and one that waits would be heard after what the next key has done.
- If another page changed the song meanwhile, an edit is refused, the page says so and shows the song as it is. So is a block that was being dragged. If the board does not answer, the edit goes off the page again.

### The Tracker

The same song as rows: a column for each instrument, a row for each step, made for the keys of the computer (lane tracker-view, 2026-12-23, tried against the mock server, which has the real looper in it, not on a board). The pictures and all keys are in [the manual](../../../docs/manuals/band.md), chapter Tracker.

- Left the order as a list, block for block with its scene, its bars and the bar it starts at, and the scenes as a table of pattern numbers, `--` for silent and `>>` for goes on. Both are typed into. At 1024 px one of the two is shown, with a key for each.
- Right the rows of the whole song. At each bar a column shows the pattern its instrument plays there. Without an order it shows the open loops side by side, each round and round.
- What is typed goes into the pattern under the cursor, in every block that plays it. A small square marks those blocks in the order, and the line below says how many there are.
- Looking opens nothing on the board and is no step of undo. Record and "Use this one" open the pattern, as in the other views.
- While the song plays, its row stays in the middle, lit, as long as Follow is on. The cursor stays where it was.
- Record, Lead-in with its bars and Retry are above the rows. Select and Quantise are in the line below them, with Copy and Paste.
- The File sheet lies over the rows and scrolls in itself, in all three views. It takes no room from them.
- When the clock stops while the song plays, Play song is not pressed any more. The song goes on from where it was started once the clock runs, and the words beside it say so.
- Tab leaves the rows. Ctrl with left or right goes to the next instrument, which is Tab in other trackers: a page on which Tab does not go on cannot be used without a mouse.
- If another page takes out the block the cursor is in, the cursor is nowhere and no key writes until a row is picked.

### With a screen reader

What the page tells a screen reader about the song, in all three views (2026-12-24). Tested on what the browser tells one, its accessibility tree, with real key events. No screen reader has read it yet.

- The steps, the rows of the Tracker, its order and its scenes are grids, each with one stop for Tab. The arrows move inside, and the focus is on the cell itself. The cell that gets the focus says first what is new about its place: "Bar 4, beat 1, empty", then "1.2, C 4, velocity 100", and the name of the instrument only when that is another one. The grids of the notes have no headers, or a reader would say the place twice. The rules are in [docs/screen-readers.md](../../../docs/screen-readers.md).
- Letters, digits, Delete, Insert and the arrows are for the notes from anywhere on the page, but not in a field, and not in the order and the scenes, which have keys of their own. Set under Assistance, all of them but the arrows work only while the focus is in the steps. Everything they do is a key on the page too, Insert above all, since screen readers keep that key. CapsLock never counts as held: some computers send its key up only when it is switched off.
- Results are said once: what a key made and of how much, "6 notes copied, 2 bars", "Undone: velocity of 4 notes, Drums, bar 2", "Plays from bar 5", "Stopped at bar 12", "SID stops at the next bar. The song brings it back at bar 5", what a take has added, "Recorded 12 notes on SID", or "Nothing recorded on SID", and the new value beside a key such as A bar more: "5 bars". While a take is counted in or recorded only "Lead-in" or "Waits for your first key", and "Recording" are said, once each. The last result and every error wait until the take has ended.
- Keys to go by ear: `;` and `'` go to the note before and the next one, `[` and `]` to the beat before and the next one, `\` to the start of the bar. The key left of the 1 says where the cursor is, with Shift what is in the bar, also during a take.
- Under Assistance, all off or Normal from the start: how much is said of a step, the note as a sound when the cursor comes onto it, the keys above on the page too, the song in words as a list, and tones where a take begins and has ended.
- Escape in a control around the steps, in the top of the page or with the focus nowhere goes back to the cursor, in all three views. On the Looper and the Arranger it ends a selection and closes the panel of the bars first. With the focus nowhere it scrolls nothing and leaves the window of bars where it is. While something lies over the page, no key is for the song behind it (`isCovered()` in `loops.js`), and one Escape closes that and does no more. A bar that is picked takes the cursor to its first step. The help for all keys is one i, the first stop of Tab after the rows, and is read in six parts, one with each press. Shift and F1 on a step says the same parts. The keys are in one list in `loops_look.js`, for the help and for the list on a wide Looper.
- The row that plays is a colour only. It moves no focus and says nothing. What changes with the beat is never part of the name of something that can have the focus, or it would be said on every change.

### When the radio drops out

Nobody has to press anything. Within a second or two of being in reach again:

- An instrument that was out of reach, or was switched off and on, has its place, its settings on the card, your keyboard if it was the one you play, and the keys and pedal you hold at that moment. Keys you let go in the meantime stay silent. Its card says Lost, looking for it, until then.
- One instrument that hardly hears anything does not slow down your keys on the others. It gets one message at a time, 4 a second, until it answers.
- If the radio part for the keys takes no more messages for 3 seconds it is started again, at most every 10 seconds. If it only has no memory for them, which a busy Wi-Fi may cause, it gets 10 seconds. The hotspot stays on. Settings then shows how often.
- ESP-NOW says nothing more about a message that was in the air when it stopped, and its order would be out of step with what waits. So `radio_gone()` in `outgoing.h` drops all that waits and counts every message on its way as lost, at the stop, at every start that fails and at the one that works. A lesson of the review of 18f39dc: taking only the keys out of the middle and reporting them lost gave their outcome to an older setting of that unit, and the keys later took the outcome of the setting. `heal_test.cpp` showed held keys and a setting lost that way, but only with the times skewed against the ticks of 10 ms, so a test of it has to try several.
- When the radio has said nothing about a message for 250 ms, all messages to that unit count as lost. What still waits for it in `outgoing.h` is then dropped too. The one in the air stays on the books as given up (`dead` in the Conductor), so that its word, which can still come, is taken for nothing. There is no timer on that: the word of any later message drops it, since the words come in order, and at most 4 stay on the books.
- The word of the radio on a message says only who it went to. `stage.cpp` knows which frame is in the air and passes its number on, and the Conductor matches the word to the message by that number. A word that never comes then costs one message: the next word shows that it was skipped. Before, the words were matched by their order alone. A late word was taken for the next message (review of b4c2997), and counting late words instead (255e9bc) let one word that never came eat the next real one, so that while somebody played the Conductor stayed one message behind for good and sent one key message in 3 s (review of 255e9bc, `a_word_that_never_comes_costs_one_message`). band_radio gives a word on every frame within 100 ms, so this is for a fault of it that nobody has seen.
- `OnAir` in `heal_test.cpp` checks at every step that the Conductor waits for exactly as many words as there are messages waiting and in the air for each unit (`off_books`). The two planted bugs of that review, which lost only the newest or only the oldest flight at a stop, passed every test before it, because the 250 ms timeout tidied up within about 50 ms and the tests only looked at how things ended.
- A page whose Wi-Fi was gone notices after 5 seconds and connects again by itself.
- Settings counts the drops of each instrument, a second or longer, with the longest one. This board cannot tell a drop from an instrument that was switched off, so that counts too, but only drops shorter than 5 s count for the longest one.

This is tested on a PC, not on boards yet.

## The light on the board

| Light | Meaning |
|---|---|
| dim blue | nothing happens |
| short flash, stronger on the first beat of a bar | the clock runs |
| amber, green or blue | a key went to a SID, a sampler or a synth. Green and blue together for any other kind |
| white | a key came in and nobody is there to play it |
| red | the radio did not start |

Brightness is on the Settings page, 0 is off.

## Working on it

```
python main_board/tests/run.py
python main_board/tests/run.py --bugs
python main_board/tools/mock_main.py
```

- The tests need g++ and the cJSON of ESP-IDF, as in [the README above](../README.md). They run the real code for units, knobs, clock and page requests over a radio that loses, repeats and delays messages, against made-up units and, in `both_test.cpp` and `join_test.cpp`, against the real code of a unit. `join_test.cpp` is about getting in and out: invitations and confirmations that get lost, either board starting again in between, two main boards that want the same unit, and one that is in only for now. `heal_test.cpp` and `both_test.cpp` let units drop out for 1, 5, 20 and 60 seconds, the made-up ones in the first. In `both_test.cpp` each way that ends a lost key is tested without the help of the others: sent again, list of keys, 300 ms of silence. `heal_test.cpp` also presses a key in the last 120 ms of a drop and after a long rest, and sends all notes off before one: each key is struck once, and nothing that was let go comes back. `--bugs` plants one bug at a time, also in `common/band_protocol.cpp`, and checks that the right test goes red. A planted bug that does not build stops the list. `--from` with its number goes on from there once it is fixed. A test that needs a message to be lost loses it for certain, with `lose_next`: with a loss at random, an unrelated change once moved the dice and a planted bug got through.
- They do not cover `stage.cpp`, `main.cpp` and `web_band.inc`, nor `main/unit.cpp`, which joins the code of a unit to its sounds.
- The mock serves the page at `http://localhost:8081` with a made-up band. The head of `mock_main.py` lists its options and how to press its keys. `/?test` clicks through the page and lists what passed. Run it at 1280 and 820 wide, both with a mouse and with a coarse pointer, which makes the icons wider, and with `--empty`, `--alone`, `--no-keyboard`, `--first-start` and `--old-units`. Start the mock again before each run. With `?test` the mock holds the load event of the page until the test is done, so that a headless Brave with `--dump-dom` waits for the results.

| File | What it does |
|---|---|
| `conductor.h`, `conductor.cpp` | who is in the band, who has the keyboard, what is sent to whom and again |
| `knobs.h`, `knobs.cpp` | the knobs that belong to this board |
| `notation.h`, `notation.cpp` | the setup of the mapper as text, read all or nothing. Lines the board cannot run yet are kept, with their place in the file |
| `setups.h`, `setups.cpp` | the named setups in `/fs/b/setups/`: which one is in use, what of it runs on the devices of this board, and the keys lines written back into its text when the page changes them, comments kept |
| `clock.h` | tempo, beats, tap |
| `devices.h` | what the keys of a device play: parts, instruments and transpose, and what fits |
| `hands.h` | what is held on each device and where it went, to end it there and give it back to a unit that was away, and what a loop holds on an instrument |
| `radio_watch.h` | when ESP-NOW has to be started again |
| `outgoing.h` | what waits for the radio: keys first, and always room for them |
| `shelf.h` | which keyboards have stored knobs, and which goes when there are too many |
| `band_json.h`, `band_json.cpp` | what the page is told, and what it may ask |
| `errand.h`, `errand.cpp` | fetches the list of tunes from a unit for the page |
| `turns.h` | whose list is next |
| `rooms.h` | what else `stage.cpp` keeps in PSRAM, so that `tests/rooms_test.cpp` counts it |
| `save_when.h` | when what has changed is written to the flash |
| `looping.h`, `looping.cpp` | the looper in the band: what it hears, what it sends, what the page asks, and its files |
| `loop_turns.h` | what somebody turns at an instrument, told from what the loop there turns itself |
| `inbox.h` | the keys on their way to the looper, without waiting for its lock |
| `loop_task.h`, `loop_task.cpp` | the task of the looper, its memory and its files. Needs ESP-IDF |
| `loops/` | what the page is told about loops and may ask, see [loops/README.md](loops/README.md) |
| `stage.h`, `stage.cpp` | tasks, lock, radio, light and storage. All that needs ESP-IDF |
| `web_band.inc` | the part of `main/web.cpp` that only this board has |
| `main.cpp` | starts everything |
| `../web_main/` | the page. `tools/web_parts.py` adds the parts it shares with `web/`, the engine of the guided tours (`guide.js`, `guide.css`) among them. `tours.js` is generated from [docs/manuals/band.md](../../../docs/manuals/band.md) by `docs/manuals/tools/manual.py tours`, together with the manual to print |

The rest is shared with the SID unit and lives in `../main/`: Wi-Fi, web server, USB keyboard, settings, updates, light and the radio. Where the two differ, the code asks for `QSID_MAIN_BOARD`.

## Good to know before changing something

- An i on the page is found by `main_board/tests/run.py` with a pattern over `main.js`: `named(label, 'key')`, with the label a plain text such as `named('Song', 'tunesongs')`. A label that is an element with quoted words of its own, as in `named(el('span', {}, 'Song'), 'tunesongs')`, is read as an i named Song, and the test fails with "no help text: Song" (lane tunes, 2026-12-21).
- The list of tunes of a unit goes through `errand.cpp` as it comes. A 404 from the unit becomes "This instrument cannot list its tunes" with status 404, anything else that is not 200 or does not come "The instrument does not answer" with 502. The page asks once each time the list is opened, never by itself after a failure.
- A key takes the short way: the task of the USB keyboard hands it to the conductor, and the task of the radio is next in line on the same core. The page runs on the other core and only ever holds the lock to copy. Slowest key on the Settings page is the time from the keyboard to the radio, not to the sound.
- What holds a key up on that way, measured since the start and in `/api/stats` under `board`: `keyLockWait` is the longest a key waited for the lock of the band, `radioLockHold` the longest one round of the task of the radio held it. A `slowestKey` well above both waited for a message in the air: one is handed to the radio at a time, and the next goes after its word. Timed on a PC the work under the lock takes well under a microsecond for a key, a tick and a copy for the page (4 units of 240 settings, 2026-12-22), so a large `keyLockWait` would mean something else holds the lock. The calls into the Wi-Fi of each quarter second (the shared clock and the channel) run before the radio task takes the lock, not with it.
- After a crash or a hang the board says under Settings, beside Running for, what it was and which version was running, until the next restart. `/api/stats` then has where both cores were, see [tools/crash](../../../tools/crash/README.md). That page also has the steps for `mainboard_fault`, an image that crashes on purpose and is not for everyday use.
- The conductor neither waits nor allocates memory, and all time is handed to it. That is what makes it testable on a PC. Keep it so.
- One message is in the air at a time, and 48 can wait. 16 of these places are kept for keys, and a unit with keys waiting is served first. The order for each unit stays as it was, because a unit drops what comes after a later number.
- A key that gets lost on its way starts no note: it is not sent again, late is worse than never. A lost end is repaired within 50 ms. The exception is a unit that was away for 300 ms or longer: it gets what is held then.
- The worst wait of a key is the one message in the air: until the radio says how that went nothing else goes out, also for another unit. `heal_test.cpp` shows it: behind a confirmation that takes 56 ms, which a board has measured once, a key waits 56 ms. Two messages in the air would not help, because the radio sends them in order. Fewer other messages while keys are held would make it rarer, not shorter.
- A unit that comes back after a short loss of power says HELLO with a number that does not follow its last one. That is how the conductor knows that its keys are gone, also when it was away for less than the 5 seconds after which it counts as lost.
- `heal_test.cpp` takes 12 ms of air for a message that fails. That is assumed, not measured.
- Values from a fader wait in the conductor, and only the newest goes out, every 10 ms at most for each unit.
- After a change on this board, what the unit reports for the same setting is ignored for 0.3 s. Otherwise an old report would pull the slider back.
- A unit can have a place without being in the band: it is there only for now and one of us has started again, or somebody set it to Solo. `ghost()` in `conductor.h` says so. The page gets it as free, or not at all while it is off, and when the band is full its place goes to the next one that is added.
- `Conductor::Kept` is stored as it is, under `kept`, and never changes: firmware of before 2026-12-20 takes exactly that length and would otherwise forget its band when somebody goes back to it. What came later is in `Conductor::More`, under `more`. A unit in there counts only with the same address at the same place in `kept`.
- A HELLO without the last byte is from a unit with that older firmware. It cannot be invited and goes on asking after a BYE, so it is shown under Wants to join.
- The band's time is the clock of the hotspot, which every unit can read. `stage.cpp` reads it between two looks at its own timer and throws the pair away if something got in between.
- ESP-NOW reserves hardware keys for encrypted peers, 7 by default, and the hotspot has to do with what is left. The band sends nothing encrypted, so `sdkconfig.defaults` sets that to 0. How many devices the driver then allows is read back from it and shown.
- A unit may announce up to 512 settings. More are cut off, and a test plants that case. The SID unit has about 255.
- What is larger than 2 KB goes to the external memory, see `main.cpp`. Whatever an interrupt, USB or DMA touches has to ask for internal memory with `heap_caps_malloc`, however small it is today.
- `Knob` is stored as it is, under `map0` to `map7`. Change `kKnobsMagic` in `stage.cpp` with it, and what was stored before is left out, unless somebody writes what `knobs::from_before()` is for the one before. Those of older firmware, under `knobs0` to `knobs7`, are taken over once and stay there for going back.
- What is stored is written 2 seconds after the last change, or a fader would wear out the flash. Add, Remove and Always connect are written at once, because the instrument stores them too and waits for this board then. Not while somebody plays, since writing stops both cores for a moment, and at most every 2 seconds. `save_when.h` decides it. Other changes are written 2 seconds after the last one also while somebody plays. What such a write costs a key on the board is not measured yet.
- Everything from the radio and from the page is checked in one place each: the decoders of `common/band_protocol.h` as the conductor calls them, and `band_json.cpp`. Do not read fields anywhere else.
- The list of tunes is the one thing this board fetches for the page from a unit, because a page on your own network cannot reach the hotspot. Only `/api/tunes` and `/api/lengths`, only from the unit with that id at that place, and only if its address is on the hotspot. It goes on as it comes, up to 1 MB and 20 seconds, and as JSON whatever the unit calls it. If it breaks off, the connection to the page is closed, so that half a list is not taken for a whole one, and the page says that only a part came.
- That runs in two tasks of its own below the keys, with room for 6 lists and for 3 of one unit. Both never work for the same unit, so a slow one only holds up its own lists. More than two would need more sockets: the web server takes 17 of 20 and the names of the hotspot one. Nothing of a list is kept here: 2000 tunes are about half a megabyte.
- It uses a socket and the HTTP parser that the web server has anyway. `esp_http_client` brings all of TLS with it, also with HTTPS switched off, and made the firmware 103 KB larger (measured 2026-12-20).
- Between `// shared: on` and `// shared: off` in `web/app.js` is what both pages use. A change there needs the page tests of both.
- Two structs with the same fields can differ in their padding, so a stored or received one is compared field by field and not with `memcmp`.
- The looper has a task and a lock of its own. A key never waits for that lock: the conductor puts it in `inbox.h`, 128 places, and an end of a note always finds room. The looper takes the band's lock only to send, never the other way round, and no lock is held while a file is read or written.
- The loops take 2.53 MB of the external memory (`band::LoopStore`, 2,654,232 bytes, with a past of 127 patterns for undo), and about 140 KB more for a file being read or written. A song as a MIDI file takes about 3.1 MB more, see [loops/README.md](loops/README.md). With the setups (132 KB) the rooms come to 6,164,444 bytes, by sizeof. Outside them 409 KB of the external memory were left at 6cf80a5, read from the board on 2026-12-22. About 16 KB of internal memory: the looper, the inbox and a stack of 6 KB. The figures of the board carry the stack that was never used as `loopStack`, and the longest round of the looper as `latestLoop`. The page does not show them yet.
- Something large is made as new with `band::renew(x)` and not with `x = T()`, which builds a T on the stack first. Until 2026-12-23 that gave `Looper::record()` a frame of 3,280 bytes, in a task that had 5,120 (6,144 since), `Looper::retry()` 6,496, and `Conductor::add()` and `remove()` 3,616. Now they have 96, 160 and 64. The build of this image stops at a frame of ours over 1,200 bytes (`-Werror=frame-larger-than` in `main/CMakeLists.txt`). The one exception is the task in `errand.cpp`, with its room on a stack of its own.
- Loop files are in `/fs/b/`, one for each instrument, named by its address in hex, and `000000000000` for the options of the page. Each has a sum. A file that makes no sense is taken for empty from the place it stops making sense.
- A note of a loop goes out at once, not with the next tick of the conductor.
- The conductor keeps what the loops hold on each instrument apart from what the fingers hold, to give it back after a drop. All sound off or all notes off from the player ends both on that channel, so nothing of it comes back. A take hears the end of each key it ends there, and the instruments get the 120 or 123 alone, with no note off for each key.
- A key on the port of an instrument that it plays itself stays held when another instrument is chosen, so its end still reaches a take on that instrument.
- An instrument that comes back at another place while its loops are still being stored from the old one waits for that, and is read only once they are stored.

### Memory while a page loads

Measured on the board on 2026-12-24 with `tools/bench/page_heap.py`, three restarts each and 6 loads after each, in KB of 1024 bytes. 98ae6cb is the version before, 93c9ffa the first with `main/net_memory.cpp`:

| Lowest since the start | 98ae6cb, one browser | 93c9ffa, one browser | 98ae6cb, two at once | 93c9ffa, two at once |
|---|---|---|---|---|
| Internal memory, `heapLow` | 27.2, 28.4, 35.5 | 82.7, 81.0, 84.8 | 25.7, 21.4, 28.1 | 74.1, 69.8, 71.0 |
| What `malloc()` had of it, `heapPlainLow` | not told | 51.4, 49.7, 53.5 | not told | 42.8, 38.6, 41.4 |
| External memory, `psramLow` | 266 | 254 to 266 | 266 | 251 to 262 |
| Load of the page, middle and longest | 0.8 s, 1.2 s | 0.7 to 0.8 s, 1.5 s | 1.2 to 1.7 s, 11.1 s | 1.3 to 1.4 s, 2.1 s |

Between the loads 111 to 115 KB were free with the version before.

What `heapLow` counts, read in ESP-IDF 5.4.0:
- 32 KB of the free internal memory are a pool that `malloc()` never gets (`CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL`), only who asks for DMA or internal memory by name: the send buffers of the radio, USB, new tasks. `heapLow` has them in it. So at 23 to 31 KB the rest was empty, and what still asked with `malloc()` was already sent outside.
- It adds up the lowest point of each region of memory, and these need not have been at the same moment.

Where it went before, worked out from the source and the settings, not measured:

| What | Each | One browser, 6 connections | All 14 connections |
|---|---|---|---|
| lwIP's copy of what is on its way, `TCP_SND_BUF` of 5,760 bytes in 4 segments with their headers | 6 KB for a connection | 36 KB | 84 KB |
| The radio's copy of each frame, at most 32 at once | 1.6 KB for a frame | 24 frames, 38 KB | 32 frames, 51 KB |
| The connection itself, its queue and locks | 0.6 KB | 4 KB | 8 KB |

That is 78 KB for one browser, and 111 less 78 is 33. The page has 21 files, 207 KB packed, and a browser asks for up to 6 at once. The live connection is one more, with about 2 KB of state a second.

What was done:
- lwIP's copies wait in the external memory (`main/net_memory.cpp`, by `--wrap=mem_malloc`, main board only). It does not build with lwIP's memory statistics on, since `mem_free()` would then expect a size in front of each block. The processor alone reads them, since the radio makes its own copy. It gave 49 to 55 KB more at the lowest point with one browser, more than the 36 KB worked out above. Why more is not known. In exchange the external memory falls up to 15 KB lower, far less than the 84 KB that all connections could take.
- `/api/stats` has `heapPlain` and `heapPlainLow`, the same without the pool, `playing`, and `pages`, `pagesMost`, `pagesRefused`, `sockets` and `socketsMost`.

What was not done, and why:
- `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`: moves lwIP as well, but the driver then needs static send buffers, 26 KB by default that are gone for good.
- `heap_caps_malloc_extmem_enable()` below 2 KB: moves everything of that size of every part, not only lwIP's.
- Fewer send buffers of the radio (`CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM`): it is the largest user now, 16 in place of 32 would save up to 25 KB with several browsers. But a full driver makes lwIP wait for its next timer, and whether ESP-NOW counts against the same number is not known. Measure first.
- A smaller `TCP_SND_BUF`: it counts for all connections, and makes the page slower for memory that is no longer internal.
- Fewer connections than 14: browsers keep six open for each device, and a tablet, a PC and what an instrument asks have to fit.
- Joined files, or one after the other: the browser would still fill as many connections as it has open, and it belongs to the page. A page that was loaded before asks for all 21 files again but gets a short 304 for each.

How long a page keeps its place, of which there are 6:
- Closed or reloaded: the browser closes the connection and the board lets go at once. If that got lost, the next message, at most a second later, brings it out (read in the source). Its browser killed: gone within 0.6 s, measured on the board.
- Left for another address, such as a link or `/?load=2` after `/?load=1`: the browser keeps the page for the Back key, with its connection open, and takes what the board sends. So it keeps its place as long as the browser likes. Measured on the board on 2026-12-24: six loads of that kind by one browser took all the places, and the last one was refused 10 times within 5 s. Seen on a PC in Brave: `pagehide` comes with `persisted` true, and the connection stays until the browser is closed. A reload does not do that. Other browsers were not tried. The board can not tell such a page from one that only watches, so the page itself has to close its connection on `pagehide`, in `connect()` of `web/app.js`. The mocks send the page with the same `Cache-Control` as the board since then: with `no-store` Brave does not keep a page, which hid this.
- The tablet sleeps or is out of range (read in the source, not measured): after 2 to 3 s nothing more fits into its connection, 10 s later it is closed, so 12 to 13 s. If all 6 places are taken, a new page now gets the place of one that has taken nothing for 2 s and takes nothing at that moment either, so after 4 to 5 s.
- The same page connects again after a drop: its old connection goes at once now, known by the number the page sends. If the number of the old one comes in last, the old one goes all the same.
- A page that finds no place shows "Lost the connection to the board" on and off and asks again twice a second, because `connect()` in `web/app.js` starts its waiting time anew as soon as the connection opens, and the board refuses only after that.

## Several keyboards and pads

The first part is built: up to 4 devices inside this board, each with parts and instruments of its own. Only the keyboard on the USB comes in on a board yet, the others come with PORT. What is built, the picks that are still open for the owner, and the design of the rest with the notation are in [docs/mapper.md](../../../docs/mapper.md).

- The board keeps several named setups as text, in `/fs/b/setups/NAME.txt`, and one of them is in use. The Setup box on the main board's page, under Keyboards and pads, picks the one in use, saves it as a new one, downloads it, loads a file and deletes one.
- A setup is applied again when a device is plugged in or an instrument joins. Devices are matched by vendor and product, instruments by name and kind, then by kind alone.
- Lines the board cannot run yet stay in the text and the page shows them as not built yet, with their line. A file from the page with a mistake is refused as a whole and the page shows the mistakes. A stored file that is broken stays listed and in use, and nothing of it runs.
- A change that could not be written to flash still plays. The page says so until it is stored, and the board tries again every 5 s. A restart before that loses it. A text that did not change is not written again.
- Load on the page sends the file byte for byte, without a byte order mark at its start.
- A change of the keys on the page writes the keys lines back into the text of the setup in use, the rest of the text and its comments stay.
- Memory: 140,724 bytes of PSRAM, taken once at the start. Fixed internal RAM 144 bytes more and flash 30 KB more than without it. Reading a setup takes about 1.3 KB of stack. Details in docs/mapper.md under "Setups on the board".

Learned the hard way while building them:

- The band tests of the synth and of the MIDI bridge call the conductor too. A change of `Conductor::sent()` was fixed in the one of the bridge and the one of the synth no longer built, unseen, because only the suites of the main board were run. Run every suite after a change of `conductor.h`.
- Both pages of this board are put together from parts, and an id of the Setup box (`setup-text`) was the id of the Wi-Fi setup already. `getElementById` found the other one and two first-start tests failed. `tools/page_test.js` now checks that no id is there twice.
- The fuzzer of the notation found that `fit()` took a name with a byte that `read()` cleans away, so a name the page stored could not be read back the same. `name_ok()` now takes only a name that is already clean.
- A static table inside a function of the notation (`line_of`) cost 1.6 KB of internal RAM for good and was not safe with two callers. It is gone. The main task has 8 KB of stack, and reading a setup takes about 1.3 KB of it, measured with `-fstack-usage` at the board's `-Og`.
- A past of 127 patterns for undo made `band::LoopStore` 2.53 MB, and the looper of a song file had a full one too. Together the rooms needed more PSRAM than the board has, `in_psram()` stopped the board and it restarted at every boot. The PC build has no such limit, so `tests/rooms_test.cpp` now adds up the rooms by sizeof and fails when less than 192 KB would be left. Any new room in PSRAM goes into that sum.
- Songs that keep the sounds of their instruments made the room of the loops 72 KB larger, and the board's boot log showed 128 KB less free (460 KB at 5848235, 332 KB at 1b0f39d). The heap of ESP-IDF 5.4 is TLSF, and for a large block `mapping_search()` rounds the size up to 1/32 of its power of two and the block keeps it: 6,202,336 bytes took 6,291,456 (the PC, with longer pointers, makes them 6,205,784), and the room of 5848235, 6,131,560 bytes by the PC, took 6,160,384. The room had crossed one of those steps of 128 KB. `in_psram()` now asks `heap_caps_realloc()` for the same size again right after, which trims the block in place and gives the rest back, 87 KB for the loops and 3 KB for the setups. `tests/rooms_test.cpp` counts as the board does since: from the figure of 1b0f39d, with the rounding of then, and with the pages that the image takes. The names of the scenes, the undo of the order and what a loop turns itself (lane song-edit) added 11,088 bytes to the loops, 6,216,872 by the PC, and 5,440 bytes to the rows of the band. Those were exactly a whole step of the heap before, and 5,440 more would have taken 8,192, so `in_psram()` takes them now too.
- With CONFIG_SPIRAM_XIP_FROM_PSRAM the code and the constants are copied into PSRAM in whole pages of 64 KB, each of the two apart, so a little more code can cost 64 KB at once. `tools/psram_pages.py` counts them after every build of this board (19 pages at 1b0f39d, 31 KB left in the last page of code and 37 KB in that of the constants) and stops the build when they are more than `kImagePages` in `tests/rooms_test.cpp`.
- The styles of the song's views go by `data-view` of the Looper screen, and it was set only once the board had told of its loops. With the Tracker a screen without it showed no view at all, so the guide of the loops did not start, and a change of the skin threw an error. `mock_loops.py` always has loops and did not see it, `mock_main.py` has none and did. After a change of a view run the tests of both, and read the lines of each run, not only how the script ended.
- A device on the page is named by its place, and a place can change hands between the page reading it and the board acting on it. `Conductor::still()` checks that the place still has the device the page saw, by plug, vendor, product, name and home, before a setup or a change of the band is put on it.
- `tests/run.py` plants a bug in a header of a subfolder (`loops/song_json.h`) only if it copies that subfolder's headers too, else the compiler takes the header without the bug and the plant counts as missed. It does now.
- A unit in the tests of `tests/both.h` has no CAN_SETTINGS unless the test gives it, and the conductor then never asks for its list, so a song keeps no sounds of it and the test sees 0. The songs tests set it (lane songset).
- Found by lane songset and tracked down by lane listfix, 2026-12-22: a unit of `tests/both.h` with the SID's list of 254 that had been away was never given its list again, the main board asked for place 13 for ever. The test had put 200 into setting 0x1000, whose row goes from -64 to 63, so 127 steps at most. `decode()` of a page refused the whole page for that one value, and place 13 is the page with rows 13 to 25, row 23 being 0x1000. With one changed value, the volume, it was in range. The SID itself never says such a value: every field goes through `qsid::field_set()` or `clamp_instrument()`, settings through `settings::set()` and a range check when read from flash, and the sound of a part is a place below the number of sounds. So the boards were not affected. The fixes: the test unit fails a test that puts a value outside its row's range (`Unit::in_range()`, unless `loose`), and since makers build their own instruments, a main board now takes a value above the span as the highest and keeps the rest of the page (docs/band-protocol.md, Settings). The song tests that used a list of one page for this run with the full list too.
- A plant in a test file was always counted as missed by `tests/run.py`: it built the test from its own folder, without the bug. It builds the planted copy now, so a mistake a test radio has to refuse can have a plant. A plant in a header of `tests/`, such as `both.h`, still is not seen, since a test finds the header next to itself first.
- `band::in_song()` is checked twice, when a song is saved and when it sets the sounds again. A plant that took the check out of `Conductor::song_values()` was not seen by a test that only looked at what reached the unit, since `take_values()` drops the same ones. The test now reads the saved file too.
- The files have CRLF in the working tree. `sed -i` writes them back with LF, which makes the whole file a change. Edit them with the Edit tool or a script that keeps the line ends.
