/*
 * loops_look.js
 * Description: how the Looper page is laid out: all loops on the left, the chosen one on the right.
 *              In the Arranger the song is above and its scenes are on the left, in the Tracker the
 *              order and the scenes are on the left of the rows
 * Status: complete for loops, songs kept on the board and a song as a MIDI file. arrange.js fills the Arranger, tracker.js the Tracker
 * Required: base.js, loops.css. loops.js fills it and does what its keys say
 *
 * Nothing in here knows what a loop is. Another layout is another LOOK and other styles, and
 * loops.js stays as it is. It finds its places by these marks, wherever they are and however often:
 *   data-do="record"     a key. What it does is DO.record in loops.js
 *   data-show="name"     its text, or its state, comes from SHOW.name
 *   data-draw="roll"     a canvas with the notes of a loop, keys for its bars in a .loop-bars,
 *                        and an <i> that runs over it
 *   data-box="rows"      a place that loops.js fills with the steps, or the line for the cursor,
 *                        or with what is in a MIDI file (data-box="song"), or with the songs on
 *                        the board (data-box="shelf")
 *   data-view="looper"   on the screen itself: the view of the song, by which the styles show and hide
 *   data-track="2"       all of these inside belong to that track. Without it: to the chosen one
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

// What the keys of the computer do, for the list beside the loops and for the i at the line of the cursor.
// All that loopKey() of loops.js, key() of tracker.js and earKey() of steps.js know, so a new key gets its
// line here. In groups, since a screen reader is told one at a time
const KEYS = (() => {
  const band = [['Space', 'runs and stops the band'], ['Enter', 'in the steps: plays or stops the loop of the instrument. A song brings it back'], ['F1 to F8', 'choose an instrument'], ['F9', 'records, and ends it. With the band stopped it starts it, with one bar of lead-in'],
    ['Shift F9', 'records after the lead-in'], ['Ctrl F9', 'Retry, a take once more'], ['F10', 'takes over from the loop, or gives back'], ['F11', 'mutes the instrument']];
  const type = [['Z to M, Q to P', 'type notes'], ['Shift and a letter', 'one more note in the same step, for a chord'], ['0 to F', 'on a velocity or a knob value: type it, two digits'], ['- and =', 'an octave lower, higher'],
    ['Del, Backspace', 'delete']];
  const change = [['Shift arrows, or drag', 'select. Shift with Page up, Page down, Home and End too, whole bars from the first step of one'], ['Escape', 'ends the selection, in a control around the steps goes back to the cursor'], ['Ctrl A', 'selects all of the pattern'],
    ['Ctrl C, X, V', 'copy, cut, paste'], ['Ctrl up, down', 'a semitone, with Shift an octave']];
  // They go by their place, as the keys of the notes do
  const ear = [["; and '", 'the note before, the next note, past the empty steps'], ['[ and ]', 'the beat before, the next beat'], ['\\', 'the start of the bar'], ['` (left of the 1)', 'says where the cursor is'], ['Shift `', 'says what is in this bar'], ['Shift F1', 'in the steps: says these keys, a part for each press']];
  const more = [['Alt up, down', 'move a note by a step'], ['Alt left, right', 'move it by 10 ticks'], ['Ctrl K', 'quantises'], ['Ctrl Z, Ctrl Y', 'undo, redo']];
  return {
    looper: [['The band', band], ['Moving', [['Arrows', 'move'], ['Page up, down', 'a bar'], ['Home, End', 'first and last row, with Ctrl first and last column'], ['Tab', 'leaves the steps']]], ['By ear', ear],
      ['Writing', type], ['Selecting', change], ['Changing', [['Ctrl left, right', 'shorter, longer'], ...more]]],
    tracker: [['The band', [...band.slice(0, 1), ['Shift Space', 'plays from the bar of the cursor'], ...band.slice(1)]],
      ['Moving', [['Arrows', 'move'], ['Ctrl left, right', 'the instrument beside it'], ['Page up, down', 'a bar'], ['Home, End', 'first and last row, with Ctrl first and last column'], ['Tab', 'leaves the rows'],
        ['Escape', 'in the rows ends the selection, in any other control goes back to the cursor']]], ['By ear', ear],
      ['Writing', [...type, ['Insert', 'puts a row in'], ['Shift Del', 'takes a row out']]], ['Selecting', change.filter(([k]) => k !== 'Escape')], ['Changing', [['Ctrl Shift left, right', 'shorter, longer'], ...more]]],
  };
})();
const keyLines = (list) => list.map(([k, what]) => k + ': ' + what + '.');
const keysInWords = (groups) => groups.map(([title, list]) => [title, ...keyLines(list)].join('\n')).join('\n');
const keysInParts = (groups) => groups.map(([title, list]) => title + '. ' + keyLines(list).join(' '));
Object.assign(HELP, {
  'loop_keys': ['Keys of the computer', keysInWords(KEYS.looper), 'They work from anywhere on this page, but not in a field, the order or the scenes. Click a bar above a loop to pick it, drag it to move it, and with Alt to copy it.', keysInParts(KEYS.looper)],
  'trk_keys': ['Keys of the rows', keysInWords(KEYS.tracker), 'They work from anywhere on this page, but not in a field, the order or the scenes. Those have an i of their own.', keysInParts(KEYS.tracker)],
});

const LOOK = (() => {
  const WORDLESS = { record: 'Record', main: 'Play', stop: 'Stop', lead: 'Record after a lead-in', retry: 'Retry' };  // until the state gives them more
  const key = (what, label, more = {}, className = '') => {
    const b = el('button', { className: 'key ' + className, data: { do: what, ...more } }, label);
    if (!b.textContent.trim() && WORDLESS[what]) b.setAttribute('aria-label', WORDLESS[what]);
    return b;
  };
  const show = (what, tag = 'span', className = '', more = {}) => el(tag, { className, data: { show: what }, ...more });
  const value = (what) => show(what, 'output', 'loop-value', { 'aria-live': 'off' });  // an output is read out at each change by itself
  const set = (...parts) => el('div', { className: 'loop-set' }, ...parts);
  const small = (words, help) => el('span', { className: 'loop-label' }, named(words, help || ''));
  const pick = (what, label) => el('select', { 'aria-label': label, data: { do: what, show: what } });
  // loops.js puts a key for each bar into .loop-bars, to pick and drag. The <b> marks the bars
  // that are shown below it, the <i> runs over it and comes last
  const roll = (what) => el('div', { className: 'loop-roll', data: { draw: what } }, el('canvas', { 'aria-hidden': 'true' }),
    el('div', { className: 'loop-bars', role: 'group', 'aria-label': 'Bars' }), el('b', { className: 'loop-window', hidden: true }), el('i'));

  // What can be done with the bars that are picked. It opens beside them
  const GRIDS = [[960, '1/4', '1/4 notes'], [480, '1/8', '1/8 notes'], [240, '1/16', '1/16 notes'], [120, '1/32', '1/32 notes'], [320, '1/8 T', '1/8 triplets'], [160, '1/16 T', '1/16 triplets']];
  const BY = [[1, '1 tick'], [10, '10 ticks'], [30, '1/32 beat']];
  const barPanel = () => el('div', { className: 'loop-barpanel', hidden: true, role: 'dialog', 'aria-label': 'Bars that are picked', data: { box: 'barpanel' } },
    el('div', { className: 'loop-barhead' }, show('barsWhat', 'h2'), small('', 'loop_bars'), key('barClose', 'Close')),
    set(small('Quantise', 'loop_barquantise'), ...GRIDS.map(([grid, words, long]) => {
      const k = key('barGrid', words, { show: 'barGrid', grid });
      k.setAttribute('aria-label', long);
      return k;
    }), ...[100, 50].map((strength) => {
      const k = key('barStrength', strength + '%', { show: 'barStrength', strength });
      k.setAttribute('aria-label', strength === 100 ? 'All the way' : 'Half the way');
      return k;
    }), key('barQuantise', 'Quantise', {}, 'lit')),
    set(small('Length', 'loop_barlength'), key('barShorter', 'Shorter', { show: 'barShorter' }), value('barCount'), key('barLonger', 'Longer', { show: 'barLonger' })),
    set(small('Move', 'loop_barnudge'), key('barEarlier', 'Earlier'), ...BY.map(([by, words]) => key('barBy', words, { show: 'barBy', by })), key('barLater', 'Later'), show('barMs', 'span', 'loop-label')),
    set(key('barCopy', 'Copy when dragged', { show: 'barCopy' }), small('Alt or Ctrl copies too')));

  // The clock of the band, and how loops are recorded
  // The same in every view of the song. Another view gets its key here, and its name in VIEWS of loops.js
  const views = () => el('div', { className: 'loop-views', role: 'group', 'aria-label': 'View of the song' },
    ...[['looper', 'Looper'], ['arranger', 'Arranger'], ['tracker', 'Tracker']].map(([view, words]) => key('view', words, { show: 'view', view })), small('', 'loop_views'));
  const transport = () => el('div', { className: 'loop-transport', role: 'group', 'aria-label': 'Clock and recording' },
    el('h2', { className: 'sr' }, 'Clock'),
    views(),
    set(key('shelf', el('b', {}, 'File'), { show: 'shelf' }, 'loop-file'), small('', 'loop_shelf')),
    set(key('run', 'Run', { show: 'run' }), key('halt', 'Stop', { show: 'halt' })),
    set(el('span', { className: 'loop-count', role: 'img', 'aria-label': 'Bar 1, beat 1', data: { show: 'counter' } }), el('span', { className: 'loop-beats', 'aria-hidden': 'true', data: { show: 'beats' } })),
    set(small('Tempo', 'loop_tempo'), key('slower', '\u2212', {}), el('input', { type: 'text', inputMode: 'decimal', size: 6, 'aria-label': 'Tempo in beats a minute', data: { do: 'tempo', show: 'tempo' } }), key('faster', '+'), key('tap', 'Tap')),
    set(small('Beats in a bar'), pick('beatsInBar', 'Beats in a bar')),
    el('div', { className: 'loop-set loop-only' }, small('Recording starts', 'loop_start'), pick('start', 'Recording starts')),
    el('div', { className: 'loop-set loop-only' }, small('New loop', 'loop_new'), pick('newBars', 'Length of a new loop'), pick('stay', 'What happens when a new loop is full')),
    set(key('metronome', 'Metronome', { show: 'metronome' }), small('', 'loop_metronome')),
    set(key('undo', 'Undo', { show: 'undo', map: 'loopundo' }), key('redo', 'Redo', { show: 'redo' })),
    set(small('Step', 'loop_step'), pick('step', 'Length of a step')));

  // The song: its order of scenes. What is kept on the board is in the sheet that the File key
  // at the top opens, loops.js fills it
  const song = () => el('div', { className: 'loop-songbar', role: 'group', 'aria-label': 'Song' },
    el('h2', { className: 'sr' }, 'Song'),
    set(small('Song', 'loop_song'), key('songPlay', 'Play song', { show: 'songPlay' }), key('songStop', 'Stop song', { show: 'songStop' }), show('songPlace', 'span', 'loop-label')),
    el('div', { className: 'arr arr-tools', data: { box: 'arrtools' } }),
    el('div', { className: 'trk trk-bar', data: { box: 'trktools' } }));

  // map: what a pad or knob can do with it, see main_board/knobs.h. Without a place: with the
  // instrument that is played
  const pads = (place) => [
    key('record', el('span', { className: 'loop-dot' }), { show: 'record', map: 'looprecord ' + place }, 'loop-rec'),
    key('main', '', { show: 'main', map: 'looptake ' + place }, 'loop-main'),
    key('stop', icon('stop'), { show: 'stop', map: 'loopstop ' + place }, 'loop-stop'),
    key('mute', 'M', { show: 'mute', map: 'loopmute ' + place }, 'loop-mute'),
    key('solo', 'S', { show: 'solo' }),
  ];

  return {
    page: () => [
      show('viewName', 'h1', 'sr'),  // which view it is, for a screen reader. The name of the instrument is a level below
      el('div', { className: 'loop-top' }, transport(), el('dialog', { className: 'loop-shelf', tabIndex: -1, data: { box: 'shelf' } })),
      el('div', { className: 'loop-recover notice', hidden: true, role: 'group', 'aria-label': 'Recovery copies', data: { show: 'recover' } }),
      song(),
      el('section', { className: 'song-words', hidden: true, 'aria-label': 'The song in words', data: { box: 'words' } }),
      el('div', { className: 'loop-offer', hidden: true, role: 'region', 'aria-label': 'What is in the MIDI file', data: { box: 'song' } }),
      show('kept', 'p', 'notice loop-notice'),
      barPanel(),
      el('div', { className: 'arr arr-song', data: { box: 'arrsong' } }),
      el('div', { className: 'trk trk-lay', data: { box: 'trk' } }),
      el('div', { className: 'loop-lay' },
        el('div', { className: 'arr arr-scenes', data: { box: 'arrscenes' } }),
        el('div', { className: 'loop-only' },
          el('h2', { className: 'sr' }, 'Loops'),
          el('ol', { className: 'loop-list', 'aria-label': 'Loops', data: { box: 'list' } }),
          el('div', { className: 'loop-keys' }, el('h2', {}, 'On the computer keyboard'),
            el('dl', {}, ...[...KEYS.looper.flatMap(([, list]) => list), ['Click a bar', 'pick it'], ['Drag a bar', 'move it, with Alt copy it']].flatMap(([k, what]) => [el('dt', {}, k), el('dd', {}, what)])))),
        el('div', { className: 'loop-one' },
          el('div', { className: 'loop-head' }, el('h1', { 'aria-level': 2 }, show('name'), el('span', { className: 'sr' }, ', notes')), show('about', 'span', 'quiet'),
            el('div', { className: 'loop-patterns' }, el('h3', { className: 'sr' }, 'Pattern'), small('Pattern', 'loop_pattern'), el('div', { className: 'loop-set', role: 'group', 'aria-label': 'Pattern', data: { show: 'patterns' } }),
              key('usePattern', 'Use this one', { show: 'usePattern' })),
            el('div', { className: 'loop-push' }, key('record', el('span', { className: 'loop-dot' }), { show: 'record', map: 'looprecord' }, 'loop-rec'),
              set(key('lead', 'Lead-in', { show: 'lead' }, 'loop-rec'), pick('leadBars', 'Bars of the lead-in'), small('', 'loop_lead')),
              key('retry', 'Retry', { show: 'retry' }), small('', 'loop_retry'),
              key('main', '', { show: 'main', map: 'looptake' }, 'loop-main'), key('mute', 'M', { show: 'mute', map: 'loopmute' }, 'loop-mute'),
              key('stop', 'Stop', { show: 'stop', map: 'loopstop' }),
              key('quantise', 'Quantise', { show: 'quantise' }), key('clear', 'Clear', { show: 'clear' }), key('pick', 'Select', { show: 'pick' }))),
          roll('roll'),
          el('div', { className: 'loop-pager', data: { box: 'pager' } }),
          el('div', { className: 'loop-sheet', tabIndex: -1, role: 'grid', 'aria-multiselectable': 'true', 'aria-label': 'Steps', data: { box: 'rows' } }),
          el('div', { className: 'loop-edit', data: { box: 'editor' } }))),
    ],
    // A line in the list. Free places have no loop, and nothing to press
    track: (track) => el('li', { className: 'loop-track', data: { track } },
      key('choose', String(track + 1), { show: 'choose' }, 'loop-number'),
      el('div', { className: 'loop-who' }, show('name', 'h2', '', { 'aria-level': 3 }), show('short', 'p', 'quiet'), show('word', 'p', 'loop-word')),
      roll('mini'), el('div', { className: 'loop-pads' }, ...pads(track + 1))),
    free: (track) => el('li', { className: 'loop-free quiet' }, el('b', {}, String(track + 1)), 'no instrument'),
    editor: { set, small, key, pick, show, value },
  };
})();
