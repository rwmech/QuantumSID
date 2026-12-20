/*
 * loops_look.js
 * Description: how the Looper page is laid out: all loops on the left, the chosen one on the right
 * Status: complete for loops, without scenes and songs
 * Required: base.js, loops.css. loops.js fills it and does what its keys say
 *
 * Nothing in here knows what a loop is. Another layout is another LOOK and other styles, and
 * loops.js stays as it is. It finds its places by these marks, wherever they are and however often:
 *   data-do="record"     a key. What it does is DO.record in loops.js
 *   data-show="name"     its text, or its state, comes from SHOW.name
 *   data-draw="roll"     a canvas with the notes of a loop, and an <i> that runs over it
 *   data-box="rows"      a place that loops.js fills with the steps, or the line for the cursor
 *   data-track="2"       all of these inside belong to that track. Without it: to the chosen one
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const LOOK = (() => {
  const key = (what, label, more = {}, className = '') => el('button', { className: 'key ' + className, data: { do: what, ...more } }, label);
  const show = (what, tag = 'span', className = '') => el(tag, { className, data: { show: what } });
  const set = (...parts) => el('div', { className: 'loop-set' }, ...parts);
  const small = (words, help) => el('span', { className: 'loop-label' }, named(words, help || ''));
  const pick = (what, label) => el('select', { 'aria-label': label, data: { do: what, show: what } });
  const roll = (what) => el('div', { className: 'loop-roll', data: { draw: what } }, el('canvas', { 'aria-hidden': 'true' }), el('i'));

  // The clock of the band, and how loops are recorded
  const transport = () => el('div', { className: 'loop-transport', role: 'group', 'aria-label': 'Clock and recording' },
    set(key('run', 'Run', { show: 'run' }), key('halt', 'Stop', { show: 'halt' })),
    set(show('counter', 'span', 'loop-count'), el('span', { className: 'loop-beats', 'aria-hidden': 'true', data: { show: 'beats' } })),
    set(small('Tempo', 'loop_tempo'), key('slower', '\u2212', {}), el('input', { type: 'text', inputMode: 'decimal', size: 6, 'aria-label': 'Tempo in beats a minute', data: { do: 'tempo', show: 'tempo' } }), key('faster', '+'), key('tap', 'Tap')),
    set(small('Beats in a bar'), pick('beatsInBar', 'Beats in a bar')),
    set(small('Recording starts', 'loop_start'), pick('countIn', 'Recording starts')),
    set(small('New loop', 'loop_new'), pick('newBars', 'Length of a new loop'), pick('stay', 'What happens when a new loop is full')),
    set(small('Step', 'loop_step'), pick('step', 'Length of a step')));

  const pads = () => [
    key('record', el('span', { className: 'loop-dot' }), { show: 'record' }, 'loop-rec'),
    key('main', '', { show: 'main' }, 'loop-main'),
    key('mute', 'M', { show: 'mute' }, 'loop-mute'),
    key('solo', 'S', { show: 'solo' }),
  ];

  const KEYS = [['Space', 'run, stop'], ['Enter', 'play, stop the loop'], ['F1 to F8', 'instrument'], ['F9', 'record'], ['F10', 'take over'], ['F11', 'mute'],
    ['Arrows', 'move'], ['Shift arrows', 'select'], ['Z to M, Q to P', 'type notes'], ['Shift Z', 'one more note here'], ['- and =', 'octave'], ['Del', 'delete'],
    ['Alt arrows', 'move a note'], ['Ctrl arrows', 'pitch, length'], ['Ctrl Z, Y', 'undo, redo'], ['Ctrl C, X, V', 'copy, cut, paste'], ['Ctrl K', 'quantise'], ['Ctrl A', 'select all']];

  return {
    page: () => [
      transport(),
      el('div', { className: 'loop-lay' },
        el('div', {},
          el('ol', { className: 'loop-list', 'aria-label': 'Loops', data: { box: 'list' } }),
          el('div', { className: 'loop-keys' }, el('h2', {}, 'On the computer keyboard'),
            el('dl', {}, ...KEYS.flatMap(([k, what]) => [el('dt', {}, k), el('dd', {}, what)])))),
        el('div', { className: 'loop-one' },
          el('div', { className: 'loop-head' }, show('name', 'h1'), show('about', 'span', 'quiet'),
            el('div', { className: 'loop-push' }, key('undo', 'Undo', { show: 'undo' }), key('redo', 'Redo', { show: 'redo' }), key('stop', 'Stop', { show: 'stop' }),
              key('quantise', '', { show: 'quantise' }), key('clear', 'Clear', { show: 'clear' }))),
          roll('roll'),
          el('div', { className: 'loop-pager', data: { box: 'pager' } }),
          el('div', { className: 'loop-sheet', tabIndex: 0, role: 'application', 'aria-label': 'Steps of the loop', data: { box: 'rows' } }),
          el('div', { className: 'loop-edit', data: { box: 'editor' } }))),
    ],
    // A line in the list. Free places have no loop, and nothing to press
    track: (track) => el('li', { className: 'loop-track', data: { track } },
      key('choose', String(track + 1), { show: 'choose' }, 'loop-number'),
      el('div', { className: 'loop-who' }, show('name', 'h2'), show('short', 'p', 'quiet'), show('word', 'p', 'loop-word')),
      roll('mini'), el('div', { className: 'loop-pads' }, ...pads())),
    free: (track) => el('li', { className: 'loop-free quiet' }, el('b', {}, String(track + 1)), 'no instrument'),
    editor: { set, small, key, pick, show },
  };
})();
