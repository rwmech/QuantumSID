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

// What a cell shows, and what a screen reader says for it. A cell that stays the same is not touched
let lateName = null;  // { node, name } that waits, since nothing is said while a take is recorded
function writeCell(node, words, className, name, title = '') {
  const as = words + '\n' + className + '\n' + name + '\n' + title;
  if (node.was === as) return;
  node.was = as;
  node.firstElementChild?.remove();
  node.className = className;
  text(node, words);
  if (node.title !== title) node.title = title;
  if (node === document.activeElement && hush()) lateName = { node, name };
  else node.setAttribute('aria-label', name);
}
function sayLateName() {
  if (!lateName || hush()) return;
  lateName.node.setAttribute('aria-label', lateName.name);
  lateName = null;
}

const knobOf = (e) => (e.kind === CONTROL ? CONTROLLERS[e.a] || 'Knob ' + e.a : { 2: 'Bend wheel', 3: 'Pressure', 4: 'Sound number', 5: 'Pressure of a key' }[e.kind] || 'Value');

// One row of the notes of p. one: what is in it, from cellsOf(). wide: how many columns of notes there
// are cells for. more: what is said of a note behind its velocity. empty: what is said where there is none
function writeSteps(cells, p, one, wide, more, empty = 'empty') {
  for (let n = 0; n < wide; n++) {
    const there = one?.notes[n], e = there?.[0], nth = n ? ', note ' + (n + 1) : '', first = cells[n * 2], vel = cells[n * 2 + 1];
    if (!e) {
      const held = one?.held[n];
      writeCell(first, held ? ' \u2502 ' : DOTS, 'note', (held ? 'held' : empty) + nth);
      writeCell(vel, '\u00b7\u00b7', 'vel', 'no velocity' + nth);
      continue;
    }
    const { off } = placeOf(p, e), says = spokenNote(e.a), others = there.length > 1;
    writeCell(first, trackerNote(e.a), 'note v' + (n % 3 + 1), says + ', velocity ' + e.b + more(e) + nth, off ? many(Math.abs(off), 'tick') + (off < 0 ? ' early' : ' late') : '');
    if (off && !first.firstElementChild) first.append(el('u', { 'aria-hidden': 'true' }));
    if (off) first.firstElementChild.style.top = 50 + (off / step) * 100 + '%';
    writeCell(vel, hex(e.b), others ? 'vel full more' : 'vel full', 'velocity ' + e.b + ', hex ' + hex(e.b) + ', ' + says + more(e) + nth, others ? many(there.length, 'note') + ' in this step. A finer step shows them' : '');
  }
  const v = one?.values, last = cells[wide * 2];
  if (v?.length) writeCell(last, valueText(v[0]), v.length > 1 ? 'value more' : 'value', knobOf(v[0]) + ' ' + valueOf(v[0]) + ', hex ' + hex(valueOf(v[0])) + more(v[0]), v.length > 1 ? v.map(valueText).join(', ') : '');
  else writeCell(last, DOTS + ' \u00b7\u00b7', 'value none', 'no knob value');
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
  const lengthOf = (e) => (isNote(e) && e.length !== step ? ', ' + stepsLong(e.length) + ' long' : '');

  function barNode(b, wide) {
    const beat = TICKS / step, rows = Array.from({ length: perBar() }, (_, i) => {
      const where = Math.floor(i / beat) + 1, fine = i % beat, r = b * perBar() + i;
      const cells = Array.from({ length: wide * 2 + 1 }, (_, f) => el('span', { role: 'gridcell', tabIndex: -1, 'aria-colindex': f + 2, data: { field: f } }));
      const num = el('b', { role: 'rowheader', 'aria-colindex': 1, 'aria-label': 'Bar ' + (b + 1) + ', step ' + where + (fine ? '.' + (fine + 1) : '') }, fine ? '.' + (fine + 1) : String(where));
      return { cells, node: el('div', { className: 'loop-row' + (i ? fine ? '' : ' beat' : ' first'), role: 'row', 'aria-rowindex': r + 1, data: { row: r } }, num, ...cells) };
    });
    return { rows, node: el('div', { className: 'loop-bar', role: 'presentation' }, el('p', { 'aria-hidden': 'true' }, 'Bar ' + (b + 1)), el('div', { className: 'loop-rows', role: 'presentation' }, ...rows.map((r) => r.node))) };
  }

  function clear() {
    for (const { node } of bars.values()) node.remove();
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
      x.rows.forEach((r, i) => writeSteps(r.cells, p, cells?.[b * perBar() + i], wide, lengthOf, empty));
    }
    box().setAttribute('aria-rowcount', all * perBar());
    box().setAttribute('aria-colcount', wide * 2 + 2);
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
    if (node !== stop) {
      if (stop) stop.tabIndex = -1;
      if (node) node.tabIndex = 0;
      stop = node;
    }
    if (!focus || document.activeElement === node) return;
    placing = true;
    (node || box()).focus({ preventScroll: true });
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
      if (placing || e.target === stop) return;
      if (e.target === box()) place(true);
      else if (e.target.dataset.field && !isAt(at(e.target))) moveTo(at(e.target));
    });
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
