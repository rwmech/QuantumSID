/*
 * steps.js
 * Description: the cells of the steps, which all three views of the Looper page have, and the sheet
 *              with the bars of one loop, below the Looper and the Arranger
 * Status: complete
 * Required: base.js and loops.js (the notes, the cursor and what is selected). tracker.js uses the
 *           first part for its rows
 *
 * The steps are a grid with a real cell for each field, so that a screen reader has them too. The cell
 * with the cursor has the focus itself, and is the one place where Tab comes to. The keys of the notes
 * work from anywhere on the page, but not in a field, the order or the scenes.
 *
 * Where a cell is, its own name says, and there are no headers of rows and columns in the grids: a
 * reader that reads those by itself would say it twice. A cell says what is in it first and then where
 * it is. Only the one that gets the focus begins with the place, and of that says what is new.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const DOTS = '\u00b7\u00b7\u00b7';

// Screen readers have Insert with another key, and Ctrl with Alt, for themselves. They have CapsLock
// too, but it does not count as held: on some computers its key up comes only when it is switched off
let insertHeld = false;
const forReader = (e) => (e.ctrlKey && e.altKey) || (insertHeld && e.key !== 'Insert') || (e.key === 'Insert' && (e.shiftKey || e.altKey || e.ctrlKey || e.metaKey));
addEventListener('keydown', (e) => { if (e.key === 'Insert') insertHeld = true; }, true);
addEventListener('keyup', (e) => { if (e.key === 'Insert') insertHeld = false; }, true);
addEventListener('blur', () => { insertHeld = false; });

// What a cell shows, and what a screen reader says for it. A cell that stays the same is not touched.
// at: where it is, { bar, step (as '2.3'), who (the instrument, in the Tracker), again (a further round
// of the pattern) }. nth: which note of the row, from 1, or 0
let lateName = null;  // a cell with a name that waits, since nothing is said while a take is recorded
function writeCell(node, words, className, name, title = '', at = node.at, nth = 0) {
  const as = [words, className, name, title, at.who, at.again, at.bar, at.step].join('\n');
  if (node.was === as) return;
  node.was = as;
  node.firstElementChild?.remove();
  node.className = className;
  text(node, words);
  if (node.title !== title) node.title = title;
  if (node.says !== name && node === document.activeElement) node.lead = node.tail = '';  // who is on it knows where
  Object.assign(node, { says: name, at, nth });
  nameCell(node);
}
function nameCell(node) {
  const { says, at, nth, lead, tail } = node;
  const name = (lead === undefined ? [says, nth > 1 && 'note ' + nth, at.who, 'bar ' + at.bar, 'step ' + at.step, at.again && 'repeat'] : [lead, says, tail]).filter(Boolean).join(', ');
  if (node.getAttribute('aria-label') === name) return;
  if (node === document.activeElement && hush()) lateName = node;
  else node.setAttribute('aria-label', name);
}
function sayLateName() {
  if (!lateName || hush()) return;
  const node = lateName;
  lateName = null;
  nameCell(node);
}

// The step of a row within its bar: 2, or 2.3 for the third row of that beat
const stepName = (inBar) => { const beat = TICKS / step, fine = inBar % beat; return Math.floor(inBar / beat) + 1 + (fine ? '.' + (fine + 1) : ''); };

// Where the cell was that had the focus last, as long as it is in the steps
let toldAt = null;
// What is new about a place, for the start and the end of the name. Coming from outside that is all of
// it but the block, which the order says
function placeWords(at, was) {
  const bar = was?.bar !== at.bar, who = !!at.who && was?.who !== at.who, whole = /^\d+$/.test(at.step);
  return {
    lead: [was && at.block && was.block !== at.block && at.block, bar && (was && at.block && was.block !== at.block ? 'bar ' : 'Bar ') + at.bar, bar ? 'step ' + at.step : was.step !== at.step && (whole ? 'Step ' : '') + at.step,
      who && at.who, at.again && (bar || who) && 'repeat'].filter(Boolean).join(', '),
    tail: (was && !who ? at.nth && was.nth !== at.nth : at.nth > 1) ? 'note ' + at.nth : '',
  };
}

// How much is selected, in words: whole bars and what is over
const sizeOf = (rows) => { const b = Math.floor(rows / perBar()), over = rows % perBar(); return [b && many(b, 'bar'), over && many(over, 'step')].filter(Boolean).join(' and '); };
let sized = null;  // what was said of it last, { rows, columns }
function sizeNews(who = '') {
  const s = selection(), was = sized || { rows: 1, columns: 1 }, first = !sized;
  sized = s && { rows: s.to - s.from + 1, columns: s.right - s.left + 1 };
  if (!s) return '';
  return [sized.rows !== was.rows && sizeOf(sized.rows), sized.columns !== was.columns && many(sized.columns, 'column'), first && who].filter(Boolean).join(', ');
}

// The cell with the cursor is node, and it was was: the one place where Tab comes to. It begins with
// where it is before it gets the focus, and the one before has its own name again once it has none
function landOn(node, was, focus, block = '') {
  if (!anchor) sized = null;
  const at = node && { ...node.at, nth: node.nth, block }, on = !!node && document.activeElement === node;
  if (node && node.tabIndex) node.tabIndex = 0;
  if (node && !on) {
    const size = focus && anchor ? sizeNews(at.who) : '';
    Object.assign(node, focus && anchor ? { lead: size, tail: '' } : placeWords(at, focus ? toldAt : null));
    nameCell(node);
  }
  if (node && focus && !on) node.focus({ preventScroll: true });
  if (on || focus) toldAt = at;
  if (!was || was === node) return;
  was.tabIndex = -1;
  was.lead = was.tail = undefined;
  if (was.isConnected) nameCell(was);
}
// The focus has left the steps, so whoever comes back is told all of the place
function leftCell(node, stop) {
  toldAt = null;
  if (node !== stop) return;
  Object.assign(node, placeWords({ ...node.at, nth: node.nth }, null));
  nameCell(node);
}

const knobOf = (e) => (e.kind === CONTROL ? CONTROLLERS[e.a] || 'Knob ' + e.a : { 2: 'Bend wheel', 3: 'Pressure', 4: 'Sound number', 5: 'Pressure of a key' }[e.kind] || 'Value');

// What is said of a note behind its velocity: how long it is if that is not a step, and what it is off it
const longWords = (e) => (isNote(e) && e.length !== step ? ', ' + stepsLong(e.length) + ' long' : '');
const offBy = (off) => (off ? many(Math.abs(off), 'tick') + (off < 0 ? ' early' : ' late') : '');

// One row of the notes of p. one: what is in it, from cellsOf(). wide: how many columns of notes there
// are cells for. at: where it is, see writeCell(). empty: what is said where there is none
function writeSteps(cells, p, one, wide, at, empty = 'empty') {
  for (let n = 0; n < wide; n++) {
    const there = one?.notes[n], e = there?.[0], first = cells[n * 2], vel = cells[n * 2 + 1];
    if (!e) {
      const held = one?.held[n];
      writeCell(first, held ? ' \u2502 ' : DOTS, 'note', held ? 'held' : empty, '', at, n + 1);
      writeCell(vel, '\u00b7\u00b7', 'vel', 'no velocity', '', at, n + 1);
      continue;
    }
    const { off } = placeOf(p, e), says = spokenNote(e.a), others = there.length > 1;
    writeCell(first, trackerNote(e.a), 'note v' + (n % 3 + 1), says + ', velocity ' + e.b + longWords(e) + (off ? ', ' + offBy(off) : ''), offBy(off), at, n + 1);
    if (off && !first.firstElementChild) first.append(el('u', { 'aria-hidden': 'true' }));
    if (off) first.firstElementChild.style.top = 50 + (off / step) * 100 + '%';
    writeCell(vel, hex(e.b), others ? 'vel full more' : 'vel full', 'velocity ' + e.b + ', hex ' + hex(e.b) + ', ' + says, others ? many(there.length, 'note') + ' in this step. A finer step shows them' : '', at, n + 1);
  }
  const v = one?.values, last = cells[wide * 2];
  if (v?.length) writeCell(last, valueText(v[0]), v.length > 1 ? 'value more' : 'value', knobOf(v[0]) + ' ' + valueOf(v[0]) + ', hex ' + hex(valueOf(v[0])), v.length > 1 ? v.map(valueText).join(', ') : '', at);
  else writeCell(last, DOTS + ' \u00b7\u00b7', 'value none', 'no knob value', '', at);
}

// What is selected now, and what was
function markCells(was, now) {
  for (const n of was) if (!now.has(n)) n.removeAttribute('aria-selected');
  for (const n of now) if (!was.has(n)) n.setAttribute('aria-selected', 'true');
  return now;
}

// The bars of one loop beside each other. A bar stays on the page as long as it is in sight, and the
// one with the cursor always, or the focus would be lost when the window goes on with the loop
const SHEET = (() => {
  const bars = new Map();  // on the page, by bar: { node, rows: [{ node, cells }] }
  let made = '';           // what they were made for
  let stop = null, marked = new Set(), placing = false;

  const box = () => boxOf('rows');
  // Also on the sheet itself, where the focus waits while there is no cell for the cursor
  const here = () => box().contains(document.activeElement);

  function barNode(b, wide) {
    const beat = TICKS / step, rows = Array.from({ length: perBar() }, (_, i) => {
      const fine = i % beat, r = b * perBar() + i;
      const cells = Array.from({ length: wide * 2 + 1 }, (_, f) => el('span', { role: 'gridcell', tabIndex: -1, 'aria-colindex': f + 1, data: { field: f } }));
      const num = el('b', { 'aria-hidden': 'true' }, fine ? '.' + (fine + 1) : stepName(i));
      return { cells, at: { bar: b + 1, step: stepName(i) }, node: el('div', { className: 'loop-row' + (i ? fine ? '' : ' beat' : ' first'), role: 'row', 'aria-rowindex': r + 1, data: { row: r } }, num, ...cells) };
    });
    return { rows, node: el('div', { className: 'loop-bar', role: 'presentation' }, el('p', { 'aria-hidden': 'true' }, 'Bar ' + (b + 1)), el('div', { className: 'loop-rows', role: 'presentation' }, ...rows.map((r) => r.node))) };
  }

  function clear() {
    placing = true;  // the focus comes back to the same place, so that is not said again
    for (const { node } of bars.values()) node.remove();
    placing = false;
    bars.clear();
    stop = null;
    marked = new Set();
  }

  // p is null while the notes are being read. all: the bars it has
  function show(p, first, count, all) {
    const had = here(), wide = p ? columnsOf(p) : 1, as = [wide, perBar(), step].join(), cells = p ? cellsOf(p) : null;
    if (as !== made) clear();
    made = as;
    const last = Math.min(first + count, all), mine = clamp(barNow(), 0, all - 1), empty = p ? 'empty' : 'being read';
    for (const [b, x] of bars) if ((b < first || b >= last) && b !== mine) {
      x.node.remove();
      bars.delete(b);
    }
    const wanted = Array.from({ length: last - first }, (_, i) => first + i);
    if (mine < first) wanted.unshift(mine);
    else if (mine >= last) wanted.push(mine);
    let before = null;
    for (const b of wanted.reverse()) {  // from the last to the first, so that each knows what is behind it
      const have = bars.get(b), x = have || barNode(b, wide);
      if (!have) {
        bars.set(b, x);
        box().insertBefore(x.node, before);
      }
      before = x.node;
      x.node.classList.toggle('loop-far', b < first || b >= last);
      x.rows.forEach((r, i) => writeSteps(r.cells, p, cells?.[b * perBar() + i], wide, r.at, empty));
    }
    box().setAttribute('aria-rowcount', all * perBar());
    box().setAttribute('aria-colcount', wide * 2 + 1);
    box().setAttribute('aria-label', 'Steps of ' + nameOf(trackNow()) + ', pattern ' + (slotOf(trackNow()) + 1));
    box().style.setProperty('--bars', count);
    box().style.setProperty('--rows', perBar());
    mark();
    place(had);
  }

  // Makes the cell with the cursor the one where Tab comes to, and gives it the focus. In the same
  // task as what took it away, so that it never falls to the page
  function place(focus) {
    const r = bars.get(Math.floor(cursor.row / perBar()))?.rows[cursor.row % perBar()], node = r?.cells[Math.min(cursor.field, r.cells.length - 1)] || null;
    const was = stop;
    stop = node;
    placing = true;
    if (focus && !node && document.activeElement !== box()) box().focus({ preventScroll: true });
    landOn(node, was, focus);
    placing = false;
  }

  function mark() {
    const s = selection(), now = new Set();
    if (s) for (const [b, x] of bars) x.rows.forEach((r, i) => {
      const row = b * perBar() + i;
      if (row >= s.from && row <= s.to) r.cells.slice(s.left, s.right + 1).forEach((n) => now.add(n));
    });
    marked = markCells(marked, now);
  }

  // A key of the computer. True if it was for the loops
  function key(e) {
    if (e.key === 'Tab' || forReader(e)) return false;
    if (!copyNow() && loopAt(trackNow()) && isTyping(e)) {
      toast(STILL_READ, true);
      return true;
    }
    return loopKey(e);
  }

  const at = (node) => ({ row: Number(node.closest('.loop-row').dataset.row), field: Number(node.dataset.field) });
  const isAt = (to) => to.row === cursor.row && to.field === cursor.field;
  function build() {
    // The focus came from outside, or a screen reader put it on a cell
    box().addEventListener('focusin', (e) => {
      if (placing) return;
      if (e.target === box() || e.target === stop) place(true);
      else if (e.target.dataset.field && !isAt(at(e.target))) moveTo(at(e.target));
    });
    box().addEventListener('focusout', (e) => { if (!placing && e.target !== box() && !box().contains(e.relatedTarget)) leftCell(e.target, stop); });
    // On glass a screen reader makes a click and nothing else. Any other has been here by pointerdown
    box().addEventListener('click', (e) => {
      const cell = e.target.closest('[data-field]');
      if (!cell || e.detail > 0) return;
      if (!isAt(at(cell))) moveTo(at(cell));
      place(true);
    });
  }

  return { build, show, clear, place, mark, key, here, at: () => stop };
})();
