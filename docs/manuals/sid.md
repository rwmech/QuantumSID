# QuantumSID

<!-- manual name=QuantumSID logo=".mark svg" logo-of=band subtitle="The SID instrument: C64 sound, tunes and a synth on one small board" date=2026-12-23 print="All of this and more is in the manual to print, docs/manuals/sid.pdf in the project." colophon="QuantumSID is free software and open hardware by Robert Mech. Firmware and pages: GPL-3.0-or-later. Hardware: CERN-OHL-S-2.0. The screenshots show the page against a stand-in for the boards on a PC, with made-up tunes, names and addresses. This manual and the guide on the page are made from one text, docs/manuals/sid.md." -->

<!--
  The source of the manual of the SID and of the guided tours on its page. How to write it:
  docs/manuals/README.md. Every claim is checked against the code or a measurement, and what
  has not been tried on a board says so in a box.
-->

## Welcome

The SID is the first instrument of QuantumSID: the sound of the Commodore 64 in software, on two small boards and a speaker. It plays .sid tunes, the music of C64 games and demos, and it turns a MIDI keyboard into a SID synth with 112 sounds of its own and room for yours. It works by itself, and it can play in a band, where a main board plays it by radio.

You work it from a web page that the board serves itself. Any phone, tablet or PC with a browser opens it, no app and no internet needed. This manual goes through that page part by part, in the order in which the page shows it.

### What is inside

- An RP2350-Zero, a small board that makes the sound. It runs a 6502, the processor of the C64, for the tunes, and an emulated SID chip, as a 6581 or an 8580, with its three voices and its filter. 20 measured filter curves give the 6581 the character of real chips.
- A MAX98357A amplifier and a speaker of 4 or 8 ohm.
- An ESP32-S3 beside it with Wi-Fi and a USB port for a keyboard. It keeps the tunes, the sounds and the settings, and serves the page.

How to build one, with the wiring and the firmware, is in the README of the project and the pages it links to. This manual starts where the boards are flashed and powered.

### The guide on the page

Every part of the page has a guide of its own. A small signpost sits in a corner of each part. Press it, and the page darkens around one control after the other, with a short text beside it. Next, Back and Close move through it, and so do the arrow keys and Escape. Guide at the top of the page lists all guides, grouped by screen.

> Tip: The guide only points and explains. It never presses anything that sounds, and nothing you hold or hear stops while it is open. You can try each control while its text is open.

This manual and the guide are made from one text. Each guide is a section here, marked with the same signpost, and each of its steps is a numbered heading. The number is the one on the screenshot, and the first paragraph under it, on a tinted ground, is word for word what the guide on the page says. What follows it is only in print.

On the first visit the page offers the guide once. Choose No, thanks, and it never asks again in that browser. Guide at the top still has all of it.

## First steps

### Power and the first connection

Plug both boards into USB power at about the same time. After a few seconds the board opens a Wi-Fi network of its own, named `QuantumSID-` and four characters, with no password.

- Join that network with a phone, tablet or PC. The page should open by itself, or behind a message such as "Sign in to network". If it does not, open `http://192.168.4.1` in the browser.
- Your device says the network has no internet. That is right, stay connected.
- Choose your own Wi-Fi from the list, type its password and press Join. Go on without Wi-Fi skips this. Settings has the same choice later.
- The page then shows the new address, as `http://quantumsid.local` and as a number. Join your own Wi-Fi again and open one of the two.
- The board's own network stays up for another minute, then goes off. It comes back by itself whenever your Wi-Fi cannot be reached.

> Not tried on a board: The page that opens by itself on joining has been tried on a PC only, not yet on real phones. Joining a Wi-Fi from the page has not been tried on a board either. If a step goes differently on your phone, a bug report with the model and the Android or iOS version helps.

> Careful: Anyone on your network can open the page and install firmware. It has no login. While the board's own network is on, that is anyone in range. Do not forward the page to the internet.

### The top of the page

<!-- tour top area="header.top" icon=".lamps" -->

The bar at the top is on every screen: the four screens of the page, two lamps that say what is connected, Guide and Skin.

<!-- shot top go=#play size=1440x900 margin=0 -->

#### The four screens
<!-- step top-screens target="header.top nav" -->
Player plays tunes. Sounds chooses and edits what your keyboard plays. MIDI is about your keyboard and its knobs. Settings has Wi-Fi, the band and the board.

Changing the screen never stops a tune. It lets go of keys held on the screen piano, which is only on Sounds.

#### Module and keyboard
<!-- step top-lamps target="header.top .lamps" -->
A lit lamp is good. Module connected means the sound board answers. Keyboard connected means a USB MIDI keyboard is plugged in. A hollow lamp says what is missing.

Module does not match means the two boards run firmware of different versions: flash both from the same one. Module sound off means the sound board failed to start its sound three times in a row and stopped trying. Unplug it and plug it in again.

#### Guide
<!-- step top-guide target="#guide-key" -->
Lists every guide of the page, grouped by screen. Choose one, and it goes to its screen and starts. The signpost in a corner of a part starts the guide of that part.

#### Skin
<!-- step top-skin target="#skin-key" -->
Changes the look of the page: colours and a few shapes, never where things are. Four of the skins are for colour blind eyes, one for each kind. This browser keeps your pick.

For red-green blindness there are two: Red-green, green weak for the most common kind, and Red-green, red weak for eyes that see red as dark. Blue-yellow, blue weak is for eyes that take blue for green. No colour at all is made of dim greys, for eyes that see no colours and are often dazzled by light. In these four a key that records has a ring and a muted one a line through it. While the band shows one skin on every instrument, it is changed on the page of the main board.

> Note: These four were made with a simulation of each kind. Nobody with one of them has tried them yet.

## The player

The Player is the first screen. At the top the title of the tune that plays, then the three voices of the chip live, the list of tunes and, on the right, the settings of the chip and the playlist. The bar at the bottom stays on every screen.

<!-- shot player-screen go=#play size=1440x900 areas caption="The Player screen." -->

### The live view

<!-- tour live area="[data-guide=live]" go=#play -->

The three voices of the SID chip and its filter, as they are at this moment. Nothing here changes the sound, except the speaker beside each voice.

<!-- shot live go=#play size=1440x900 -->

#### The three voices
<!-- step live-lanes target="#lanes" -->
One row for each voice of the chip, in its own colour: cyan, magenta and yellow. On the left the note it plays and its waveform, on the right the wave itself, as on an oscilloscope.

These colours mean the same voice everywhere on the page and on the light of the board: the scopes under Sounds use them too. The bars at the right end of each scope show how loud the voice is.

#### Switch a voice off
<!-- step live-mute target="#lanes .lane .mute" -->
The speaker beside a voice switches it off and on. The tune plays on without it, so that somebody else can play that part. It is remembered for each song of a tune.

The choice goes away with the tune. The voices of the built-in demo always start switched on. In a band, a main board can switch the voices of a tune too, and what it switched is heard again a minute after it has gone.

#### The filter
<!-- step live-filter target="[data-guide=live] .filter" -->
What the filter of the chip does now: low notes on the left, high ones on the right. Below it the type of filter, which voices go through it, the cutoff and the resonance.

The SID has one filter for all three voices. A tune moves it all the time, and the sweeps of the cutoff are much of what C64 music sounds like. The picture follows the chip, so you see a sweep as it happens.

> Note: The sound of the chip, the filter sweeps included, has been heard and tested on the board (2026-12-21).

### Tunes

<!-- tour tunes area="[data-guide=tunes]" icon="[data-guide=tunes] .bar h2" go=#play -->

The list of tunes on this board: find one, play it, add more, and tidy the list.

<!-- shot tunes go=#play size=1440x1000 hide="footer.deck" -->

#### Search
<!-- step tune-search target="#search" -->
Type a few letters of a title, an author or a year. The list shrinks while you type. Empty the field to see all again.

#### Add tunes
<!-- step tune-add target="#add" -->
Choose .sid files from your device, or drop them anywhere on this page. Up to 2000 tunes fit, 11.9 MB in all. A file that is no tune or does not fit in C64 memory is refused, and the page says why.

PSID tunes are what the board is made for. RSID tunes are taken and tried, but many of them need a whole C64 and stay silent. Tunes are kept in the flash of the ESP32, so they stay through power cuts and firmware updates.

<!-- index term="Drop files" -->

#### The list
<!-- step tune-list target="#tunes" -->
Click a title to play it. The columns show author, year, how many songs the file holds, the length, the chip and the TV system it was written for.

A .sid file can hold several songs, such as the music of each level of a game. The list shows the length of the song that starts first, and Song in the bar at the bottom picks another one. Chip says which SID the tune asks for. Clock is PAL, European at 50 pictures a second, or NTSC, American at 60. Each tune plays at its own speed, so there is nothing to set for it.

#### Select tunes
<!-- step tune-pick target="#tunes .c-pick" -->
Tick one or more tunes, and a bar above the list offers Move up, Move down, Rename, Length, Delete and Clear selection. The box in the head ticks all that are shown.

Length is offered for one tune at a time. Rename changes the name of the file, not the title inside it.

#### Length
<!-- step tune-length target="#tunes th.c-length" -->
A .sid file does not say how long it plays. The board finds out by itself, running each tune once without sound in the background. About means that the notes come back but the sound is not quite the same.

The length of a tune that goes round for ever is its intro and one pass. Three dots mean that the turn of the tune has not come yet, and unknown that the board found no length. That happens with about one tune in ten, measured on a PC.

To type a length, tick the tune and press Length. Choose the song and type minutes and seconds, from 0:01 to 60:00. What you type always wins. Leave it empty to go back to what the board worked out. For a song that ran out of time, or at which the board crashed, saving it empty lets the board try once more, for up to 5 minutes of work.

The work waits while you hold a key, for a second after the last key or knob, and while the demo of a sound plays. Stats under Sounds says how many tunes are still to do.

### Sound chip and playlist

<!-- tour chip area="#chip" go=#play -->

Which SID chip plays, how its filter sounds, and what happens at the end of a tune. Sound chip and playlist settings folds this part away.

<!-- shot chip go=#play size=1440x1000 -->

#### Model
<!-- step chip-model target="#chip [data-setting=chip]" show="#chip summary" -->
The 6581 sat in the first C64s and sounds darker and rougher. The 8580 came later and is cleaner and brighter. From tune takes the one each tune asks for.

With From tune a tune that names no chip gets the 6581, and the keyboard plays on the 8580. The drawing of the chip above shows which one is in use.

#### 6581 filter curve
<!-- step chip-curve target="#chip [data-slider=curve]" show="#chip summary" -->
Hardly two 6581 chips filter alike. These are 20 of them, measured. Only heard while the 6581 plays. Try a tune with filter sweeps and go through them.

This setting belongs to the whole board, not to a sound. The curves come from measurements by Antti S. Lankila, as used by the SIDKick-pico project.

#### Louder samples on the 8580
<!-- step chip-digiboost target="#chip .named:has([data-setting=digiboost])" show="#chip summary" -->
Some tunes play recorded drums or speech. A 6581 plays them loud, an 8580 hardly at all. This brings them back on the 8580.

#### Go on to the next tune
<!-- step playlist-next target="#chip label.check:has([data-setting=autonext])" show="#chip summary" -->
On: a tune ends at its length and the next one starts. Off: a tune plays until you stop it.

If a length arrives while a tune is already past it, the pass that plays is finished first.

#### Tunes of unknown length
<!-- step playlist-unknown target="#chip .pair.after" show="#chip summary" -->
For a tune whose length the board did not find, the time after which it goes on, in minutes and seconds. A tune with a known length plays to its end, however long that is.

#### Sort the list
<!-- step playlist-sort target="#sort" show="#chip summary" -->
Puts the whole list in order of title, author, year, length or file name, once. Unknown lengths go last. Move up and Move down change it from there.

### The playback bar

<!-- tour deck area="[data-guide=deck]" -->

The bar at the bottom of every screen plays, stops and steps through the tunes, and sets the volume.

<!-- shot deck go=#play size=1440x900 margin=8 -->

#### Previous, play, stop, next
<!-- step deck-keys target="[data-guide=deck] .buttons" -->
Play starts the tune that is chosen, and the same key pauses and goes on. Stop ends it. The arrows go to the tune before or after in the list.

Pause stops the emulated C64 and its SID where they are, and play goes on from there. A key on a MIDI keyboard stops a tune that plays. Every key here can be mapped to a button of your keyboard, see MIDI.

#### The counter
<!-- step deck-counter target="#counter" -->
Minutes and seconds played, on drums like the counter of a tape deck.

#### Title and time
<!-- step deck-track target="[data-guide=deck] .track" -->
The tune that plays, the time played and its length, such as 1:12 / 4:37, and a bar that fills up. Without a known length there is no bar.

#### Song
<!-- step deck-song target="[data-guide=deck] .songs" -->
A tune with several songs plays the one chosen here. Each song keeps its own length and its own voices that are switched off.

#### Shuffle and repeat
<!-- step deck-modes target="[data-guide=deck] .modes" -->
Shuffle plays the list in a random order. Repeat goes from off to the whole list to one song, and the key shows a 1 for one song.

#### Silent
<!-- step deck-silent target="#silent" -->
Makes the board silent and leaves the volume where it is. Press it again to hear it at the same level.

#### Volume
<!-- step deck-volume target="[data-guide=deck] .volume" -->
The volume of the whole board, from 0 to 255. After power-up it is 180, loud enough for the demo tune on a small speaker.

The volume is set in the sound engine and in the SID itself. At 180 no built-in sound clips, measured on a PC.

## Sounds

Sounds is the synth. On the left a panel with the list of sounds, the filter, the health of the boards and your knobs. In the middle the sound that your keyboard plays, how it is shared out over the three voices, and the editor. At the bottom the keys of a piano to play it with the mouse, a finger or the computer keyboard.

<!-- shot sounds-screen go=#sounds size=1440x900 areas caption="The Sounds screen." -->

### The panel

<!-- tour panel area="#browser" icon="#find-count" go=#sounds -->

The panel on the left has four tabs: the list of sounds, the filter, how both boards are doing, and what the knobs of your keyboard do.

<!-- shot panel go=#sounds size=1440x1000 do="click:#tab-key-sounds" -->

#### Close and open the panel
<!-- step panel-fold target="#browse" -->
Folds the panel away, and Open the panel in the same place brings it back. B on the computer keyboard does both. Nothing you hold or hear stops.

With the panel away the live scopes are larger, the filter joins them as a fourth, and the name of the sound with Previous and Next stays on top while you scroll. The browser remembers whether the panel is open, for wide and for narrow windows apart. On a first visit it is open where it has room, and closed below 1080 pixels.

#### The tabs
<!-- step panel-tabs target="#panel-tabs" show="#browse" -->
Sounds, Filter, Stats and Knobs. The arrow keys go from tab to tab, and the browser remembers the one you had.

#### Search sounds
<!-- step sound-find target="#find" show="#browse|#tab-key-sounds" -->
Finds sounds by name, by kind or by any word of their description. The number beside it says how many are left, and Clear shows all again.

#### Chords, one note, kinds
<!-- step sound-filters target="#tab-sounds .find-row:has(#find-notes)" show="#browse|#tab-key-sounds" -->
All, Chords and One note narrow the list to sounds that play several notes at once or only one. The menu beside it picks a kind, such as Pianos, Basses or Drums.

#### The list of sounds
<!-- step sound-list target="#sound-list" show="#browse|#tab-key-sounds" -->
One line for each sound, with how many notes it plays at once. Click one and your keyboard plays it. Point at it for a card that says what it is like and which keys suit it.

Your own sounds come first, then the 112 built-in ones by kind. The arrow keys move through the list. On a touch screen a tap chooses the sound, and the words of the card show under its name. Previous and Next beside the name of the sound go through what the search has left.

#### Hear a sound
<!-- step sound-demo target="#sound-list .sound .demo" show="#browse|#tab-key-sounds" -->
The play key on a row plays a short phrase with that sound. Your sound and its unsaved changes stay as they are. A second press, any key, or a tune ends it.

The phrase is played by the board itself, so the Wi-Fi does not touch its timing. It uses a slot of its own and puts everything back afterwards. It also ends when the page that started it closes.

#### Filter
<!-- step panel-filter target="#pad-box" show="#browse|#tab-key-filter" -->
Two curves: as set, where Cutoff and Resonance stand, and now, the filter of the chip at this moment. Drag the orange point sideways for the cutoff and up for the resonance, or use the arrow keys.

The sliders under the picture are the same ones as in the Filter box of the editor, and moving one moves the other. The 6581 filter curve below them belongs to the whole board and not to the sound. While nothing sounds there is only the curve as set.

<!-- index term="Cutoff" -->

#### Stats
<!-- step panel-stats target="#tab-stats" show="#browse|#tab-key-stats" -->
How both boards are doing, with what is wrong on top: load, gaps in the sound, the link between the boards, memory, chip temperatures, and what the chips are.

A filled lamp is good, a hollow one is worth a look. A value that a board does not measure has no row, so an older sound board shows fewer. The temperatures are those inside the chips, warmer than the room. The one of the ESP32 is good to 1 degree, says Espressif. The one of the sound board can be several degrees off. From 80 degrees Celsius the page calls it hot.

Audio load is the part of its time that the sound board needs to make the sound. Measured at 150 MHz with no gap in the sound: the demo tune 31% on average and 54% at worst, three-note chords of the poly synths 27 to 31%, and 22 tunes of the owner 76% at most. Up to 6 ms of sound are made ahead of time, so a moment above 100% does no harm by itself.

#### Knobs
<!-- step panel-knobs target="#tab-knobs" show="#browse|#tab-key-knobs" -->
Everything the knobs of your keyboard do, with the value each one has now. A row lights up when you move its knob, which is also how to find out which knob is which.

Click a row to see the control it moves. The wheel, the pedal and the pressure have no control on the page, so they are changed here. The profile in use is chosen at the top.

> Not tried on a board: The Filter and Knobs tabs have not been tried with a real knob yet.

### The sound that plays

<!-- tour sound area="[data-guide=sound]" icon="#p-file" go=#sounds -->

The name of the sound that your keyboard plays, and what you can do with it: keep your changes, make a new sound, or pass it on as a file.

<!-- shot sound go=#sounds size=1440x900 -->

#### Previous and next
<!-- step sound-step target="[data-guide=sound] .patch-pick" -->
The arrows go to the sound before or after in the list. Below the name its kind, whether it is built in or yours, and whether it has unsaved changes.

#### Save
<!-- step sound-save target="#p-save" -->
Save puts your changes into the sound that is loaded. A built-in sound cannot change, so Save asks for a name and makes one of your own. Save as and Duplicate always make a new one.

Duplicate only suggests the name. Rename and Delete work on your own sounds.

#### Undo changes
<!-- step sound-undo target="#p-undo" -->
Goes back to the sound as it was saved, whatever you changed since.

#### Export and import
<!-- step sound-files target="#p-export" -->
Export saves the sound as a file on your device. Import reads such a file back as a sound of your own.

### What the keyboard plays

<!-- tour play-how area="[data-guide=play-how]" go=#sounds -->

One sound over the whole keyboard, or three sounds at once, split by key or by MIDI channel.

<!-- shot play-how go=#sounds size=1440x900 -->

#### Keyboard plays
<!-- step setup-mode target="#setup-mode" -->
One sound uses all 3 voices of the chip. Split by key puts a sound on the low, the middle and the high keys. By MIDI channel gives each sound a channel of its own, for a sequencer or pads.

With three sounds each one has one voice, and so plays one note at a time. With a split, Part 2 from and Part 3 from set the keys where the parts change. By MIDI channel, each part has its channel and a transpose. Tabs for the three parts choose the one the editor shows, and This part plays switches one off.

#### The parts
<!-- step setup-parts target="#part-tabs" optional -->
With three sounds, one tab for each part. The editor below shows the part that is chosen, and This part plays switches a part off.

### Notes and voices

<!-- tour voices area="[data-guide=voices]" go=#sounds -->

The SID has three voices. This part says how many notes the sound plays at once and why, and shows the three voices live.

<!-- shot voices go=#sounds size=1440x900 -->

#### How many notes
<!-- step poly-notes target="#poly-notes" -->
In plain words, how many notes you can play at once with this sound, and the reason below.

A sound with 1 voice in each note plays chords of up to 3 notes. One with 2 or 3 voices in each note sounds fuller, and plays one note at a time. With more notes than voices the oldest one ends.

#### Voices in each note
<!-- step poly-each target="#poly-each" -->
With 1, you can play chords of 3 notes. With 2 or 3, oscillators 2 and 3 join each note for a fuller tone, and you play one note at a time. Hold a key and switch between 1 and 3.

#### Voices this sound may take
<!-- step poly-voices target="#setup-voices" -->
Fewer than 3 means fewer notes at once, or a thinner tone. Set 1 to hear what the sound is like as one of three sounds, where each has a single voice.

#### The three voices, live
<!-- step sound-scopes target="[data-guide=voices] .scopes" -->
The same live view as on the Player, for the sound you play. A demo of a sound shows here what it plays, and Stop the demo ends it.

The speaker beside each scope switches that voice off, as on the Player.

### The editor

<!-- tour editor area="#editor" go=#sounds -->

Everything a sound is made of: three oscillators, the filter, how hard or soft keys play, vibrato, glide, arpeggio and the attack table. Each change is heard at once.

<!-- shot editor go=#sounds size=1440x2000 clip="#editor" hide="#keys, footer.deck" -->

#### Oscillators
<!-- step edit-osc target="#editor .osc1" -->
Each oscillator has a waveform, a pulse width, an envelope of attack, decay, sustain and release, a pitch and a detune, and Through the filter. Oscillator 1 always plays.

Oscillators 2 and 3 join a note only with 2 or 3 voices in each note. Triangle is soft and round, saw bright and buzzy, noise is for drums and wind, and pulse goes from full to thin with the pulse width. Ring modulation and hard sync need two oscillators in a note, so they too only work with 2 or 3 voices in each note.

#### The pictures
<!-- step edit-picture target="#editor .osc1 canvas" -->
Drawn from the settings, so they stand still: the shape of one wave, and the loudness of a note over time. The live scopes above show what the chip really plays.

#### Filter
<!-- step edit-filter target="#editor .filter-group" -->
The type of filter, cutoff, resonance, an envelope that moves the cutoff with each note, a sweep, and Follow the keys. It only works on oscillators with Through the filter on.

When you hold several keys, the newest one decides how the filter moves. The same cutoff sounds different on a 6581 and an 8580, and on a 6581 it also depends on the filter curve.

#### Playing hard or soft
<!-- step edit-velocity target="#editor .group:has(#f-velocity_loudness)" -->
How much a key that is struck softly is quieter and darker. At 0 every key sounds the same, like on a C64. The keys of this page always play at the same strength.

Piano, bass, guitar and the like come with these on, the classic C64 sounds with them off. Try them on a MIDI keyboard.

#### Vibrato and glide
<!-- step edit-vibrato target="#editor .group:has(#f-vibrato_depth)" -->
Vibrato wobbles the pitch, after a delay if you like. Glide slides from one note to the next. A sound that plays one note at a time slides only while the keys overlap.

#### Arpeggio
<!-- step edit-arp target="#editor .group:has(#f-arp_pattern)" -->
One key plays the notes of a chord one after the other. Fast, they melt into a chord. C64 tunes got whole chords out of one voice this way.

#### Attack table
<!-- step edit-steps target="#editor .group:has(#f-attack_steps)" -->
Up to 8 short steps at the start of each note, each with its own waveform and pitch for oscillator 1. A step of noise, 8 ms long, gives the click of a pick.

#### Help beside a setting
<!-- step edit-help target="#editor .info" -->
The i in a circle explains what is beside it: what you hear and when you would use it, often with one thing to try. Point at it, or click or tap to keep it open.

Every setting of the editor has such a text or is covered by the one next to it. The texts are checked against the sound engine.

### The keys

<!-- tour keys area="#keys" icon="#keys-fold" go=#sounds -->

A piano at the bottom of Sounds, for the mouse, a finger or the keys of the computer.

<!-- shot keys go=#sounds size=1440x900 clip="#keys" -->

#### Piano
<!-- step keys-piano target="#piano" -->
Press a key with the mouse or a finger, or slide over them. The keys A to L of the computer play the white keys shown on them, the row above the black ones.

A key on this page always plays at the same strength. All keys end when the window loses the focus, so none hangs.

#### Lower and higher
<!-- step keys-octave target="#keys .keys-tools" -->
Moves the keys one octave down or up. The range in between says which notes they reach.

#### Hide keys
<!-- step keys-hide target="#keys-fold" -->
Folds the piano away, for more room on a small screen, and brings it back.

## MIDI and knobs

A USB MIDI keyboard plugs into the port marked USB of the ESP32, with an OTG adapter. It plays the sound chosen under Sounds, and a key stops a tune that plays. Out of the box the pitch bend wheel bends by up to 2 semitones, the modulation wheel and aftertouch give vibrato, the pedal holds notes, and controllers 7, 74 and 71 set loudness, brightness and resonance.

> Careful: Most ESP32-S3 boards give no 5 V on the port marked USB until a pad on the back is bridged. Read the wiring page of the project before you solder.

> Note: One class compliant keyboard at a time, plugged in directly. Hubs are not supported, and a keyboard with a hub built in may not be named.

<!-- shot midi-screen go=#midi size=1440x900 areas caption="The MIDI screen." -->

### Keyboard and profile

<!-- tour keyboard area="[data-guide=keyboard]" go=#midi -->

Which keyboard is plugged in, and its profile: what its knobs do, its sounds, split, channel and transpose.

<!-- shot keyboard go=#midi size=1440x900 clip="#midi-screen .device" margin=200 -->

#### The keyboard
<!-- step midi-device target="#midi-title" -->
The name of the keyboard in the USB port, or No keyboard connected. The line below says what to do when it does not show up.

A keyboard that lights up but is not named may sit behind a hub. One that stays dark gets no power from the port, see the box above.

#### Profile
<!-- step midi-profile target="#profile" -->
Each keyboard gets a profile of its own, which saves itself and comes back when it is plugged in. You can keep several for one keyboard and switch between them here.

A keyboard the board has not seen starts with the standard profile. There is room for 32. After that a new keyboard takes the place of the profile that was used longest ago. If a profile cannot be saved, because the storage is full or damaged, this screen says so until it can. Deleting some tunes makes room, and the board saves it by itself.

#### Rename, copy, export
<!-- step midi-profile-do target="[data-guide=keyboard] .pair:has([data-profile])" -->
Rename, Duplicate, Copy to another keyboard, Reset to the standard one, Delete, and Export and Import as a file for somebody with the same model.

In a file from another board, a button that picks one of their own sounds goes by the name of that sound. If you have none of that name, the list says so, and the button works once you save one and use the profile again.

### Knobs, buttons and pads

<!-- tour maps area="[data-guide=maps]" go=#midi -->

What the knobs, sliders, buttons and pads of your keyboard do. Almost everything on the page can be given to one of them.

<!-- shot maps go=#midi size=1440x900 -->

#### The small knob
<!-- step map-mark target="[data-guide=deck] .volume .map-key" -->
This mark sits beside every control that a knob can move. Click it, then turn a knob or press a button of your keyboard. That is all: the control follows it from then on.

The window that opens also sets the lowest and highest value, turns it backwards, says whether the sound may jump when you first touch the knob, takes another knob, or removes it. For aftertouch, press a key and lean on it. Escape or Cancel ends the waiting, and after a minute it ends by itself.

A mapped control then shows the name of its knob, lit: C21 is controller 21, A2 a pad or key by its note, Touch is aftertouch, Bend the pitch bend wheel. A dashed mark waits until you turn the knob past the value that is set now, so nothing jumps. One knob can do up to 8 things.

> Not tried on a board: Mapping has been tried with a real keyboard on the board, but not yet with a real knob on the Filter and Knobs tabs.

#### The list
<!-- step map-list target="#maps" -->
Everything your keyboard does, up to 64 of them, with all that can be set by hand: the channel, and for a button whether it switches or works only while held.

The list marks a knob that waits after a change of sound, until it passes the value that is set now. The waiting can be turned off for each knob. When every part has its own MIDI channel, a knob works on the part that plays on its channel. A knob on a channel that no part plays on works on all parts.

#### Add by hand
<!-- step map-add target="#map-add" -->
Adds a line to the list by hand, for a knob you cannot turn right now.

### Playing

<!-- tour playing area="[data-guide=playing]" go=#midi -->

What the keyboard listens to, where it plays, and what it sends.

<!-- shot playing go=#midi size=1440x900 -->

#### Listen to
<!-- step midi-channel target="#midichannel" -->
The MIDI channel the board listens to, or all of them.

#### Transpose and octave
<!-- step midi-transpose target="[data-guide=playing] [data-slider=transpose]" -->
Moves every key by semitones. Octave down and Octave up move it by 12. Both are kept in the profile of the keyboard.

#### Stop all sound
<!-- step midi-panic target="#panic" -->
Ends every note at once, for a note that hangs.

#### Incoming
<!-- step midi-incoming target="[data-guide=playing] .bar:has(#monitor-clear)" -->
Every message from the keyboard, newest first. Lean on a key: if no Pressure shows up, your keyboard sends no aftertouch, or it has to be switched on in the keyboard.

Program change picks a sound by its place in the list, counted from 0: 0 to 111 are the built-in ones, and your own start at 112. MIDI stops at 127, so a program change reaches your first 16 sounds only. Built-in sounds that a later version adds take the numbers after the old ones, and your own then move up.

## Settings

Wi-Fi, the band, the sound board, the light, the storage and firmware updates.

<!-- shot settings-screen go=#settings size=1440x900 areas caption="The Settings screen." -->

### Wi-Fi

<!-- tour wifi area="#settings-screen .columns > div:first-child" icon="#wifi-title" go=#settings -->

Which network the board is on, and how to join another one.

<!-- shot wifi go=#settings size=1440x900 -->

#### Now
<!-- step wifi-now target="#wifi-now" -->
The network the board is on, and its address there.

The board tries a home Wi-Fi that went away every minute while nobody is on its own network, and every 5 minutes while devices are on it but no page is open. A try takes up to 20 seconds and can throw devices off the board's own network for a moment.

#### Look for networks
<!-- step wifi-scan target="#wifi-scan" -->
Lists the networks in range. Choose one, type its password and press Join. The board only sees 2.4 GHz networks, and leaves out those it cannot join.

Networks with WEP or with a user name, such as company networks, are left out.

> Careful: The password of your Wi-Fi goes through the air unencrypted while you type it on the board's own network, because that network is open. Somebody nearby who records it at that moment has it.

#### Forget this network
<!-- step wifi-forget target="#wifi-forget" -->
The board leaves the network and goes back to its own. Join that one to reach this page again.

### Band

<!-- tour band area="#band-part" go=#settings -->

Solo, or in a band with a main board that plays this instrument by radio.

<!-- shot band go=#settings size=1440x900 -->

#### This instrument plays
<!-- step band-mode target="#band-part fieldset" -->
Solo: by itself, with its own network or your Wi-Fi. In a band: a main board plays it by radio, and everything here goes on working. The switch moves by itself when a main board adds it.

#### In the band now
<!-- step band-now target="#band-now" -->
Whether a main board plays this instrument now, and which one.

#### Look for main boards
<!-- step band-look target="#band-look" optional -->
The other way into a band: lists the main boards in range. Choose yours, then press Add to the band on the page of the main board.

#### Leave this band
<!-- step band-forget target="#band-forget" optional -->
Takes this instrument out of the band. It goes back to Solo, to its own network or to your Wi-Fi, and is free at once.

### Assistance

<!-- tour assist area="#assist" go=#settings -->

For whoever uses this page with a screen reader or with the keys alone. Each browser remembers its own.

<!-- shot assist go=#settings size=1440x1000 hide=".deck" -->

#### Spoken messages
<!-- step assist-spoken target="#assist [data-assist=spoken]" -->
What a screen reader is told: results and who joins or leaves, or results only. Errors and a lost connection are always said.

#### Letters play notes
<!-- step assist-letters target="#assist [data-assist=letters]" -->
From anywhere on the page, or only in the piano: after a click on it, or once Tab has reached it. B, which folds the list of sounds away, does the same.

#### Fewer stops for Tab
<!-- step assist-tabs target="#assist [data-assist=tabs]" -->
Tab then leaves out the small knobs, the i in a circle and the guide marks. On a control, Shift and F1 reads its help, Shift and F2 maps a knob to it. All guides are behind Guide at the top.

### The board

<!-- tour board area="#settings-screen .columns > div:last-child" go=#settings -->

The sound board, the light, the storage and the firmware.

<!-- shot board go=#settings size=1440x1000 -->

#### Sound module
<!-- step board-module target="#module-facts" -->
What the sound board says about itself: its firmware, its load, missed audio blocks, dropped MIDI messages, the slowest key, and how many messages on the wire between the boards were damaged or unanswered.

If both counts rise, look for a loose wire between the boards.

#### Light on the board
<!-- step board-light target="#settings-screen [data-slider=light]" -->
The light of the ESP32 shows what plays: green, blue and amber for the three voices, dim blue while nothing plays, red when something is wrong. 0 is off, 25 is dim, 100 is full.

Red for 3 seconds means a tune that would not play, a sound board that stopped answering, or sound that is off.

#### Storage
<!-- step board-storage target="#storage-text" -->
How much of the room for tunes is used, and how many tunes there are.

#### Install an update
<!-- step board-update target="#update" -->
Choose a firmware file built for this board. The board installs it and starts again with it. Tunes, sounds and settings stay.

> Careful: Anyone on the same network can install firmware. While the board's own network is on, that is anyone nearby, and such firmware could read the Wi-Fi password saved on the board.

## With a screen reader or the keyboard alone

Every control has a name that says what it does and for what, headings lead to the parts of a page, and the focus stays where you work. High contrast, under Skin at the top, has the strongest contrast. Zoomed in up to 400 %, nothing has to be moved sideways, and the bars that otherwise stay in sight scroll along.

> Note: Checked with real key presses and with what the browser hands to a screen reader. Nobody has worked with it through NVDA, JAWS, Narrator, VoiceOver or TalkBack yet. If something is in your way there, please open an issue.

### Keys

| Key | What it does |
|---|---|
| Tab, Shift and Tab | to the next control and back |
| Space or Enter | presses a key, Space ticks a box |
| Arrow keys | move a fader and choose in a list. A fader says its value by itself |
| Escape | closes a sheet, a help text, a guide or the window of a knob, and brings you back to where you were |
| A to L | play the white keys of the piano, the row above the black ones. With a screen reader, go to the piano with Tab first |
| B, on Sounds | folds the list of sounds away and brings it back |

### How to

- Choose a sound: on Sounds, type into Search sounds, go to the list with the arrow down and press Enter. The name is said once.
- Set the filter: with the faders for cutoff and resonance. The picture with the point to drag shows the same and is left out.
- Map a knob: press the small knob beside a control and turn yours. The page says which one it was.
- Read the help: press the i beside a setting. Reaching it with Tab says only its name.
- Take a guide: Guide at the top lists them. Each step is read out, Enter goes on and Escape ends it.

### What is said and what is not

Said once: the tune that you started, what was saved, loaded, deleted or mapped, errors, that a key has stopped the tune, that the connection is lost for 5 seconds and that it is back, what has come of joining a Wi-Fi.

Never said: the counter, the time of a tune, the live view, the load, and a setting while you turn a knob. You hear that.

### Settings for it

Under Settings, Assistance, and each browser remembers its own:

- Spoken messages: Results only leaves out that a keyboard was plugged in or pulled out.
- Letters play notes: Only in the piano, if a letter that belongs to your screen reader or to voice control sets off a note.
- Fewer stops for Tab: about half as many stops on Sounds. On a control, Shift and F1 reads its help, Shift and F2 maps a knob to it.

## In a band

A main board can play this instrument by radio, beside whoever plays it here. Notes, knobs and the beat go from board to board by ESP-NOW, a quick radio for short messages. Web pages and updates go over the Wi-Fi of the main board.

### Into the band

- Switch this instrument on and open the Live page of the main board. It finds the instrument by itself within a few seconds, or at once with Scan now.
- Press Add to the band there. Nothing has to be set here: the switch under Settings moves to In a band by itself.
- Always connect this instrument, on its card on the main board, brings it back after every power-up. Off, it stays only until either board restarts.
- Remove from the band, on the main board, or Leave this band here, puts it back on Solo.

On the network of the main board this instrument answers to a name of its own, such as `quantumsid-12ab.local`, since several instruments can be there. The Open its page link on the main board leads to it.

### Playing together

- The keyboard here and the one at the main board each have their own keys, pedal, wheels and pressure, so two people can play at once.
- Where the sound has one value for both, such as the volume, the one who moved it last sets it. Who leaves puts back only what he moved last.
- A SID still has 3 voices for everybody. With more notes than that the oldest one ends.
- The main board sees 253 settings of this board and can put a knob on each: the volume, Silent, the voices of the tune, the chip, and everything in the editor.

> Not tried on a board: Two boards have played together on the bench: a keyboard at the main board played this SID by radio, with none of about 1,000 messages lost. A knob of the keyboard at the main board has been mapped on this page. What the radio does when the connection really drops has not been tried, and the 253 settings are on the boards but not tried one by one.

### When the main board is gone

- When the radio is quiet for 0.3 s, the keys that came by radio end, so no note hangs.
- When this board has not heard the main board for 10 s, it opens its own network again and works alone. It goes back by itself, but not while anything sounds here.
- After a power-up it looks for its own main board for 15 s. If that is not there, any main board may add it until its own is back.

## Troubleshooting

<!-- index term="Troubleshooting" -->

| What you see | What to do |
|---|---|
| No network to join | Look at the console of the ESP32 over the port marked COM or UART. No text at all means the cable is in the wrong port, or it only charges. |
| The page does not open by itself | Open `http://192.168.4.1`. If that fails too, switch off mobile data for the moment, the phone may be using that. |
| Android only says no internet access | Its Private DNS setting with a fixed provider keeps it from asking the board. Open `http://192.168.4.1`, or set Private DNS to automatic. |
| The page stops answering at 192.168.4.1 | Your router may use 192.168.4.x too. Give it another range, such as 192.168.1.x. |
| quantumsid.local does not open | Some Android phones and company PCs do not look up such names. Use the address shown on the page and on the console. |
| Open this board by its address or as quantumsid.local | The page was opened under another name. This keeps other web sites from reaching the board through your browser. |
| Your Wi-Fi is not in the list | The board only sees 2.4 GHz. Networks with WEP or with a user name are left out. |
| No module | Check the wires from GP0 to 16, GP1 to 17 and ground, and the USB power of the sound board. |
| Module does not match | The two boards run firmware of different versions. Flash both from the same one. |
| Module sound off | The sound board gave up on starting its sound. Unplug it and plug it in again. |
| The keyboard stays dark | The port gives no 5 V. See the wiring page before you bridge the pad. |
| The keyboard lights up but is not named | It may sit behind a hub, or have one built in. Hubs are not supported. |
| A tune stays silent | It may be an RSID tune that needs a whole C64. |
| A note hangs | Stop all sound under MIDI. |
| The tune storage cannot be read | The board never erases tunes on its own. The page offers to do it. |
| Tunes are gone after flashing | The partition table changed. See the warning in `partitions.csv`. |

## Facts and figures

| | |
|---|---|
| Sound | One emulated SID, 6581 or 8580, three voices and the filter, reSID 0.16 as changed for SIDKick-pico |
| Filter curves of the 6581 | 20, measured |
| Audio | 44.1 kHz, 16 bits, the same on both channels, into a MAX98357A |
| Tunes | Up to 2000, 11.9 MB, PSID; RSID tried |
| Sounds | 112 built in, plus your own |
| Notes at once | 3 with 1 voice in each note |
| Profiles | 32 keyboards |
| Knobs | 64 in a profile, up to 8 jobs for one knob |
| Volume after power-up | 180 of 255 |
| Clock of the sound board | 150 MHz, the stock speed |
| Load, measured | Demo tune 31% on average, 54% at worst; 22 tunes 76% at most |
| Chip temperatures, measured | 36 degrees Celsius in the sound board, 45 in the ESP32 |

The firmware and the pages are free software under the GNU GPL version 3 or later. The hardware is open under CERN-OHL-S-2.0. The SID emulation is reSID 0.16 by Dag Lem, as changed for SIDKick-pico by Carsten Dachsbacher, and its 6581 filter curves are derived from measurements by Antti S. Lankila.
