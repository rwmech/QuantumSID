/*
 * proofs.js
 * Description: fills the proofs of the Tracker page, A to D, with a made-up song. Only a picture:
 *   no key does anything. make_proofs.py puts it into a page with the real header and skin
 * Status: complete for the proofs of 2026-12-22
 * Required: proofs.css, and app.css, main.css and loops.css of the main board's page
 *
 * The song follows common/band_song.h: tracks, 16 patterns (slots) on each, scenes that say for
 * each track which pattern plays, silence or goes on, and an order of entries, each a scene and a
 * length in bars. A pattern shorter than its entry repeats.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

// The song ------------------------------------------------------------------------------------
const SILENT = 'x', ON = '>';
const TRACKS = [
  { name: 'SID', kind: 'SID', columns: 3 },
  { name: 'Synth', kind: 'Synth', columns: 2 },
  { name: 'Piano', kind: 'MIDI bridge', columns: 2 },
  { name: 'Drums', kind: 'MIDI bridge', columns: 3 },
];
// Bars of each pattern, by track and slot (1 to 16). Slots not named are empty
const PATTERNS = [
  { 1: 2, 2: 4, 3: 4, 4: 1 },
  { 1: 8, 2: 4, 3: 2 },
  { 1: 4, 2: 4, 3: 4 },
  { 1: 1, 2: 1, 3: 2, 4: 1 },
];
const SCENES = [  // a pattern for each track
  [1, SILENT, 1, SILENT],
  [2, 1, 2, 1],
  [3, 2, 3, 2],
  [ON, 3, SILENT, 3],
  [1, SILENT, 1, 4],
];
const SCENE_WORDS = ['Intro', 'Verse', 'Chorus', 'Break', 'Outro'];  // not in the model: a name would be a new field
const ORDER = [[1, 4], [2, 8], [3, 8], [2, 8], [3, 8], [4, 4], [3, 8], [5, 4]];  // scene, bars
const NOW = { entry: 2, bar: 14, beat: 3 };  // entry counted from 0, bar from 1
const BEATS = 4, STEPS = 16;  // steps in a bar, at 1/16

const startOf = (e) => ORDER.slice(0, e).reduce((s, [, b]) => s + b, 0);
const BARS = startOf(ORDER.length);

// What a track plays in an entry: the pattern and the bar of the song where it began
function cueOf(track, entry) {
  for (let e = entry; e >= 0; e--) {
    const p = SCENES[ORDER[e][0] - 1][track];
    if (p !== ON) return { slot: p, from: startOf(e) };
  }
  return { slot: SILENT, from: 0 };
}

// Notes, made up but always the same --------------------------------------------------------
function dice(seed) {
  return () => {
    seed |= 0; seed = seed + 0x6D2B79F5 | 0;
    let t = Math.imul(seed ^ seed >>> 15, 1 | seed);
    t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t;
    return ((t ^ t >>> 14) >>> 0) / 4294967296;
  };
}
const ROOTS = [45, 41, 48, 43];  // A, F, C, G
// { at, length } in steps of 1/16, key, velocity, column
function notesOf(track, slot) {
  const bars = PATTERNS[track][slot];
  const r = dice(track * 100 + slot * 7 + 3);
  const out = [];
  for (let b = 0; b < bars; b++) {
    const root = ROOTS[(b + slot) % 4];
    const at = b * STEPS;
    if (track === 0) {
      for (let s = 0; s < STEPS; s += 2) if (s % 8 !== 6 || r() > .4) out.push({ at: at + s, length: 1, key: root + (s % 8 === 4 ? 12 : 0), vel: 80 + (r() * 30 | 0), column: 0 });
      if (slot !== 1) for (let s = 1; s < STEPS; s += 4) out.push({ at: at + s, length: 1, key: root + 24 + [0, 3, 7, 12][(s >> 2) % 4], vel: 60 + (r() * 20 | 0), column: 1 });
      if (slot >= 2) for (let s = 0; s < STEPS; s += r() > .5 ? 4 : 6) out.push({ at: at + s, length: 2 + (r() * 3 | 0), key: root + 31 + [0, 2, 3, 5, 7][r() * 5 | 0], vel: 90 + (r() * 20 | 0), column: 2 });
    } else if (track === 1) {
      out.push({ at, length: STEPS, key: root + 24, vel: 70, column: 0 }, { at, length: STEPS, key: root + 28 - (b % 2), vel: 70, column: 1 });
    } else if (track === 2) {
      for (let s = 0; s < STEPS; s += 4) {
        out.push({ at: at + s, length: 3, key: root + 12, vel: 64 + (r() * 30 | 0), column: 0 });
        if (s % 8 === 0) out.push({ at: at + s, length: 6, key: root + 19, vel: 58, column: 1 });
      }
    } else {
      for (let s = 0; s < STEPS; s += 2) {
        if (s % 8 === 0 || (slot > 2 && s === 10)) out.push({ at: at + s, length: 1, key: 36, vel: 110, column: 0 });
        if (s % 8 === 4) out.push({ at: at + s, length: 1, key: 38, vel: 100, column: 1 });
        if (slot !== 4 || s % 4 === 0) out.push({ at: at + s, length: 1, key: 42, vel: s % 4 ? 60 : 84, column: 2 });
      }
    }
  }
  return out;
}

// Little helpers -----------------------------------------------------------------------------
function h(tag, props = {}, ...kids) {
  const n = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (k === 'class') n.className = v;
    else if (k === 'style') n.style.cssText = v;
    else n.setAttribute(k, v);
  }
  for (const k of kids.flat()) if (k !== null && k !== undefined && k !== false) n.append(k instanceof Node ? k : document.createTextNode(k));
  return n;
}
const html = (s) => { const t = document.createElement('template'); t.innerHTML = s; return t.content; };
const key = (words, more = '', props = {}) => h('button', { class: 'key ' + more, ...props }, words);
const info = () => h('button', { class: 'info' }, 'i');
const label = (words, withInfo) => h('span', { class: 'loop-label' }, h('span', { class: 'named' }, words, withInfo ? info() : null));
const set = (...kids) => h('div', { class: 'loop-set' }, ...kids);
const NAMES = ['C-', 'C#', 'D-', 'D#', 'E-', 'F-', 'F#', 'G-', 'G#', 'A-', 'A#', 'B-'];
const noteName = (k) => NAMES[k % 12] + (Math.floor(k / 12) - 1);
const hex = (n) => n.toString(16).toUpperCase().padStart(2, '0');
const sceneColour = (s) => 'var(--scene-' + s + ')';
const slotText = (p) => p === SILENT ? '\u2013' : p === ON ? '\u2192' : String(p);

// A small picture of the notes of a pattern, as SVG
function roll(track, slot, bars, w, ht, repeatBars) {
  const notes = notesOf(track, slot);
  const plen = PATTERNS[track][slot] * STEPS;
  const total = (repeatBars || PATTERNS[track][slot]) * STEPS;
  const keys = notes.map((n) => n.key);
  const lo = Math.min(...keys) - 2, hi = Math.max(...keys) + 2;
  let s = '<svg class="mini" viewBox="0 0 ' + w + ' ' + ht + '" preserveAspectRatio="none" style="width:100%;height:100%">';
  for (let b = 1; b < total / STEPS; b++) s += '<rect x="' + (b * STEPS / total * w).toFixed(1) + '" y="0" width="1" height="' + ht + '" fill="' + (b % (plen / STEPS) === 0 ? 'rgba(255,236,214,.28)' : 'var(--glass-line)') + '"/>';
  for (let at = 0; at < total; at += plen) {
    for (const n of notes) {
      const x = (at + n.at) / total * w, y = ht - (n.key - lo) / (hi - lo) * ht;
      s += '<rect x="' + x.toFixed(1) + '" y="' + (y - 1).toFixed(1) + '" width="' + Math.max(1.5, n.length / total * w - .6).toFixed(1) + '" height="2.2" fill="var(--v' + (n.column % 3 + 1) + ')"/>';
    }
  }
  return html(s + '</svg>');
}

// The rows of steps, in the classes of the Looper page (loops.css)
function rows(track, slot, fromBar, bars, opts = {}) {
  const notes = notesOf(track, slot);
  const columns = TRACKS[track].columns;
  const plen = PATTERNS[track][slot] * STEPS;
  const box = h('div', { class: 'loop-rows' });
  for (let r = fromBar * STEPS; r < (fromBar + bars) * STEPS; r++) {
    const at = r % STEPS, here = r % plen;
    const row = h('div', { class: 'loop-row' + (at === 0 ? ' first' : at % 4 === 0 ? ' beat' : '') + (opts.playing === r ? ' playing' : '') });
    if (!opts.noNumber) row.append(h('b', {}, at % 4 === 0 ? String(at / 4 + 1) : '.' + (at % 4 + 1)));
    for (let c = 0; c < columns; c++) {
      const n = notes.find((e) => e.at === here && e.column === c);
      const held = notes.find((e) => e.column === c && e.at < here && e.at + e.length > here);
      const note = h('span', { class: 'note' + (n ? '' : ' none') }, n ? noteName(n.key) : held ? ' \u2502 ' : '\u00b7\u00b7\u00b7');
      if (n) note.style.color = 'var(--v' + (c % 3 + 1) + ')';
      if (opts.cursor && opts.cursor[0] === r && opts.cursor[1] === c) note.classList.add('cursor');
      row.append(note, h('span', { class: 'vel' + (n ? '' : ' none') }, n ? hex(n.vel) : '\u00b7\u00b7'));
    }
    const knob = track === 0 && at % 4 === 0 && slot >= 2;
    row.append(h('span', { class: 'value' + (knob ? '' : ' none') }, knob ? 'C74 ' + hex(0x28 + (r % 32) * 3) : '\u00b7\u00b7\u00b7 \u00b7\u00b7'));
    box.append(row);
  }
  return box;
}

function counter() {
  return h('span', { class: 'loop-count' }, String(NOW.bar).padStart(3, '0') + '.' + NOW.beat + '.1');
}
function beatLamps() {
  const b = h('span', { class: 'loop-beats' });
  for (let i = 1; i <= BEATS; i++) b.append(h('i', { class: i <= NOW.beat ? 'on' : '' }));
  return b;
}

// The bar at the top, the same in every proof
function transport(more = []) {
  return h('div', { class: 'loop-transport', role: 'group' },
    set(key('Night Drive', 'loop-file'), info()),
    set(key('Run', 'lit'), key('Stop')),
    set(counter(), beatLamps()),
    set(label('Tempo', true), key('\u2212'), h('input', { type: 'text', size: 5, value: '124' }), key('+'), key('Tap', 'tap')),
    set(label('Beats in a bar'), h('select', {}, h('option', {}, '4'))),
    set(key('Metronome')),
    set(key('Undo'), key('Redo', '', { disabled: '' })),
    ...more);
}

// The keys of a track: its number, its name, what it plays now
function trackHead(t, opts = {}) {
  const tr = TRACKS[t];
  const cue = cueOf(t, NOW.entry);
  return h('div', { class: 'tk-head' + (opts.chosen ? ' chosen' : '') },
    key(String(t + 1), 'loop-number' + (opts.chosen ? ' lit' : '')),
    h('div', { class: 'tk-who' }, h('h2', {}, tr.name), h('p', {}, opts.sub !== undefined ? opts.sub : cue.slot === SILENT ? 'Silent now' : 'Pattern ' + cue.slot)),
    opts.keys === false ? null : h('div', { class: 'tk-keys' }, key('M', 'tk-m' + (t === 2 && opts.mute ? ' mute-on' : '')), key('S')));
}

const sceneChip = (s, more = '') => h('span', { class: 'scene-chip ' + more, style: '--c:' + sceneColour(s) }, String(s));

// Proof A: arranger ----------------------------------------------------------------------------
function proofA(root) {
  root.append(transport([set(key('Play song', 'lit'), label('from entry 3, bar 14'))]));
  const lay = h('div', { class: 'a-lay' });
  // The song over time
  const arr = h('div', { class: 'a-arr' });
  const heads = h('div', { class: 'a-heads' },
    h('div', { class: 'a-corner' }, label('Bar')),
    h('div', { class: 'a-orderhead' }, h('h2', {}, 'Order'), info()));
  TRACKS.forEach((_, t) => heads.append(trackHead(t, { chosen: t === 0, mute: true })));
  heads.append(h('div', { class: 'a-more' }, '5 to 12: no instrument'));
  const time = h('div', { class: 'a-time', style: '--bars:' + BARS });
  const ruler = h('div', { class: 'a-ruler' });
  for (let b = 0; b < BARS; b++) ruler.append(h('span', { class: b % 4 === 0 ? 'four' : '' }, b % 4 === 0 ? String(b + 1) : ''));
  ruler.append(h('span', { class: 'a-end' }, ''));
  time.append(ruler);
  const order = h('div', { class: 'a-order' });
  ORDER.forEach(([s, bars], e) => order.append(h('div', { class: 'a-entry' + (e === NOW.entry ? ' is-now' : ''), style: '--from:' + startOf(e) + ';--n:' + bars + ';--c:' + sceneColour(s) },
    h('b', {}, 'Scene ' + s), h('span', {}, ' ' + SCENE_WORDS[s - 1] + ', ' + bars + ' bars'), h('i', { class: 'a-grip' }))));
  order.append(h('button', { class: 'key a-add', style: '--from:' + BARS }, '+ Entry'));
  time.append(order);
  TRACKS.forEach((_, t) => {
    const lane = h('div', { class: 'a-lane' });
    ORDER.forEach(([s, bars], e) => {
      const p = SCENES[s - 1][t];
      const from = startOf(e);
      if (p === SILENT) { lane.append(h('div', { class: 'a-block silent', style: '--from:' + from + ';--n:' + bars })); return; }
      const cue = cueOf(t, e);
      const block = h('div', { class: 'a-block' + (p === ON ? ' goes-on' : '') + (t === 0 && e === NOW.entry ? ' picked' : ''), style: '--from:' + from + ';--n:' + bars + ';--c:' + sceneColour(s) },
        h('span', { class: 'a-pname' }, p === ON ? '\u2192 ' + cue.slot : 'P' + p));
      block.append(h('div', { class: 'a-mini' }, roll(t, cue.slot, 0, bars * 16, 40, bars)));
      lane.append(block);
    });
    time.append(lane);
  });
  time.append(h('i', { class: 'a-head', style: '--at:' + (NOW.bar - 1 + (NOW.beat - 1) / BEATS) }));
  arr.append(heads, h('div', { class: 'a-scroll' }, time));
  lay.append(arr);

  // Below: the scenes, and the pattern as a piano roll
  const low = h('div', { class: 'a-low' });
  const scenes = h('div', { class: 'a-scenes' }, h('div', { class: 'tk-title' }, h('h2', {}, 'Scenes'), info(), h('span', { class: 'grow' }), key('+ Scene')));
  const table = h('table', { class: 'scene-table' }, h('tr', {}, h('th', {}, ''), ...TRACKS.map((tr) => h('th', {}, tr.name))));
  SCENES.forEach((sc, i) => table.append(h('tr', { class: i === 2 ? 'is-now' : '' }, h('td', {}, sceneChip(i + 1), ' ' + SCENE_WORDS[i]),
    ...sc.map((p, t) => h('td', { class: 'slot' + (p === SILENT ? ' silent' : '') + (i === 2 && t === 0 ? ' picked' : '') }, slotText(p))))));
  scenes.append(table, h('p', { class: 'quiet hint' }, 'Drag a scene onto the order to add an entry. A cell picks the pattern, silence or goes on.'));
  low.append(scenes);

  const ed = h('div', { class: 'a-editor' });
  ed.append(h('div', { class: 'loop-head' }, h('h1', {}, 'SID'), h('span', { class: 'quiet' }, 'Pattern 3, 4 bars, in scene 3, played in 3 entries'),
    h('div', { class: 'loop-push' }, set(label('Pattern'), ...[1, 2, 3, 4, 5].map((n) => key(String(n), n === 3 ? 'lit slotkey' : 'slotkey')), key('+', 'slotkey')),
      key('Copy'), key('Quantise'), key('Clear'))));
  ed.append(pianoRoll(0, 3));
  lay.append(low);
  low.append(ed);
  root.append(lay);
}

function pianoRoll(t, slot) {
  const notes = notesOf(t, slot);
  const bars = PATTERNS[t][slot];
  const lo = 44, hi = 88;
  const box = h('div', { class: 'pr' });
  const keys = h('div', { class: 'pr-keys', style: '--keys:' + (hi - lo + 1) });
  for (let k = hi; k >= lo; k--) keys.append(h('i', { class: [1, 3, 6, 8, 10].includes(k % 12) ? 'black' : k % 12 === 0 ? 'c' : '', style: '--k:' + (hi - k) }, k % 12 === 0 ? 'C' + (k / 12 - 1) : ''));
  const grid = h('div', { class: 'pr-grid', style: '--keys:' + (hi - lo + 1) + ';--steps:' + bars * STEPS });
  for (let b = 0; b < bars; b++) grid.append(h('span', { class: 'pr-bar', style: '--b:' + b }, 'Bar ' + (b + 1)));
  for (const n of notes) {
    if (n.key < lo || n.key > hi) continue;
    grid.append(h('i', { class: 'pr-note' + (n.at === 20 && n.column === 2 ? ' picked' : ''), style: '--at:' + n.at + ';--len:' + n.length + ';--k:' + (hi - n.key) + ';--c:var(--v' + (n.column % 3 + 1) + ')' }));
  }
  grid.append(h('i', { class: 'pr-head', style: '--at:' + ((NOW.bar - 13) * STEPS + (NOW.beat - 1) * 4) }));
  const vel = h('div', { class: 'pr-vel', style: '--steps:' + bars * STEPS });
  for (const n of notes) vel.append(h('i', { style: '--at:' + n.at + ';--v:' + n.vel + ';--c:var(--v' + (n.column % 3 + 1) + ')' }));
  box.append(h('div', { class: 'pr-left' }, keys), h('div', { class: 'pr-right' }, grid, vel));
  return box;
}

// Proof B: pattern rows ------------------------------------------------------------------------
function proofB(root) {
  root.append(transport([set(key('Play song', 'lit'), key('Play from the cursor'), key('Follow', 'lit'))]));
  const lay = h('div', { class: 'b-lay' });
  const side = h('div', { class: 'b-side' });
  const order = h('div', { class: 'b-order' }, h('div', { class: 'tk-title' }, h('h2', {}, 'Order'), info(), h('span', { class: 'grow' }), label(BARS + ' bars, repeats')));
  const ot = h('table', { class: 'b-table' }, h('tr', {}, h('th', {}, '#'), h('th', {}, 'Scene'), h('th', { class: 'num' }, 'Bars'), h('th', { class: 'num' }, 'At')));
  ORDER.forEach(([s, bars], e) => ot.append(h('tr', { class: e === NOW.entry ? 'is-now' : '' },
    h('td', { class: 'num' }, String(e + 1).padStart(2, '0')), h('td', {}, sceneChip(s), ' ' + SCENE_WORDS[s - 1]),
    h('td', { class: 'num' }, e === NOW.entry ? h('span', { class: 'b-step' }, key('\u2212'), h('b', {}, String(bars)), key('+')) : String(bars)),
    h('td', { class: 'num' }, String(startOf(e) + 1)))));
  order.append(ot, h('div', { class: 'bar b-keys' }, key('Insert'), key('Copy'), key('Delete'), key('Up'), key('Down')));
  const scenes = h('div', { class: 'b-scenes' }, h('div', { class: 'tk-title' }, h('h2', {}, 'Scenes'), info(), h('span', { class: 'grow' }), key('+ Scene')));
  const st = h('table', { class: 'b-table b-grid' }, h('tr', {}, h('th', {}, ''), ...TRACKS.map((tr, t) => h('th', { class: 'num' }, String(t + 1).padStart(2, '0')))));
  SCENES.forEach((sc, i) => st.append(h('tr', { class: i === 2 ? 'is-now' : '' }, h('td', {}, sceneChip(i + 1)),
    ...sc.map((p, t) => h('td', { class: 'num mono' + (p === SILENT ? ' dim' : '') + (i === 2 && t === 1 ? ' cell-cursor' : '') }, p === SILENT ? '--' : p === ON ? '>>' : String(p).padStart(2, '0'))))));
  scenes.append(st, h('p', { class: 'quiet hint' }, '-- silent, >> goes on. Type a number, or Shift with the arrows.'));
  side.append(order, scenes);

  const main = h('div', { class: 'b-main' });
  const head = h('div', { class: 'b-cols' }, h('div', { class: 'b-rownum' }, h('span', { class: 'loop-label' }, 'Bar 14')));
  const body = h('div', { class: 'b-cols b-body' });
  const first = 13, shown = 3;  // song bars 13 to 15 are bars 1 to 3 of the patterns of entry 3
  const numbers = h('div', { class: 'b-rownum loop-rows' });
  for (let r = 0; r < shown * STEPS; r++) {
    const at = r % STEPS;
    numbers.append(h('div', { class: 'loop-row' + (at === 0 ? ' first' : at % 4 === 0 ? ' beat' : '') + (r === 24 ? ' playing' : '') },
      h('b', {}, at === 0 ? String(first + r / STEPS) : at % 4 === 0 ? String(at / 4 + 1) : '.' + (at % 4 + 1))));
  }
  body.append(numbers);
  TRACKS.forEach((tr, t) => {
    const cue = cueOf(t, NOW.entry);
    head.append(h('div', { class: 'b-th', style: '--cols:' + tr.columns },
      h('b', {}, String(t + 1).padStart(2, '0') + ' ' + tr.name), h('span', { class: 'b-pat' }, 'P' + String(cue.slot).padStart(2, '0') + ' ' + PATTERNS[t][cue.slot] + ' bars'),
      key('M', t === 2 ? 'mute-on' : ''), key('S')));
    const startBar = (first - 1 - cue.from) % PATTERNS[t][cue.slot];
    const box = h('div', { class: 'b-track', style: '--cols:' + tr.columns });
    for (let b = 0; b < shown; b++) {
      const part = rows(t, cue.slot, (startBar + b) % PATTERNS[t][cue.slot], 1, { noNumber: true });
      box.append(...part.children);
    }
    box.children[24].classList.add('playing');
    if (t === 0) box.children[25].querySelectorAll('.note')[1].classList.add('cursor');
    body.append(h('div', { class: 'loop-rows b-trackbox', style: '--cols:' + tr.columns }, box));
  });
  for (let i = TRACKS.length; i < 6; i++) {
    head.append(h('div', { class: 'b-th empty' }, h('b', {}, String(i + 1).padStart(2, '0')), h('span', { class: 'b-pat' }, 'no instrument')));
    body.append(h('div', { class: 'b-emptycol' }));
  }
  main.append(head, h('div', { class: 'b-scroll' }, body));
  main.append(h('div', { class: 'loop-edit' }, h('h2', {}, 'Bar 14, step 3.2'), set(label('Note'), key('\u2212'), h('span', { class: 'loop-value' }, 'E-5'), key('+')),
    set(label('Velocity'), key('\u2212'), h('span', { class: 'loop-value' }, '43 67'), key('+')), set(label('Octave'), h('span', { class: 'loop-value' }, '4')),
    set(label('Step'), h('select', {}, h('option', {}, '1/16'))), set(label('Edit step'), h('span', { class: 'loop-value' }, '1'))));
  lay.append(side, main);
  root.append(lay);
}

// Proof C: scene grid --------------------------------------------------------------------------
function proofC(root) {
  root.append(transport([]));
  // The order as a strip
  const strip = h('div', { class: 'c-strip' }, h('div', { class: 'c-striphead' }, h('h2', {}, 'Order'), info(), label(BARS + ' bars')));
  const chips = h('div', { class: 'c-chips' });
  ORDER.forEach(([s, bars], e) => chips.append(h('div', { class: 'c-entry' + (e === NOW.entry ? ' is-now' : '') + (e === 5 ? ' picked' : ''), style: '--c:' + sceneColour(s) + ';--n:' + bars },
    h('b', {}, String(s)), h('span', {}, '\u00d7' + bars),
    e === NOW.entry ? h('i', { class: 'c-progress', style: '--p:' + ((NOW.bar - 1 - startOf(e)) / bars) }) : null)));
  chips.append(h('div', { class: 'c-drop' }, 'Drop a scene here'));
  const edit = h('div', { class: 'c-entryedit' }, label('Entry 6, scene 4'), key('\u2212'), h('span', { class: 'loop-value' }, '4 bars'), key('+'), key('Copy'), key('Delete'));
  strip.append(set(key('Play song', 'lit'), key('Loop this scene')), chips, edit);
  root.append(strip);

  const lay = h('div', { class: 'c-lay' });
  const grid = h('div', { class: 'c-grid', style: '--tracks:' + TRACKS.length });
  grid.append(h('div', { class: 'c-corner' }, label('Scene', true)));
  TRACKS.forEach((tr, t) => grid.append(h('div', { class: 'c-th' + (t === 0 ? ' chosen' : '') }, key(String(t + 1), 'loop-number' + (t === 0 ? ' lit' : '')),
    h('div', { class: 'tk-who' }, h('h2', {}, tr.name), h('p', {}, tr.kind)), key('M', t === 2 ? 'mute-on' : ''), key('S'))));
  SCENES.forEach((sc, i) => {
    const s = i + 1;
    const playing = i === 2, next = i === 1;
    grid.append(h('div', { class: 'c-scene' + (playing ? ' is-now' : '') + (next ? ' next' : ''), style: '--c:' + sceneColour(s) },
      key('', 'c-launch' + (playing ? ' lit' : ''), {}), h('div', {}, h('b', {}, 'Scene ' + s), h('small', {}, playing ? 'Playing, 2 of 8' : next ? 'Next, at bar 21' : SCENE_WORDS[i]))));
    grid.lastChild.querySelector('.c-launch').append(html('<svg aria-hidden="true"><use href="#i-play"/></svg>'));
    sc.forEach((p, t) => {
      if (p === SILENT) { grid.append(h('div', { class: 'c-cell silent' }, h('span', {}, 'Silent'))); return; }
      if (p === ON) { grid.append(h('div', { class: 'c-cell goes-on' }, h('span', {}, '\u2192 Goes on with ' + cueOf(t, 5).slot))); return; }
      const cell = h('div', { class: 'c-cell' + (playing ? ' is-now' : '') + (playing && t === 0 ? ' picked' : ''), style: '--c:' + sceneColour(s) },
        h('div', { class: 'c-cellhead' }, h('b', {}, 'Pattern ' + p), h('span', {}, PATTERNS[t][p] + (PATTERNS[t][p] === 1 ? ' bar' : ' bars'))),
        h('div', { class: 'c-mini' }, roll(t, p, 0, 200, 40)));
      if (playing) cell.append(h('i', { class: 'c-progress', style: '--p:' + (((NOW.bar - 13) % PATTERNS[t][p]) + (NOW.beat - 1) / 4) / PATTERNS[t][p] }));
      grid.append(cell);
    });
  });
  grid.append(h('div', { class: 'c-scene empty' }, key('+ Scene', 'c-new')));
  TRACKS.forEach(() => grid.append(h('div', { class: 'c-cell empty' })));
  lay.append(grid);

  // The pattern of the cell that is picked
  const ed = h('div', { class: 'c-editor' });
  ed.append(h('div', { class: 'loop-head' }, h('h1', {}, 'SID'), h('span', { class: 'quiet' }, 'Pattern 3 of scene 3'), h('span', { class: 'grow' }), key('Close', 'c-close')));
  const slots = h('div', { class: 'c-slots' }, label('Plays in scene 3', true));
  for (let n = 1; n <= 16; n++) slots.append(key(String(n), 'slotkey' + (n === 3 ? ' lit' : PATTERNS[0][n] ? ' full' : '')));
  slots.append(key('Silent', 'slotkey wide'), key('Goes on', 'slotkey wide'));
  ed.append(slots);
  ed.append(h('div', { class: 'loop-roll c-roll' }, roll(0, 3, 0, 400, 80)));
  const sheet = h('div', { class: 'c-sheet' });
  for (let b = 0; b < 2; b++) sheet.append(h('div', { class: 'loop-bar' }, h('p', {}, 'Bar ' + (b + 1)), rows(0, 3, b, 1, { playing: b === 1 ? 24 : -1, cursor: b === 1 ? [24, 2] : null })));
  ed.append(sheet);
  lay.append(ed);
  root.append(lay);
}

// Proof D: the Looper page with a song on top ---------------------------------------------------
function proofD(root) {
  root.append(transport([set(label('New loop', true), h('select', {}, h('option', {}, '4 bars'))), set(label('Step', true), h('select', {}, h('option', {}, '1/16')))]));
  // The song: order as a strip of bars over time, and the scenes as keys
  const song = h('div', { class: 'd-song' });
  song.append(h('div', { class: 'd-songhead' }, h('h2', {}, 'Song'), info(), key('Play song', 'lit'), key('Stop song'),
    label('Entry 3 of 8, bar 14 of ' + BARS), h('span', { class: 'grow' }), label('Scene'), ...SCENES.map((_, i) => key(String(i + 1), 'd-scenekey' + (i === 2 ? ' lit' : ''), { style: '--c:' + sceneColour(i + 1) })), key('+')));
  const tl = h('div', { class: 'd-order', style: '--bars:' + BARS });
  ORDER.forEach(([s, bars], e) => tl.append(h('div', { class: 'd-entry' + (e === NOW.entry ? ' is-now' : ''), style: '--n:' + bars + ';--c:' + sceneColour(s) }, h('b', {}, String(s)), h('span', {}, '\u00d7' + bars))));
  tl.append(h('i', { class: 'd-head', style: '--at:' + (NOW.bar - 1 + (NOW.beat - 1) / BEATS) }));
  song.append(h('div', { class: 'd-orderbox' }, tl, key('+ Entry')));
  root.append(song);

  const lay = h('div', { class: 'loop-lay d-lay' });
  const list = h('ol', { class: 'loop-list' });
  const STATE = ['Playing', 'Playing', 'Muted', 'Playing'];
  TRACKS.forEach((tr, t) => {
    const cue = cueOf(t, NOW.entry);
    const li = h('li', { class: 'loop-track d-track' + (t === 0 ? ' loop-mine' : '') },
      key(String(t + 1), 'loop-number' + (t === 0 ? ' lit' : ''), { 'aria-pressed': t === 0 ? 'true' : 'false' }),
      h('div', { class: 'loop-who' }, h('h2', {}, tr.name), h('p', {}, cue.slot === SILENT ? 'Silent' : 'Pattern ' + cue.slot), h('p', { class: 'loop-word' }, STATE[t])),
      cue.slot === SILENT ? h('div', { class: 'loop-roll d-none' }) : h('div', { class: 'loop-roll' }, roll(t, cue.slot, 0, 118, 44)),
      h('div', { class: 'loop-pads' }, key('', 'loop-rec', {}), key('Take over'), key('\u25a0'), key('M', t === 2 ? 'loop-mute' : '', t === 2 ? { 'aria-pressed': 'true' } : {}), key('S')));
    li.querySelector('.loop-rec').append(h('span', { class: 'loop-dot' }));
    const slots = h('div', { class: 'd-slots' });
    for (let n = 1; n <= 16; n++) slots.append(h('button', { class: 'd-slot' + (n === cue.slot ? ' on' : PATTERNS[t][n] ? ' full' : '') }, String(n)));
    slots.append(h('button', { class: 'd-slot word' + (cue.slot === SILENT ? ' on' : '') }, '\u2013'), h('button', { class: 'd-slot word' }, '\u2192'));
    li.append(slots);
    list.append(li);
  });
  for (let i = 5; i <= 8; i++) list.append(h('li', { class: 'loop-free' }, h('b', {}, String(i)), 'no instrument'));
  lay.append(list);

  const one = h('div', { class: 'loop-one' });
  one.append(h('div', { class: 'loop-head' }, h('h1', {}, 'SID'), h('span', { class: 'quiet' }, 'Pattern 3, 4 bars, 58 notes, 16 knob values'),
    h('div', { class: 'loop-push' }, key('', 'loop-rec'), key('Lead-in', 'loop-rec'), key('Retry', '', { disabled: '' }), key('Take over'), key('M'), key('Undo'), key('Stop'), key('Quantise'), key('Clear'), key('Select'))));
  one.querySelector('.loop-push .loop-rec').append(h('span', { class: 'loop-dot' }));
  const r = h('div', { class: 'loop-roll d-big' }, roll(0, 3, 0, 800, 120));
  const bars = h('div', { class: 'loop-bars' });
  for (let b = 0; b < 4; b++) bars.append(h('button', { class: 'loop-barkey' }, 'Bar ' + (b + 1)));
  r.append(bars, h('i', { style: 'left:' + (((NOW.bar - 13) + (NOW.beat - 1) / 4) / 4 * 100) + '%' }));
  one.append(r);
  const sheet = h('div', { class: 'loop-sheet d-sheet', style: '--bars:2' });
  for (let b = 1; b < 3; b++) sheet.append(h('div', { class: 'loop-bar' }, h('p', {}, 'Bar ' + (b + 1)), rows(0, 3, b, 1, { playing: b === 1 ? 24 : -1, cursor: b === 1 ? [24, 2] : null })));
  one.append(sheet);
  lay.append(one);
  root.append(lay);
}

const root = document.querySelector('[data-proof]');
({ a: proofA, b: proofB, c: proofC, d: proofD })[root.dataset.proof](root);
