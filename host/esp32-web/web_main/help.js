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

  // Units
  'choose': ['Who your keyboard plays', 'Your keyboard plays one unit at a time. Press the number of another one, and the next key you press is for that one. Keys you still hold are let go on the old one, so nothing hangs.', 'Put a pad on the number of each unit, with the small knob beside it.'],
  'found': ['Wants to join', 'A unit that is set to In a band and has chosen this board. Add it and it gets the next free number, which it keeps. Until then this board does not play it.'],
  'volume': ['Volume and mute', 'Turns the whole unit up or down. It is the same volume as on the page of that unit. Muted, the unit goes silent but plays on. Press Mute again and it is back, in the middle of the song.'],
  'voices': ['The three voices of the tune', 'A SID tune is played by three voices. Switch one off and play its part yourself on another unit. The unit remembers it with the tune.', 'Find the one with the melody, switch it off and take over.'],
  'unit_settings': ['Settings of the unit', 'What the unit offers to the main board. A knob mapped here moves it whichever unit your keyboard plays.', 'Map the filter of the SID, then play the drums.'],

  // Knobs
  'knobs': ['Knobs that stay put', 'A knob in this list always does the same, whichever unit your keyboard plays. One that is not here goes to the chosen unit, and does there what is set on that unit for this keyboard. A knob belongs to its unit and waits for it, also when you forget the unit and add it again.'],

  // Settings
  'light': ['Light on the board', 'Dim blue while nothing happens, with a small flash on each beat while the clock runs. A key you play lights up in the colour of its unit: amber for the SID, green for samples, blue for a synth. White means that a key came in and nobody is there to play it. Red means that the radio did not start.', 'Turn it down to 0 and it stays off.'],
  'stat_lost': ['Lost messages', 'Messages that did not reach the unit. The next one repairs a lost key, so a few do not matter. Many mean that the unit is too far away or something is in between.'],
  'stat_delay': ['Delay by radio', 'The time one message takes to the unit, measured four times a second. From your key to the sound is longer, because the unit has to make the sound first.'],
  'stat_heat': ['Chip temperature', 'Inside the chip, so it is warmer than the room. 80 degrees Celsius is hot.'],
  'stat_cores': ['Load of the cores', 'The chip has two processors. One does the page and the Wi-Fi, the other your keyboard.'],
};

// Settings that are covered by the text of another one. There are none here
const PLAIN = {};
