# QuantumBand

<!-- manual name=QuantumBand logo=".mark svg" subtitle="The main board: one keyboard, the clock and every instrument of the band" date=2026-12-23 print="All of this and more is in the manual to print, docs/manuals/band.pdf in the project." colophon="QuantumSID is free software and open hardware by Robert Mech. Firmware and pages: GPL-3.0-or-later. Hardware: CERN-OHL-S-2.0. The screenshots show the page against a stand-in for the boards on a PC, with made-up instruments, names and addresses. This manual and the guide on the page are made from one text, docs/manuals/band.md." -->

<!--
  The source of the manual of the main board and of the guided tours on its page. How to write
  it: docs/manuals/README.md. Every claim is checked against the code or a measurement, and what
  has not been tried on a board says so in a box.
-->

## Welcome

The main board is the one man band of QuantumSID. It makes no sound of its own. One USB MIDI keyboard plugs into it, and it plays every instrument of the band by radio: the SID, the synth, the MIDI bridge, and the instruments that other people build. It keeps the clock of the band, the knobs that always do the same, and a looper for each instrument.

Each instrument has its own board, speaker and page, and also works alone. The main board only sends MIDI and settings to it, and the instrument tells the main board which settings it has. So a new kind of instrument needs nothing new on the main board.

### What is inside

- An ESP32-S3 N16R8 board, the same kind as the one of the SID, with two USB-C ports. Nothing else.
- Notes, knobs and the beat go from board to board by ESP-NOW, a quick radio for short messages. Web pages and updates go over the Wi-Fi of the main board. Both share one antenna and one channel.
- A band has room for 8 instruments.

### The guide on the page

Every part of the page has a guide of its own. A small signpost sits in a corner of each part. Press it, and the page darkens around one control after the other, with a short text beside it. Next, Back and Close move through it, and so do the arrow keys and Escape. Guide at the top of the page lists all guides, grouped by screen. On a window narrower than 1240 px the bar at the top has no room for its own signpost, and its guide is first on that list.

> Tip: The guide only points and explains. It never presses anything that sounds, and nothing you hold or hear stops while it is open.

This manual and the guide are made from one text. Each guide is a section here, marked with the same signpost, and each of its steps is a numbered heading. The number is the one on the screenshot, and the first paragraph under it, on a tinted ground, is word for word what the guide on the page says.

On the first visit the page offers the guide once. Choose No, thanks, and it never asks again in that browser.

## First steps

### Power and the first connection

- Power the main board over the port marked COM or UART. After a few seconds it opens a network named `QuantumBand-` and four characters, with no password. It never goes off, because the instruments are on it.
- Join it. The page opens by itself, or at `http://192.168.4.1`. Choose your own Wi-Fi or go on without it. On your own network the page is at `http://quantumband.local`.
- Switch an instrument on. It shows up on the Live page under Instruments nearby, with nothing to do on the instrument. Press Add to the band.
- Plug the keyboard into the port marked USB and play. With one instrument in the band it plays that one. With more, press the number on the card of the one you want.

> Careful: The network of the main board is open and always on. Anyone in range can join it, use the page and install firmware. Such firmware could read the Wi-Fi password saved on the board. Anyone with a main board in range can also add an instrument that is free.

The board has one radio. While it looks for other networks it is away from the channel of the instruments for a few seconds. So it never looks by itself: press Look for networks under Settings, and not while an instrument plays.

### The top of the page

<!-- tour top area="header.top" icon=".lamps" -->

The bar at the top is on every screen: the four screens of the page, two lamps that say what is connected, Guide and Skin.

<!-- shot top go=#live size=1440x900 margin=0 -->

#### The four screens
<!-- step top-screens target="header.top nav" -->
Live has the clock and the instruments. Looper records loops and puts them in order as a song. Knobs has the knobs that always do the same. Settings has Wi-Fi, the light, the radio in numbers and updates.

#### Instruments and keyboard
<!-- step top-lamps target="header.top .lamps" -->
How many instruments are in the band, and whether a keyboard is plugged in. A lit lamp is good, a hollow one says what is missing.

#### Guide
<!-- step top-guide target="#guide-key" -->
Lists every guide of the page, grouped by screen. Choose one, and it goes to its screen and starts. The signpost in a corner of a part starts the guide of that part.

#### Skin
<!-- step top-skin target="#skin-key" -->
Changes the look of the page: colours and a few shapes, never where things are. Four of the skins are for colour blind eyes, one for each kind. This browser keeps your pick.

For red-green blindness there are two: Red-green, green weak for the most common kind, and Red-green, red weak for eyes that see red as dark. Blue-yellow, blue weak is for eyes that take blue for green. No colour at all is made of dim greys, for eyes that see no colours and are often dazzled by light. In these four a key that records has a ring and a muted one a line through it. The band can also show one skin on every instrument, with the keys at the bottom of the sheet.

> Note: These four were made with a simulation of each kind. Nobody with one of them has tried them yet.

## Live

The clock of the band at the top, then a card for each instrument, and below them the instruments nearby that can join.

<!-- shot live-screen go=#live size=1440x1000 areas caption="The Live screen." -->

### The clock

<!-- tour clock area=".transport" go=#live -->

The beat of the whole band: run and stop, where it is, the tempo and the beats in a bar. Every instrument and every loop follows it.

<!-- shot clock go=#live size=1440x900 -->

#### Run and stop
<!-- step clock-run target=".transport .buttons" -->
Run starts the clock at bar 1, Stop ends it. Both can be given to a pad or button of your keyboard with the small knob beside them.

Play song on the Looper starts the clock too, when it is stopped.

#### Bar and beat
<!-- step clock-where target=".transport .where" -->
Where the band is, as bar and beat. The first beat of each bar lights up brighter.

#### Tempo
<!-- step clock-tempo target=".transport .tempo" -->
Beats in a minute, for the whole band. Slide it, type it, step it by one, or tap it in time with Tap. It can change while the clock runs, and no beat is lost.

A SID tune has a speed of its own and does not follow the tempo.

#### Beats in a bar
<!-- step clock-beats target=".transport .meter-pick" -->
4 for most songs, 3 for a waltz. It can only change while the clock stands still, because the bars are counted from the start.

### The band

<!-- tour band area="#units" icon=".units-head .info" go=#live -->

One card for each instrument in the band, with a number from 1 to 8 that it keeps. Your keyboard plays one of them at a time.

<!-- shot band go=#live size=1440x1000 clip="#units" -->

#### Previous and next
<!-- step band-choose target=".units-head" -->
Your keyboard plays one instrument at a time, as if it was plugged into that one. Previous and Next give it to the one before or after. A pad or key can do the same.

Keys still held, the pedal and the bend are let go on the instrument that was played before. The keys 1 to 8 of the computer choose an instrument as well.

#### Play this
<!-- step unit-play target="#units .unit .number" -->
The number of the instrument. Press it, and your keyboard plays this one: keys, pedal, wheels, pressure, and its knobs as they are set up on its own page.

#### Name
<!-- step unit-name target="#units .unit .name" -->
The name goes by the kind of instrument, a second one gets a 2. Click it to type another one, up to 23 letters. It is kept on this board.

The four characters under it are those of its own network, so you can tell two of the same kind apart.

#### Always connect this instrument
<!-- step unit-always target="#units .unit .always" -->
On: it comes back by itself whenever both boards are on, in any order. Off: it stays only until one of the two is switched off, and then waits under Instruments nearby.

Its place, its name and its knobs are kept either way.

#### The band uses the keyboard plugged into it
<!-- step unit-shares target="#units .unit .shares" optional -->
On: a keyboard or pads in the USB port of this instrument still play it, and the band has them too, under Keyboards and pads. Off: they play this instrument only, and nothing of them goes to the band. The same switch is on the page of the instrument, and the last change on either side counts.

Only an instrument that can pass on what is plugged into it has the switch, the SID for one. It is on from the factory. When you switch it off, whatever the keyboard there holds on other instruments ends at once, keys, pedal and bend. The instrument keeps the switch over a restart of either board, and it cannot be moved while the instrument is away.

> Not tried on a board: The switch on the card has been tried against the mock server and in PC tests only.

#### The tune of a SID
<!-- step unit-tune target="#units .unit .tune-box" optional -->
Play and stop the tune of a SID from here. Click its name for the list of tunes stored on that SID, with author, year, lengths and a search. Click one and it plays from its start. Under the one that plays, a key for each of its songs.

The list comes over Wi-Fi from the instrument, through this board. A length shows once the SID has worked it out, or somebody typed it on its page. With more than one song in the file, two keys beside the voices go through them too. An instrument whose firmware has no list says that it cannot list its tunes, and Play still starts the one chosen last.

> Not tried on a board: Playing a tune from the list on the main board has not been tried on boards yet.

#### Voices of the tune
<!-- step unit-voices target="#units .unit .voices" optional -->
A SID tune is played by three voices. Switch one off and play its part yourself on another instrument. The SID remembers it with the tune.

#### Volume and mute
<!-- step unit-level target="#units .unit .level-box" -->
The volume of the whole instrument, the same one as on its own page. Muted, it goes silent but plays on, and comes back in the middle of the song.

#### Its page, settings, remove
<!-- step unit-links target="#units .unit .links" -->
Open its page shows the page of the instrument itself. Settings lists everything else it offers. Remove from the band lets it play on its own again.

Open its page only works for a device on the network of the main board. Settings shows what the instrument tells the main board, 253 settings in the case of the SID, each of which a knob can move. An instrument that tells no settings has no volume, mute or Settings here.

### Instruments nearby

<!-- tour nearby area="#near-box" go=#live -->

What is switched on near this board and plays in no band. One key adds it.

<!-- shot nearby go=#live size=1440x1000 mock="--empty" -->

#### Scan now
<!-- step near-scan target="#scan" -->
The board asks every 3 seconds who is near. Scan now asks at once, and says after 2 seconds if nobody answered. You can press it while you play.

With this board on your home Wi-Fi it can take up to a minute until an instrument shows up, because it first has to find the channel.

#### Add to the band
<!-- step near-list target="#near-box .rows" -->
Each instrument that is free. Add to the band, and it joins within a few seconds, with nothing to do on the instrument. It gets the next free number and keeps it.

An instrument that is in another band does not show up here. Remove it there, or switch it off and on: it waits 15 seconds for its own band, and then any band can take it.

> Not tried on a board: Adding has worked between two boards through the interface of the page, once, in 0.7 s. By hand on the page, and with Always connect switched off, it has not been tried yet.

#### Wants to join
<!-- step near-found target="#found-box" optional -->
An instrument whose player has chosen this band on its own page. It waits here until you add it.

## Looper

A loop for each instrument of the band, recorded from the keyboard at the main board. All loops follow the clock of the band. On the left the loops of all instruments, on the right the one you chose, with its notes as a roll and as rows of steps.

The screen has three views of the same song. This chapter is about the Looper. The next ones are about the Arranger, which puts the loops in order, and the Tracker, which shows the song as rows of steps.

<!-- shot looper-screen go=#looper size=1440x1000 areas caption="The Looper screen." -->

### Clock and recording

<!-- tour loop-clock area=".loop-transport" go=#loops -->

The view of the song, the song that is open, the clock of the band, the same as on the Live page, and how a new loop is recorded.

<!-- shot loop-clock go=#looper size=1440x900 -->

#### Looper, Arranger and Tracker
<!-- step loop-views target=".loop-views" -->
Three views of the same song. Looper has a loop for each instrument, to record and play by hand. Arranger puts them in order. Tracker shows the song as rows, to type. The clock, the song, undo and the notes are the same in all, and what plays or records goes on when you change.

The browser remembers the view. `http://quantumband.local/#looper`, `/#arranger` and `/#tracker` open the page with one of them.

#### File
<!-- step song-key target=".loop-transport [data-do=shelf]" -->
Beside the word File is the name of the open song, Untitled until it has one, and a * while it is not saved. It opens a sheet. On top is the open song: New, Save, Save as, Import MIDI, Export MIDI. Under Open a song are those on the board, up to 64, each with Open, Rename, Duplicate, Export and Delete.

<!-- shot loop-sheet go=#loops size=1440x900 mock="--songs" do="click:.loop-transport [data-do=shelf]; wait:600" clip=".loop-shelf" margin="14,96" caption="The File key, and the sheet it opens" -->

Export MIDI makes a file on this computer or tablet, and Import MIDI takes one from there. In the row of the open song the key says Open saved while there are changes, and goes back to the song as it was saved. Without changes it says Open again, and sets the sounds the song keeps on the instruments once more.

The sheet lies over the page. With many songs it scrolls, and what is below it stays as it is.

New and Open put the cursor on the first step, in the first column of notes. When another page opens a song, or the board has restarted, a message says so and names the song that is open now. After a song from another page nothing you type or change in it is taken until a second after that message, and after the last key that was refused, so that nothing lands in the wrong song by accident. Tempo, Beats in a bar and Mute work all the time, and Record can end a take. A take that runs when another song is opened ends there. After a restart notes are taken at once, in the Tracker as soon as it has read the song, and they go into the song that is open then. If the one before was not saved and the board has a copy of it, the message says that the copy is under File. It can be 30 s older than what you had.

The sheet can be used with the keyboard alone: Tab goes from key to key and stays in the sheet, Enter or Space presses one, Escape closes it. A question keeps the focus until it is answered, and Escape is Cancel. A screen reader gets the name of the song with every key, and what came of it. While a take is counted in or recorded only errors and a lost connection are read out, and the last three messages come after it.

Before New, another song or a MIDI file takes the place of a song that is not saved, the sheet asks: Save, Don't save or Cancel, and says what comes next. Loops that are in no saved song count as not saved, also after a restart of the board. A song that was saved is open again after a restart. The board copies a song that is not saved every 30 s after a change, and after a restart a line above the loops offers that copy: Open or Throw away. After Don't save it offers what was open too. The board has room for two of these copies. When both wait and the open song needs one, the line of the older copy says that the next one takes its place within 30 seconds, and the question names it. If both copies are of the same song, each says whether it is from before the restart or was kept when another song was opened, or which one is newer. If the board is too full for a copy, the question says that the song would be lost.

A file saved here comes back exactly as it was, on the instruments it came from. Before the parts of a file from elsewhere are imported, the page shows what is in it and which instrument gets each part. Its tempo goes to the band, and its beats in a bar too while the clock stands still.

A song also keeps the sounds of its instruments. Save takes what each instrument in the band is set to: on a SID the three sounds and all their settings, chip model, filter curve, transpose and volume. Not what belongs to the instrument itself, such as Silent or its skin. Opening the song sets them again on the instruments at the same places, and so does Play song from its beginning. An instrument that is away then gets them when it is back. Its loops stay out until it is in the band and you open the song again. The page says so when you open the song and in the sheet, and before Save would drop those loops from the song it asks: Save as keeps the song as it is and puts what is here under another name. The sheet says how many instruments the song keeps the sounds of. What you change after that stays as you set it, until the song is opened or played from its beginning again. A sound you change after opening a song is kept in the song only when you Save it, and the name of the song has a * until then. A file from another program keeps no sounds and changes none.

> Not tried on a board: Keeping and setting the sounds has been tried in PC tests and against the mock server only.

#### Run and stop
<!-- step loop-run target=".loop-transport .loop-set:has([data-do=run])" -->
The clock of the whole band, the same keys as on the Live page. Loops play while it runs.

#### Bar and beat
<!-- step loop-count target=".loop-transport .loop-set:has([data-show=counter])" -->
Where the band is, as bar and beat, with a light for each beat of the bar.

#### Tempo
<!-- step loop-tempo target=".loop-transport .loop-set:has([data-do=tempo])" -->
Beats in a minute, for the whole band. Type it, step it by one, or tap it. All loops follow at once, also while they play.

Record slowly, then play it faster.

#### Beats in a bar
<!-- step loop-beats target=".loop-transport .loop-set:has([data-do=beatsInBar])" -->
4 for most songs, 3 for a waltz. Loops are counted in bars of this length.

#### Recording starts
<!-- step loop-start target=".loop-transport .loop-set:has([data-do=start])" show=".loop-views [data-view=looper]" -->
On the next bar line, at least a beat away, or with the first key you press. The first key is beat 1 then, and it starts the band if it stands still.

If the band stands still, Record starts it and gives you one bar to get ready, with a click on each beat. For more bars to get ready, use Lead-in beside Record.

#### New loop
<!-- step loop-new target=".loop-transport .loop-set:has([data-do=newBars])" show=".loop-views [data-view=looper]" -->
How many bars a loop gets that has nothing in it yet, or Until I stop. When it is full it starts over, and what you play then is added, or recording ends there.

Until I stop makes the loop as long as you played, to the nearest bar. Take 4 bars for chords and 1 for drums.

#### Metronome
<!-- step loop-metronome target=".loop-transport .loop-set:has([data-do=metronome])" -->
Clicks on every beat while the clock of the band runs, recording or not. The click sounds in this browser and is never recorded. With it off, the page clicks only during a lead-in.

Tones for a take, in the settings under Assistance, adds a high tone where a take begins after its lead-in and a low one when it has ended.

The first beat of a bar is higher and louder. No instrument gives up a voice for it. A browser lets a page sound only after you have pressed something on it, so the first press of Record, Run or the Metronome is enough. After 30 s without a click the page lets its sound rest. Safari on an iPad may then want another press before it clicks again: not tried yet. The board keeps the switch, off from the start. How the click is kept on the beat: host/esp32-web/main_board/loops/README.md.

#### Undo and redo
<!-- step loop-undo target=".loop-transport .loop-set:has([data-do=undo])" -->
Takes back the last change of the song, and does it again: a take with its retries, a clear, an edit, a mute, the tempo, a scene or a block of the order. The key says what it takes back. The board keeps them, so they work from every page that is open.

A tempo turned by a knob or tapped is no step. Ctrl Z and Ctrl Y do the same.

#### Step
<!-- step loop-step target=".loop-transport .loop-set:has([data-do=step])" -->
How fine the rows of steps are, and what Quantise moves notes to. A sixteenth fits most music.

Notes between two rows keep their exact time and have a small orange mark: above the middle is early, below is late.

### Song

<!-- tour loop-song area=".loop-songbar" go=#loops -->

Plays the scenes of the song in their order, from the start. The Arranger shows and changes that order. The songs kept on the board are under the File key at the top.

<!-- shot loop-song go=#loops size=1440x900 -->

#### Play song
<!-- step song-play target=".loop-songbar .loop-set:has([data-do=songPlay])" -->
Plays the song from its beginning and sets the sounds it keeps on its instruments again. It starts the clock of the band if it stands still. Stop song ends it. Beside them is the block of the order that plays now.

A song has an order once you made one in the Arranger, or loaded a MIDI file that has one.

### The loops of the band

<!-- tour loop-list area=".loop-list" go=#looper -->

One line for each instrument of the band, in the order of their numbers. Each has its loop and the keys for it.

<!-- shot loop-list go=#looper size=1440x1260 clip=".loop-lay > div:has(.loop-list)" -->

#### Choose
<!-- step loop-choose target=".loop-list .loop-track .loop-number" -->
The number of the instrument. Press it and its loop opens on the right, and your keyboard plays that instrument.

#### What it is doing
<!-- step loop-who target=".loop-list .loop-track .loop-who" -->
The name of the instrument, the length of its loop, and what the loop does now: empty, playing, recording, or You play it.

Starts in counts the beats down to the start of a recording, Lead-in, starts in does so during a lead-in, or it waits for your first key. Away means the instrument is out of reach.

#### The notes
<!-- step loop-mini target=".loop-list .loop-track .loop-roll" -->
The notes of the loop as a small roll, with a line that runs along while it plays.

#### Record, play, stop, mute, solo
<!-- step loop-pads target=".loop-list .loop-track .loop-pads" -->
Record what you play on the keyboard of the main board, play it, stop it at the end of the bar, mute it (M), or hear only this one (S). All but S can go to a pad of your keyboard.

Play turns into Take over while the loop plays: the loop goes silent and you play the part yourself, until Give back. Stop pressed twice within a bar stops at once.

#### On the computer keyboard
<!-- step loop-keys target=".loop-keys" -->
The keys of the computer that work on this screen. Space runs and stops the band, F1 to F8 choose an instrument, F9 records, Shift F9 records after the lead-in, Ctrl F9 is Retry.

Enter in the steps plays or stops the loop of the instrument. While a song plays it stops at the next bar, and the song brings it back at the next block that has a pattern for it. F9 with the band stopped starts the band too, with one bar of lead-in.

The keys ; and ' go to the note before and the next one, past the empty steps, [ and ] to the beat before and the next one, and \ to the start of the bar. They go by their place on the keyboard, as the letters for the notes do, so on another layout other signs are printed there.

Escape in a control around the steps, or in the top of the page, goes back to the cursor. What is selected and the panel of the bars go first.

On a window without room for this list it is behind the i beside Keys, in the line below the steps.

### The chosen loop

<!-- tour loop-one area=".loop-one" icon=".loop-one .loop-head [data-show=about]" go=#loops -->

The loop of the instrument you chose, to record, play and edit, step by step.

<!-- shot loop-one go=#loops size=1440x1300 hide="#keys" -->

#### Pattern
<!-- step one-pattern target=".loop-one .loop-patterns" -->
An instrument has 16 patterns, so 16 loops. The number that is lit is shown below, to look at and edit. The one with a line under it is open: the loop that Play and Record use. Use this one opens the pattern that is shown.

The numbers that have notes are here, and + takes the next empty one. Picking a pattern changes nothing on the board, also while a song plays: it is no step for Undo and does not mark the song as changed. Play and Record open the pattern that is shown first.

#### Record and play
<!-- step one-push target=".loop-one .loop-head [data-do=record]" -->
Record, play or take over, and mute, as in the list on the left.

#### Lead-in
<!-- step one-lead target=".loop-one .loop-head .loop-set:has([data-do=lead])" -->
Records after the bars you pick beside it, 1 to 4, counted from the next bar line, with a click on every beat of them. The take starts on the bar after the lead-in.

The first beat of a bar clicks higher. The board keeps the number of bars. Pressed while it records, it ends the take, as Record does.

#### Retry
<!-- step one-retry target=".loop-one .loop-head [data-do=retry]" -->
Throws the take away, so that the loop is as it was before it, and records again from the same bar of the loop, with the lead-in again if it had one.

A take and its retries are one step for Undo. Retry works once the take has begun, not during its lead-in.

#### Stop
<!-- step one-stop target=".loop-one .loop-head [data-do=stop]" -->
Stops the loop at the end of the bar. Press it again within a bar to stop at once.

#### Quantise
<!-- step one-quantise target=".loop-one .loop-head [data-do=quantise]" -->
Moves every note of the loop that is between two steps onto the nearest step. It says how many there are, and All on a step when none is left.

Undo brings their exact times back.

#### Clear
<!-- step one-clear target=".loop-one .loop-head [data-do=clear]" -->
Empties the loop. Undo brings it back.

#### Select
<!-- step one-pick target=".loop-one .loop-head [data-do=pick]" -->
While it is lit, a click or a touch on the steps selects, as Shift does with the keys: the first one is where it begins. Escape ends it.

#### The roll
<!-- step one-roll target=".loop-one .loop-roll" -->
All notes of the loop, high ones at the top, with a line that runs along while it plays.

#### Bars
<!-- step one-bars target=".loop-one .loop-bars" -->
A key for each bar, above the notes, and over the small roll of every loop on the left. Click one to pick it and open its panel. Drag it onto any bar of any loop to move it there. On a touch screen a swipe over the small rolls scrolls the list: hold a finger on a bar there for half a second, then drag.

The cursor goes to the first step of what you pick, if the steps show that loop. Shift and a click, or a finger held on a bar and then a tap on another, picks the bars between. Enter on a bar key picks it too. What is dragged takes the place of what was in the bars where it lands. A loop that is too short for it gets longer, up to 64 bars. On the loop of another instrument the notes stay as they are, and that instrument plays them.

Hold Alt or Ctrl while you drag, or switch on Copy when dragged in the panel, and the bars stay where they were as well. The browser keeps that switch.

A note belongs to the bar it starts in, or to the next one if it starts at most 1/8 of a beat before it, so that a note played a little early goes with its bar. Knob values go with the bars too.

<!-- shot loop-bars go=#loops size=1440x1000 do="click:.loop-one .loop-bars > :nth-child(2); wait:300" clip=".loop-barpanel" margin=14 -->

The panel of the bars that are picked:

- Quantise moves the start of every note in them to the nearest line of the grid: quarter notes (1/4), 1/8, 1/16 or 1/32 notes, or triplets of 1/8 and 1/16. 50% moves each one half the way, which keeps some of the feel. How long the notes are stays.
- Shorter takes the last bar off what is picked and empties it. Longer repeats what was picked into the bar after it, again and again. Where the bars picked end with the loop, the loop gets shorter or longer with them.
- Earlier and Later move all that starts in the bars by 1 tick, 10 ticks or 1/32 of a beat, a tick being 1/960 of a beat. The panel says how many milliseconds that is at the tempo now. What goes past the end of the loop comes in at its start.
- Each of them, and each drag, is one step for Undo. A move to another loop is one step for both loops. Presses of Earlier and Later within a second of each other are one step.
- While an instrument records, or waits for its take to begin, its bars stay where they are, and the page says so.
- Escape or Close puts the panel away.

#### Steps
<!-- step one-rows target=".loop-one .loop-sheet" -->
The loop as rows of steps, as in a tracker: for each step its notes and knob values. Click a place, or move there with the arrows, and type notes with Z to M and Q to P.

Shift Z, or any other of these letters with Shift, adds one more note in the same row, for a chord. Del deletes, Ctrl Z and Ctrl Y undo and redo, Ctrl C, X and V copy, cut and paste, Ctrl K quantises.

These keys work from anywhere on the page, but not in a field, and not in the order and the scenes of a song. Tab goes to the steps and leaves them again. Home and End go to the first and the last row, with Ctrl to the first and the last column. Shift with Page up and Page down selects whole bars from the first step of one.

#### Edit
<!-- step one-edit target=".loop-one .loop-edit" -->
What is at the cursor: note, velocity, time and length of a note, or the value of a knob, each with minus and plus. Below that the loop itself: its length in bars, copy a bar, and how many notes sound at once.

Earlier sends the notes of this loop a few milliseconds earlier, for a sound that takes time before you hear it. Less than 0 makes them later.

> Note: The looper has been tried on the boards. Lead-in, the metronome, Retry and the bars, with drag and drop and their panel, are new and have not been tried on a board yet.

## Arranger

The Looper screen seen as a song: which instrument plays what, and when. Scenes say who plays which pattern, and the order puts the scenes one after the other. Press Arranger at the top left of the Looper screen.

<!-- shot arranger-screen go=#arranger size=1440x1000 settle=6 areas caption="The Arranger." -->

To make a song of loops:

- Record a loop for each instrument on the Looper. Another pattern of the same instrument is a second loop, for another part of the song.
- In the Arranger, From loops makes a scene of the patterns that are open now. Give it a name, such as Verse.
- + Scene or Copy makes the next one. Click its cells and pick what each instrument plays in it.
- Drag the scenes onto the order, or press To the order. Drag the right edge of a block to change its length.
- Play song.

> Not tried on a board: The Arranger has been tried in PC tests and against the mock server, which runs the looper of the board. It is on a board since 2026-12-23, and nobody has worked with it there yet.

### The order

<!-- tour arr-order area=".arr-song" icon=".arr-barword" inside go=#arranger -->

The song from left to right. Each block is a scene, and under it is what each instrument plays there.

<!-- shot arr-order go=#arranger size=1440x700 clip=none do="click:.arr-block:nth-child(3); wait:300" -->

#### Blocks
<!-- step arr-blocks target=".arr-song .arr-order" optional -->
Each block is a scene, as long as its bars. Drag it to another place, or drag its right edge to make it longer or shorter. A finger holds a block for a moment, then drags. + Block at the end puts the scene that is picked there.

A song has up to 128 blocks of 1 to 255 bars. A new block is as long as the longest pattern of its scene. With a block in the focus of the keyboard, the arrows go from block to block, Alt and an arrow moves it, + and - change its bars, and Delete takes it out. A key that is held down is one step for Undo, and Delete takes one block each time it is pressed. Escape ends a drag.

#### The numbers of the bars
<!-- step arr-ruler target=".arr-song .arr-ruler" optional -->
Click a number, and the song plays from that bar. The band starts if it stands still.

The line shows where the song is. The counter at the top counts from Run, so the bar of the song is said beside Stop song.

#### Lanes
<!-- step arr-lanes target=".arr-song .arr-lane" optional -->
What an instrument plays in each block, as a small picture of the notes. A dashed box is silent, and an arrow means that it goes on with the pattern before. Click one, and its notes are below, to edit. That opens nothing and is no step for Undo.

M mutes the instrument and S plays only this one, as on the Looper. A narrow window leaves these two out. A place whose instrument is gone keeps its lane while a scene has a pattern for it, and is silent.

#### Repeat
<!-- step arr-repeat target=".arr-tools [data-do=arrRepeat]" -->
While it is lit, the song begins again after its last block. It is kept in the song.

#### Zoom and Follow
<!-- step arr-zoom target=".arr-tools .loop-set:has([data-do=arrZoom])" -->
Three sizes, to see all of a long song or the notes of a few bars. While Follow beside it is lit, the picture goes along with the line that plays. Scroll it by hand, and it stays where you put it, until you press Follow.

#### The block that is picked
<!-- step arr-entry target=".arr-entrytools" -->
Click a block and change it here: its scene, its bars with minus and plus, Earlier and Later, Copy and Delete. Play from here starts the song at that block. All that can be dragged can be done with these keys too.

### The scenes

<!-- tour arr-scenes area=".arr-scenes" icon=".arr-scenes .arr-head .loop-label" go=#arranger -->

A scene says what every instrument plays at the same time. A song has up to 32 of them.

<!-- shot arr-scenes go=#arranger size=1440x1000 margin=14 -->

#### The table
<!-- step arr-table target=".arr-scenes .arr-table" optional -->
A row for each scene and a column for each instrument. A number is a pattern, a line is silent, and an arrow goes on with what it played before. Click a cell to pick it, or drag the name of a scene onto the order.

The arrow keys go from cell to cell. The editor beside it shows the pattern of the cell.

#### What it plays
<!-- step arr-choices target=".arr-scenes .arr-choices" optional -->
What the instrument of the picked cell plays in that scene: nothing, on with what it played before, or one of its 16 patterns. Dashed ones have no notes yet. Pick one and write or record them.

A change of a scene is heard in every block of it.

#### Name, To the order, Copy, Delete
<!-- step arr-scene target=".arr-scenes .loop-set:has([data-do=arrName])" optional -->
The scene that is picked. To the order puts it behind the block that is picked, or at the end. Delete takes its blocks out of the order too, and one Undo brings all of it back.

A name has 23 letters at most, fewer with accents. Without one it is called by its number.

#### From loops, + Scene
<!-- step arr-new target=".arr-scenes .arr-head .loop-push" -->
From loops makes a scene of the patterns that are open on the Looper now. Instruments whose loop is empty are silent in it. + Scene makes one in which all are silent.

## Tracker

The Looper screen seen as rows: a column for each instrument, a row for each step, and the song from top to bottom. It is made for the computer keyboard. Press Tracker at the top left of the Looper screen.

<!-- shot tracker-screen go=#tracker size=1440x1000 settle=6 areas caption="The Tracker." -->

It shows the same song as the Arranger, with the same scenes and blocks. Without a song it shows the open loops side by side, so it is of use before there is one.

A pattern that plays in several blocks is there several times. Change a note in one place, and it changes in all of them.

> Not tried on a board: The Tracker has been tried in PC tests and against the mock server, which runs the looper of the board. Not on a board yet.

> Note: Screen readers get the rows, the order and the scenes as tables with real cells. A cell says its note in words, such as C 4, velocity 100. Tab goes into a table and out of it again, and the arrows move inside. No screen reader has read this page yet, only the browser's own tree of what it tells one.

### The order as a list

<!-- tour trk-order area=".trk-side" icon=".trk-order .trk-headline h2" go=#tracker -->

The song from top to bottom. Each line is a block: its number, its scene, its bars and the bar it starts at.

<!-- shot trk-order go=#tracker size=1440x1000 clip=".trk-order" margin="44,14" -->

#### The blocks
<!-- step trk-list target=".trk-order .trk-list" show=".trk-tabs [data-tab=order]" optional -->
Click a block, and the rows go there. The one that plays is marked. A small square stands at the other blocks in which the pattern at the cursor plays too: a change of it is heard there as well.

With the focus in the list, up and down go from block to block, left and right to its scene or its bars, and a number that is typed there changes that. + and - change the bars, Alt and an arrow moves the block, Insert puts one in front, Delete takes it out, and Enter goes to the rows.

#### Change a block
<!-- step trk-block target=".trk-order .trk-tools" show=".trk-tabs [data-tab=order]" optional -->
The block that is picked: its bars with minus and plus, its scene, Insert, Copy and Delete, and Up and Down to move it. All of it can be undone.

#### Repeat the song
<!-- step trk-repeat target=".trk-order [data-do=arrRepeat]" show=".trk-tabs [data-tab=order]" -->
While it is lit, the song begins again after its last block. It is the same key as in the Arranger.

### The scenes as numbers

<!-- tour trk-scenes area=".trk-side" icon=".trk-scenes .trk-headline h2" go=#tracker -->

Who plays what in each scene, as a table of pattern numbers. A row is a scene, a column is an instrument.

<!-- shot trk-scenes go=#tracker size=1440x1000 clip=".trk-scenes" margin="44,14" -->

#### The numbers
<!-- step trk-cells target=".trk-scenes .trk-grid" show=".trk-tabs [data-tab=scenes]" optional -->
Click a cell and type the number of a pattern, 1 to 16. Two dashes are silent, and two arrows go on with what the instrument played before.

On the keyboard, - makes a cell silent and > lets it go on. Shift with up or down goes through all of them, which is one step for Undo however long the key is held. Enter goes to the first block that plays the scene.

#### Change a scene
<!-- step trk-scene target=".trk-scenes .trk-tools" show=".trk-tabs [data-tab=scenes]" optional -->
Minus and plus change the cell that is picked. Below that the name of the scene, To the order, which puts it into the song, Copy and Delete.

#### Make a scene
<!-- step trk-new target=".trk-scenes .trk-headline .loop-push" show=".trk-tabs [data-tab=scenes]" -->
From loops makes a scene of the patterns that are open on the Looper now. + Scene makes one in which all are silent.

### The rows

<!-- tour trk-rows area=".trk-rows" icon=".trk-bar" inside go=#tracker -->

The notes of all instruments, step by step. The Step at the top says how much of a beat a row is.

<!-- shot trk-rows go=#tracker size=1440x1000 margin=14 -->

#### The instruments
<!-- step trk-heads target=".trk-rows .trk-top" -->
A column for each instrument: its name, the pattern it plays at this bar and how long that is, M to mute it and S to hear only this one. On a narrow window the columns scroll sideways.

An arrow before the pattern means that it goes on with the one of the block before.

#### Notes and values
<!-- step trk-notes target=".trk-rows .trk-body" -->
A note and its velocity in hex, 01 to 7F, up to three and more side by side, then a knob and its value. Click a place, or go there with the arrows, and type notes with Z to M and Q to P. In a velocity or a value type 0 to 9 and A to F. A line under a note means that it still sounds.

The keys work from anywhere on the page, but not in a field, and not in the order and the scenes, which have keys of their own. Tab goes to the rows and leaves them again.

- The arrows move. Ctrl with left or right goes to the next instrument.
- Page up and Page down go a bar.
- Home and End go to the first and the last row, with Ctrl to the first and the last column.
- Shift with these selects. Ctrl A selects the pattern, Escape ends it.
- Ctrl C, X and V copy, cut and paste, Ctrl K quantises, Ctrl Z and Ctrl Y undo and redo.
- Delete takes a note out. Insert moves the rest of the column a row down, and Shift with Delete moves it up again.
- Ctrl with up or down changes the pitch, Ctrl with Shift and left or right the length, and Alt with an arrow the time.
- Shift with Space plays from the cursor, Space runs and stops the band.
- Enter plays or stops the loop of the instrument. While the song plays, the song brings it back at the next block that has a pattern for it. F1 to F8 choose one, F9 records, Shift F9 records after the lead-in.
- The keys ; and ' go to the note before and the next one, [ and ] to the beat before and the next one, \ to the start of the bar.
- Shift with a letter adds one more note in the same step, for a chord.
- Escape in any control around the rows goes back to the cursor.
- Tab leaves the rows. In other trackers it goes to the next instrument, which is Ctrl with an arrow here.

Looking changes nothing. A click opens no pattern and is no step for Undo.

#### Play from the cursor
<!-- step trk-here target=".trk-bar [data-do=trkHere]" -->
The song starts at the bar the cursor is in, and the band starts if it stands still.

#### Follow the song
<!-- step trk-follow target=".trk-bar [data-do=arrFollow]" -->
While it is lit, the rows go along with the song and the row that plays stays in the middle, lit. The cursor stays where it was. Scroll by hand, and the rows stay where you put them, until you press Follow.

#### Record into the pattern
<!-- step trk-record target=".trk-bar .loop-rec" -->
Records what you play on the keyboard at the main board, into the pattern of the instrument the cursor is in. Lead-in beside it counts in first, for the bars you pick. Retry throws the take away and starts again.

#### The line below
<!-- step trk-edit target=".loop-one .loop-edit" -->
What the keys do, for a finger: the note at the cursor with minus and plus for its pitch, velocity, time and length, the octave, a row in or out, copy and paste, select and quantise. It says how many blocks play this pattern. The i beside Keys has all keys of the computer.

Edit step says how many rows the cursor goes down after a note. Take 4 for a bass drum on every beat of 1/16 steps, or 0 for a chord. Where nothing plays, New pattern here gives the instrument one in that scene.

## Knobs

The knobs, sliders, buttons and pads of the keyboard at the main board. Most of them go to the instrument you play and do what is set up on its page. Some can stay put here and always do the same.

> Note: This screen is for one keyboard. A mapper for several keyboards and pads at once, with setups to switch between and mappings as lines of text, is being designed and will take its place.

<!-- shot knobs-screen go=#knobs size=1440x900 areas caption="The Knobs screen." -->

### Knobs that stay put

<!-- tour knobs area="#knobs-screen .columns > div:first-child" go=#knobs -->

A knob in this list does the same whichever instrument your keyboard plays, such as the tempo, or the volume of the SID while you play the synth.

<!-- shot knobs go=#knobs size=1440x900 -->

#### The list
<!-- step knob-list target="#knob-list" -->
Every knob that stays put, with what it moves and its value now. A row lights up when you move its knob.

The knobs are kept for each keyboard, for the last 8 of them. A knob belongs to its instrument, not to the place: remove the instrument, and another one at that place gets none of its knobs.

#### Give a knob a job
<!-- step knob-how target="#knobs-screen .columns > div:first-child .bar" -->
Click the small knob beside a control on the Live page, then turn a knob or press a pad of your keyboard. That is all: it moves that one thing from then on.

### All the other knobs

<!-- tour others area="#knobs-screen .columns > div:last-child" go=#knobs -->

What a knob that does not stay put does: it goes to the instrument you play.

<!-- shot others go=#knobs size=1440x900 -->

#### Where they go
<!-- step others-go target="#others-go" -->
Which instrument the other knobs go to now, and where its knobs are set up for this keyboard.

What you set up on the page of an instrument goes with your keyboard, and works the same from here.

#### Stop all sound
<!-- step others-panic target="#knobs-screen #panic" -->
Ends every note on every instrument at once, for a note that hangs. It stops the loops and the tune of a SID too.

#### Incoming
<!-- step others-incoming target="#knobs-screen .bar:has(#monitor-clear)" -->
Every message from the keyboard, newest first. Move a knob to see its number.

## Settings

Wi-Fi, the light, the radio in numbers, and updates.

<!-- shot settings-screen go=#settings size=1440x1000 areas caption="The Settings screen." -->

### Wi-Fi and the light

<!-- tour wifi area="#settings-screen .columns > div:first-child" icon="#wifi-title" go=#settings -->

Which network the board is on besides its own, and the light on the board.

<!-- shot wifi go=#settings size=1440x1000 -->

#### Now
<!-- step wifi-now target="#wifi-now" -->
The networks of the board: its own, always, and your Wi-Fi if it has joined one.

A home Wi-Fi that goes away is not looked for while an instrument is in the band. The page then says so, with a key to try at once, which is refused while an instrument plays.

#### Look for networks
<!-- step wifi-scan target="#wifi-scan" -->
Lists the networks in range. While it looks, the instruments hear nothing for a few seconds, so it is refused while one plays.

Your home network must not use 192.168.4.x, because the network of the board does. Change the range in the router, for example to 192.168.1.x.

#### Light on the board
<!-- step light target="#light-part" -->
Dim blue while nothing happens, a flash on each beat while the clock runs, and the colour of the instrument for each key. 0 is off.

| Light | Meaning |
|---|---|
| dim blue | nothing happens |
| a short flash, stronger on the first beat of a bar | the clock runs |
| amber, green or blue | a key went to a SID, a sampler or a synth |
| white | a key came in and nobody is there to play it |
| red | the radio did not start |

### Assistance

<!-- tour assist area="#assist" go=#settings -->

For whoever uses this page with a screen reader or with the keys alone. Each browser remembers its own.

<!-- shot assist go=#settings size=1440x1000 -->

#### Spoken messages
<!-- step assist-spoken target="#assist [data-assist=spoken]" -->
What a screen reader is told: results and who joins or leaves, or results only. Errors and a lost connection are always said.

#### Digits choose an instrument
<!-- step assist-digits target="#assist [data-assist=digits]" -->
From anywhere on Live, or only while the focus is in the list of instruments, if a digit that belongs to your screen reader or to voice control changes the instrument.

#### Letters write notes
<!-- step assist-steps target="#assist [data-assist=steps]" -->
From anywhere on the Looper, the Arranger and the Tracker, or only while the focus is on one of the steps. That is for all letters, digits and signs, those to go by ear too, and for Delete, Backspace and Insert.

#### Fewer stops for Tab
<!-- step assist-tabs target="#assist [data-assist=tabs]" -->
Tab then leaves out the small knobs, the i in a circle and the guide marks. On a control, Shift and F1 reads its help, Shift and F2 maps a knob to it. All guides are behind Guide at the top.

#### Speech in the steps
<!-- step assist-speech target="#assist [data-assist=speech]" -->
How much a screen reader says of a step, of the bar and of the song in words. Short leaves out the velocity and says only the number of an empty step. Full adds how long a note is, to half a step, and what sounds with it.

#### Hear the note
<!-- step assist-hear target="#assist [data-assist=hear]" -->
Moving onto a note then plays it for a moment on its own instrument, while the band stands still. It is not recorded and is no step for Undo.

It sounds once the cursor rests, so of a quick run you hear only the last one. Nothing is played while the band runs or something records, or while a tune is on there, also a paused one. The page says why, once each time.

#### Keys to go by ear
<!-- step assist-ear target="#assist [data-assist=ear]" -->
Shows seven keys below the steps: the note before and the next one, the beat before and the next one, the start of the bar, where am I, and what is in this bar. The keys of the computer for that work without them too, wherever letters write notes.

#### The song in words
<!-- step assist-words target="#assist [data-assist=words]" -->
Shows a list on the Arranger and the Tracker with a line for each block: who comes in there, who changes the pattern, who stops and who goes on. The arrows go through it, and Enter goes to the notes of that block.

#### Tones for a take
<!-- step assist-tones target="#assist [data-assist=tones]" -->
A high tone on the beat where a take begins after its lead-in, and a low one when it has ended. They come from this browser, as the metronome does, and are never recorded.

### The radio and the board

<!-- tour radio area="#settings-screen .columns > div:last-child" go=#settings -->

How the radio to each instrument is doing, the board itself, and firmware updates.

<!-- shot radio go=#settings size=1440x1000 -->

#### Radio to the instruments
<!-- step stat-radio target="#stat-radio" optional -->
For each instrument: the delay of a message, lost messages, and drops of a second or longer. A few lost messages do no harm, the next one repairs a lost key.

Measured on 2026-12-20 with the boards next to each other: none of about 1,000 messages lost, 1.5 ms on average and 19.6 ms at worst until the radio confirmed. After 12,752 messages still none was lost.

#### This board
<!-- step stat-board target="#stat-board" -->
The load of its two cores, its memory and the temperature of the chip, which is warmer than the room. 80 degrees Celsius is hot.

#### Install an update
<!-- step board-update target="#settings-screen #update" -->
Only a firmware file for the main board. One for an instrument goes in on the page of that instrument, and is refused here.

> Careful: Anyone on the same network can install firmware, and the network of the main board has no password.

## With a screen reader or the keyboard alone

Every control has a name that says what it does and for what, headings lead to the parts of a page, and the focus stays where you work. High contrast, under Skin at the top, has the strongest contrast. Zoomed in up to 400 %, nothing has to be moved sideways on Live, Knobs and Settings, and the bars that otherwise stay in sight scroll along.

> Note: Checked with real key presses and with what the browser hands to a screen reader. Nobody has worked with it through NVDA, JAWS, Narrator, VoiceOver or TalkBack yet. If something is in your way there, please open an issue.

### Keys

| Key | What it does |
|---|---|
| Tab, Shift and Tab | to the next control and back |
| Space or Enter | presses a key, Space ticks a box |
| Arrow keys | move a fader and choose in a list. A fader says its value by itself |
| Escape | closes a sheet, a help text, a guide or the window of a knob, and brings you back to where you were. On the Looper, the Arranger and the Tracker it goes from any control back to the steps |
| 1 to 8, on Live | choose the instrument |
| ; and ', in the steps | the note before and the next one, past the empty steps |
| [ and ] | the beat before and the next one |
| \ | the start of the bar |
| the key left of the 1 | says where you are: the block, the bar, the instrument, what is there, whether it is muted, and whether the band runs |
| Shift and the key left of the 1 | says what is in this bar |
| Shift and F1, in the steps | says the keys that work there, a part for each press |

Those from ; to the key left of the 1 go by their place on the keyboard, given here for a US one. Semicolon and quote are the two to the right of L, the brackets and the backslash the three to the right of P. Where these places belong to your screen reader, show the same keys on the page under Settings, Assistance.

### How to

- Add an instrument: on Live, press Scan now. The page says how many it has found. Press Add to the band, and it says when the instrument has joined and which number it has.
- Choose the one you play: its number on Live, or Previous and Next. The page says You play and the name.
- Map a knob: press the small knob beside a control and turn yours. The page says which one it was.
- Read the help: press the i beside a control. Reaching it with Tab says only its name.
- Take a guide: Guide at the top lists them. Each step is read out, Enter goes on and Escape ends it.
- Record with a count-in: on the Looper, press the key Record after a lead-in. The page says Lead-in, then Recording, and then nothing until the take has ended. After that it says how many notes the take has added, or Nothing recorded. The Tracker has the same key.
- Read and change notes: in the steps the arrows go from cell to cell, and each says its note or that it is empty. The place comes first, and of it only what is new: Bar 4, beat 1, then 1.2 for the second step of that beat, then 1.3. The name of the instrument is said when you come to another one. Repeat means that a short pattern begins again. An empty cell beside a note of the same instrument says so: empty here, D 2 in note 2. One where a note goes on says held here in the same way. A note that takes the place of another says which one.
- Select and copy: Shift with the arrows says how much is selected. Ctrl with C, X and V say what they took and where they put it. Undo says what it took back. From the first step of a bar, Shift with Page down takes whole bars. A note or a paste into the repeat of a short pattern goes to where that plays first, and the page says so. Letters write, Delete takes out and says what, Ctrl and Z undoes it. Tab leads out again. On the Tracker the rows of all instruments are beside each other.
- Stop and go on: Space says in which bar the song stopped, and from which one it plays when you press it again. That is where it was started, not where it stopped. Shift and Space on the Tracker plays from the cursor.
- Pick a bar: Enter on a key above the notes. The cursor goes to the first step of that bar, and the page says so. With a bar of another instrument, or of a pattern that the steps do not show, they stay where they are. The page says that too, and the next note you type says all of its place.
- Silence an instrument while the song plays: Enter in its steps. The page says when it stops and in which bar the song brings it back.
- Build a song: in the Arranger each block says its scene and its bars. Arrow keys go from one to the next, and Alt with an arrow moves the block.

### What is said and what is not

Said once: the tune that you started, what was saved, added or removed, who has joined, is gone for 5 seconds or is back, errors, that the connection is lost for 5 seconds and that it is back, what has come of joining a Wi-Fi.

Never said: the beat, the counter, the row that plays, the notes that come in, and a setting while you turn a knob. While you record, only Lead-in or Waits for your first key, Recording, and what you ask for with the key left of the 1. An error waits until the take has ended.

Follow goes off when you move the cursor away while the band plays, and that is said once.

While a guide, the list of guides, the skins, the window of a knob, the File sheet or a question is open, no key plays, writes or undoes anything behind it. Escape closes what is open, and only that.

### Settings for it

Under Settings, Assistance, and each browser remembers its own:

- Spoken messages: Results only leaves out who joins, leaves or turns up nearby, and that a keyboard was plugged in or pulled out.
- Digits choose an instrument: Only in the list, if a digit that belongs to your screen reader or to voice control changes the instrument.
- Letters write notes: Only in the steps, if letters of your screen reader or of voice control write notes on the Looper.
- Fewer stops for Tab: about a third fewer stops on Live. On a control, Shift and F1 reads its help, Shift and F2 maps a knob to it.
- Speech in the steps: Short, Normal or Full.
- Hear the note: moving onto a note plays it while the band stands still.
- Keys to go by ear: the keys of the table above as keys on the page, below the steps.
- The song in words: a list on the Arranger and the Tracker, a line for each block.
- Tones for a take: where it begins after a lead-in, and when it has ended.

## Troubleshooting

<!-- index term="Troubleshooting" -->

| What you see | What to do |
|---|---|
| An instrument does not show up nearby | Switch it on and wait a few seconds, or press Scan now. On your home Wi-Fi it can take up to a minute. |
| It is in another band | Remove it there, or switch it off and on. After 15 seconds any band can take it. |
| A card says Lost, looking for it | The instrument is out of reach or off. It comes back by itself, with its place, its settings and the keys you hold. |
| Looking for networks is refused | An instrument plays, or did in the last 5 seconds. Stop it first. |
| The page stops answering at 192.168.4.1 | Your router uses 192.168.4.x too. Give it another range, such as 192.168.1.x. |
| Open its page does not open | It only works on a device that is on the network of the main board. |
| A note hangs | Stop all sound under Knobs. |
| The light is white when you play | No instrument is there to play the key. Add one, or press its number. |
| The light is red | The radio did not start. Switch the board off and on. |

## Facts and figures

| | |
|---|---|
| Board | ESP32-S3 N16R8, no sound of its own |
| Instruments | Up to 8 |
| Radio | ESP-NOW for notes, knobs and the clock, Wi-Fi for pages and updates, on one channel |
| Measured, boards side by side | None of about 1,000 messages lost, 1.5 ms on average and 19.6 ms at worst until confirmed. 17 ms for the slowest key from USB to the radio |
| Not measured yet | The time from a key to the sound of an instrument |
| Keyboards | One at a time today. Knobs are kept for the last 8 |

The firmware and the pages are free software under the GNU GPL version 3 or later. The hardware is open under CERN-OHL-S-2.0.
