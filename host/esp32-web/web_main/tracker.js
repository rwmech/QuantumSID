/*
 * tracker.js
 * Description: the Tracker, the view of the Looper page that shows a song as rows of steps: a column for
 *              each instrument, the order as a numbered list and the scenes as a grid of numbers
 * Status: complete for the notes, the scenes and the order. Without an order it shows the loops
 * Required: base.js, loops_look.js (where it goes), loops.js (the editor of the notes, DO and SHOW),
 *           song.js (the song, its edits and what is picked) and tracker.css
 *
 * The rows are the song. At each bar a column shows the pattern its instrument plays there, so one
 * pattern can be on the screen many times. The cursor is a place in the song: the block that is
 * picked, `entry` of song.js, and how far into it. sync() finds the pattern there, and gives it to
 * loops.js as the one that is shown, with the row in it. All that edits notes there works on that.
 *
 * Only the beats in sight are on the page. A piece is one beat of one column.
 *
 * Names of scenes and instruments come from outside. They are only ever put on the page as text.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

Object.assign(HELP, {
  'trk_order': ['Order', 'The song as a list, from top to bottom: the number of the block, its scene, how many bars it plays and the bar it starts at. Click a block, and the rows go there. A small square marks the other blocks where the pattern at the cursor plays too, so a change of it is heard there as well. The line under the list says how many there are.', 'On the keyboard: the arrows, a number for the scene or the bars, + and - for the bars, Alt and an arrow moves the block, Insert puts one in front, Delete takes it out, Enter goes to the rows.'],
  'trk_scenes': ['Scenes', 'A row for each scene, a column for each instrument, and in it the number of the pattern it plays. -- is silent, and >> goes on with what it played before.', 'On the keyboard: the arrows, a number for the pattern, - for silent, > for goes on. Shift with up or down goes through them.'],
  'trk_skip': ['Edit step', 'How many rows the cursor goes down after a note was typed. 0 stays, for a chord or to try notes in one place.', 'Take 4 for a bass drum on every beat of 1/16 steps.'],
});

const TRACKER = (() => {
  const REST_MS = 300;    // the cursor has to stay this long on an instrument before the keyboard goes there too
  const TYPE_MS = 1200;   // a number that could go on is taken after this
  const MOST_PX = 8e6;    // no browser shows a page of any height. A song with more rows is shown in parts
  const IN_NOTE = 8;      // characters for a note and its velocity, with the space behind
  const IN_VALUE = 6;     // and for a knob value
  const SKIPS = [0, 1, 2, 3, 4, 6, 8, 12, 16];
  const DOTS = '\u00b7\u00b7\u00b7 \u00b7\u00b7';

  let parts = null;       // the nodes that stay
  let cols = [];          // what is beside each other: { track, there, wide (note columns), x, w, body, now, pieces }
  let at = { track: 0, tick: 0 };  // the cursor: the instrument, and ticks from the start of the block, or of the loops
  let on = -1;            // loopId() of the pattern under the cursor, -1 where nothing plays
  let mine = -1;          // the track whose pick was made here
  let gone = false;       // somebody else took the block out that the cursor was in
  let skip = SKIPS.includes(Number(recall('trk-skip') ?? 1)) ? Number(recall('trk-skip') ?? 1) : 1;

  let tab = recall('trk-tab') === 'scenes' ? 'scenes' : 'order';  // on a small window

  // Where things are -------------------------------------------------------------------------------

  const inSong = () => !!doc?.order.length;
  const tracks = () => units().map((u) => u.place - 1).filter((t) => loopAt(t)).sort((a, b) => a - b);
  // Bars of all that is shown
  const allBars = () => (inSong() ? totalBars() : Math.max(1, ...tracks().map((t) => barsOf(t, slotOf(t)) || 1)));
  const startTick = () => (inSong() ? startOf(Math.max(entry, 0)) * barTicks() : 0);
  const rowNow = () => Math.floor((startTick() + at.tick) / step);
  const beatRows = () => TICKS / step;

  // What each track plays in each block, worked out once for a song
  let playedFor = '';
  const playedBy = new Map();
  function plays(track) {
    const now = songEra + '/' + songMade + '/' + songVersion;
    if (now !== playedFor) playedBy.clear();
    playedFor = now;
    if (!playedBy.has(track)) playedBy.set(track, played(track));
    return playedBy.get(track);
  }

  // The pattern a track plays in a bar and the bar of it, or null where it plays nothing
  function what(track, bar, e = inSong() ? entryAt(bar) : -1) {
    if (!inSong()) {
      const slot = slotOf(track);
      return bar < (barsOf(track, slot) || 1) ? { slot, bar, on: false } : null;
    }
    const r = plays(track)[e];
    return r && r.play >= 0 ? { slot: r.play, bar: (bar - r.since) % (barsOf(track, r.play) || 1), on: r.on, since: r.since } : null;
  }

  // The cursor of loops.js is a row of a pattern. It is set from the place in the song
  let asSong = false;
  function sync() {
    const all = tracks(), before = on, was = at.track;
    if (inSong() !== asSong) {  // from the loops to the song, or back: another place altogether
      asSong = !asSong;
      at.tick = 0;
      gone = false;
      setTimeout(seeCursor);
    }
    if (all.length && !all.includes(at.track)) at.track = all.includes(trackOnBoard()) ? trackOnBoard() : all[0];
    if (inSong() && entry < 0 && !gone) entry = 0;
    const most = (inSong() ? doc.order[entry]?.[1] ?? 1 : barsOf(at.track, slotOf(at.track)) || 1) * barTicks();
    at.tick = clamp(at.tick, 0, most - 1);
    const place = startTick() + at.tick, bar = Math.floor(place / barTicks());
    const w = gone || !all.length ? null : what(at.track, bar);
    if (mine >= 0 && (mine !== at.track || !w)) {
      picks.delete(mine);
      mine = -1;
    }
    on = w ? loopId(at.track, w.slot) : -1;
    if (on !== before || was !== at.track) anchor = null;
    if (!w) return;
    if (inSong()) {
      picks.set(at.track, w.slot);
      mine = at.track;
    }
    cursor = { row: Math.floor((w.bar * barTicks() + (place % barTicks())) / step), field: cursor.field };
    const p = copyOf(at.track, w.slot);
    if (p) cursor.field = clamp(cursor.field, 0, valueField(p));
  }

  // Note columns of an instrument: as many as any of its patterns needs, so that its rows are in line
  function columns(track = at.track) {
    let most = 3;
    for (const p of patternsOf(track)) for (const e of p.events) if (isNote(e) && e.column >= most) most = e.column + 1;
    return most;
  }
  function patternsOf(track) {
    const slots = inSong() ? new Set(plays(track).map((r) => r.play)) : [slotOf(track)];
    return [...slots].map((slot) => slot >= 0 && copyOf(track, slot)).filter(Boolean);
  }

  // The cursor moves -----------------------------------------------------------------------------

  // To a row of the song. The block it is in is picked, and so is its scene
  function goTo(row, field = cursor.field, track = at.track) {
    const most = allBars() * perBar(), to = clamp(row, 0, most - 1), bar = Math.floor(to / perBar());
    gone = false;
    anchor = null;
    if (inSong()) entry = entryAt(bar);
    at = { track, tick: to * step - startTick() };
    cursor.field = field;
    sync();
    if (inSong()) cell = { scene: doc.order[entry][0], track: at.track };
    moved();
  }

  // The instrument the keyboard plays goes with it, once it stays
  let resting = 0;
  function moved(see = true) {
    if (headRow() >= 0) follows = false;  // somebody works here now
    clearTimeout(resting);
    resting = setTimeout(rests, REST_MS);
    dirty = sideDirty = true;
    if (see) seeCursor();
    showEditor();
  }
  function rests() {
    clearTimeout(resting);
    resting = 0;
    if (tracks().includes(at.track) && at.track !== (chose?.track ?? trackOnBoard())) chooseOnBoard(at.track);
  }

  // A cursor of loops.js that was moved within its pattern, as Shift with the arrows and Alt do it.
  // It stays in the same round of the pattern, and where the instrument plays it
  function rowTo(from, to) {
    if (on < 0) return;
    const before = anchor, now = rowNow(), here = what(at.track, Math.floor(now / perBar())), by = Math.sign(to.row - from.row);
    const first = Math.floor(now / perBar()) - here.bar;  // the bar where this round of it began
    const same = (row) => {
      const bar = Math.floor(row / perBar()), w = row >= 0 && row < allBars() * perBar() ? what(at.track, bar) : null;
      return !!w && w.slot === here.slot && w.since === here.since && bar - w.bar === first;
    };
    let row = now + to.row - from.row;
    while (row !== now && !same(row)) row -= by;  // the pattern may be cut off before its end
    if (inSong()) entry = entryAt(Math.floor(row / perBar()));
    at.tick = row * step - startTick();
    sync();
    anchor = before;
    moved();
  }

  const after_ = (field) => goTo(rowNow() + skip, field);

  // To the next field, and over the edge to the next instrument
  function aside(by) {
    const p = copyNow(), last = p ? valueField(p) : columns() * 2, to = cursor.field + by;
    if (to >= 0 && to <= last) goTo(rowNow(), to);
    else {
      const next = beside(by);
      if (next !== undefined) goTo(rowNow(), by > 0 ? 0 : columns(next) * 2, next);
    }
  }
  const beside = (by) => tracks()[tracks().indexOf(at.track) + by];

  function toTrack(track) {
    if (!tracks().includes(track)) return;
    at.track = track;
    cell.track = track;
    cursor.field = 0;
    sync();
    moved();
  }

  // The rest of this column, up to the end of the pattern, goes a row down or up. What falls out is gone
  function push(by) {
    const p = copyNow();
    if (!p) return;
    const values = cursor.field === valueField(p), column = cursor.field >> 1, all = ticksOf(p), rows = rowsOf(p);
    const list = [];
    for (const e of p.events) {
      if (e.at >= all || (values ? isNote(e) : !isNote(e) || e.column !== column)) continue;
      const { row } = placeOf(p, e);
      if (row < cursor.row) continue;
      const out = by > 0 ? row === rows - 1 : row === cursor.row;
      list.push(out ? { out: e } : { out: e, in: { ...e, at: mod(e.at + by * step, all) } });
    }
    change(list);
  }

  // Keys of the computer -------------------------------------------------------------------------

  const plain = (e) => !e.altKey && !e.ctrlKey && !e.metaKey;

  // Those of the rows. The notes, their velocity and all that edits them are those of loops.js
  function key(e) {
    if (e.key === 'Tab') {
      const next = e.target === parts.scroll && plain(e) ? beside(e.shiftKey ? -1 : 1) : undefined;
      if (next !== undefined) goTo(rowNow(), 0, next);
      return next !== undefined;  // behind the last one the focus leaves the rows
    }
    if (plain(e) && e.shiftKey) {  // selects, in this pattern
      const by = { ArrowUp: [-1, 0], ArrowDown: [1, 0], ArrowLeft: [0, -1], ArrowRight: [0, 1], PageUp: [-perBar(), 0], PageDown: [perBar(), 0] }[e.key];
      if (by) moveBy(...by, true);
      else if (e.key === 'Home' || e.key === 'End') moveTo({ row: e.key === 'Home' ? 0 : 1e6, field: cursor.field }, true);
      else if (e.key === 'Delete' || e.key === 'Insert') { if (!e.repeat) push(e.key === 'Delete' ? -1 : 1); }
      else if (e.key === ' ') { if (!e.repeat) DO.trkHere(); }
      else return note(e);
      return true;
    }
    if (plain(e)) {
      const to = { ArrowUp: -1, ArrowDown: 1, PageUp: -perBar(), PageDown: perBar(), Home: -1e9, End: 1e9 }[e.key];
      if (to) goTo(rowNow() + to);
      else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') aside(e.key === 'ArrowLeft' ? -1 : 1);
      else if (e.key === 'Insert') { if (!e.repeat) push(1); }
      else return note(e);
      return true;
    }
    return note(e);
  }

  // A key that types says why it does nothing where there is no pattern
  function note(e) {
    if (copyNow() || !plain(e) || e.repeat || !(LOW_KEYS.includes(e.code) || HIGH_KEYS.includes(e.code) || /^[0-9a-f]$/i.test(e.key))) return loopKey(e);
    toast(gone ? 'The block the cursor was in is gone. Go to a row first' : on < 0 ? nameOf(at.track) + ' is silent here. Give it a pattern in the scene first' : 'These notes are still being read. Try again in a moment');
    return true;
  }

  // A number that is typed into the order or the scenes. It is one edit, however many digits it has
  let typed = null;  // { what, digits, timer }
  let column = 'scene';  // of the order, where a number goes: 'scene' or 'bars'
  function digit(what_, d, most) {
    if (typed?.what !== what_) take();
    clearTimeout(typed?.timer);
    typed = { what: what_, digits: (typed?.digits || '') + d };
    const long = String(most).length;
    sideDirty = true;
    if (typed.digits.length >= long || Number(typed.digits) * 10 > most) take();
    else typed.timer = setTimeout(take, TYPE_MS);
  }
  function take() {
    if (!typed) return;
    const { what: what_, digits, timer } = typed, n = Number(digits);
    clearTimeout(timer);
    typed = null;
    sideDirty = true;
    if (!digits) return;
    if (what_ === 'cell') {
      if (n < 1 || n > SLOTS) toast('Patterns go from 1 to ' + SLOTS);
      else setCell(n - 1);
    } else if (!doc?.order[entry]) toast('The block you were typing for is gone, so nothing was changed');
    else if (what_ === 'bars') {
      if (n < 1 || n > MOST.bars) toast('A block has 1 to ' + MOST.bars + ' bars');
      else setBars(entry, n);
    } else if (!doc.scenes[n - 1]) toast('There is no scene ' + n + ' yet');
    else if (doc.order[entry][0] !== n - 1) editSong('setEntry', { entry, scene: n - 1 });
  }
  function dropTyped() {
    clearTimeout(typed?.timer);
    typed = null;
    sideDirty = true;
  }

  function setCell(play) {
    if (!doc?.scenes[cell.scene] || doc.scenes[cell.scene].cells[cell.track] === play) return;
    editSong('setCell', { ...cell, play });
  }
  const stepped = (play, by) => clamp(play + by, ON, SLOTS - 1);
  // Held down it is one edit, as keyBars() of song.js
  function keyCell(e, by) {
    const now = doc.scenes[cell.scene].cells[cell.track], play = stepped(now, by);
    if (play === now) return;
    if (goesOn(e)) {
      heldEdit.body.play = play;
      APPLY.setCell(doc, heldEdit.body);
      songMade++;
      songChanged();
      showLoops();
    } else if (!e.repeat) holdEdit(e, 'setCell', { ...cell, play });
  }

  function sideKey(e) {
    if (e.altKey && /^Arrow(Left|Right)$/.test(e.key)) e.preventDefault();  // else the browser leaves the page
    if (e.key === ' ' && e.target.closest('button')) pressed = true;  // until it is up, which is the click
    if (e.target.closest('input, select')) {
      if (!forAll(e) || e.key === ' ') e.stopPropagation();
      return;
    }
    const list = e.target === parts.list, grid = e.target === parts.grid;
    if (e.target === parts.side && /^Arrow(Up|Down)$/.test(e.key) && plain(e)) {
      e.preventDefault();
      e.stopPropagation();
      [parts.list, parts.grid].find((n) => n.getClientRects().length)?.focus({ preventScroll: true });
      return;
    }
    if (typed && !/^\d$/.test(e.key) && !['Shift', 'Control', 'Alt', 'Meta'].includes(e.key)) {
      if (e.key === 'Escape' || e.key === 'Backspace') {
        dropTyped();
        e.preventDefault();
        e.stopPropagation();
        return;
      }
      take();
    }
    const did = (e.key === 'Enter' && e.repeat) || (list ? listKey(e) : grid ? gridKey(e) : false);
    if (!did && forAll(e)) return;
    if (did) e.preventDefault();
    e.stopPropagation();
  }

  function listKey(e) {
    const n = entry, last = (doc?.order.length || 0) - 1;
    const by = { ArrowUp: -1, ArrowDown: 1, ArrowLeft: -1, ArrowRight: 1 }[e.key];
    if (by && e.altKey) {  // always, else the browser leaves the page
      if (doc?.order[n]) keyMove(e, n, by);
      return true;
    }
    if (!doc || !plain(e)) return false;
    if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') column = by < 0 ? 'scene' : 'bars';
    else if (e.key === 'Insert') { if (!e.repeat) DO.trkInsert(); }
    else if (last < 0) return false;
    else if (e.key in { ArrowUp: 1, ArrowDown: 1, PageUp: 1, PageDown: 1, Home: 1, End: 1 }) {
      const to = clamp(by ? n + by : { PageUp: n - 8, PageDown: n + 8, Home: 0, End: last }[e.key], 0, last);
      if (to !== n) pickEntry(to, true);
    } else if (!doc.order[n]) return false;
    else if (e.key === '+' || e.key === '=') keyBars(e, n, 1);
    else if (e.key === '-') keyBars(e, n, -1);
    else if (e.key === 'Delete' || e.key === 'Backspace') { if (!e.repeat) editSong('deleteEntry', { entry: n }); }  // one for each time it is pressed
    else if (e.key === 'Enter') parts.scroll.focus({ preventScroll: true });
    else if (/^\d$/.test(e.key)) { if (!e.repeat) digit(column, e.key, column === 'bars' ? MOST.bars : MOST.scenes); }
    else return false;
    sideDirty = true;
    return true;
  }

  function gridKey(e) {
    const by = { ArrowUp: -1, ArrowDown: 1, ArrowLeft: -1, ArrowRight: 1 }[e.key];
    if (by && e.altKey) return true;
    if (!doc?.scenes[cell.scene] || !plain(e)) return false;
    const all = lanes(), upright = e.key === 'ArrowUp' || e.key === 'ArrowDown';
    if (upright && e.shiftKey) keyCell(e, -by);
    else if (upright) {
      const to = clamp(cell.scene + by, 0, doc.scenes.length - 1);
      if (to !== cell.scene) pickCell(to, cell.track);
    } else if (by) {
      const to = all[all.indexOf(cell.track) + by];
      if (to !== undefined) pickCell(cell.scene, to);
    } else if (/^\d$/.test(e.key)) { if (!e.repeat) digit('cell', e.key, SLOTS); }
    else if (['-', 'Delete', 'Backspace'].includes(e.key)) { if (!e.repeat) setCell(SILENT); }
    else if (e.key === '>' || e.key === '.') { if (!e.repeat) setCell(ON); }
    else if (e.key === 'Enter') {  // to the first block that plays it
      const first = doc.order.findIndex(([s]) => s === cell.scene);
      if (first < 0) toast(sceneName(cell.scene) + ' is not in the order yet');
      else {
        const { track } = cell;
        pickEntry(first);
        if (tracks().includes(track)) toTrack(track);
        parts.scroll.focus({ preventScroll: true });
      }
    } else return false;
    return true;
  }

  // What the keys do -------------------------------------------------------------------------------

  Object.assign(DO, {
    trkHere: () => { if (inSong() && !gone) playFrom(Math.floor(rowNow() / perBar())); },
    trkEntry: (track, node) => {
      const e = Number(node.dataset.entry), to = node.dataset.col;
      if (!doc?.order[e]) return;
      take();
      column = to === 'bars' ? 'bars' : 'scene';
      pickEntry(e, true);
    },
    // In front of the block that is picked, the same scene once more, and then a number makes it another
    trkInsert: () => {
      if (!doc?.scenes.length) return;
      const n = entry < 0 ? doc.order.length : entry;
      column = 'scene';
      addEntry(doc.order[n]?.[0] ?? cell.scene, n);
      parts.list.focus({ preventScroll: true });
    },
    trkCell: (track, node) => {
      const scene = Number(node.dataset.scene), to = node.dataset.col;
      if (!doc?.scenes[scene]) return;
      take();
      pickCell(scene, to === undefined ? cell.track : Number(to));
    },
    trkLess: onScene(() => setCell(stepped(doc.scenes[cell.scene].cells[cell.track], -1))),
    trkMore: onScene(() => setCell(stepped(doc.scenes[cell.scene].cells[cell.track], 1))),
    // Where an instrument is silent: its next empty pattern goes into the scene
    trkNew: () => {
      const e = entry, slot = Array.from({ length: SLOTS }, (_, s) => s).find((s) => isEmpty(at.track, s) && !doc?.scenes.some((x) => x.cells[at.track] === s));
      if (!doc?.order[e]) return;
      if (slot === undefined) toast('All ' + SLOTS + ' patterns of ' + nameOf(at.track) + ' are in use');
      else editSong('setCell', { scene: doc.order[e][0], track: at.track, play: slot });
    },
    // Where there is no room for the order and the scenes, one of them is shown
    trkTab: (track, node) => {
      tab = parts.side.dataset.tab = node.dataset.tab;
      remember('trk-tab', tab);
      sideDirty = true;
      paintLoops();
    },
    trkSkip: (track, node) => { skip = Number(node.value); remember('trk-skip', skip); },
  });

  // Where else the pattern at the cursor plays: the blocks with it, the one of the cursor too
  const alsoIn = () => (on < 0 || !inSong() ? [] : plays(at.track).flatMap((r, e) => (r.play === on >> 4 ? [e] : [])));

  const alsoWords = (all) => 'Pattern ' + ((on >> 4) + 1) + (all.length > 1 ? ', in ' + all.length + ' blocks' : '');

  const wordOf = (play) => (play === SILENT ? '--' : play === ON ? '>>' : String(play + 1).padStart(2, '0'));
  const withCell = (n) => { n.disabled = !doc?.scenes[cell.scene]; };
  Object.assign(SHOW, {
    trkHere: (n) => { n.disabled = !inSong() || gone; },
    trkInsert: (n) => { n.disabled = !doc?.scenes.length; },
    trkTotal: (n) => text(n, !doc ? '' : many(doc.order.length, 'block') + ', ' + many(totalBars(), 'bar')),
    trkCellWhat: (n) => text(n, doc?.scenes[cell.scene] ? (unitAt(cell.track + 1) ? nameOf(cell.track) : 'Place ' + (cell.track + 1)) + ' in ' + sceneName(cell.scene) : ''),
    trkCell: (n) => text(n, doc?.scenes[cell.scene] ? wordOf(doc.scenes[cell.scene].cells[cell.track]) : '..'),
    trkLess: (n) => { n.disabled = !(doc?.scenes[cell.scene]?.cells[cell.track] > ON); },
    trkMore: (n) => { n.disabled = !(doc?.scenes[cell.scene]?.cells[cell.track] < SLOTS - 1); },
    trkTab: (n) => press(n, n.dataset.tab === tab),
    trkSkip: (n) => fillSelect(n, SKIPS.map((s) => [s, s]), skip),
    // The same words under the order, beside the square that marks those blocks, and in the line of the cursor
    trkAlso: (n) => {
      const all = alsoIn();
      text(n, on < 0 ? '' : alsoWords(all));
      n.title = all.length > 1 ? 'A change here is heard in the blocks ' + all.map((e) => e + 1).join(', ') : '';
      n.classList.toggle('trk-many', all.length > 1);
    },
    // What an instrument plays where the song is, or where the cursor is
    trkPlays: (n, track) => {
      const row = headRow(track), bar = Math.floor(clamp(row >= 0 ? row : rowNow(), 0, allBars() * perBar() - 1) / perBar()), w = what(track, bar);
      const muted = loopAt(track)?.mute ? ', muted' : '';
      text(n, !unitAt(track + 1)?.here ? 'Away' : w ? (w.on ? '\u2192 ' : '') + 'P' + String(w.slot + 1).padStart(2, '0') + ' ' + many(barsOf(track, w.slot) || 1, 'bar') + muted : 'Silent' + muted);
    },
    trkName: (n, track) => text(n, nameOf(track)),
  });
  for (const name of ['arrCopyScene', 'arrDeleteScene', 'arrAdd']) SHOW[name] = withCell;
  freeKeys('trk');
  FREE.delete('trkPlays');

  // How it is laid out -----------------------------------------------------------------------------

  const { key: k, show: shown, set, small, pick } = LOOK.editor;
  const labelled = (node, words) => { node.setAttribute('aria-label', words); node.title = words; return node; };

  function build() {
    boxOf('trktools').append(
      k('trkHere', 'Play from the cursor', { show: 'trkHere' }), k('arrFollow', 'Follow', { show: 'arrFollow' }),
      set(k('record', el('span', { className: 'loop-dot' }), { show: 'record' }, 'loop-rec'), k('retry', 'Retry', { show: 'retry' })),
      set(k('quantise', '', { show: 'quantise' }), k('pick', 'Select', { show: 'pick' })),
      el('div', { className: 'loop-set trk-loops' }, small('Pattern', 'loop_pattern'), el('div', { className: 'loop-set', role: 'group', 'aria-label': 'Pattern', data: { show: 'patterns' } }), k('usePattern', 'Use this one', { show: 'usePattern' })));
    parts = {
      list: el('div', { className: 'trk-list', tabIndex: 0, role: 'grid', 'aria-label': 'Order of the song' }),
      grid: el('div', { className: 'trk-grid', tabIndex: 0, role: 'grid', 'aria-label': 'Scenes' }),
      empty: el('div', { className: 'trk-empty', hidden: true }),
      heads: el('div', { className: 'trk-heads' }),
      corner: el('p', { className: 'trk-corner' }),
      nums: el('div', { className: 'trk-nums' }),
      body: el('div', { className: 'trk-body' }),
      now: el('i', { className: 'trk-now', hidden: true }),
      cursor: el('i', { className: 'trk-cursor', hidden: true }),
      picked: el('i', { className: 'trk-picked', hidden: true }),
      ruler: el('span', { className: 'trk-probe', 'aria-hidden': 'true' }, '0'.repeat(100)),
    };
    parts.paper = el('i', { className: 'trk-paper' });
    parts.body.append(parts.paper, parts.now, parts.picked, parts.cursor);
    parts.top = el('div', { className: 'trk-top' }, parts.corner, parts.heads);
    parts.inner = el('div', { className: 'trk-inner' }, parts.top, el('div', { className: 'trk-under' }, parts.nums, parts.body), parts.ruler);
    parts.scroll = el('div', { className: 'trk-rows', tabIndex: 0, role: 'application', 'aria-label': 'Rows of the song' }, parts.inner);
    parts.name = el('input', { type: 'text', maxLength: MOST.name, 'aria-label': 'Name of the scene', placeholder: 'Name', autocomplete: 'off', data: { do: 'arrName' } });
    parts.orderTools = el('div', { className: 'trk-tools' }, shown('trkAlso', 'p', 'trk-same'),
      set(labelled(k('arrLess', '\u2212', { show: 'arrLess' }), 'A bar shorter'), shown('arrBars', 'output', 'loop-value'), labelled(k('arrMore', '+', { show: 'arrMore' }), 'A bar longer')),
      pick('arrTo', 'Scene of the block'),
      el('div', { className: 'loop-set trk-five' }, k('trkInsert', 'Insert', { show: 'trkInsert' }), k('arrCopy', 'Copy', { show: 'arrCopy' }), k('arrDelete', 'Delete', { show: 'arrDelete' }), k('arrBack', 'Up', { show: 'arrBack' }), k('arrForth', 'Down', { show: 'arrForth' })));
    parts.sceneTools = el('div', { className: 'trk-tools' },
      set(shown('trkCellWhat', 'span', 'loop-label'), labelled(k('trkLess', '\u2212', { show: 'trkLess' }), 'The pattern before'), shown('trkCell', 'output', 'loop-value'), labelled(k('trkMore', '+', { show: 'trkMore' }), 'The next pattern')),
      parts.name, set(k('arrAdd', 'To the order', { show: 'arrAdd' }), k('arrCopyScene', 'Copy', { show: 'arrCopyScene' }), k('arrDeleteScene', 'Delete', { show: 'arrDeleteScene' })));
    parts.side = el('div', { className: 'trk-side', tabIndex: -1, data: { tab } },
      el('div', { className: 'trk-tabs', role: 'group', 'aria-label': 'What is shown beside the rows' }, ...[['order', 'Order'], ['scenes', 'Scenes']].map(([which, words]) => k('trkTab', words, { show: 'trkTab', tab: which }))),
      el('section', { className: 'trk-order', 'aria-label': 'Order' },
        el('div', { className: 'trk-headline' }, el('h2', {}, 'Order'), small('', 'trk_order'), shown('trkTotal', 'span', 'loop-label loop-push'), k('arrRepeat', 'Repeat', { show: 'arrRepeat' })),
        parts.empty, parts.list, parts.orderTools),
      el('section', { className: 'trk-scenes', 'aria-label': 'Scenes' },
        el('div', { className: 'trk-headline' }, el('h2', {}, 'Scenes'), small('', 'trk_scenes'), el('div', { className: 'loop-push' }, k('arrFromLoops', 'From loops'), k('arrNew', '+ Scene'))),
        parts.grid, parts.sceneTools));
    const { side } = parts;
    boxOf('trk').append(side, parts.scroll);

    side.addEventListener('keydown', sideKey);
    side.addEventListener('focusout', take);
    // After a press the keys of the computer go on in the list or the grid
    side.addEventListener('click', (e) => {
      if (e.detail > 0 && e.target.closest('button')) (e.target.closest('.trk-order') ? parts.list : parts.grid).focus({ preventScroll: true });
    });
    parts.scroll.addEventListener('scroll', () => {
      if (Math.abs(parts.scroll.scrollTop - scrolledTo) > 1) follows = false;
      dirty = true;
    });
    // A mouse sets the cursor as it goes down, and selects when it moves. A finger may be scrolling
    parts.scroll.addEventListener('pointerdown', (e) => {
      if (e.pointerType !== 'mouse' || e.button > 0) return;
      dragging = !!put(e, e.shiftKey);
    });
    parts.scroll.addEventListener('pointermove', (e) => { if (dragging && e.buttons & 1) put(e, true); });
    addEventListener('pointerup', () => { dragging = false; });
    parts.scroll.addEventListener('click', (e) => { if (e.pointerType !== 'mouse') put(e, false); });
    addEventListener('resize', () => { measured = ''; dirty = true; });
    addEventListener('skin', () => { measured = ''; dirty = true; });
  }

  // The rows ---------------------------------------------------------------------------------------

  let dirty = true, sideDirty = true, scrolledTo = 0, measured = '', dragging = false;
  let size = { row: 21, ch: 8, top: 40 };  // pixels: of a row, of a character, and of what stands over the rows
  let base = 0;  // the first bar that is on the page, which is not 0 only in a song that is too long
  const versions = new Map();  // by loopId(): counts the changes of its notes
  const cellCache = new Map();

  const partBars = () => Math.max(1, Math.min(allBars() - base, Math.floor(MOST_PX / size.row / perBar())));
  const yOf = (row) => (row - base * perBar()) * size.row;
  const fieldAt = (field, wide) => (field === wide * 2 ? 1 + wide * IN_NOTE : 1 + (field >> 1) * IN_NOTE + (field % 2) * 4);
  const fieldLong = (field, wide) => (field === wide * 2 ? IN_VALUE : field % 2 ? 2 : 3);

  function measure() {
    const now = [innerWidth, innerHeight, devicePixelRatio, parts.scroll.clientWidth].join();
    if (now === measured) return;
    measured = now;
    // The page is as high as the window from here on, so that only the rows scroll
    const top = looper().getBoundingClientRect().top + scrollY;
    looper().style.setProperty('--trk-high', 'calc(100vh - ' + Math.round(top) + 'px)');
    size = { row: parseFloat(getComputedStyle(parts.scroll).getPropertyValue('--row')) || 21, ch: parts.ruler.getBoundingClientRect().width / 100 || 8, top: parts.top.offsetHeight };
    laidOut = '';
  }

  // The shades of beats and bars, by the step and the beats in a bar
  function shade() {
    parts.body.style.setProperty('--beat', beatRows() * size.row + 'px');
    parts.body.style.setProperty('--bar', perBar() * size.row + 'px');
  }

  // The columns are made again when another instrument is there or one needs more room
  let laidOut = '';
  function layOut() {
    const all = lanes().map((t) => ({ track: t, there: !!loopAt(t) && !!unitAt(t + 1) })).map((c) => ({ ...c, wide: c.there ? columns(c.track) : 0 }));
    const now = JSON.stringify([all, size.ch]);
    if (now === laidOut) return;
    laidOut = now;
    for (const c of cols) c.body.remove();
    let x = 0;
    cols = all.map((c) => {
      const w = Math.ceil((c.there ? c.wide * IN_NOTE + IN_VALUE + 2 : 11) * size.ch) + 1;
      const made = { ...c, x, w, pieces: new Map(), body: el('div', { className: 'trk-col' }), now: el('i', { className: 'trk-now', hidden: true }) };
      made.body.style.left = x + 'px';
      made.body.style.width = w + 'px';
      made.body.append(made.now);
      x += w;
      return made;
    });
    parts.body.append(...cols.map((c) => c.body));
    parts.body.style.width = parts.heads.style.width = x + 'px';
    const heads = all.map((c) => c.track + (c.there ? '' : '-')).join();
    if (parts.heads.dataset.was !== heads) {
      parts.heads.dataset.was = heads;
      parts.heads.replaceChildren(...all.map((c) => (c.there
        ? el('div', { className: 'trk-head', data: { track: c.track } }, k('choose', el('b', {}, String(c.track + 1).padStart(2, '0')), { show: 'choose' }, 'trk-who'), k('mute', 'M', { show: 'mute' }, 'loop-mute'), k('solo', 'S', { show: 'solo' }))
        : el('div', { className: 'trk-head trk-gone quiet' }, el('b', {}, String(c.track + 1).padStart(2, '0')), 'No instrument'))));
      for (const h of $$('.trk-who', parts.heads)) h.append(el('span', {}, shown('trkName'), shown('trkPlays', 'span', 'trk-plays')));
      paintLoops();
    }
    [...parts.heads.children].forEach((h, i) => { h.style.width = cols[i].w + 'px'; });
  }

  // The rows of a pattern by step, kept as long as its notes are the same
  function cellsFor(track, slot) {
    const id = loopId(track, slot), p = copies.get(id);
    if (!p) return null;
    const as = [versions.get(id) || 0, step, state.clock.beats].join(), have = cellCache.get(id);
    if (have && have.p === p && have.as === as) return have.rows;
    if (cellCache.size > 48) cellCache.clear();
    const rows = cellsOf(p);
    cellCache.set(id, { p, as, rows });
    return rows;
  }

  // One row of one instrument. What is empty is one piece of text
  function rowOf(p, one, wide) {
    const row = el('p');
    let words = ' ';
    const put_ = (what_, className, title) => {
      if (words) row.append(words);
      words = '';
      const s = el('span', { className }, what_);
      if (title) s.title = title;
      row.append(s);
      return s;
    };
    for (let c = 0; c < wide; c++) {
      const there = one?.notes[c], e = there?.[0];
      if (!e) words += (one?.held[c] ? ' \u2502  \u00b7\u00b7' : DOTS) + '  ';
      else {
        const { off } = placeOf(p, e), n = put_(trackerNote(e.a), 'v' + (c % 3 + 1), off ? many(Math.abs(off), 'tick') + (off < 0 ? ' early' : ' late') : '');
        if (off) {
          const mark = el('u');
          mark.style.top = 50 + (off / step) * 100 + '%';
          n.append(mark);
        }
        words = ' ';
        put_(hex(e.b), there.length > 1 ? 'vel more' : 'vel', there.length > 1 ? many(there.length, 'note') + ' in this step. A finer step shows them' : '');
        words = '  ';
      }
    }
    const v = one?.values;
    if (v?.length) put_(valueText(v[0]), v.length > 1 ? 'value more' : 'value', v.length > 1 ? v.map(valueText).join(', ') : '');
    else words += DOTS;
    if (words) row.append(words);
    return row;
  }

  // What is in a piece, as text to compare: made again only when that is another one
  function pieceFor(c, beat) {
    const { beats } = state.clock, bar = Math.floor(beat / beats), w = c.there ? what(c.track, bar) : null;
    if (!w) return null;
    const id = loopId(c.track, w.slot), have = copies.has(id), none = !have && isEmpty(c.track, w.slot);
    return { as: [id, w.bar, have ? versions.get(id) || 0 : none ? 'none' : 'waits', copies.get(id)?.asked, step, c.wide].join(), w, have, none };
  }

  function fill(node, c, beat, piece) {
    const n = beatRows(), from = piece.w.bar * perBar() + (beat % state.clock.beats) * n;
    const p = copyOf(c.track, piece.w.slot), rows = piece.have ? cellsFor(c.track, piece.w.slot) : null;
    node.classList.toggle('trk-waits', !rows && !piece.none);
    node.replaceChildren(...Array.from({ length: n }, (_, i) => rowOf(p, rows?.[from + i], c.wide)));
  }

  function numbers(node, beat) {
    const { beats } = state.clock, bar = Math.floor(beat / beats), n = beatRows();
    node.replaceChildren(...Array.from({ length: n }, (_, i) => el('p', { className: i || beat % beats ? '' : 'trk-barnum' }, i ? '.' + (i + 1) : beat % beats ? String(beat % beats + 1) : String(bar + 1))));
    if (!inSong()) return;
    const e = entryAt(bar), first = beat % beats === 0 && startOf(e) === bar;
    node.style.setProperty('--sc', 'var(' + colourOf(doc.order[e][0]) + ')');
    node.classList.add('trk-inscene');
    node.classList.toggle('trk-first', first);
    if (first) node.firstChild.title = 'Block ' + (e + 1) + ', ' + sceneName(doc.order[e][0]);
  }

  // Puts the beats that are in sight on the page, and takes the others away
  function drawRows() {
    const { scroll } = parts, beat = beatRows() * size.row, high = scroll.clientHeight - size.top, { beats } = state.clock;
    if (high <= 0) return;
    shift(Math.floor(scroll.scrollTop / size.row / perBar()) + base);
    const first = Math.max(0, Math.floor(scroll.scrollTop / beat) - 1) + base * beats;
    const last = Math.min((base + partBars()) * beats, Math.ceil((scroll.scrollTop + high) / beat) + 1 + base * beats);
    const left = scroll.scrollLeft, right = left + scroll.clientWidth;
    const { nums } = parts, was = nums.pieces || (nums.pieces = new Map()), numbered = [songMade, songVersion, songEra, step, beats, inSong()].join();
    sweep(was, first, last);
    for (let b = first; b < last; b++) {
      let node = was.get(b);
      if (node?.dataset.as === numbered) continue;
      node?.remove();
      node = el('div', { className: 'trk-beat', data: { as: numbered } });
      node.style.top = (b - base * beats) * beat + 'px';
      numbers(node, b);
      nums.append(node);
      was.set(b, node);
    }
    for (const c of cols) {
      const seen = c.x < right && c.x + c.w > left - 60;
      sweep(c.pieces, seen ? first : 0, seen ? last : 0);
      if (!seen) continue;
      for (let b = first; b < last; b++) {
        const piece = pieceFor(c, b), have = c.pieces.get(b);
        if (!piece) {
          have?.node.remove();
          c.pieces.delete(b);
          continue;
        }
        const top = (b - base * beats) * beat;
        if (have?.as === piece.as && have.top === top) continue;
        const node = have?.node || el('div', { className: 'trk-beat' });
        node.style.top = top + 'px';
        fill(node, c, b, piece);
        if (!have) c.body.append(node);
        c.pieces.set(b, { node, as: piece.as, top });
      }
      c.body.classList.toggle('trk-muted', !!loopAt(c.track)?.mute);
    }
  }
  function sweep(pieces, first, last) {
    for (const [b, piece] of pieces) {
      if (b >= first && b < last) continue;
      (piece.node || piece).remove();
      pieces.delete(b);
    }
  }

  // Another part of a song that is too long for one page, with this bar in its middle
  function shift(bar, always = false) {
    const all = allBars(), room = Math.floor(MOST_PX / size.row / perBar());
    const near = (bar - base < room * 0.05 && base > 0) || (bar - base > room * 0.95 && base + room < all);
    const to = all <= room ? 0 : near || always ? clamp(bar - (room >> 1), 0, all - room) : clamp(base, 0, all - room);
    if (to === base) return;
    const { scroll } = parts, was = scroll.scrollTop;
    const by = (to - base) * perBar() * size.row;
    base = to;
    for (const c of cols) sweep(c.pieces, 0, 0);
    sweep(parts.nums.pieces || new Map(), 0, 0);
    high_();
    scrollTo_(was - by);
  }

  function high_() {
    const h = partBars() * perBar() * size.row, { body, nums } = parts;
    if (body.style.height === h + 'px') return;
    body.style.height = nums.style.height = h + 'px';
  }

  function drawCursor() {
    const c = cols.find((x) => x.track === at.track && x.there), { cursor: node, picked } = parts, wide = c?.wide ?? 3;
    node.hidden = !c || gone;
    picked.hidden = node.hidden || !anchor;
    if (node.hidden) return;
    const row = rowNow(), field = Math.min(cursor.field, wide * 2);
    const box = (n, r, rows, from, to) => {
      n.style.transform = 'translate(' + (c.x + fieldAt(from, wide) * size.ch - 2) + 'px,' + yOf(r) + 'px)';
      n.style.width = (fieldAt(to, wide) + fieldLong(to, wide) - fieldAt(from, wide)) * size.ch + 4 + 'px';
      n.style.height = rows * size.row + 'px';
    };
    box(node, row, 1, field, field);
    const s = selection();
    if (s) box(picked, row - cursor.row + s.from, s.to - s.from + 1, s.left, s.right);
  }

  // By the page itself, which is no scrolling by hand
  function scrollTo_(y) {
    parts.scroll.scrollTop = y;
    scrolledTo = parts.scroll.scrollTop;
  }

  function seeCursor() {
    const { scroll } = parts, row = rowNow(), room = Math.floor(MOST_PX / size.row / perBar()), bar = Math.floor(row / perBar());
    if (!scroll.clientHeight) return;
    high_();
    if (bar < base || bar >= base + room) shift(bar, true);
    const y = yOf(row), high = scroll.clientHeight - size.top, c = cols.find((x) => x.track === at.track);
    if (y < scroll.scrollTop) scrollTo_(y - 2 * size.row);
    else if (y + size.row > scroll.scrollTop + high) scrollTo_(y + 3 * size.row - high);
    if (!c) return;
    const nums = parts.nums.offsetWidth, x = c.x + fieldAt(Math.min(cursor.field, c.wide * 2), c.wide) * size.ch, w = scroll.clientWidth - nums;
    if (x < scroll.scrollLeft + 10) scroll.scrollLeft = cursor.field ? x - 10 : c.x;
    else if (x + 60 > scroll.scrollLeft + w) scroll.scrollLeft = Math.min(c.x, x + 60 - w) > scroll.scrollLeft ? Math.min(c.x, x + 60) : x + 60 - w;
  }

  // The place under a mouse or a finger
  function put(e, select) {
    const box = parts.body.getBoundingClientRect(), head = parts.top.getBoundingClientRect();
    if (e.target.closest?.('.trk-top') || e.clientY < head.bottom) return false;
    const x = e.clientX - box.left, c = cols.find((one) => x >= one.x && x < one.x + one.w);
    const row = Math.floor((e.clientY - box.top) / size.row) + base * perBar();
    if (!c?.there || row < 0 || row >= allBars() * perBar()) return false;
    const ch = (x - c.x) / size.ch - 1, n = Math.floor(ch / IN_NOTE);
    const field = ch < 0 ? 0 : n >= c.wide ? c.wide * 2 : n * 2 + (ch - n * IN_NOTE >= 3.5 ? 1 : 0);
    if ((select || (picking && anchor)) && c.track === at.track && on >= 0) {
      const to = cursor.row + row - rowNow();
      if (to !== cursor.row || field !== cursor.field) moveTo({ row: Math.max(0, to), field }, true);
      return true;
    }
    goTo(row, field, c.track);
    if (picking) anchor = { ...cursor };
    return true;
  }

  // The order and the scenes -----------------------------------------------------------------------
  // Their lines stay and only get other words, so that one that is pressed is never taken away

  function drawSide() {
    const none = !units().length, scenes = !!doc?.scenes.length;
    const why = none ? 'none' : !doc ? 'reading' : !scenes ? 'scenes' : !inSong() ? 'order' : '';
    if (parts.empty.dataset.was !== why) {
      parts.empty.dataset.was = why;
      parts.empty.hidden = !why;
      parts.empty.replaceChildren(...({
        none: [el('p', {}, 'No instrument in the band yet. Add one on the Live page.'), el('a', { className: 'key', href: '#live' }, 'Live page')],
        reading: [el('p', {}, 'The song is being read.')],
        scenes: [el('p', {}, 'No song yet, so the rows are the loops. A scene says which pattern each instrument plays, and the order puts scenes one after the other. From loops makes the first scene.')],
        order: [el('p', {}, 'The order is empty, so the rows are the loops. To the order puts the scene that is picked into it.')],
      }[why] || []));
    }
    parts.list.hidden = parts.orderTools.hidden = !inSong();
    parts.grid.hidden = parts.sceneTools.hidden = !scenes;
    looper().querySelector('.trk-loops').hidden = inSong();
    if (!doc) return;
    drawOrder();
    drawScenes();
  }

  function mostOf(box, n, make) {
    while (box.children.length > n) box.lastChild.remove();
    while (box.children.length < n) box.append(make(box.children.length));
  }

  function drawOrder() {
    const { list } = parts, others = alsoIn(), also = new Set(others);
    mostOf(list, doc.order.length, (e) => el('div', { className: 'trk-entry', role: 'row', id: 'trk-e' + e, data: { do: 'trkEntry', entry: e, col: 'scene' } },
      el('span', { role: 'rowheader' }, String(e + 1).padStart(2, '0')), el('b', { role: 'gridcell' }), el('span', { className: 'trk-named', role: 'gridcell' }),
      el('i'), el('span', { role: 'gridcell', data: { do: 'trkEntry', entry: e, col: 'bars' } }), el('span', { role: 'gridcell', className: 'quiet' })));
    let bar = 0;
    doc.order.forEach(([scene, bars], e) => {
      const n = list.children[e], here = e === entry, [, chip, name, mark, long, start] = n.children;
      const typing = (what_) => (here && typed?.what === what_ ? typed.digits + '_' : null);
      n.style.setProperty('--sc', 'var(' + colourOf(scene) + ')');
      text(chip, typing('scene') ?? String(scene + 1));
      text(name, sceneName(scene));
      text(long, typing('bars') ?? String(bars));
      text(start, String(bar + 1));
      n.setAttribute('aria-selected', here);
      chip.classList.toggle('trk-field', here && column === 'scene');
      long.classList.toggle('trk-field', here && column === 'bars');
      const marked = also.has(e) && !here;
      mark.classList.toggle('trk-mark', marked);
      mark.title = marked ? alsoWords(others) + '. It plays here too, so a change of it is heard here as well' : '';
      bar += bars;
    });
    if (doc.order[entry]) list.setAttribute('aria-activedescendant', 'trk-e' + entry);
    else list.removeAttribute('aria-activedescendant');
    if (seen !== entry && doc.order[entry]) inList(list.children[entry]);
    seen = entry;
  }
  let seen = -1;
  function inList(n) {
    const { list } = parts;
    if (n.offsetTop < list.scrollTop) list.scrollTop = n.offsetTop;
    else if (n.offsetTop + n.offsetHeight > list.scrollTop + list.clientHeight) list.scrollTop = n.offsetTop + n.offsetHeight - list.clientHeight;
  }

  let gridFor = '', cellSeen = '';
  function drawScenes() {
    const { grid } = parts, all = lanes();
    if (!doc.scenes.length) return;
    if (!all.includes(cell.track)) cell.track = all.includes(at.track) ? at.track : all[0] ?? 0;
    if (gridFor !== all.join()) {
      gridFor = all.join();
      grid.replaceChildren();
      grid.style.setProperty('--cols', all.length);
    }
    mostOf(grid, doc.scenes.length + 1, (i) => (i
      ? el('div', { className: 'trk-scene', role: 'row' }, el('b', { role: 'rowheader', data: { do: 'trkCell', scene: i - 1 } }, String(i)),
        ...all.map((t) => el('span', { role: 'gridcell', id: 'trk-s' + (i - 1) + '-' + t, data: { do: 'trkCell', scene: i - 1, col: t } })))
      : el('div', { className: 'trk-scene trk-tracks quiet', role: 'row' }, el('i'), ...all.map((t) => el('span', { role: 'columnheader' }, String(t + 1).padStart(2, '0'))))));
    [...grid.firstChild.children].slice(1).forEach((n, i) => {
      const words = unitAt(all[i] + 1) ? nameOf(all[i]) : 'No instrument at this place';
      if (n.title !== words) n.title = words;
      n.classList.toggle('trk-mine', all[i] === at.track);
    });
    doc.scenes.forEach((s, i) => {
      const n = grid.children[i + 1], here = i === cell.scene;
      n.style.setProperty('--sc', 'var(' + colourOf(i) + ')');
      n.classList.toggle('trk-here', here);
      if (n.firstChild.title !== sceneName(i)) n.firstChild.title = sceneName(i);
      all.forEach((t, j) => {
        const c = n.children[j + 1], play = s.cells[t], mark = here && t === cell.track;
        text(c, mark && typed?.what === 'cell' ? typed.digits + '_' : wordOf(play));
        c.classList.toggle('trk-field', mark);
        c.setAttribute('aria-selected', mark);
        c.classList.toggle('quiet', play < 0);
        c.classList.toggle('trk-also', on >= 0 && t === at.track && play === on >> 4);
      });
    });
    grid.setAttribute('aria-activedescendant', 'trk-s' + cell.scene + '-' + cell.track);
    const now = cell.scene + '/' + cell.track;
    if (now !== cellSeen) grid.children[cell.scene + 1]?.children[all.indexOf(cell.track) + 1]?.scrollIntoView({ block: 'nearest', inline: 'nearest' });
    cellSeen = now;
    fillInput(parts.name, doc.scenes[cell.scene]?.name ?? '');
  }

  // What is shown ----------------------------------------------------------------------------------

  // Another page, a pad or a key of the keyboard has chosen an instrument: the cursor goes there
  let lastChosen = -1;
  function heed() {
    const board = trackOnBoard();
    if (board === lastChosen) return;
    lastChosen = board;
    if (board === at.track || resting || chose || !tracks().includes(board)) return;
    at.track = cell.track = board;
    cursor.field = 0;
    sync();
    dirty = sideDirty = true;
    if (!follows || headRow() < 0) seeCursor();
  }

  function show() {
    if (!parts) return;
    if (pressed) missed = true;  // the song stays as it is on the page until that is let go
    else checkSong();
    heed();
    sync();
    dirty = sideDirty = true;
  }

  // The row that plays, of the song or of one loop, or -1
  function headRow(track = at.track) {
    if (inSong()) {
      const bar = songAt();
      return bar < 0 ? -1 : Math.min(Math.floor(bar * perBar() + 1e-6), allBars() * perBar() - 1);
    }
    const head = headOf(track, slotOf(track));
    return head < 0 ? -1 : Math.floor(head / step);
  }

  let lit = '';
  function frame() {
    if (!parts || !parts.scroll.clientWidth) return;
    measure();
    if (dirty) {
      sync();
      layOut();
      high_();
      shade();
    }
    const rows = inSong() ? [headRow()] : cols.map((c) => (c.there ? headRow(c.track) : -1)), now = rows.join() + inSong() + base;
    if (now !== lit || dirty) {
      const turned = now !== lit;
      lit = now;
      const mine_ = inSong() ? rows[0] : rows[cols.findIndex((c) => c.track === at.track)] ?? -1;
      const light = (node, row) => {
        node.hidden = row < 0;
        if (row >= 0) node.style.transform = 'translateY(' + yOf(row) + 'px)';
      };
      if (follows && mine_ >= 0 && !dragging && doc) goWith(mine_);
      light(parts.now, inSong() ? rows[0] : -1);
      cols.forEach((c, i) => light(c.now, inSong() ? -1 : rows[i]));
      const e = state.loops.song.playing ? state.loops.song.entry : -1;
      [...parts.list.children].forEach((n, i) => n.classList.toggle('trk-plays-now', i === e));
      text(parts.corner, 'Bar ' + (Math.floor((mine_ >= 0 ? mine_ : rowNow()) / perBar()) + 1));
      if (turned && mine_ % perBar() === 0) paintLoops();  // the patterns that play now
      dirty = true;
    }
    if (dirty) {
      dirty = false;
      drawRows();
      drawCursor();
    }
    if (sideDirty) {
      sideDirty = false;
      drawSide();
    }
  }

  // The rows go with the one that plays, which stays in the middle. A cursor that would be left
  // behind comes along, so that what is typed is always in sight
  function goWith(row) {
    const { scroll } = parts, high = scroll.clientHeight - size.top, bar = Math.floor(row / perBar());
    const room = Math.floor(MOST_PX / size.row / perBar());
    if (bar < base || bar >= base + room) shift(bar, true);
    scrollTo_(yOf(row) - Math.floor(high / size.row / 2) * size.row);
    const y = yOf(rowNow());
    if (anchor || gone || (y >= scroll.scrollTop && y + size.row <= scroll.scrollTop + high)) return;
    if (inSong()) entry = entryAt(bar);
    at.tick = row * step - startTick();
    sync();
    sideDirty = true;
    showEditor();
  }

  // For song.js and loops.js --------------------------------------------------------------------------

  // The song is another one. The block that is picked stays, and the cursor in it. If it is gone, the
  // cursor is nowhere until somebody puts it somewhere, or a note would land in what is there now
  function keep(to, entryTo) {
    if (entry >= 0 && entryTo(entry) < 0) {
      gone = true;
      if (typed && typed.what !== 'cell') {
        dropTyped();
        toast('The block you were typing for is gone, so nothing was changed');
      }
    }
    if (typed?.what === 'cell' && !((to[cell.scene] ?? -1) >= 0)) {
      dropTyped();
      toast('The scene you were typing for is gone, so nothing was changed');
    }
    return null;
  }

  // A block was picked: the cursor goes to its first row
  function wentTo(e, focus) {
    at.tick = 0;
    gone = false;
    sync();
    if (focus) parts.list.focus({ preventScroll: true });
    moved(false);
    if (!parts.scroll.clientHeight) return;
    const row = rowNow(), bar = Math.floor(row / perBar()), room = Math.floor(MOST_PX / size.row / perBar());
    high_();
    if (bar < base || bar >= base + room) shift(bar, true);
    scrollTo_(yOf(row));
  }

  // The view is opened or left
  function open(yes) {
    if (yes) {
      at.track = trackSoonOnBoard();
      lastChosen = trackOnBoard();
      measured = '';
      on = -1;
      at.tick = 0;
      gone = false;
      return;
    }
    take();
    if (resting) rests();
    mine = -1;  // what the cursor was on stays picked in the other views
  }

  return {
    build, show, frame, keep, open, key, rowTo, inSong,
    // The names song.js calls: a block was picked, and the focus fell to the page
    // Where no key changes anything: a Delete for a block is not one for a scene or a note. An arrow goes on
    lost: () => parts.side.focus({ preventScroll: true }),
    went: wentTo,
    drags: () => false,
    toTrack, columns, next: after_,
    track: () => at.track,
    playsHere: () => on >= 0,
    focus: () => parts.scroll.focus({ preventScroll: true }),
    again: () => { sync(); dirty = sideDirty = true; },
    // The patterns in sight first, then those that come, then the rest of the song
    onPage: () => {
      if (!parts) return [];
      const all = tracks();
      if (!inSong()) return all.map((t) => [t, slotOf(t)]);
      const e = Math.max(0, headRow() >= 0 && follows ? state.loops.song.entry : entry), seen_ = new Set();
      for (let i = 0; i < doc.order.length; i++) for (const t of all) {
        const { play } = plays(t)[(e + i) % doc.order.length];
        if (play >= 0 && !isEmpty(t, play)) seen_.add(loopId(t, play));
      }
      return [...seen_].map((id) => [id % 16, id >> 4]);
    },
    newNotes: (track, slot) => {
      const id = loopId(track, slot);
      versions.set(id, (versions.get(id) || 0) + 1);
      dirty = true;
    },
    // The bar of the song and the step in it, for the line of the cursor
    where: () => {
      const row = rowNow(), inBar = row % perBar(), beat = beatRows();
      return 'Bar ' + (Math.floor(row / perBar()) + 1) + ', step ' + (Math.floor(inBar / beat) + 1) + '.' + (inBar % beat + 1);
    },
    why: () => (gone ? 'gone' : on < 0 ? 'silent' : ''),
    // For the tests: what is shown
    at: () => ({ ...at, entry, row: rowNow(), slot: on < 0 ? -1 : on >> 4, field: cursor.field, gone }),
  };
})();
