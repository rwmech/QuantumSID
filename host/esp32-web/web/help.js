/*
 * help.js
 * Description: every help text of the web page, and one line about each built-in sound
 * Status: complete
 * Required: app.js, which shows them
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Write for a musician who has never programmed a C64: what you hear when you turn it up or
 * down, and when you would. One to three short sentences. Check every claim in engine/synth.cpp.
 * Keep one entry on each line and its name first: tests/help_test.cpp reads this file, and
 * fails if a setting or a built-in sound has nothing here.
 */
'use strict';

// name: [title, text, one thing to try]
// The settings of a sound go by their key in common/qsid_instrument.cpp. osc_ and step_ stand
// for all three oscillators and all eight steps, and osc1_ is for the first one alone.
const HELP = {
  // Settings
  'band': ['Solo or in a band', 'In a band a main board plays this instrument by radio. Everything here goes on working: your own keyboard, the tunes and this page, all at the same time. It is then on the network of the main board and not on your Wi-Fi. When the main board is away, it opens its own network again. On Solo a main board nearby can add it on its page, and this switch then moves by itself.'],
  'bandkeys': ['The band uses the keyboard here', 'On: once the main board asks for it, what a keyboard in the USB port of this instrument plays goes to the band as well, and it still plays here. Off: it plays this instrument only, and nothing of it goes to the band. A main board can set it as well, and the last change counts.'],

  // Near the top of Sounds
  'setups': ['What the keyboard plays', 'One sound uses all 3 voices of the chip. Split by key puts another sound on the low, the middle and the high keys. By MIDI channel gives each sound a channel of its own, for a sequencer or for pads. With three sounds each plays one note at a time.'],
  'save': ['Save, Save as and Duplicate', 'Save puts your changes into the sound that is loaded. A built-in sound cannot change, so Save asks for a name and makes one of your own. Save as and Duplicate always make a new one from what you hear now and leave the old one alone. Duplicate only suggests the name.'],
  'mode': ['Voices in each note', 'The SID has 3 voices to share out. With 1 in each note you can play chords of 3 notes. With 2 or 3, oscillators 2 and 3 join in for a fuller tone, but then you play one note at a time.', 'Hold one key and switch between 1 and 3.'],
  'voices': ['Voices this sound may take', 'Fewer than 3 means fewer notes at once, or a thinner tone. Set it to 1 to hear what a sound will be like as one of three sounds, where each has a single voice.'],

  // Oscillators
  'osc_wave': ['Waveform', 'The raw tone. Triangle is soft and round, saw bright and buzzy, noise is for drums and wind. Pulse goes from full to thin with the pulse width. The combined ones are hollow and rough.', 'Hold a key and go through the list.'],
  'osc_pulse_width': ['Pulse width', 'Only heard with a waveform that has pulse in it. 50% is full and hollow. Towards either end it gets thin and nasal.', 'Move it slowly while you hold a low key.'],
  'osc_pwm_depth': ['Pulse width sweep', 'Moves the pulse width to and fro by itself, so a single voice sounds wide and alive. The rate below is how fast. It needs a waveform with pulse in it.', '45% at 0.6 Hz for strings.'],
  'osc_envelope': ['Attack, decay and release', 'How the loudness of a note moves. Attack is the time to reach full level, decay the time to fall to the sustain level, release how long it rings after you let go.', 'Attack of 250 ms or more for a pad, 2 ms for a piano.'],
  'osc_sustain': ['Sustain level', 'How loud the note stays while you hold the key. At 0 it dies away although you hold it, like a piano or a drum. At 15 it stays at full level, like an organ.'],
  'osc_cents': ['Detune', 'Moves the pitch of this oscillator by cents, hundredths of a semitone. Two oscillators that are a little apart beat against each other and sound wide. With 1 voice in each note it only puts you out of tune.', '8 on one oscillator and -8 on another.'],
  'osc_filter': ['Through the filter', 'Sends this oscillator through the filter below. While it is off, nothing you do in the filter changes this oscillator.'],
  'osc_ring': ['Ring modulation', 'Clangy, metallic tones, from the pitch of the oscillator before this one. Only heard with Triangle or Pulse + triangle, and with 2 or 3 voices in each note.', 'Pitch 7 or 19 on one of the two.'],
  'osc1_ring': ['Ring modulation', 'Clangy, metallic tones. Oscillator 1 takes them from the pitch of oscillator 3, so this needs 3 voices in each note. Only heard with Triangle or Pulse + triangle.', 'Waveform Triangle here, pitch 17 on oscillator 3.'],
  'osc_sync': ['Hard sync', 'Makes this oscillator start over each time the one before it does. That gives a hard, tearing tone, strongest when this one is pitched higher. It needs 2 or 3 voices in each note.', 'Saw, and turn up the pitch of this oscillator.'],
  'osc1_sync': ['Hard sync', 'Makes oscillator 1 start over each time oscillator 3 does, for a hard, tearing tone. It needs 3 voices in each note. Oscillator 3 may be silent and still does its part.', 'Load Sync Lead to hear it.'],

  // Filter
  'Filter': ['The filter', 'The SID has one filter for all its voices. It works only on oscillators that have Through the filter switched on. When you hold several keys, the newest one decides how it moves.'],
  'filter_picture': ['The two curves', 'What gets through the filter, low notes left and high ones right. The bright curve, now, is the filter of the chip at this moment, with all that the note, the sweep and your keyboard do to it. The other one, as set, is where Cutoff and Resonance stand. The orange point belongs to that one: drag it sideways for the cutoff, up for more resonance.', 'Set an envelope amount and hold a key: now runs away from as set.'],
  'stat_load': ['Audio load', 'How much of its time the module needs to make the sound, over the last second. The worst moment is the slowest 1.5 ms so far. One above 100% does no harm by itself, because up to 6 ms of sound are ready ahead of time.', 'Three notes with the filter, or a busy tune, push it up.'],
  'stat_cores': ['The two cores', 'The web board does its work on two cores, over the last second here. This page itself takes some of core 0. Core 1 is kept for your keyboard, so a busy page does not delay a key.'],
  'stat_heat': ['Chip temperature', 'From a sensor inside each chip, which is warmer than the room. The one in the web board is good to 1 degree, says its maker. The one in the sound module is rough: it compares with the 3.3 V supply, and 1% there makes 4 degrees. Watch how it changes rather than the number.'],
  'filter_mode': ['Filter type', 'What gets through. Low pass takes the top off and sounds warm. High pass takes the bottom off and sounds thin. Band pass leaves only the middle, and notch cuts a slice out of it.', 'Start with low pass.'],
  'cutoff': ['Cutoff', 'Where the filter sets in. With low pass, down is darker and up is brighter. The same number sounds different on a 6581 and an 8580, and on a 6581 it also depends on the filter curve.', 'Move it while you hold a key. This is the sweep the SID is loved for.'],
  'resonance': ['Resonance', 'Lifts what lies right at the cutoff. Low is smooth. High whistles and squelches when the cutoff moves.', 'Set 13, then sweep the cutoff.'],
  'filter_amount': ['Filter envelope', 'How far each note moves the cutoff by itself. Above 0 the note opens bright and then closes, below 0 it dips dark first. The four envelope settings below shape that move over time.', '800, with a decay of 300 ms, for a pluck or a squelchy bass.'],
  'filter_lfo_depth': ['Filter sweep', 'Moves the cutoff up and down for as long as a note sounds. Slow is a drifting pad, fast is a wobble. The rate is how fast.', '38% at 3 Hz on a low note.'],
  'key_track': ['Follow the keys', 'Opens the filter for high keys and closes it for low ones, so a sound keeps its colour all over the keyboard. At 0, high notes are duller than low ones with a low pass.'],

  // The rest of the editor
  'velocity_loudness': ['Loudness: softer keys are quieter', 'At 0 every key is equally loud, like on a C64. The higher it is, the quieter a soft key gets. The keys on this page always play at the same strength, so try it on a MIDI keyboard.', '60 to 70% for piano and guitar, around 40% for strings and winds.'],
  'velocity_brightness': ['Brightness: softer keys are darker', 'A soft key lowers the cutoff, at 100% by up to three octaves, as a real piano is darker when you play softly. With high pass a soft key sounds fuller instead. Only heard in sounds that go through the filter.'],
  'vibrato_depth': ['Vibrato', 'Wobbles the pitch, as singers and violinists do. 100 cents is one semitone. With a delay, the note starts straight and wobbles later.', '15 cents at 5.5 Hz after 0.3 s.'],
  'glide': ['Glide', 'Slides from one note to the next. A sound that plays one note at a time slides only while the keys overlap. One that plays chords slides every time.', '0.08 s for a lead or a bass.'],
  'arp_pattern': ['Arpeggio', 'One key plays the notes of a chord one after the other. Fast, they melt together. C64 tunes got whole chords out of one voice this way.', 'Speed 50 for a chord, 8 to hear every note.'],
  'attack_steps': ['Attack steps', 'How many of the 8 steps below run at the start of each note. Each one can change the waveform and the pitch of oscillator 1 for a moment. 0 switches them off.', '1 step of noise, 8 ms long, for the click of a pick.'],

  // Player
  'chip': ['Two kinds of SID', 'The 6581 sat in the first C64s and sounds darker and rougher. The 8580 came later and is cleaner and brighter. From tune takes the one each tune asks for, the 6581 for tunes that do not say, and the 8580 for the keyboard.'],
  'curve': ['6581 filter curve', 'Hardly two 6581 chips filter alike, so one may be dull where another is bright. These are 20 of them, measured. Only heard while the 6581 plays.', 'Play a tune with filter sweeps and go through them.'],
  'digiboost': ['Louder samples', 'Some tunes play recorded drums or speech. A 6581 plays them loud, an 8580 hardly at all. This brings them back on the 8580.'],
  'length': ['Length', 'A .sid file does not say how long it plays, so the board runs each tune once without sound and finds out. Most tunes go round for ever: the length is then one pass, up to where they start again. With about, the notes come back but the sound is not quite the same.', 'Select a tune and press Length to type your own. The list shows the song that starts first.'],
  'songlength': ['Tunes of unknown length', 'For some tunes the board finds no length. After this time it goes on to the next one. A tune whose length is known plays to the end of it, however long that is.'],
  'clock': ['Clock', 'The TV system a tune was written for. PAL is European and runs at 50 pictures a second, NTSC is American and runs at 60. Each tune plays at its own speed, so there is nothing to set.'],

  // MIDI
  'maps': ['What can move a sound', 'Knobs, sliders, buttons, pads, the pitch bend wheel, and aftertouch, which is leaning on a key that is already down. A new keyboard starts with vibrato on aftertouch. Not every keyboard has it.', 'Hold a key, lean on it and watch Incoming for Pressure.'],
  'profile': ['Profiles', 'Every keyboard gets its own, and you can have several for one keyboard and switch between them. Export makes a file for somebody with the same model.', 'Duplicate it before you change a lot.'],
};

// Settings that need no i, because their name says it or because the help next to them covers
// them. The second half names that help.
const PLAIN = {
  'osc_semitones': '',
  'osc_attack': 'osc_envelope',
  'osc_decay': 'osc_envelope',
  'osc_release': 'osc_envelope',
  'osc_pwm_rate': 'osc_pwm_depth',
  'filter_attack': 'filter_amount',
  'filter_decay': 'filter_amount',
  'filter_sustain': 'filter_amount',
  'filter_release': 'filter_amount',
  'filter_lfo_rate': 'filter_lfo_depth',
  'vibrato_rate': 'vibrato_depth',
  'vibrato_delay': 'vibrato_depth',
  'arp_rate': 'arp_pattern',
  'attack_step_ms': 'attack_steps',
  'step_wave': 'attack_steps',
  'step_pitch': 'attack_steps',
};

// name: [what you get, lowest key, highest key]. The keys are MIDI numbers, 60 is middle C.
// They are the ones the sound was made for, see the comments in common/qsid_presets.cpp.
// Without them the sound is at its best around middle C.
const SOUND_HELP = {
  // Pianos
  'Piano': ['Hammered strings that mellow as they fade. Hard keys are brighter.', 21, 108],
  'Bright Piano': ['Hard, clear attack that cuts through a mix.', 36, 96],
  'Honky-Tonk': ['Saloon piano with two strings out of tune. For melodies.', 36, 84],
  'E-Piano': ['Glassy start, then soft and round. Slow chords.', 40, 88],
  'Reed E-Piano': ['Barks when struck, then trembles gently. Soul and funk.', 33, 84],
  'Clav': ['Tight, nasal and short. Funky rhythm parts.', 36, 84],
  'Harpsichord': ['Thin, bright pluck, the same however hard you play.', 29, 89],

  // Organs
  'Organ': ['Steady and full for as long as you hold it. Chords and hymns.', 36, 96],
  'Drawbars': ['Three smooth pipes: the note, its octave and a fifth above.', 36, 84],
  'Jazz Organ': ['A ping at the start, then a warm hum. Solos.', 48, 84],
  'Combo Organ': ['Thin and nasal with a fast wobble, like a sixties garage band.', 48, 96],
  'Church Organ': ['Big pipes that take a moment to speak and ring on.', 36, 84],
  'Reed Organ': ['Harmonium: slow to speak, then steady and a bit hollow.', 41, 84],
  'Accordion': ['Three reeds, two of them out of tune, for that cafe shimmer.', 53, 89],
  'Harmonica': ['Bends up into the note and trembles, as if cupped in the hands.', 60, 96],

  // Plucked strings
  'Nylon Guitar': ['Warm, soft fingers. Picked chords and ballads.', 40, 76],
  'Steel Guitar': ['Bright, ringing strings and a hard pick. Strummed chords.', 40, 80],
  'Muted Guitar': ['The hand rests on the strings: short, damped rhythm parts.', 40, 76],
  'Dist Guitar': ['Every key is a power chord, with the fifth built in. Riffs.', 40, 84],
  'Banjo': ['Loud, dry and short. Fast picking.', 48, 86],
  'Sitar': ['A buzz that climbs while the note fades. Overlap keys to slide.', 43, 79],
  'Koto': ['Hard pick, then mellow, sagging back into tune.', 43, 86],
  'Harp': ['Soft with a long ring. Broken chords up and down the keyboard.', 24, 103],
  'Pluck': ['Opens bright and shuts fast. Riffs and sequences.', 36, 84],

  // Basses
  'Finger Bass': ['Round and steady electric bass. Fits nearly every song.', 40, 67],
  'Upright Bass': ['A woody thump, then almost a pure tone. Walking lines.', 40, 67],
  'Fretless Bass': ['Opens slowly and sings. Overlap keys to slide.', 40, 72],
  'Slap Bass': ['The string snaps first, then a hard, hollow tone. Funk.', 36, 67],
  'Synth Bass': ['Fat and punchy with a quick bite. Dance and pop.', 36, 67],
  'Acid Bass': ['Squelches on every note. Overlap keys to slide.', 33, 69],
  'PWM Bass': ['Thick, and moves by itself while you hold it.', 36, 67],
  'Wobble Bass': ['Opens and shuts three times a second. Hold long notes.', 36, 60],
  'Sub Bass': ['Felt more than heard. A small speaker hardly plays it.', 36, 60],

  // Strings
  'Violin': ['The bow bites, then the vibrato creeps in. Melodies.', 55, 100],
  'Cello': ['Dark, slow bow. Sad tunes and long low lines.', 36, 76],
  'Pizzicato': ['Strings plucked with a finger: short and light.', 36, 88],
  'Strings': ['An orchestra that swells in and shimmers. Held chords.', 43, 88],
  'String Machine': ['Seventies keyboard strings, wide, with an octave on top.', 36, 84],
  'Tremolo Strings': ['Fast, nervous bows. Suspense.', 43, 88],
  'Orchestra Hit': ['Everybody at once, and gone. Single stabs.', 48, 72],

  // Brass
  'Trumpet': ['Bright, with a scoop into the note. Fanfares.', 54, 86],
  'Muted Trumpet': ['Thin, pinched and close by. Late night jazz.', 54, 86],
  'Trombone': ['Broad and bold. Overlap keys to slide.', 40, 72],
  'French Horn': ['Round and far away, no edge. Slow melodies.', 41, 77],
  'Tuba': ['Deep with a soft edge. Marching bass lines.', 28, 60],
  'Brass': ['One player for each key, so you build the section yourself.', 48, 84],
  'Brass Section': ['Three players on one note, with a swell. Big riffs.', 43, 79],
  'Synth Horn': ['Eighties synth brass, rounder than the real thing. Hooks.', 43, 84],

  // Reeds and pipes
  'Clarinet': ['Hollow, smooth and straight, without vibrato.', 50, 91],
  'Oboe': ['Thin and nasal, and still heard over everything.', 58, 91],
  'Bassoon': ['Dry and throaty. Comic or gloomy low lines.', 34, 72],
  'Saxophone': ['Scoops up from below, with breath in it. Solos.', 49, 80],
  'Flute': ['Pure, with a puff of air and a gentle vibrato.', 60, 96],
  'Recorder': ['Straight and clear, with a chirp at the start.', 60, 91],
  'Pan Flute': ['Half tone, half air. Slow, lonely melodies.', 55, 96],
  'Whistle': ['Somebody whistling, an octave above the key.', 60, 84],
  'Ocarina': ['Small, round and simple, with a little scoop.', 57, 84],
  'Bagpipe': ['A flick before every note and drones that follow the key.', 55, 81],

  // Mallets and bells
  'Vibraphone': ['Soft metal bars that ring and waver. Jazz chords.', 53, 89],
  'Marimba': ['Warm wood with a short ring. Rolling patterns.', 45, 96],
  'Xylophone': ['Hard, dry wood, over at once. Quick runs.', 65, 96],
  'Glockenspiel': ['Small, bright steel bars, an octave above the key.', 67, 96],
  'Music Box': ['Tiny and delicate, an octave above the key. Lullabies.', 60, 96],
  'Kalimba': ['Thumb piano, with a little rattle in the attack.', 48, 84],
  'Steel Drum': ['Caribbean pan: the octave blooms after the hit.', 52, 84],
  'Tubular Bells': ['Church chimes with a long ring. Leave room between notes.', 60, 77],
  'Bells': ['Clangy and not quite in tune, as cast bells are.', 55, 91],
  'Timpani': ['Kettle drum with a clear pitch. Rolls and low accents.', 40, 57],

  // Voices and pads
  'Choir': ['Many singers on a soft vowel, slow to swell.', 48, 84],
  'Solo Voice': ['One singer on "aah". Overlap keys to slide.', 48, 79],
  'Voice Ooh': ['A hum with the lips nearly closed. Quiet and close.', 48, 84],
  'Slow Pad': ['Takes nearly a second to arrive and never stands still.', 36, 79],
  'Glass Pad': ['Wet fingers on wine glasses. Cold and floating.', 55, 84],

  // Leads
  'Square Lead': ['Hollow and clean, the classic game melody.', 48, 91],
  'Saw Lead': ['Wide and loud, made to sit on top of everything.', 48, 91],
  'Sync Lead': ['Every note tears open. Aggressive solos.', 48, 84],
  'Filter Sweep': ['Hold one low key: it opens for a second, then closes.', 33, 72],
  'Theremin': ['Never quite still. Overlap keys for long slides.', 48, 84],

  // Arpeggios
  'Arp Major': ['One key gives a whole major chord, the chip trick. Cheerful.', 36, 84],
  'Arp Minor': ['One key gives a whole minor chord. Sad or tense.', 36, 84],
  'Arp Seventh': ['One key strikes a jazzy chord that fades.', 36, 84],
  'Arp Sweep': ['A minor chord note by note, while the filter drifts.', 36, 84],

  // SID classics
  'Drum Bass': ['A drum hit and a bass note from a single voice.', 36, 60],
  'Octave Bass': ['Hold a key and it bounces between two octaves.', 36, 60],
  'Ring Lead': ['Metallic, and clangs into every note.', 48, 84],
  'Chord Stab': ['A whole minor seventh chord on one key. House and rave.', 48, 84],
  'Combined Wave': ['Two waveforms at once: a hollow buzz, typical of the SID.', 36, 79],

  // Drums
  'Kick': ['Tight bass drum with a click.'],
  'Deep Kick': ['Long and round, for slow beats.'],
  'Snare': ['A crack of noise with a short drum under it.'],
  'Rimshot': ['Dry knock of the stick on the rim.'],
  'Clap': ['A few hands, slightly apart.'],
  'Closed Hat': ['A very short tick, to keep time.'],
  'Open Hat': ['A longer hiss, for between the beats.'],
  'Crash Cymbal': ['A bright splash that takes two seconds to settle.'],
  'Shaker': ['A soft swish without a hard edge.'],
  'Tom': ['The pitch drops after the hit. Several keys make a fill.'],
  'Conga': ['Short skin drum with a clear pitch. Use two or three keys.'],
  'Cowbell': ['Two clashing tones, dry and loud.'],

  // Effects
  'Laser': ['A zap that falls from very high to low.'],
  'Coin': ['Two quick blips, as when you pick something up in a game.'],
  'Explosion': ['A burst that rumbles away for seconds.'],
  'Wind': ['Hold the key: it rises and howls by itself.'],
  'Helicopter': ['Hold the key and the blades turn, 11 times a second.'],

  // Poly synths
  'Warm Pad': ['Soft and dark. Slow chords under a melody.', 43, 84],
  'PWM Strings': ['Silky, and every note of the chord moves on its own.', 43, 88],
  'Soft Saw': ['Smooth all-round synth, quick enough for melodies.', 36, 91],
  'Glass Keys': ['Thin and clear with a sparkle at the start. High chords.', 55, 91],
  'Poly Brass': ['Chords that open like a horn section.', 43, 79],
  'Poly Pluck': ['Snaps shut and rings on. Broken chords and riffs.', 43, 91],
  'Sweep Pad': ['Hold it: a second to open, three to close again.', 36, 79],
  'Octave Synth': ['Every key sounds its octave too, so a chord seems doubled.', 36, 79],
};
