# QuantumBand

<!-- manual name=QuantumBand logo=".mark svg" subtitle="The main board: one keyboard, the clock and every instrument of the band" date=2026-12-21 print="All of this and more is in the manual to print, docs/manuals/band.pdf in the project." colophon="QuantumSID is free software and open hardware by Robert Mech. Firmware and pages: GPL-3.0-or-later. Hardware: CERN-OHL-S-2.0. The screenshots show the page against a stand-in for the boards on a PC, with made-up instruments, names and addresses. This manual and the guide on the page are made from one text, docs/manuals/band.md." -->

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

The bar at the top is on every screen: the four screens of the page, two lamps that say what is connected, and Guide.

<!-- shot top go=#live size=1440x900 margin=0 -->

#### The four screens
<!-- step top-screens target="header.top nav" -->
Live has the clock and the instruments. Looper records and plays a loop for each instrument. Knobs has the knobs that always do the same. Settings has Wi-Fi, the light, the radio in numbers and updates.

#### Instruments and keyboard
<!-- step top-lamps target="header.top .lamps" -->
How many instruments are in the band, and whether a keyboard is plugged in. A lit lamp is good, a hollow one says what is missing.

#### Guide
<!-- step top-guide target="#guide-key" -->
Lists every guide of the page, grouped by screen. Choose one, and it goes to its screen and starts. The signpost in a corner of a part starts the guide of that part.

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

<!-- shot looper-screen go=#loops size=1440x1000 areas caption="The Looper screen." -->

### Clock and recording

<!-- tour loop-clock area=".loop-transport" go=#loops -->

The song that is open, the clock of the band, the same as on the Live page, and how a new loop is recorded.

<!-- shot loop-clock go=#loops size=1440x900 -->

#### The Song key
<!-- step song-key target=".loop-transport [data-do=shelf]" -->
First in the bar of the clock, with the name of the open song and a * while it is not saved. It opens a sheet from the top with the songs kept on the board, up to 64: New, Save, Save as new, Upload MIDI file and Download MIDI file, and for each song Rename, Duplicate, Download and Delete.

<!-- shot loop-sheet go=#loops size=1440x900 do="click:.loop-transport [data-do=shelf]; wait:600" clip=".loop-shelf" margin="14,96" caption="The Song key, and the sheet it opens" -->

Before New, another song or a MIDI file takes the place of a song that is not saved, the sheet asks: Save, Don't save or Cancel. The board copies a song that is not saved every 30 s after a change. After a restart a line above the loops offers that copy: Open or Throw away.

A file saved here comes back exactly as it was, on the instruments it came from. Before the parts of a file from elsewhere are loaded, the page shows what is in it and which instrument gets each part. Its tempo goes to the band, and its beats in a bar too while the clock stands still.

A song also keeps the sounds of its instruments. Save takes what each instrument in the band is set to: on a SID the three sounds and all their settings, chip model, filter curve, transpose and volume. Not what belongs to the instrument itself, such as Silent or its skin. Opening the song sets them again on the instruments at the same places, and so does Play song from its beginning. An instrument that is away then gets them when it is back. The sheet says how many instruments the song keeps the sounds of. What you change after that stays as you set it, until the song is opened or played from its beginning again. A sound you change after opening a song is kept in the song only when you Save it, and the name of the song has a * until then. A file from another program keeps no sounds and changes none.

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
<!-- step loop-start target=".loop-transport .loop-set:has([data-do=start])" -->
On the next bar line, at least a beat away, or with the first key you press. The first key is beat 1 then, and it starts the band if it stands still.

If the band stands still, Record starts it and gives you one bar to get ready, with a click on each beat. For more bars to get ready, use Lead-in beside Record.

#### New loop
<!-- step loop-new target=".loop-transport .loop-set:has([data-do=newBars])" -->
How many bars a loop gets that has nothing in it yet, or Until I stop. When it is full it starts over, and what you play then is added, or recording ends there.

Until I stop makes the loop as long as you played, to the nearest bar. Take 4 bars for chords and 1 for drums.

#### Metronome
<!-- step loop-metronome target=".loop-transport .loop-set:has([data-do=metronome])" -->
Clicks on every beat while the clock of the band runs, recording or not. The click sounds in this browser and is never recorded. With it off, the page clicks only during a lead-in.

The first beat of a bar is higher and louder. No instrument gives up a voice for it. A browser lets a page sound only after you have pressed something on it, so the first press of Record, Run or the Metronome is enough. After 30 s without a click the page lets its sound rest. Safari on an iPad may then want another press before it clicks again: not tried yet. The board keeps the switch, off from the start. How the click is kept on the beat: host/esp32-web/main_board/loops/README.md.

#### Step
<!-- step loop-step target=".loop-transport .loop-set:has([data-do=step])" -->
How fine the rows of steps are, and what Quantise moves notes to. A sixteenth fits most music.

Notes between two rows keep their exact time and have a small orange mark: above the middle is early, below is late.

### Song

<!-- tour loop-song area=".loop-songbar" go=#loops -->

The order of the scenes of the song, played from its start. The songs kept on the board are under the Song key at the top.

<!-- shot loop-song go=#loops size=1440x900 -->

#### Play song
<!-- step song-play target=".loop-songbar .loop-set:has([data-do=songPlay])" -->
Plays the song from its beginning, once a MIDI file has been loaded, and sets the sounds it keeps on its instruments again. It starts the clock of the band if it stands still. Stop song ends it.

### The loops of the band

<!-- tour loop-list area=".loop-list" go=#loops -->

One line for each instrument of the band, in the order of their numbers. Each has its loop and the keys for it.

<!-- shot loop-list go=#loops size=1440x1000 clip=".loop-lay > div:first-child" -->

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

### The chosen loop

<!-- tour loop-one area=".loop-one" icon=".loop-one .loop-head [data-show=about]" go=#loops -->

The loop of the instrument you chose, to record, play and edit, step by step.

<!-- shot loop-one go=#loops size=1440x1300 hide="#keys" -->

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

#### Undo and redo
<!-- step one-undo target=".loop-one .loop-head [data-do=undo]" -->
Takes back the last change of the song, and does it again: a take with its retries, a clear, an edit, a mute, the tempo or the beats in a bar. The key says what it takes back. A tempo turned by a knob or tapped is no step. The board keeps them, so they work from every page that is open.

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

Shift and a click, or a finger held on a bar and then a tap on another, picks the bars between. Enter on a bar key picks it too. What is dragged takes the place of what was in the bars where it lands. A loop that is too short for it gets longer, up to 64 bars. On the loop of another instrument the notes stay as they are, and that instrument plays them.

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

Shift Z adds one more note in the same row. Del deletes, Ctrl Z and Ctrl Y undo and redo, Ctrl C, X and V copy, cut and paste, Ctrl K quantises.

#### Edit
<!-- step one-edit target=".loop-one .loop-edit" -->
What is at the cursor: note, velocity, time and length of a note, or the value of a knob, each with minus and plus. Below that the loop itself: its length in bars, copy a bar, and how many notes sound at once.

Earlier sends the notes of this loop a few milliseconds earlier, for a sound that takes time before you hear it. Less than 0 makes them later.

> Note: The looper has been tried on the boards. Lead-in, the metronome, Retry and the bars, with drag and drop and their panel, are new and have not been tried on a board yet.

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

<!-- tour wifi area="#settings-screen .columns > div:first-child" icon="#wifi-title" inside go=#settings -->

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
