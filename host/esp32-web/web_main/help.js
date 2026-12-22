/*
 * help.js
 * Description: every help text on the page of the main board
 * Status: complete
 * Required: base.js, which shows them
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Write for a musician: what it does when you use it, and when you would. One to three short
 * sentences. Keep one entry on each line and its name first: main_board/tests/run.py reads
 * them, and fails if an i on the page has no text or a text has no i.
 */
'use strict';

// name: [title, text, one thing to try]
const HELP = {
  // The clock
  'bars': ['Bar and beat', 'Where the band is. Run starts at bar 1. The first beat of each bar lights up brighter.'],
  'tempo': ['Tempo', 'Beats in a minute, for the whole band. You can change it while it runs, and no beat is lost. A SID tune has a speed of its own and does not follow it.', 'Tap in time with a tune that plays.'],
  'beats': ['Beats in a bar', '4 for most songs, 3 for a waltz. It can only change while the clock stands still, because the bars are counted from the start.'],

  // Instruments
  'choose': ['Who your keyboard plays', 'Your keyboard plays one instrument at a time, as if it was plugged into that one: keys, pedal, wheels and its knobs. Press Play this on another one, and the next key you press is for that one. Keys you still hold are let go on the old one, so nothing hangs.', 'Put a pad on Play this of each instrument, with the small knob beside it.'],
  'nearby': ['Instruments nearby', 'What is switched on and plays in no band. Add one and it joins within a few seconds, with nothing to do on the instrument. With this board on your home Wi-Fi it can take up to a minute until one shows up, and Scan now cannot speed that up.'],
  'always': ['Always connect this instrument', 'On: it comes back into the band by itself whenever it and this board are switched on, in any order. Off: it stays only until one of the two is switched off, and then waits under Instruments nearby. Its place, name and knobs are kept.', 'Switch it off for an instrument that is only here for tonight.'],
  'shares': ['The band uses the keyboard plugged into it', 'On: a keyboard or pads in the USB port of this instrument still play it, and the band has them too, under Keyboards and pads, for loops and to play other instruments. Off: they play this instrument only, and nothing of them goes to the band. The same switch is on the page of the instrument, and the last change on either counts.', 'Switch it off for a second player who only wants to play this one.'],
  'found': ['Wants to join', 'Somebody has chosen this band on the page of that instrument. Add it and it gets the next free number, which it keeps. Until then this board does not play it.'],
  'volume': ['Volume and mute', 'Turns the whole instrument up or down. It is the same volume as on its own page. Muted, it goes silent but plays on. Press Mute again and it is back, in the middle of the song.'],
  'tunes': ['The tunes on an instrument', 'Click one and it plays from its start. A length is shown once the instrument has worked it out or somebody typed it there. The list comes from the instrument itself, and tunes are put on it on its own page.', 'Next tune, Previous tune and Next song are under Settings of the instrument. There a pad or a button of your keyboard can do them.'],
  'tunesongs': ['Songs of a tune', 'Some files hold several songs, often the music of each level of a game. Under the tune that plays there is a key for each, and the one that plays is lit. Press another and it plays from its start.'],
  'voices': ['The three voices of the tune', 'A SID tune is played by three voices. Switch one off and play its part yourself on another instrument. The SID remembers it with the tune.', 'Find the one with the melody, switch it off and take over.'],
  'devices': ['Keyboards and pads', 'The MIDI devices on the USB of this board and of the instruments. Keys on this board play the instrument you choose with Play this, keys on an instrument play that instrument, unless you give them another one. Split the keys to play two instruments from one keyboard, and add an instrument to a part to play both at once, or the same one twice an octave apart. Transpose moves the notes in semitones. Knobs, pads and buttons go from the first device only, to the instrument you play.', 'Split at C4: the bass below, the SID above.'],
  'setups': ['Setups', 'What every keyboard and pad plays, kept on this board as a text file, one for each gig or song. Switch between them here. What you change under Keyboards and pads goes into the one in use. Lines the board cannot run yet stay in the file and are listed below with the reason.', 'Download one, change it in a text editor and load it again.'],
  'unit_settings': ['Settings of the instrument', 'What the instrument offers to the main board. A knob mapped here moves it whichever instrument your keyboard plays.', 'Map the filter of the SID, then play the drums.'],

  // Knobs
  'knobs': ['Knobs that stay put', 'A knob in this list always does the same, whichever instrument your keyboard plays. One that is not here goes to the instrument you play, and does what is set up on the page of that instrument for this keyboard. A knob belongs to its instrument and waits for it, also when you remove the instrument and add it again.'],

  // Settings
  'light': ['Light on the board', 'Dim blue while nothing happens, with a small flash on each beat while the clock runs. A key you play lights up in the colour of its instrument: amber for the SID, green for drums, blue for a synth. White means that a key came in and nobody is there to play it. Red means that the radio did not start.', 'Turn it down to 0 and it stays off.'],
  'stat_lost': ['Lost messages', 'Messages that did not reach the instrument. The next one repairs a lost key, so a few do not matter. Many mean that the instrument is too far away or something is in between.'],
  'stat_delay': ['Delay by radio', 'The time one message takes to the instrument, measured four times a second. From your key to the sound is longer, because the instrument has to make the sound first.'],
  'stat_drops': ['Drops', 'How often the main board heard nothing from the instrument for a second or longer, since the main board started, and the longest time. The instrument comes back by itself, with its settings and the keys you hold. Switching it off counts as a drop, but only drops shorter than 5 s count for the longest one.'],
  'stat_restarts': ['Radio started again', 'The part of the radio that carries the keys took nothing any more, so the main board has started it again by itself. The Wi-Fi goes on. If it happens more than once, please tell the project.'],
  'stat_heat': ['Chip temperature', 'Inside the chip, so it is warmer than the room. 80 degrees Celsius is hot.'],
  'stat_cores': ['Load of the cores', 'The chip has two processors. One does the page and the Wi-Fi, the other your keyboard.'],
};

// Settings that are covered by the text of another one. There are none here
const PLAIN = {};
