/*
 * tracker.js
 * Description: the Tracker, the view of the Looper page that shows a song as rows of steps: a column for
 *              each instrument, the order as a numbered list and the scenes as a grid of numbers
 * Status: complete for the notes, the scenes and the order. Without an order it shows the loops
 * Required: base.js, loops_look.js (where it goes), loops.js (the editor of the notes, DO and SHOW),
 *           song.js (the song, its edits and what is picked), steps.js (what a cell shows and says)
 *           and tracker.css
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
  'trk_order': ['Order', 'The song as a list, from top to bottom: the number of the block, its scene, how many bars it plays and the bar it starts at. Click a block, and the rows go there. A small square marks the other blocks where the pattern at the cursor plays too, so a change of it is heard there as well. The line under the list says how many there are.', 'On the keyboard: the arrows, Home and End for the first and the last block, with Ctrl for the scene and the bars, a number for the scene or the bars, + and - for the bars, Alt and an arrow moves the block, Insert puts one in front, Delete takes it out, Enter goes to the rows.'],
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
  const NUM = 66;         // pixels for the numbers of the rows, as .trk-num has them
  const VALUE = Infinity; // the field behind all notes, however many columns a pattern has

  let parts = null;       // the nodes that stay
  let cols = [];          // what is beside each other: { track, there, wide (note columns), x, w, first (its number in the grid), body, now }
  let at = { track: 0, tick: 0, field: 0 };  // the cursor: the instrument, ticks from the start of the block, or of the loops, and the field
  let on = -1;            // loopId() of the pattern under the cursor, -1 where nothing plays
  let mine = -1;          // the track whose pick was made here
  let gone = '';          // 'block' or 'instrument' when somebody took that away with the cursor in it
  let known = -1;         // the track of the cursor while its instrument was there
  let goneRow = 0;        // where it was then
  let skip = SKIPS.includes(Number(recall('trk-skip') ?? 1)) ? Number(recall('trk-skip') ?? 1) : 1;

  let tab = recall('trk-tab') === 'scenes' ? 'scenes' : 'order';  // on a small window

  // Where things are -------------------------------------------------------------------------------

  const inSong = () => !!doc?.order.length;
  const tracks = () => units().map((u) => u.place - 1).filter((t) => loopAt(t)).sort((a, b) => a - b);
  // Bars of all that is shown
  const allBars = () => (inSong() ? totalBars() : Math.max(1, ...tracks().map((t) => barsOf(t, slotOf(t)) || 1)));
  const startTick = () => (inSong() ? startOf(Math.max(entry, 0)) * barTicks() : 0);
  const rowNow = () => (gone ? Math.min(goneRow, allBars() * perBar() - 1) : Math.floor((startTick() + at.tick) / step));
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

  // The pattern a track plays in a bar and the bar of it, or null where it plays nothing. again: it has
  // been through already
  function what(track, bar, e = inSong() ? entryAt(bar) : -1) {
    if (!inSong()) {
      const slot = slotOf(track);
      return bar < (barsOf(track, slot) || 1) ? { slot, bar, on: false } : null;
    }
    const r = plays(track)[e];
    if (!r || r.play < 0) return null;
    const long = barsOf(track, r.play) || 1;
    return { slot: r.play, bar: (bar - r.since) % long, on: r.on, since: r.since, again: bar - r.since >= long };
  }

  // The bar of the page, from 0, where a bar of a pattern plays: the one next to the cursor, or -1
  function barOf(track, slot, bar) {
    const now = Math.floor(rowNow() / perBar()), all = allBars();
    for (let by = 0; by < all; by++) for (const b of [now - by, now + by]) {
      const w = b >= 0 && b < all ? what(track, b) : null;
      if (w?.slot === slot && w.bar === bar) return b;
    }
    return -1;
  }

  // The instrument of the cursor was taken out of the band. As with a block that is gone, the cursor is
  // nowhere until somebody puts it somewhere, or a note would land in another instrument
  function stays() {
    const all = tracks();
    if (all.length && !all.includes(at.track)) {
      if (known === at.track) {
        goneRow = rowNow();
        gone = 'instrument';
        toast('The instrument the cursor was in is gone. Go to a row first', true);
      }
      at.track = all.includes(trackOnBoard()) ? trackOnBoard() : all[0];
      at.field = 0;
    }
    if (all.length) known = at.track;
  }

  // The cursor of loops.js is a row of a pattern. It is set from the place in the song
  let asSong = false, made = -1, opened;  // opened: the song that the page has read, made: which reading or edit of it
  function sync() {
    if (songMade !== made) {
      if (songIs() !== opened && !inSong() && mine >= 0) {  // what was picked was in the song before. Without an order the open pattern is shown
        picks.delete(mine);
        mine = -1;
      }
      made = songMade;
      opened = songIs();
    }
    stays();
    const all = tracks(), before = on, was = at.track;
    if (inSong() !== asSong) {  // from the loops to the song, or back: another place altogether
      asSong = !asSong;
      at.tick = 0;
      gone = '';
      setTimeout(seeCursor);
    }
    if (inSong() && entry < 0 && !gone) entry = 0;
    const most = (inSong() ? doc.order[entry]?.[1] ?? 1 : barsOf(at.track, slotOf(at.track)) || 1) * barTicks();
    at.tick = clamp(at.tick, 0, most - 1);
    const place_ = startTick() + at.tick, bar = Math.floor(place_ / barTicks());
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
    const p = copyOf(at.track, w.slot), last = p ? valueField(p) : COLUMNS * 2;
    cursor = { row: Math.floor((w.bar * barTicks() + (place_ % barTicks())) / step),
      field: at.field === VALUE ? (p ? last : 0) : at.field < last ? at.field : (last - 2) | (at.field & 1) };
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
  function goTo(row, field = at.field, track = at.track) {
    take();  // a number that is half typed is for the block and the cell of before
    const most = allBars() * perBar(), to = clamp(row, 0, most - 1), bar = Math.floor(to / perBar());
    gone = '';
    anchor = null;
    if (inSong()) entry = entryAt(bar);
    at = { track, field, tick: to * step - startTick() };
    sync();
    if (inSong()) cell = { scene: doc.order[entry][0], track: at.track };
    moved();
  }

  // The instrument the keyboard plays goes with it, once it stays
  let resting = 0;
  function moved(see = true) {
    awaited = null;
    const had = here();
    if (follows && headRow() >= 0) {  // somebody works here now
      follows = false;
      followIsOff();
    }
    clearTimeout(resting);
    resting = setTimeout(rests, REST_MS);
    dirty = sideDirty = true;
    if (see) seeCursor();
    showEditor();
    place(had);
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
    const before = anchor, now = rowNow(), this_ = what(at.track, Math.floor(now / perBar())), by = Math.sign(to.row - from.row);
    const first = Math.floor(now / perBar()) - this_.bar;  // the bar where this round of it began
    const same = (row) => {
      const bar = Math.floor(row / perBar()), w = row >= 0 && row < allBars() * perBar() ? what(at.track, bar) : null;
      return !!w && w.slot === this_.slot && w.since === this_.since && bar - w.bar === first;
    };
    let row = now + to.row - from.row;
    while (row !== now && !same(row)) row -= by;  // the pattern may be cut off before its end
    if (inSong()) entry = entryAt(Math.floor(row / perBar()));
    at.tick = row * step - startTick();
    at.field = to.field === valueField(copyNow()) ? VALUE : to.field;
    sync();
    anchor = before;
    moved();
  }

  // A note was typed. The cursor goes on, so a screen reader has to be told here what went in
  function after_(field, key_, old) {
    const repeat_ = inRepeat();
    if (skip || repeat_ || old) say(spokenNote(key_) + old + repeat_);
    goTo(rowNow() + skip, field);
  }

  // In a repeat a note is written where the pattern plays for the first time
  function inRepeat() {
    const { bar, again } = TRACKER.writesAt(cursor.row);
    return again ? ', at bar ' + (bar + 1) + ' and in its repeats' : '';
  }

  // To the next field, and over the edge to the next instrument. A silent place is one cell
  function aside(by) {
    const p = copyNow(), last = p ? valueField(p) : 0, to = cursor.field + by;
    if (p && to >= 0 && to <= last) goTo(rowNow(), to === last ? VALUE : to);
    else toBeside(by, by > 0 ? 0 : VALUE);
  }
  function toBeside(by, field = 0) {
    const all = tracks(), next = all[all.indexOf(at.track) + by];
    if (next !== undefined) goTo(rowNow(), field, next);
  }

  function toTrack(track) {
    if (!tracks().includes(track)) return;
    take();
    if (gone === 'instrument') gone = '';
    at.track = track;
    cell.track = track;
    at.field = 0;
    sync();
    moved();
  }

  // The rest of this column, up to the end of the pattern, goes a row down or up. What falls out is gone
  function push(by) {
    const p = copyNow();
    if (!p) return;
    const values = cursor.field === valueField(p), column_ = cursor.field >> 1, all = ticksOf(p), rows = rowsOf(p);
    const list = [];
    for (const e of p.events) {
      if (e.at >= all || (values ? isNote(e) : !isNote(e) || e.column !== column_)) continue;
      const { row } = placeOf(p, e);
      if (row < cursor.row) continue;
      const out = by > 0 ? row === rows - 1 : row === cursor.row;
      list.push(out ? { out: e } : { out: e, in: { ...e, at: mod(e.at + by * step, all) } });
    }
    if (change(list)) say(by > 0 ? 'A row put in' : 'The row taken out');
  }

  // Keys of the computer -------------------------------------------------------------------------

  const plain = (e) => !e.altKey && !e.ctrlKey && !e.metaKey;
  // Those of the rows. The notes, their velocity and all that edits them are those of loops.js. Those
  // of the order and the scenes do not come here, see sideKey()
  function key(e) {
    if (e.key === 'Tab' || forReader(e)) return false;
    if (earKey(e)) return true;
    const ends = e.key === 'Home' || e.key === 'End', first = e.key === 'Home', sides = e.key === 'ArrowLeft' || e.key === 'ArrowRight';
    if (!copyNow() && needsNotes(e)) {
      if (!e.repeat) refuse(whyNot());
      return true;
    }
    if (plain(e) && e.shiftKey) {  // selects, in this pattern
      const by = { ArrowUp: [-1, 0], ArrowDown: [1, 0], ArrowLeft: [0, -1], ArrowRight: [0, 1], PageUp: [-perBar(), 0], PageDown: [perBar(), 0] }[e.key];
      if (by && /^Page/.test(e.key)) selectBar(Math.sign(by[0]));
      else if (by) moveBy(...by, true);
      else if (ends) moveTo({ row: first ? 0 : 1e6, field: cursor.field }, true);
      else if (e.key === 'Delete') { if (!e.repeat) push(-1); }
      else if (e.key === ' ') { if (!e.repeat) DO.trkHere(); }
      else return note(e);
      return true;
    }
    if (plain(e)) {
      const to = { ArrowUp: -1, ArrowDown: 1, PageUp: -perBar(), PageDown: perBar() }[e.key];
      if (to) goTo(rowNow() + to);
      else if (sides) aside(e.key === 'ArrowLeft' ? -1 : 1);
      else if (ends) goTo(first ? 0 : 1e9);
      else if (e.key === 'Insert') { if (!e.repeat) push(1); }
      else return note(e);
      return true;
    }
    if (!e.altKey) {
      const all = tracks();
      if (ends && e.shiftKey) moveTo({ row: cursor.row, field: first ? 0 : 1e6 }, true);
      else if (ends) goTo(rowNow(), first ? 0 : VALUE, first ? all[0] : all[all.length - 1]);
      else if (sides && !e.shiftKey) toBeside(e.key === 'ArrowLeft' ? -1 : 1);  // with Shift it is the length of the note
      else if (/^a$/i.test(e.key)) { if (!e.repeat) DO.trkAll(); }
      else return note(e);
      return true;
    }
    return note(e);
  }

  // The keys that select or edit, and why they do nothing where there is no pattern
  function needsNotes(e) {
    if (/^(Delete|Backspace|Insert)$/.test(e.key)) return plain(e);
    if (e.ctrlKey || e.metaKey) return !e.altKey && (/^[acxvk]$/i.test(e.key) || /^Arrow(Up|Down)$/.test(e.key) || (e.shiftKey && /^(Arrow(Left|Right)|Home|End)$/.test(e.key)));
    return /^(Arrow(Up|Down|Left|Right))$/.test(e.key) ? e.altKey || e.shiftKey : plain(e) && e.shiftKey && /^(PageUp|PageDown|Home|End)$/.test(e.key);
  }
  function note(e) {
    if (copyNow() || !isTyping(e)) return loopKey(e);
    refuse(whyNot());
    return true;
  }
  const whyNot = () => (gone ? 'The ' + gone + ' the cursor was in is gone. Go to a row first' : on < 0 ? nameOf(at.track) + ' is silent here. Give it a pattern in the scene first' : STILL_READ);

  // A number that is typed into the order or the scenes. It is one edit, however many digits it has
  let typed = null;  // { what, digits, timer }
  const TYPED_GONE = 'The block you were typing for is gone, so nothing was changed';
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
      if (n < 1 || n > SLOTS) toast('Patterns go from 1 to ' + SLOTS, true);
      else setCell(n - 1);
    } else if (!doc?.order[entry]) toast(TYPED_GONE, true);
    else if (what_ === 'bars') {
      if (n < 1 || n > MOST.bars) toast('A block has 1 to ' + MOST.bars + ' bars', true);
      else setBars(entry, n);
    } else if (!doc.scenes[n - 1]) toast('There is no scene ' + n + ' yet', true);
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
    if (covered) return;
    if (e.altKey && /^Arrow(Left|Right)$/.test(e.key)) e.preventDefault();  // else the browser leaves the page
    if (e.key === ' ' && e.target.closest('button')) pressed = true;  // until it is up, which is the click
    if (e.target.closest('input, select')) {
      if (e.key === 'Escape') return;
      if (!forAll(e) || e.key === ' ') e.stopPropagation();
      return;
    }
    if (forReader(e)) return;
    if (e.key === 'Escape' && !typed) return;  // to the rows, see backToRows()
    const list = parts.list.contains(e.target), grid = parts.grid.contains(e.target);
    if (e.target === parts.side && /^Arrow(Up|Down)$/.test(e.key) && plain(e)) {
      e.preventDefault();
      e.stopPropagation();
      toSide([parts.list, parts.grid].find((n) => n.getClientRects().length) || parts.list);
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
    if (did) {
      e.preventDefault();
      drawSide();  // the focus goes with the key at once
    }
    e.stopPropagation();
  }

  function listKey(e) {
    const n = entry, last = (doc?.order.length || 0) - 1;
    const by = { ArrowUp: -1, ArrowDown: 1, ArrowLeft: -1, ArrowRight: 1 }[e.key];
    if (by && e.altKey) {  // always, else the browser leaves the page
      if (doc?.order[n]) keyMove(e, n, by);
      return true;
    }
    const ends = e.key === 'Home' || e.key === 'End';
    if (!doc || !(plain(e) || (ends && !e.altKey))) return false;
    if (ends && !plain(e)) column = e.key === 'Home' ? 'scene' : 'bars';
    else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') column = by < 0 ? 'scene' : 'bars';
    else if (e.key === 'Insert') { if (!e.repeat) DO.trkInsert(); }
    else if (last < 0) return false;
    else if (e.key in { ArrowUp: 1, ArrowDown: 1, PageUp: 1, PageDown: 1, Home: 1, End: 1 }) {
      const to = clamp(by ? n + by : { PageUp: n - 8, PageDown: n + 8, Home: 0, End: last }[e.key], 0, last);
      if (to !== n) pickEntry(to, true);
    } else if (!doc.order[n]) return false;
    else if (e.key === '+' || e.key === '=') keyBars(e, n, 1);
    else if (e.key === '-') keyBars(e, n, -1);
    else if (e.key === 'Delete' || e.key === 'Backspace') { if (!e.repeat) editSong('deleteEntry', { entry: n }); }  // one for each time it is pressed
    else if (e.key === 'Enter') place(true);
    else if (/^\d$/.test(e.key)) { if (!e.repeat) digit(column, e.key, column === 'bars' ? MOST.bars : MOST.scenes); }
    else return false;
    sideDirty = true;
    return true;
  }

  function gridKey(e) {
    const by = { ArrowUp: -1, ArrowDown: 1, ArrowLeft: -1, ArrowRight: 1 }[e.key];
    if (by && e.altKey) return true;
    const ends = e.key === 'Home' || e.key === 'End', first_ = e.key === 'Home';
    if (!doc?.scenes[cell.scene] || !(plain(e) || (ends && !e.altKey))) return false;
    const all = lanes(), upright = e.key === 'ArrowUp' || e.key === 'ArrowDown';
    if (ends) {
      if (plain(e)) pickCell(first_ ? 0 : doc.scenes.length - 1, cell.track);
      else pickCell(cell.scene, all[first_ ? 0 : all.length - 1]);
    } else if (upright && e.shiftKey) keyCell(e, -by);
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
        place(true);
      }
    } else return false;
    return true;
  }

  // What the keys do -------------------------------------------------------------------------------

  Object.assign(DO, {
    trkHere: () => {
      if (gone) toast('The ' + gone + ' the cursor was in is gone. Go to a row first', true);
      else if (!inSong()) toast('There is no order yet, so there is nothing to play from here. Space starts the band');
      else playFrom(Math.floor(rowNow() / perBar()));
    },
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
    },
    trkCell: (track, node) => {
      const scene = Number(node.dataset.scene), to = node.dataset.col;
      if (!doc?.scenes[scene]) return;
      take();
      pickCell(scene, to === undefined ? cell.track : Number(to));
      drawSide();
      toSide(parts.grid);
    },
    trkLess: onScene(() => setCell(stepped(doc.scenes[cell.scene].cells[cell.track], -1))),
    trkMore: onScene(() => setCell(stepped(doc.scenes[cell.scene].cells[cell.track], 1))),
    // Where an instrument is silent: its next empty pattern goes into the scene
    trkNew: () => {
      const e = entry, slot = Array.from({ length: SLOTS }, (_, s) => s).find((s) => isEmpty(at.track, s) && !doc?.scenes.some((x) => x.cells[at.track] === s));
      if (!doc?.order[e]) return;
      if (slot === undefined) toast('All ' + SLOTS + ' patterns of ' + nameOf(at.track) + ' are in use');
      else if (editSong('setCell', { scene: doc.order[e][0], track: at.track, play: slot })) say('New pattern ' + (slot + 1) + ', ' + nameOf(at.track) + ' in ' + sceneName(doc.order[e][0]));
    },
    // Where there is no room for the order and the scenes, one of them is shown
    trkTab: (track, node) => {
      tab = parts.side.dataset.tab = node.dataset.tab;
      remember('trk-tab', tab);
      sideDirty = true;
      paintLoops();
    },
    // What Insert, Shift with Delete, and Ctrl with C, V and A do in the rows
    trkPush: () => push(1),
    trkPull: () => push(-1),
    trkCopy: () => copySelected(),
    trkPaste: () => paste(),
    trkAll: () => selectAll(),
    trkSkip: (track, node) => { skip = Number(node.value); remember('trk-skip', skip); },
  });

  // Where else the pattern at the cursor plays: the blocks with it, the one of the cursor too
  const alsoIn = () => (on < 0 || !inSong() ? [] : plays(at.track).flatMap((r, e) => (r.play === on >> 4 ? [e] : [])));

  const alsoWords = (all) => 'Pattern ' + ((on >> 4) + 1) + (all.length > 1 ? ', in ' + all.length + ' blocks' : '');

  const wordOf = (play) => (play === SILENT ? '--' : play === ON ? '>>' : String(play + 1).padStart(2, '0'));
  const whoAt = (track) => (unitAt(track + 1) ? nameOf(track) : 'Place ' + (track + 1));
  const cellWho = () => whoAt(cell.track) + (doc?.scenes[cell.scene] ? ' in ' + sceneName(cell.scene) : '');
  const blockWho = () => (doc?.order[entry] ? 'Block ' + (entry + 1) : 'No block');
  const withCell = (n) => setOff(n, !doc?.scenes[cell.scene]);
  Object.assign(SHOW, {
    trkHere: (n) => setOff(n, !inSong() || gone),
    trkInsert: (n) => setOff(n, !doc?.scenes.length),
    trkTotal: (n) => text(n, !doc ? '' : many(doc.order.length, 'block') + ', ' + many(totalBars(), 'bar')),
    trkCellWhat: (n) => text(n, doc?.scenes[cell.scene] ? cellWho() : ''),
    trkCell: (n) => {
      const there = !!doc?.scenes[cell.scene];
      text(n, there ? wordOf(doc.scenes[cell.scene].cells[cell.track]) : '..');
      n.dataset.say = there ? cellWords(cell.scene, cell.track) : '';
    },
    trkLess: (n) => { setOff(n, !(doc?.scenes[cell.scene]?.cells[cell.track] > ON)); label(n, cellWho() + ', the pattern before'); },
    trkMore: (n) => { setOff(n, !(doc?.scenes[cell.scene]?.cells[cell.track] < SLOTS - 1)); label(n, cellWho() + ', the next pattern'); },
    trkBarLess: (n) => { SHOW.arrLess(n); label(n, blockWho() + ', a bar shorter'); },
    trkBarMore: (n) => { SHOW.arrMore(n); label(n, blockWho() + ', a bar longer'); },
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
    trkName: (n, track) => { text(n, nameOf(track)); label(n.closest('.trk-head'), nameOf(track)); },
  });
  for (const name of ['arrCopyScene', 'arrDeleteScene', 'arrAdd']) SHOW[name] = withCell;
  freeKeys('trk');
  FREE.delete('trkPlays');

  // How it is laid out -----------------------------------------------------------------------------

  const { key: k, show: shown, set, small, pick, value } = LOOK.editor;

  function build() {
    boxOf('trktools').append(
      k('trkHere', 'Play from the cursor', { show: 'trkHere' }), k('arrFollow', 'Follow', { show: 'arrFollow' }),
      set(k('record', el('span', { className: 'loop-dot' }), { show: 'record' }, 'loop-rec'), k('lead', 'Lead-in', { show: 'lead' }, 'loop-rec'), pick('leadBars', 'Bars of the lead-in'), small('', 'loop_lead'), k('retry', 'Retry', { show: 'retry' })),
      el('div', { className: 'loop-set trk-loops' }, small('Pattern', 'loop_pattern'), el('div', { className: 'loop-set', role: 'group', 'aria-label': 'Pattern', data: { show: 'patterns' } }), k('usePattern', 'Use this one', { show: 'usePattern' })));
    const hidden = { 'aria-hidden': 'true' };
    parts = {
      list: el('div', { className: 'trk-list', role: 'grid', 'aria-label': 'Order of the song' }),
      grid: el('div', { className: 'trk-grid', role: 'grid', 'aria-label': 'Scenes' }),
      empty: el('div', { className: 'trk-empty', hidden: true }),
      heads: el('div', { className: 'trk-heads' }),
      bar: el('span', hidden),
      body: el('div', { className: 'trk-body', role: 'grid', 'aria-label': 'Rows of the song', 'aria-multiselectable': 'true' }),
      now: el('i', { className: 'trk-now', hidden: true, ...hidden }),
      ruler: el('span', { className: 'trk-probe', ...hidden }, '0'.repeat(100)),
    };
    parts.corner = el('p', { className: 'trk-corner' }, parts.bar);
    parts.body.append(el('i', { className: 'trk-paper', ...hidden }), parts.now);
    // The heads are keys beside the grid and no headers of it, since each cell names its instrument
    parts.top = el('div', { className: 'trk-top', role: 'group', 'aria-label': 'Instruments' }, parts.corner, parts.heads);
    parts.inner = el('div', { className: 'trk-inner' }, parts.top, parts.body, parts.ruler);
    // No stop for Tab itself, as some browsers make one of all that scrolls
    parts.scroll = el('div', { className: 'trk-rows', tabIndex: -1 }, parts.inner);
    parts.name = el('input', { type: 'text', maxLength: MOST.name, 'aria-label': 'Name of the scene', placeholder: 'Name', autocomplete: 'off', data: { do: 'arrName' } });
    parts.orderTools = el('div', { className: 'trk-tools' }, shown('trkAlso', 'p', 'trk-same'),
      set(k('arrLess', '\u2212', { show: 'trkBarLess' }), value('arrBars'), k('arrMore', '+', { show: 'trkBarMore' })),
      pick('arrTo', 'Scene of the block'),
      el('div', { className: 'loop-set trk-five', role: 'group', 'aria-label': 'Block' }, k('trkInsert', 'Insert', { show: 'trkInsert' }), k('arrCopy', 'Copy', { show: 'arrCopy' }), k('arrDelete', 'Delete', { show: 'arrDelete' }), k('arrBack', 'Up', { show: 'arrBack' }), k('arrForth', 'Down', { show: 'arrForth' })));
    parts.sceneTools = el('div', { className: 'trk-tools' },
      set(shown('trkCellWhat', 'span', 'loop-label'), k('trkLess', '\u2212', { show: 'trkLess' }), value('trkCell'), k('trkMore', '+', { show: 'trkMore' })),
      parts.name, el('div', { className: 'loop-set', role: 'group', 'aria-label': 'Scene' }, k('arrAdd', 'To the order', { show: 'arrAdd' }), k('arrCopyScene', 'Copy', { show: 'arrCopyScene' }), k('arrDeleteScene', 'Delete', { show: 'arrDeleteScene' })));
    parts.side = el('div', { className: 'trk-side', tabIndex: -1, role: 'group', 'aria-label': 'Order and scenes', data: { tab } },
      el('div', { className: 'trk-tabs', role: 'group', 'aria-label': 'What is shown beside the rows' }, ...[['order', 'Order'], ['scenes', 'Scenes']].map(([which, words]) => k('trkTab', words, { show: 'trkTab', tab: which }))),
      el('section', { className: 'trk-order', 'aria-label': 'Order' },
        el('div', { className: 'trk-headline' }, el('h2', {}, 'Order'), small('', 'trk_order'), shown('trkTotal', 'span', 'loop-label loop-push'), k('arrRepeat', 'Repeat', { show: 'arrRepeat' })),
        parts.empty, parts.list, parts.orderTools),
      el('section', { className: 'trk-scenes', 'aria-label': 'Scenes' },
        el('div', { className: 'trk-headline' }, el('h2', {}, 'Scenes'), small('', 'trk_scenes'), el('div', { className: 'loop-push' }, k('arrFromLoops', 'From loops'), k('arrNew', '+ Scene'))),
        parts.grid, parts.sceneTools));
    const { side, scroll } = parts;
    boxOf('trk').append(side, el('h2', { className: 'sr' }, 'Rows'), scroll);  // for who goes by the headings

    side.addEventListener('keydown', sideKey);
    side.addEventListener('focusout', (e) => { if (![parts.list, parts.grid].some((n) => n.contains(e.target) && n.contains(e.relatedTarget))) take(); });  // from field to field is no end
    // After a press the keys of the computer go on in the list or the grid
    side.addEventListener('click', (e) => {
      if (e.detail > 0 && e.target.closest('button')) toSide(e.target.closest('.trk-order') ? parts.list : parts.grid);
    });
    scroll.addEventListener('scroll', () => {
      if (Math.abs(scroll.scrollTop - scrolledTo) > 1) follows = false;
      dirty = true;
    });
    // A mouse sets the cursor as it goes down, and selects when it moves. A finger may be scrolling
    scroll.addEventListener('pointerdown', (e) => {
      if (e.pointerType !== 'mouse' || e.button > 0) return;
      dragging = !!put(e, e.shiftKey);
    });
    scroll.addEventListener('mousedown', (e) => { if (e.target.closest('.trk-inner')) e.preventDefault(); });  // put() says what has the focus
    scroll.addEventListener('pointermove', (e) => { if (dragging && e.buttons & 1) put(e, true); });
    addEventListener('pointerup', () => { dragging = false; });
    scroll.addEventListener('click', (e) => { if (e.pointerType !== 'mouse') put(e, false); });
    // By Tab the cell comes in sight. A screen reader may give the focus to any cell, and the cursor goes there
    scroll.addEventListener('focusin', (e) => {
      if (placing) return;
      if (e.target === scroll) place(true);
      else if (e.target === stop) {
        place(true);
        seeCursor();
      } else if (e.target.getAttribute('role') === 'gridcell') {
        const index = Number(e.target.getAttribute('aria-colindex')), c = cols.find((one) => one.there && index >= one.first && index < one.first + one.wide * 2 + 1);
        if (c) goTo(Number(e.target.closest('.trk-row').getAttribute('aria-rowindex')) - 1, index - c.first === c.wide * 2 ? VALUE : index - c.first, c.track);
      }
    });
    scroll.addEventListener('focusout', (e) => { if (here(e.target) && !here(e.relatedTarget)) leftCell(e.target, stop); });
    addEventListener('resize', () => { measured = ''; dirty = true; });
    addEventListener('skin', () => { measured = ''; dirty = true; });
  }

  // The keys of the line below for what the computer keyboard does in the rows. For a finger, and for
  // those who can not press them: a screen reader has Insert for itself
  const named_ = (what_, words, says) => { const n = k(what_, words); n.setAttribute('aria-label', says); return n; };
  const keys = () => el('div', { className: 'loop-set trk-row-keys', role: 'group', 'aria-label': 'Rows and notes at the cursor' }, small('Rows'),
    named_('trkPush', 'Insert', 'Insert a row at the cursor'), named_('trkPull', 'Take out', 'Take the row at the cursor out'),
    named_('trkCopy', 'Copy', 'Copy what is selected'), named_('trkPaste', 'Paste', 'Paste at the cursor'), k('pick', 'Select', { show: 'pick' }), named_('trkAll', 'All', 'Select all of the pattern'), k('quantise', '', { show: 'quantise' }),
    k('mute', 'M', { show: 'mute' }, 'loop-mute'), k('solo', 'S', { show: 'solo' }));

  // The rows ---------------------------------------------------------------------------------------
  // A grid with a real cell for each field, so that a screen reader has them too. Only the beats and
  // the instruments in sight are on the page, and always the cell with the cursor. Cells stay as long
  // as they can and get other words

  let dirty = true, sideDirty = true, scrolledTo = 0, measured = '', dragging = false;
  let size = { row: 21, ch: 8, top: 40 };  // pixels: of a row, of a character, and of what stands over the rows
  let base = 0;  // the first bar that is on the page, which is not 0 only in a song that is too long
  const versions = new Map();  // by loopId(): counts the changes of its notes
  const cellCache = new Map();
  const beats = new Map();     // on the page, by beat: { node, rows, top, as, parts (by track, what they were made of) }

  const partBars = () => Math.max(1, Math.min(allBars() - base, Math.floor(MOST_PX / size.row / perBar())));
  const yOf = (row) => (row - base * perBar()) * size.row;
  const fieldAt = (field, wide) => (field === wide * 2 ? 1 + wide * IN_NOTE : 1 + (field >> 1) * IN_NOTE + (field % 2) * 4);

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
  let laidOut = '', ruled = '';
  const ruling = () => step + '/' + state.clock.beats;
  function layOut() {
    const all = lanes().map((t) => ({ track: t, there: !!loopAt(t) && !!unitAt(t + 1) })).map((c) => ({ ...c, wide: c.there ? columns(c.track) : 0 }));
    const now = JSON.stringify([all, size.ch, ruling()]);
    if (now === laidOut) return;
    laidOut = now;
    ruled = ruling();
    for (const c of cols) c.body.remove();
    for (const x of beats.values()) x.node.remove();
    beats.clear();
    let x = 0, first = 1;
    cols = all.map((c) => {
      const w = Math.ceil((c.there ? c.wide * IN_NOTE + IN_VALUE + 2 : 11) * size.ch) + 1;
      const made = { ...c, x, w, first, body: el('div', { className: 'trk-col', 'aria-hidden': 'true' }), now: el('i', { className: 'trk-now', hidden: true }) };
      made.body.style.left = NUM + x + 'px';
      made.body.style.width = w + 'px';
      made.body.append(made.now);
      x += w;
      first += c.there ? c.wide * 2 + 1 : 1;
      return made;
    });
    parts.now.after(...cols.map((c) => c.body));
    parts.body.style.width = NUM + x + 'px';
    parts.heads.style.width = x + 'px';
    parts.body.setAttribute('aria-colcount', first - 1);
    const heads = all.map((c) => c.track + (c.there ? '' : '-')).join();
    if (parts.heads.dataset.was !== heads) {
      parts.heads.dataset.was = heads;
      const noStop = (n) => { n.tabIndex = -1; return n; };  // the keys for the instrument at the cursor are in the line below
      parts.heads.replaceChildren(...all.map((c) => {
        const number = el('b', {}, String(c.track + 1).padStart(2, '0'));
        if (!c.there) return el('div', { className: 'trk-head trk-gone quiet' }, number, 'No instrument');
        const who = noStop(k('choose', number, { show: 'choose' }, 'trk-who'));
        const plays_ = shown('trkPlays', 'span', 'trk-plays');
        plays_.setAttribute('aria-hidden', 'true');  // changes with the song, and a name does not. The cells of the scenes say it
        who.append(el('span', {}, shown('trkName'), plays_));
        return el('div', { className: 'trk-head', role: 'group', data: { track: c.track } }, who, noStop(k('mute', 'M', { show: 'mute' }, 'loop-mute')), noStop(k('solo', 'S', { show: 'solo' })));
      }));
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

  // One row of one instrument, see writeSteps()
  function writeRow(cells, p, one, c, how, at_) {
    if (how === 'silent') writeCell(cells[0], '', 'trk-silent', 'silent', '', at_);
    else writeSteps(cells, p, one, c.wide, at_, how === 'waits' ? 'being read' : 'empty');
  }

  // What an instrument plays in a beat, as text to compare: written again only when that is another one
  // Only the list of the patterns tells
  const isNone = (track, slot) => patterns.changed >= 0 && isEmpty(track, slot);
  function pieceFor(c, beat) {
    const w = what(c.track, Math.floor(beat / state.clock.beats));
    if (!w) return { as: 'silent,' + nameOf(c.track), w, how: 'silent' };
    const id = loopId(c.track, w.slot), have = copies.has(id), how = have ? '' : isNone(c.track, w.slot) ? 'none' : 'waits';
    return { as: [id, w.bar, have ? versions.get(id) || 0 : how, copies.get(id)?.asked, nameOf(c.track), w.again].join(), w, how };
  }

  function beatAt(b) {
    const have = beats.get(b);
    if (have) return have;
    const n = beatRows();
    const rows = Array.from({ length: n }, (_, i) => {
      const num = el('span', { className: 'trk-num', 'aria-hidden': 'true' });
      return { num, node: el('div', { className: 'trk-row', role: 'row', 'aria-rowindex': b * n + i + 1 }, num), parts: new Map() };
    });
    const x = { rows, node: el('div', { className: 'trk-beat', role: 'presentation' }, ...rows.map((r) => r.node)), top: null, as: '', parts: new Map() };
    let next = null, near = Infinity;  // a screen reader reads them in the order they have here
    for (const [other, y] of beats) if (other > b && other < near) {
      near = other;
      next = y.node;
    }
    parts.body.insertBefore(x.node, next);
    beats.set(b, x);
    return x;
  }

  function numbers(x, beat) {
    const now = [songMade, songVersion, songEra, inSong()].join();
    if (x.as === now) return;
    x.as = now;
    const inBar = state.clock.beats, bar = Math.floor(beat / inBar), nth = beat % inBar, e = inSong() ? entryAt(bar) : -1;
    const first = e >= 0 && !nth && startOf(e) === bar;
    x.rows.forEach(({ num }, i) => {
      text(num, i ? '.' + (i + 1) : String((nth || bar) + 1));
      num.className = 'trk-num' + (i || nth ? '' : ' trk-barnum') + (first && !i ? ' trk-first' : '') + (e < 0 ? '' : ' trk-inscene');
    });
    if (e >= 0) x.node.style.setProperty('--sc', 'var(' + colourOf(doc.order[e][0]) + ')');
  }

  // A beat with these instruments, which are in the order of the page
  function drawBeat(b, which) {
    const x = beatAt(b), n = beatRows(), top = yOf(b * n), all = partBars() * perBar() * size.row;
    if (x.top !== top + '/' + all) {
      x.top = top + '/' + all;
      const far = top < 0 || top >= all;  // of another part of a song that is too long for one page. It only has the focus
      x.node.classList.toggle('trk-far', far);
      x.node.style.top = (far ? 0 : top) + 'px';
    }
    numbers(x, b);
    for (const track of x.parts.keys()) if (!which.some((c) => c.track === track)) {
      for (const r of x.rows) {
        r.parts.get(track).node.remove();
        r.parts.delete(track);
      }
      x.parts.delete(track);
    }
    which.forEach((c, i) => {
      const piece = pieceFor(c, b), { w } = piece;
      if (x.parts.get(c.track) === piece.as) return;
      x.parts.set(c.track, piece.as);
      const long = w ? c.wide * 2 + 1 : 1, from = w ? w.bar * perBar() + (b % state.clock.beats) * n : 0;
      const p = w && copyOf(c.track, w.slot), lines = p ? cellsFor(c.track, w.slot) : null;
      x.rows.forEach((r, j) => {
        let part = r.parts.get(c.track);
        if (part?.cells.length !== long) {
          part?.node.remove();
          part = { cells: Array.from({ length: long }, (_, f) => el('span', { role: 'gridcell', tabIndex: -1, 'aria-colindex': c.first + f })), node: el('div', { role: 'presentation' }) };
          if (!w) part.cells[0].setAttribute('aria-colspan', c.wide * 2 + 1);
          part.node.style.left = NUM + c.x + 'px';
          part.node.style.width = c.w + 'px';
          part.node.append(...part.cells);
          r.node.insertBefore(part.node, which.slice(i + 1).map((o) => r.parts.get(o.track)?.node).find(Boolean) || null);
          r.parts.set(c.track, part);
        }
        part.node.className = 'trk-part' + (piece.how === 'waits' ? ' trk-waits' : '') + (loopAt(c.track)?.mute ? ' trk-muted' : '');
        const inBar = (b % state.clock.beats) * n + j;
        writeRow(part.cells, p, lines?.[from + j], c, piece.how, { who: nameOf(c.track), bar: Math.floor(b / state.clock.beats) + 1, step: stepName(inBar), again: !!w?.again });
      });
    });
  }

  // Puts the beats that are in sight on the page, and takes the others away
  const own = () => cols.find((c) => c.track === at.track && c.there);
  const inSight = (c) => c.there && c.x < parts.scroll.scrollLeft + parts.scroll.clientWidth - NUM && c.x + c.w > parts.scroll.scrollLeft;
  const beatNow = () => Math.floor(rowNow() / beatRows());
  let quiet = '';
  function drawRows() {
    const { scroll } = parts, beat = beatRows() * size.row, high = scroll.clientHeight - size.top, inBar = state.clock.beats;
    if (high <= 0) return;
    shift(Math.floor(scroll.scrollTop / size.row / perBar()) + base);
    const first = Math.max(0, Math.floor(scroll.scrollTop / beat) - 1) + base * inBar;
    const last = Math.min((base + partBars()) * inBar, Math.ceil((scroll.scrollTop + high) / beat) + 1 + base * inBar);
    const its = own(), keep_ = its ? beatNow() : -1, seen_ = cols.filter(inSight);
    const muted = cols.map((c) => (loopAt(c.track)?.mute ? 1 : 0)).join('');
    if (muted !== quiet) for (const x of beats.values()) for (const r of x.rows) for (const [track, part] of r.parts) part.node.classList.toggle('trk-muted', !!loopAt(track)?.mute);
    quiet = muted;
    for (const [b, x] of beats) if ((b < first || b >= last) && b !== keep_) {
      x.node.remove();
      beats.delete(b);
    }
    for (let b = first; b < last; b++) drawBeat(b, b === keep_ ? cols.filter((c) => c === its || seen_.includes(c)) : seen_);
    if (its && (keep_ < first || keep_ >= last)) drawBeat(keep_, [its]);
  }

  // The cell with the cursor ----------------------------------------------------------------------
  // It is the one place of the rows where Tab comes to, and has the focus itself

  let stop = null, placing = false;
  let wants = true;  // the view was opened, so its cell gets the focus once it is there
  // In the rows. The keys in the heads keep the focus themselves
  const here = (node = document.activeElement) => !!parts && parts.body.contains(node);

  // The field of the grid. An instrument can have more note columns than the pattern at the cursor
  function fieldNow(c) {
    const p = on < 0 ? null : copyOf(at.track, on >> 4);
    return p ? (cursor.field === valueField(p) ? c.wide * 2 : cursor.field) : Math.min(at.field, c.wide * 2);
  }
  function cellNode(row, c, field) {
    const n = beatRows(), cells = beats.get(Math.floor(row / n))?.rows[row % n].parts.get(c.track)?.cells;
    return cells?.[Math.min(field, cells.length - 1)] || null;
  }

  // Makes the cell of the cursor that stop, and gives it the focus. In the same task as what took it away
  function place(focus) {
    if (!parts || !parts.scroll.clientHeight) return;
    if (ruled !== ruling()) layOut();
    const c = own();
    if (c) drawBeat(beatNow(), cols.filter((o) => o === c || inSight(o)));
    const node = c ? cellNode(rowNow(), c, fieldNow(c)) : null;
    const was = stop, e = inSong() ? entry : -1;
    stop = node;
    parts.scroll.classList.toggle('trk-nowhere', gone);
    placing = true;
    if (focus && !node) parts.side.focus({ preventScroll: true });
    landOn(node, was, focus, doc?.order[e] ? 'Block ' + (e + 1) + ', ' + sceneName(doc.order[e][0]) : '');
    placing = false;
  }

  // What is selected
  let marked = new Set();
  function markPicked() {
    const s = selection(), c = own(), next = new Set();
    if (s && c && !gone) {
      const p = copyNow(), wide = (f) => (p && f === valueField(p) ? c.wide * 2 : f), first = rowNow() - cursor.row;
      for (const [b, x] of beats) x.rows.forEach((r, i) => {
        const row = b * beatRows() + i - first;
        if (row >= s.from && row <= s.to) r.parts.get(c.track)?.cells.slice(wide(s.left), wide(s.right) + 1).forEach((n) => next.add(n));
      });
    }
    marked = markCells(marked, next);
  }

  // Another part of a song that is too long for one page, with this bar in its middle
  function shift(bar, always = false) {
    const all = allBars(), room = Math.floor(MOST_PX / size.row / perBar());
    const near = (bar - base < room * 0.05 && base > 0) || (bar - base > room * 0.95 && base + room < all);
    const to = all <= room ? 0 : near || always ? clamp(bar - (room >> 1), 0, all - room) : clamp(base, 0, all - room);
    if (to === base) return;
    const was = parts.scroll.scrollTop, by = (to - base) * perBar() * size.row;
    base = to;
    high_();
    scrollTo_(was - by);
  }

  function high_() {
    const h = partBars() * perBar() * size.row + 'px', { body } = parts, rows = String(allBars() * perBar());
    if (body.style.height !== h) body.style.height = h;
    if (body.getAttribute('aria-rowcount') !== rows) body.setAttribute('aria-rowcount', rows);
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
    const y = yOf(row), high = scroll.clientHeight - size.top, c = own();
    if (y < scroll.scrollTop) scrollTo_(y - 2 * size.row);
    else if (y + size.row > scroll.scrollTop + high) scrollTo_(y + 3 * size.row - high);
    if (!c) return;
    const field = fieldNow(c), x = c.x + fieldAt(field, c.wide) * size.ch, w = scroll.clientWidth - NUM;
    if (x < scroll.scrollLeft + 10) scroll.scrollLeft = field ? x - 10 : c.x;
    else if (x + 60 > scroll.scrollLeft + w) scroll.scrollLeft = Math.min(c.x, x + 60 - w) > scroll.scrollLeft ? Math.min(c.x, x + 60) : x + 60 - w;
  }

  // The place under a mouse or a finger. The number of a row is for the column the cursor is in
  function put(e, select) {
    const box = parts.body.getBoundingClientRect(), head = parts.top.getBoundingClientRect(), left = parts.scroll.getBoundingClientRect().left;
    if (e.target.closest?.('.trk-top') || e.clientY < head.bottom) return false;
    const number = e.clientX < left + NUM, row = Math.floor((e.clientY - box.top) / size.row) + base * perBar();
    const x = e.clientX - box.left - NUM, c = number ? own() : cols.find((one) => x >= one.x && x < one.x + one.w);
    if (!c?.there || row < 0 || row >= allBars() * perBar()) return false;
    const ch = (x - c.x) / size.ch - 1, n = Math.floor(ch / IN_NOTE);
    const field = number ? at.field : ch < 0 ? 0 : n >= c.wide ? VALUE : n * 2 + (ch - n * IN_NOTE >= 3.5 ? 1 : 0);
    if ((select || (picking && anchor)) && c.track === at.track && on >= 0) {
      const p = copyNow(), to = { row: Math.max(0, cursor.row + row - rowNow()), field: field === VALUE ? 1e6 : field };
      if (p && (to.row !== cursor.row || Math.min(to.field, valueField(p)) !== cursor.field)) moveTo(to, true);
    } else {
      goTo(row, field, c.track);
      if (picking) anchor = { ...cursor };
    }
    place(true);
    return true;
  }

  // The order and the scenes -----------------------------------------------------------------------
  // Their lines stay and only get other words, so that one that is pressed is never taken away. Each is
  // a grid with one cell where Tab comes to: that of the block or the scene that is picked

  function drawSide() {
    const had = [parts.list, parts.grid].find((n) => n.contains(document.activeElement));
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
    if (doc) {
      if (inSong()) drawOrder();
      drawScenes();
    }
    if (had) toSide(had);
  }

  // The focus to the picked cell of the list or the grid. Where there is none, to a place where no key
  // changes anything
  function toSide(box) {
    const node = (box.getClientRects().length && box.querySelector('[tabindex="0"]')) || parts.side;
    if (document.activeElement !== node) node.focus({ preventScroll: true });
  }
  const stopAt = (node, yes) => { if (node.tabIndex !== (yes ? 0 : -1)) node.tabIndex = yes ? 0 : -1; };
  const label = (node, words) => { if (node.getAttribute('aria-label') !== words) node.setAttribute('aria-label', words); };

  function mostOf(box, n, make) {
    while (box.children.length > n) box.lastChild.remove();
    while (box.children.length < n) box.append(make(box.children.length));
  }

  // The name of a block says all that its line shows, since it is read alone
  let seen = -1;
  function drawOrder() {
    const { list } = parts, others = alsoIn(), also = new Set(others), hidden = { 'aria-hidden': 'true' }, blocks = doc.order.length;
    const playing = state.loops.song.playing ? state.loops.song.entry : -1, near = clamp(entry < 0 ? seen : entry, 0, blocks - 1);
    mostOf(list, blocks, (e) => el('div', { className: 'trk-entry', role: 'row', data: { do: 'trkEntry', entry: e, col: 'scene' } },
      el('span', hidden, String(e + 1).padStart(2, '0')), el('b', { role: 'gridcell', tabIndex: -1 }), el('span', { className: 'trk-named', ...hidden }),
      el('i', hidden), el('span', { role: 'gridcell', tabIndex: -1, data: { do: 'trkEntry', entry: e, col: 'bars' } }), el('span', { className: 'quiet', ...hidden })));
    let bar = 0;
    doc.order.forEach(([scene, long], e) => {
      const n = list.children[e], picked = e === entry, [, chip, name, mark, bars_, start] = n.children;
      const typing = (what_) => (picked && typed?.what === what_ ? typed.digits + '_' : null);
      const same = also.has(e) && !picked;
      n.style.setProperty('--sc', 'var(' + colourOf(scene) + ')');
      text(chip, typing('scene') ?? String(scene + 1));
      text(name, sceneName(scene));
      text(bars_, typing('bars') ?? String(long));
      text(start, String(bar + 1));
      label(chip, 'Block ' + (e + 1) + ', ' + sceneName(scene) + ', ' + many(long, 'bar') + ', from bar ' + (bar + 1) + (same ? ', has pattern ' + ((on >> 4) + 1) + ' too' : ''));
      label(bars_, many(long, 'bar') + ', block ' + (e + 1) + ', ' + sceneName(scene));
      n.setAttribute('aria-selected', picked);
      stopAt(chip, e === near && column === 'scene');
      stopAt(bars_, e === near && column === 'bars');
      chip.classList.toggle('trk-field', picked && column === 'scene');
      bars_.classList.toggle('trk-field', picked && column === 'bars');
      n.classList.toggle('trk-plays-now', e === playing);
      mark.classList.toggle('trk-mark', same);
      mark.title = same ? alsoWords(others) + '. It plays here too, so a change of it is heard here as well' : '';
      bar += long;
    });
    if (seen !== entry && doc.order[entry]) inList(list.children[entry]);
    if (entry >= 0) seen = entry;
  }
  function inList(n) {
    const { list } = parts;
    if (n.offsetTop < list.scrollTop) list.scrollTop = n.offsetTop;
    else if (n.offsetTop + n.offsetHeight > list.scrollTop + list.clientHeight) list.scrollTop = n.offsetTop + n.offsetHeight - list.clientHeight;
  }

  // What a cell of a scene says. What it goes on with is that of the picked block, or of the first with the scene
  function cellWords(scene, track) {
    const play = doc.scenes[scene].cells[track], who = whoAt(track) + ' in ' + sceneName(scene) + ', ';
    if (play !== ON) return who + (play === SILENT ? 'silent' : 'pattern ' + (play + 1));
    const e = doc.order[entry]?.[0] === scene ? entry : doc.order.findIndex(([s]) => s === scene), slot = plays(track)[e]?.play ?? SILENT;
    return who + (slot === SILENT ? 'goes on with what it played' : 'goes on with pattern ' + (slot + 1));
  }

  let gridFor = '', cellSeen = '';
  function drawScenes() {
    const { grid } = parts, all = lanes();
    if (!doc.scenes.length) return;
    if (!all.includes(cell.track)) {
      if (typed?.what === 'cell') {
        dropTyped();
        toast('The instrument you were typing for is gone, so nothing was changed', true);
      }
      cell.track = all.includes(at.track) ? at.track : all[0] ?? 0;
    }
    if (gridFor !== all.join()) {
      gridFor = all.join();
      grid.replaceChildren();
      grid.style.setProperty('--cols', all.length);
    }
    mostOf(grid, doc.scenes.length + 1, (i) => (i
      ? el('div', { className: 'trk-scene', role: 'row' }, el('b', { role: 'rowheader', data: { do: 'trkCell', scene: i - 1 } }, String(i)),
        ...all.map((t) => el('span', { role: 'gridcell', tabIndex: -1, id: 'trk-s' + (i - 1) + '-' + t, data: { do: 'trkCell', scene: i - 1, col: t } })))
      : el('div', { className: 'trk-scene trk-tracks quiet', role: 'row' }, el('i', { role: 'columnheader', 'aria-label': 'Scene' }), ...all.map((t) => el('span', { role: 'columnheader' }, String(t + 1).padStart(2, '0'))))));
    [...grid.firstChild.children].slice(1).forEach((n, i) => {
      const words = unitAt(all[i] + 1) ? nameOf(all[i]) : 'No instrument at place ' + (all[i] + 1);
      if (n.title !== words) n.title = words;
      label(n, words);
      n.classList.toggle('trk-mine', all[i] === at.track);
    });
    doc.scenes.forEach((s, i) => {
      const n = grid.children[i + 1], picked = i === cell.scene;
      n.style.setProperty('--sc', 'var(' + colourOf(i) + ')');
      n.classList.toggle('trk-here', picked);
      if (n.firstChild.title !== sceneName(i)) n.firstChild.title = sceneName(i);
      label(n.firstChild, 'Scene ' + (i + 1) + (s.name ? ', ' + s.name : ''));
      all.forEach((t, j) => {
        const c = n.children[j + 1], play = s.cells[t], mark = picked && t === cell.track;
        text(c, mark && typed?.what === 'cell' ? typed.digits + '_' : wordOf(play));
        label(c, cellWords(i, t));
        c.classList.toggle('trk-field', mark);
        stopAt(c, mark);
        c.classList.toggle('quiet', play < 0);
        c.classList.toggle('trk-also', on >= 0 && t === at.track && play === on >> 4);
      });
    });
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
    at.track = board;
    // Who types into the scenes stays there: the number that was begun is for that cell, and so is the next one
    if (!typed && !parts.grid.contains(document.activeElement)) cell.track = board;
    at.field = 0;
    sync();
    dirty = sideDirty = true;
    if (!follows || headRow() < 0) seeCursor();
  }

  function show() {
    if (!parts) return;
    if (pressed) missed = true;  // the song stays as it is on the page until that is let go
    else checkSong();
    sync();  // before heed(), or it would not be seen that the instrument of the cursor is gone
    heed();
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

  // Opened by its key or by the address, the cell with the cursor gets the focus. Not if somebody is
  // elsewhere on the page already
  function wanted() {
    const n = document.activeElement;
    return wants && (!n || n === document.body || n.matches('[data-do="view"], a[href^="#"]'));
  }

  // The row that plays is only lit. It has no name and takes no focus, or a screen reader would talk all the time
  let lit = '';
  function frame() {
    if (!parts || !parts.scroll.clientWidth) return;
    const had = here();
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
      text(parts.bar, 'Bar ' + (Math.floor((mine_ >= 0 ? mine_ : rowNow()) / perBar()) + 1));
      if (turned && mine_ % perBar() === 0) {  // the patterns and the block that play now
        paintLoops();
        sideDirty = true;
      }
      dirty = true;
    }
    if (dirty) {
      dirty = false;
      drawRows();
      const want = wanted();
      place(had || want);
      if (want && here()) wants = false;
      markPicked();
    }
    if (sideDirty) {
      sideDirty = false;
      drawSide();
    }
  }

  // The rows go with the one that plays, which stays in the middle. The cursor stays where it is, and
  // the first key that moves it or writes brings it back in sight
  function goWith(row) {
    const { scroll } = parts, high = scroll.clientHeight - size.top, bar = Math.floor(row / perBar());
    const room = Math.floor(MOST_PX / size.row / perBar());
    if (bar < base || bar >= base + room) shift(bar, true);
    scrollTo_(yOf(row) - Math.floor(high / size.row / 2) * size.row);
  }

  // For song.js and loops.js --------------------------------------------------------------------------

  // The song is another one. The block that is picked stays, and the cursor in it. If it is gone, the
  // cursor is nowhere until somebody puts it somewhere, or a note would land in what is there now
  function keep(to, entryTo) {
    if (entry >= 0 && entryTo(entry) < 0 && songIs() === opened) {  // with another song it begins anew
      goneRow = rowNow();
      gone = 'block';
      if (typed && typed.what !== 'cell') {
        dropTyped();
        toast(TYPED_GONE, true);
      } else if (here()) say('The block the cursor was in is gone. Go to a row first', true);
    }
    if (typed?.what === 'cell' && !((to[cell.scene] ?? -1) >= 0)) {
      dropTyped();
      toast('The scene you were typing for is gone, so nothing was changed', true);
    }
    return null;
  }

  // Another song was opened: the cursor begins at its first step, in the first column of notes
  function anew() {
    if (typed) {
      dropTyped();
      lostTo('the number was not set');
    }
    dragging = false;
    at.tick = at.field = 0;
    gone = '';
    if (view !== 'arranger') entry = -1;  // sync() takes the first block. The Arranger keeps what is picked there
    dirty = sideDirty = true;
    setTimeout(seeCursor);
  }

  // Where the cursor is in the song, and back there after a restart of the board, see pickAgain()
  const placeNow = () => (inSong() && !gone ? { ...at } : null);
  function goBack(was) {
    Object.assign(at, was);
    gone = '';
    asSong = true;
    dirty = sideDirty = true;
    setTimeout(seeCursor);
  }

  // A block was picked: the cursor goes to its first row
  function wentTo(e, focus) {
    at.tick = 0;
    gone = '';
    sync();
    moved(false);
    if (focus) {
      drawSide();
      toSide(parts.list);
    }
    if (!parts.scroll.clientHeight) return;
    const row = rowNow(), bar = Math.floor(row / perBar()), room = Math.floor(MOST_PX / size.row / perBar());
    high_();
    if (bar < base || bar >= base + room) shift(bar, true);
    scrollTo_(yOf(row));
  }

  // The view is opened or left
  function open(yes) {
    if (yes) {
      at = { track: trackSoonOnBoard(), tick: 0, field: 0 };
      lastChosen = trackOnBoard();
      measured = '';
      on = known = -1;
      gone = '';
      wants = true;
      return;
    }
    take();
    if (resting) rests();
    mine = -1;  // what the cursor was on stays picked in the other views
  }

  return {
    build, show, frame, keep, anew, open, key, keys, rowTo, inSong,
    // The names song.js calls: a block was picked, and the focus fell to the page
    // Where no key changes anything: a Delete for a block is not one for a scene or a note. An arrow goes on
    lost: () => parts.side.focus({ preventScroll: true }),
    went: wentTo,
    drags: () => false,
    toTrack, columns, next: after_, inRepeat, here, barOf,
    track: () => at.track,
    playsHere: () => on >= 0,
    focus: () => place(true),
    place: placeNow, goBack,
    back: () => { place(true); seeCursor(); },
    // For what somebody asks by ear, see steps.js
    sight: () => {
      const p = copyNow(), row = rowNow(), w = gone ? null : what(at.track, Math.floor(row / perBar()));
      return { row, bars: allBars(), field: p ? cursor.field : at.field === VALUE ? 0 : at.field, value: at.field === VALUE || (!!p && cursor.field === valueField(p)), again: !!w?.again,
        block: inSong() && doc.order[entry] ? 'Block ' + (entry + 1) + ' of ' + doc.order.length + ', ' + sceneName(doc.order[entry][0]) : '',
        rows: (b) => {
          const there = what(at.track, b);
          if (!there) return [];
          const all = copyOf(at.track, there.slot) ? cellsFor(at.track, there.slot) : null;
          return all ? all.slice(there.bar * perBar(), (there.bar + 1) * perBar()) : isNone(at.track, there.slot) ? [] : null;
        },
        go: (to, field) => goTo(to, field < 0 ? VALUE : field) };
    },
    // Another amount of speech, so each cell gets its name again
    sayAnew: () => {
      for (const x of beats.values()) for (const track of x.parts.keys()) x.parts.set(track, '');
      dirty = true;
    },
    // The bar of the page, from 0, of a row of the pattern at the cursor. In a repeat it is written where
    // the pattern plays for the first time, so it is that one
    barAt: (row) => Math.floor((rowNow() - cursor.row + row) / perBar()),
    writesAt: (row) => {
      const w = what(at.track, Math.floor(rowNow() / perBar()));
      return w?.again ? { bar: w.since + Math.floor(row / perBar()), again: true } : { bar: Math.floor((rowNow() - cursor.row + row) / perBar()), again: false };
    },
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
    why: () => (gone === 'instrument' ? 'left' : gone ? 'gone' : on < 0 ? 'silent' : ''),
    // For the tests: what is shown
    at: () => ({ ...at, entry, row: rowNow(), slot: on < 0 ? -1 : on >> 4, field: cursor.field, gone }),
    stop: () => stop,
  };
})();
