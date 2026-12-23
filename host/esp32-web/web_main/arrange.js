/*
 * arrange.js
 * Description: the Arranger, the view of the Looper page that shows a song over time: the order of
 *              its scenes with a lane for each instrument, and the scenes as a table
 * Status: complete for scenes and the order
 * Required: base.js, loops_look.js (where it goes), loops.js (the editor of the notes, the line of
 *           requests, DO and SHOW), arrange.css, and GET /api/song with the song edits of
 *           POST /api/loops as main_board/loops/README.md has them
 *
 * The page has a copy of the song. An edit changes the copy at once and goes to the board in the
 * same line as the edits of notes and undo, with the number the song had. If the board refuses it,
 * or an undo changes the song, what was made on the old copy goes and the song is read again.
 *
 * Names of scenes and instruments come from outside. They are only ever put on the page as text.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

Object.assign(HELP, {
  'arr_order': ['Order', 'The song from left to right: each block is a scene and as long as its bars. Drag a block to move it and its right edge to make it longer or shorter. Under it, each instrument has a lane with the pattern it plays there. A dashed box is silent, and an arrow means that it goes on with what it played before. Click a pattern to edit its notes below.', 'Click the numbers of the bars to play from there.'],
  'arr_entry': ['The block that is picked', 'Click a block of the order and change it here: its scene, how many bars it plays, and where it is. On the keyboard, the arrows go from block to block, Alt and an arrow moves the block, + and - change its bars, and Delete takes it out.'],
  'arr_scenes': ['Scenes', 'A scene says what each instrument plays: one of its patterns, nothing, or that it goes on with what it played before. Click a cell, then pick below the table. A scene can be in the order as often as you like, and a change of it is heard everywhere.', 'From loops makes a scene of the patterns that are open on the Looper now.'],
});

const ARRANGE = (() => {
  const ZOOMS = [10, 30, 64];  // pixels of a bar
  const HEAD_AT = 0.15;        // where the line of the song is put when the view goes on
  const HOLD_MS = 350;         // a finger held this long on a block drags it, before that it scrolls
  const MOVE_PX = 6;           // a press that moves less is a click
  const EDGE_PX = 40;          // this near to a side while dragging, the song scrolls
  const MOST = { scenes: 32, entries: 128, bars: 255, name: 23 };  // as common/band_song.h
  const SILENT = -1, ON = -2;
  const COLOURS = 8;           // --s1 to --s8 of every skin

  // The song ------------------------------------------------------------------------------

  let doc = null;       // as GET /api/song has it, with the edits that are on their way
  let number = -1;      // of the song on the board, as it answered last
  let era = 0;          // another one when the copy is given up: edits made before it are dropped
  let pending = 0;      // edits that have no answer yet
  let old = true;       // to be read again
  let reading = false;
  let entry = -1;       // the block that is picked
  let cell = { scene: 0, track: 0 };  // of the table
  let version = 0;      // counts what changes the picture

  const colourOf = (scene) => '--s' + (scene % COLOURS + 1);
  const sceneName = (s) => doc.scenes[s]?.name || 'Scene ' + (s + 1);
  const total = () => doc.order.reduce((n, [, b]) => n + b, 0);
  const startOf = (e) => doc.order.slice(0, e).reduce((n, [, b]) => n + b, 0);

  function changed() {
    version++;
    entry = clamp(entry, -1, (doc?.order.length || 0) - 1);
    cell.scene = clamp(cell.scene, 0, Math.max(0, (doc?.scenes.length || 0) - 1));
  }

  async function read() {
    if (reading || pending) return;
    reading = true;
    const mine = era;
    try {
      const got = await request('/api/song', { signal: AbortSignal.timeout(LIMIT_MS) });
      if (mine === era && !pending) {
        doc = { repeat: got.repeat, scenes: got.scenes, order: got.order };
        number = got.changed;
        old = false;
        changed();
      }
    } catch (e) { /* the next state message tries again */ }
    reading = false;
    if (!looper().hidden && view === 'arranger') show();
  }

  function giveUp() {
    era++;
    old = true;
  }

  // What the board does with an edit, on the copy of the page. As apply() in song_edit.cpp
  const APPLY = {
    setCell: (d, b) => { d.scenes[b.scene].cells[b.track] = b.play; },
    addScene: (d, b) => { d.scenes.push({ name: b.name || '', cells: b.cells ? [...b.cells] : Array(12).fill(SILENT) }); },
    copyScene: (d, b) => { d.scenes.push({ name: b.name ?? d.scenes[b.scene].name, cells: [...d.scenes[b.scene].cells] }); },
    deleteScene: (d, b) => {
      d.scenes.splice(b.scene, 1);
      d.order = d.order.filter(([s]) => s !== b.scene).map(([s, bars]) => [s > b.scene ? s - 1 : s, bars]);
    },
    nameScene: (d, b) => { d.scenes[b.scene].name = b.name; },
    addEntry: (d, b) => { d.order.splice(b.at ?? d.order.length, 0, [b.scene, b.bars]); },
    copyEntry: (d, b) => { d.order.splice(b.entry + 1, 0, [...d.order[b.entry]]); },
    deleteEntry: (d, b) => { d.order.splice(b.entry, 1); },
    moveEntry: (d, b) => { d.order.splice(b.to, 0, ...d.order.splice(b.entry, 1)); },
    setEntry: (d, b) => { d.order[b.entry] = [b.scene ?? d.order[b.entry][0], b.bars ?? d.order[b.entry][1]]; },
    repeatSong: (d, b) => { d.repeat = b.on; },
  };

  // True if it was made and sent
  function edit(what, more) {
    if (offline()) return false;
    if (!doc || old) {
      toast('The song is being read. Try again in a moment');
      return false;
    }
    const body = { do: what, ...more }, mine = era;
    APPLY[what](doc, body);
    pending++;
    changed();
    inLine = inLine.then(async () => {
      if (mine !== era) {
        pending--;
        if (old) read();
        return;
      }
      body.changed = number;
      const reply = await send(trackNow(), '/api/loops', JSON.stringify(body));  // what is wrong is said
      pending--;
      if (reply) number = reply.song;
      else giveUp();
      if (old) read();
    });
    showLoops();
    return true;
  }

  // Undo and redo may have changed the song. What was made after that was made on what is gone
  function wentBack(song) {
    if (song === number || !doc) return;
    if (pending) toast('The song was changed back first, so what came after it was not done. Try again');
    giveUp();
    read();
  }

  // Which pattern a track plays in each entry: { play: slot or -1, on: it goes on, since: the bar where it began }
  function played(track) {
    const out = [];
    let now = { play: SILENT, since: 0 }, bar = 0;
    for (const [scene, bars] of doc.order) {
      const play = doc.scenes[scene]?.cells[track] ?? SILENT;
      if (play !== ON) now = { play, since: bar };
      out.push({ ...now, on: play === ON });
      bar += bars;
    }
    return out;
  }

  // Instruments of the band, and what a scene has for a place where none is
  function lanes() {
    const there = units().map((u) => u.place - 1);
    const more = doc ? Array.from({ length: 12 }, (_, t) => t).filter((t) => !there.includes(t) && doc.scenes.some((s) => s.cells[t] !== SILENT)) : [];
    return [...there, ...more].sort((a, b) => a - b);
  }

  const barsOf = (track, slot) => copyOf(track, slot)?.bars ?? (slot === openSlot(track) && loopAt(track) ? loopAt(track).bars : patternAt(track, slot)?.[1]);
  const isEmpty = (track, slot) => !patternAt(track, slot) && !(slot === openSlot(track) && loopAt(track)?.events);
  // An entry begins as long as the longest pattern of its scene
  const lengthOf = (scene) => Math.max(0, ...doc.scenes[scene].cells.map((play, t) => (play >= 0 && !isEmpty(t, play) ? barsOf(t, play) || 0 : 0))) || 4;

  // The loops whose notes are in the picture
  function onPage() {
    if (!doc) return [];
    const seen = new Set();
    for (const [s] of doc.order) doc.scenes[s]?.cells.forEach((play, t) => { if (play >= 0 && !isEmpty(t, play)) seen.add(loopId(t, play)); });
    return [...seen].map((id) => [id % 16, id >> 4]);
  }

  // What the keys do ------------------------------------------------------------------------

  // The instrument the keyboard plays is the one that is edited, as on the Looper
  function choose(track) {
    if (track !== trackNow() && unitAt(track + 1)) DO.choose(track);
  }

  function pickCell(scene, track) {
    cell = { scene, track };
    const play = doc.scenes[scene].cells[track];
    choose(track);
    if (play >= 0 && loopAt(track)) pickPattern(track, play);
    changed();
    showLoops();
  }

  // The pattern that the instrument in the editor plays in an entry, also if it goes on with it
  function showPattern(e) {
    const track = trackNow(), r = played(track)[e];
    if (r?.play >= 0 && loopAt(track)) pickPattern(track, r.play);
  }

  function pickEntry(e, focus = false) {
    entry = e;
    if (doc.order[e]) cell = { scene: doc.order[e][0], track: trackNow() };
    showPattern(e);
    changed();
    showLoops();
    const k = keysOf()[e], { scroll } = parts, was = scroll.scrollLeft;
    if (focus) k?.focus({ preventScroll: true });
    k?.scrollIntoView({ block: 'nearest', inline: 'nearest' });
    if (scroll.scrollLeft !== was) seeOther(scroll.scrollLeft);
  }

  function addEntry(scene, at) {
    if (doc.order.length >= MOST.entries) toast('The order of a song has ' + MOST.entries + ' blocks at most');
    else if (edit('addEntry', { scene, bars: lengthOf(scene), at })) pickEntry(at);
  }
  const behind = () => (entry < 0 ? doc.order.length : entry + 1);

  function moveEntry(from, to) {
    if (to === from || to < 0 || to >= doc.order.length) return;
    if (edit('moveEntry', { entry: from, to })) pickEntry(to);
  }

  function setBars(e, bars) {
    const now = clamp(bars, 1, MOST.bars);
    if (doc.order[e] && now !== doc.order[e][1]) edit('setEntry', { entry: e, bars: now });
  }

  function addScene(more) {
    if (doc.scenes.length >= MOST.scenes) {
      toast('A song has ' + MOST.scenes + ' scenes at most');
      return;
    }
    const at = doc.scenes.length;
    if (edit(more.scene === undefined ? 'addScene' : 'copyScene', more)) {
      cell = { ...cell, scene: at };
      changed();
      showLoops();
    }
  }

  // The pattern that is open on each instrument, if it has notes
  const openCells = () => Array.from({ length: 12 }, (_, t) => (loopAt(t)?.events && unitAt(t + 1) ? openSlot(t) : SILENT));

  // From a bar of the whole song. The band runs if it stands still, as with Play song
  async function playFrom(bar) {
    let e = 0, left = bar;
    while (doc.order[e] && left >= doc.order[e][1]) left -= doc.order[e++][1];
    if (!doc.order[e] || offline()) return;
    const mine = era;
    inLine = inLine.then(async () => {
      if (mine !== era) return null;
      return send(trackNow(), '/api/loops', JSON.stringify({ do: 'song', play: e, bar: left, changed: number }));
    });
    if (!await inLine) return;
    follows = true;
    if (!state.clock.running) clock('run');
  }

  Object.assign(DO, {
    arrRepeat: () => edit('repeatSong', { on: !doc.repeat }),
    arrZoom: (track, node) => zoomTo(zoom + Number(node.dataset.by)),
    arrFollow: () => { follows = !follows; paintLoops(); },
    arrEntry: (track, node) => { if (!dragged) pickEntry(Number(node.dataset.entry)); },
    arrTo: (track, node) => { if (doc.order[entry]) edit('setEntry', { entry, scene: Number(node.value) }); },
    arrLess: () => setBars(entry, doc.order[entry][1] - 1),
    arrMore: () => setBars(entry, doc.order[entry][1] + 1),
    arrBack: () => moveEntry(entry, entry - 1),
    arrForth: () => moveEntry(entry, entry + 1),
    arrCopy: () => {
      if (doc.order.length >= MOST.entries) toast('The order of a song has ' + MOST.entries + ' blocks at most');
      else if (edit('copyEntry', { entry })) pickEntry(entry + 1);
    },
    arrDelete: () => edit('deleteEntry', { entry }),
    arrHere: () => playFrom(startOf(entry)),
    arrEnd: () => addEntry(cell.scene, doc.order.length),
    arrScene: (track, node) => { if (!dragged) pickCell(Number(node.dataset.scene), trackNow()); },
    arrCell: (track, node) => pickCell(Number(node.dataset.scene), Number(node.dataset.col)),
    arrPlay: (track, node) => {
      const play = Number(node.dataset.play);
      if (doc.scenes[cell.scene].cells[cell.track] !== play && !edit('setCell', { ...cell, play })) return;
      pickCell(cell.scene, cell.track);
    },
    arrNew: () => addScene({}),
    arrFromLoops: () => addScene({ cells: openCells() }),
    arrAdd: () => addEntry(cell.scene, behind()),
    arrCopyScene: () => addScene({ scene: cell.scene }),
    arrDeleteScene: () => edit('deleteScene', { scene: cell.scene }),
    arrName: (track, node) => {
      const name = node.value.trim();
      if (new TextEncoder().encode(name).length > MOST.name) toast('That name is too long. ' + MOST.name + ' letters at most, fewer with accents');
      else if (name !== doc.scenes[cell.scene].name) edit('nameScene', { scene: cell.scene, name });
    },
  });

  const withEntry = (n) => { n.disabled = !doc?.order[entry]; };
  Object.assign(SHOW, {
    arrRepeat: (n) => { n.disabled = !doc; press(n, doc?.repeat); },
    arrZoom: (n) => { const to = zoom + Number(n.dataset.by); n.disabled = to < 0 || to >= ZOOMS.length; },
    arrFollow: (n) => press(n, follows),
    arrWhat: (n) => text(n, doc?.order[entry] ? 'Block ' + (entry + 1) + ' of ' + doc.order.length : doc?.order.length ? 'Pick a block of the order' : ''),
    arrTo: (n) => {
      const names = doc ? doc.scenes.map((s, i) => (i + 1) + ' ' + sceneName(i)) : [], was = names.join('\n');
      if (n.dataset.was !== was) n.replaceChildren(...names.map((words, i) => el('option', { value: i }, words)));
      n.dataset.was = was;
      n.disabled = !doc?.order[entry];
      n.value = n.disabled ? '' : String(doc.order[entry][0]);
    },
    arrBars: (n) => text(n, doc?.order[entry] ? many(doc.order[entry][1], 'bar') : '...'),
    arrLess: (n) => { n.disabled = !(doc?.order[entry]?.[1] > 1); },
    arrMore: (n) => { n.disabled = !(doc?.order[entry]?.[1] < MOST.bars); },
    arrBack: (n) => { n.disabled = !(entry > 0); },
    arrForth: (n) => { n.disabled = !(entry >= 0 && entry < doc?.order.length - 1); },
    arrCopy: withEntry, arrDelete: withEntry, arrHere: withEntry,
    arrLane: (n, track) => text(n, unitAt(track + 1).here ? 'Pattern ' + (openSlot(track) + 1) + (loopAt(track).mute ? ', muted' : '') : 'Away'),
  });
  for (const name of [...Object.keys(DO), ...Object.keys(SHOW)]) if (name.startsWith('arr') && name !== 'arrLane') FREE.add(name);

  // How it is laid out ------------------------------------------------------------------------

  const { key, show: shown, set, small, pick } = LOOK.editor;
  let zoom = recalled('song-zoom', [1, 2, 3], 2) - 1;  // kept from 1, since nothing kept reads as 0
  let follows = true;  // the song scrolls with the line that plays, until somebody scrolls
  let parts = null;    // the nodes that stay

  const keysOf = () => [...parts.order.children];
  const labelled = (node, words) => { node.setAttribute('aria-label', words); node.title = words; return node; };

  function build() {
    boxOf('arrtools').append(
      key('arrRepeat', 'Repeat', { show: 'arrRepeat' }),
      set(small('Zoom'), labelled(key('arrZoom', '\u2212', { show: 'arrZoom', by: -1 }), 'See more of the song'), labelled(key('arrZoom', '+', { show: 'arrZoom', by: 1 }), 'See it larger')),
      key('arrFollow', 'Follow', { show: 'arrFollow' }),
      el('div', { className: 'loop-set arr-entrytools', role: 'group', 'aria-label': 'The block that is picked' },
        shown('arrWhat', 'span', 'loop-label'), small('', 'arr_entry'), pick('arrTo', 'Scene of the block'),
        labelled(key('arrLess', '\u2212', { show: 'arrLess' }), 'A bar shorter'), shown('arrBars', 'output', 'loop-value'), labelled(key('arrMore', '+', { show: 'arrMore' }), 'A bar longer'),
        key('arrBack', 'Earlier', { show: 'arrBack' }), key('arrForth', 'Later', { show: 'arrForth' }),
        key('arrCopy', 'Copy', { show: 'arrCopy' }), key('arrDelete', 'Delete', { show: 'arrDelete' }), key('arrHere', 'Play from here', { show: 'arrHere' })));
    parts = {
      heads: el('div', { className: 'arr-heads' }),
      canvas: el('canvas', { 'aria-hidden': 'true' }),
      ruler: el('div', { className: 'arr-ruler', tabIndex: 0, role: 'slider', 'aria-label': 'Play from bar', 'aria-valuemin': 1 }),
      order: el('div', { className: 'arr-order', role: 'group', 'aria-label': 'Order of the song' }),
      end: key('arrEnd', '+ Block', {}, 'arr-end'),
      hint: el('p', { className: 'arr-hint quiet' }, 'Drag a scene here, or press To the order'),
      line: el('i', { className: 'arr-line', hidden: true }),
      mark: el('b', { className: 'arr-mark', hidden: true }),
      empty: el('div', { className: 'arr-empty notice', hidden: true }),
    };
    // The first two stay, since the mark of the guide is in one of them
    parts.first = [el('p', { className: 'arr-barword quiet' }, 'Bar'), el('p', { className: 'arr-orderword' }, small('Order', 'arr_order'))];
    parts.heads.append(...parts.first);
    parts.inner = el('div', { className: 'arr-inner' }, parts.canvas, parts.ruler, parts.order, parts.end, parts.hint, parts.line, parts.mark);
    parts.scroll = el('div', { className: 'arr-scroll' }, parts.inner);
    parts.time = el('div', { className: 'arr-time' }, parts.heads, parts.scroll);
    boxOf('arrsong').append(parts.empty, parts.time);
    parts.table = el('table', { className: 'arr-table' });
    parts.choices = el('div', { className: 'arr-choices', role: 'group' });
    parts.name = el('input', { type: 'text', maxLength: MOST.name, 'aria-label': 'Name of the scene', placeholder: 'Name', autocomplete: 'off', data: { do: 'arrName' } });
    parts.scene = el('div', { className: 'arr-scene' }, parts.choices,
      set(parts.name, key('arrAdd', 'To the order', {}, 'lit'), key('arrCopyScene', 'Copy'), key('arrDeleteScene', 'Delete')));
    parts.scenes = el('div', {}, el('div', { className: 'arr-wide' }, parts.table), parts.scene);
    boxOf('arrscenes').append(el('div', { className: 'arr-head' }, el('h2', {}, 'Scenes'), small('', 'arr_scenes'),
      el('div', { className: 'loop-push' }, key('arrFromLoops', 'From loops'), key('arrNew', '+ Scene'))), parts.scenes);
    parts.scroll.addEventListener('scroll', () => { if (Math.abs(parts.scroll.scrollLeft - scrolledTo) > 1) follows = false; });
    parts.canvas.addEventListener('click', clickLane);
    parts.ruler.addEventListener('click', (e) => playFrom(barAt(e.clientX)));
    for (const box of $$('.arr', looper())) {
      box.addEventListener('pointerdown', down);
      box.addEventListener('keydown', onKey);
    }
    boxOf('arrsong').addEventListener('touchmove', still, { passive: false });
    boxOf('arrscenes').addEventListener('touchmove', still, { passive: false });
    addEventListener('pointermove', move);
    addEventListener('pointerup', up);
    addEventListener('pointercancel', up);
    addEventListener('blur', () => drop(false));
    addEventListener('skin', () => { pictures.clear(); version++; });
  }

  // The table and the left side are made again when something in them changes, the blocks stay, as
  // one of them may be under a finger
  let drawnAs = '';
  function show() {
    if (!parts) return;
    if (!pending && !old && state.loops.song.changed !== number && fresh()) old = true;  // changed by somebody else
    if (old) read();
    const none = !units().length;
    const rows = lanes();
    const as = [version, zoom, trackNow(), slotOf(trackNow()), patterns.changed, none, openCells().some((c) => c >= 0),
      ...rows.map((t) => (unitAt(t + 1) ? nameOf(t) + unitAt(t + 1).here : ''))].join('/');
    if (as === drawnAs) return;
    drawnAs = as;
    shownBox(none, rows);
    if (!doc) return;
    showBlocks();
    showTable(rows);
    dirty = true;
  }

  function shownBox(none, rows) {
    const no = none ? 'none' : !doc ? 'reading' : !doc.scenes.length ? 'scenes' : '';
    parts.empty.hidden = !no;
    parts.time.hidden = !!no;
    parts.scenes.hidden = !doc?.scenes.length;
    const words = no + openCells().some((c) => c >= 0);
    if (no && parts.empty.dataset.was !== words) {
      parts.empty.dataset.was = words;
      const has = openCells().some((c) => c >= 0), make = key('arrFromLoops', 'Make one from the loops there are now', {}, 'lit');
      make.disabled = !has;
      parts.empty.replaceChildren(...({
        none: [el('p', {}, 'No instrument in the band yet. Add one on the Live page, record loops with it, and put them in order here.'), el('a', { className: 'key', href: '#live' }, 'Live page')],
        reading: [el('p', {}, 'The song is being read.')],
        scenes: [el('p', {}, 'No scenes yet. A scene says which pattern each instrument plays, and the song goes from scene to scene.' + (has ? '' : ' Record a loop on the Looper first, or begin with an empty scene.')),
          set(make, key('arrNew', 'Empty scene'))],
      }[no]));
    }
    const heads = rows.map((t) => t + (unitAt(t + 1) ? '' : '-')).join();
    if (parts.heads.dataset.was === heads) return;
    parts.heads.dataset.was = heads;
    parts.heads.replaceChildren(...parts.first, ...rows.map((t) => (unitAt(t + 1)
      ? el('div', { className: 'arr-lane', data: { track: t } }, key('choose', String(t + 1), { show: 'choose' }, 'loop-number'),
        el('div', { className: 'loop-who' }, shown('name', 'h2'), shown('arrLane', 'p', 'quiet')),
        key('mute', 'M', { show: 'mute' }, 'loop-mute'), key('solo', 'S', { show: 'solo' }))
      : el('div', { className: 'arr-lane arr-gone quiet' }, el('b', {}, String(t + 1)), 'No instrument at this place'))));
    paintLoops();
  }

  function showBlocks() {
    const px = ZOOMS[zoom], blocks = parts.order;
    while (blocks.children.length > doc.order.length) blocks.lastChild.remove();
    while (blocks.children.length < doc.order.length) {
      blocks.append(el('button', { type: 'button', className: 'arr-block', data: { do: 'arrEntry', entry: blocks.children.length } }, el('b'), el('span'), el('i', { className: 'arr-edge' })));
    }
    let bar = 0;
    doc.order.forEach(([scene, bars], e) => {
      const k = blocks.children[e], long = drag?.kind === 'edge' && drag.entry === e ? drag.bars : bars, wide = long * px;
      k.style.setProperty('--sc', 'var(' + colourOf(scene) + ')');
      k.style.left = bar * px + 'px';
      k.style.width = wide + 'px';
      text(k.children[0], wide >= 22 ? String(scene + 1) : '');
      text(k.children[1], wide >= 60 ? sceneName(scene) + (wide >= 150 ? ', ' + many(long, 'bar') : '') : '');
      const words = 'Block ' + (e + 1) + ', ' + sceneName(scene) + ', ' + many(long, 'bar') + ' from bar ' + (bar + 1);
      if (k.title !== words) labelled(k, words);
      press(k, e === entry);
      bar += long;
    });
    parts.inner.style.width = bar * px + 120 + 'px';
    parts.end.style.left = bar * px + 6 + 'px';
    parts.end.hidden = !doc.order.length;
    parts.hint.hidden = !!doc.order.length;
    parts.ruler.style.width = parts.order.style.width = bar * px + 'px';
    parts.ruler.setAttribute('aria-valuemax', bar);
    rulerAt = clamp(rulerAt, 0, Math.max(0, bar - 1));
    parts.ruler.setAttribute('aria-valuenow', rulerAt + 1);
  }

  const wordOfCell = (play) => (play === SILENT ? '\u2013' : play === ON ? '\u2192' : String(play + 1));
  const sayCell = (play) => (play === SILENT ? 'silent' : play === ON ? 'goes on' : 'pattern ' + (play + 1));
  function showTable(rows) {
    if (!doc.scenes.length) return;
    if (!rows.includes(cell.track)) cell.track = rows.includes(trackNow()) ? trackNow() : rows[0] ?? 0;
    const at = document.activeElement?.closest?.('.arr-table [data-do], .arr-choices [data-do]');
    const again = at && [at.closest('table') ? parts.table : parts.choices, ['do', 'scene', 'col', 'play'].filter((d) => at.dataset[d] !== undefined).map((d) => '[data-' + d + '="' + at.dataset[d] + '"]').join('')];
    const said = (t) => (unitAt(t + 1) ? nameOf(t) : 'Place ' + (t + 1));
    parts.table.replaceChildren(
      el('tr', {}, el('th', {}, 'Scene'), ...rows.map((t) => el('th', { className: t === trackNow() ? 'arr-mine' : '', title: said(t) }, said(t)))),
      ...doc.scenes.map((s, i) => {
        const chip = key('arrScene', el('b', {}, String(i + 1)), { scene: i }, 'arr-chip');
        chip.append(el('span', {}, sceneName(i)));
        chip.style.setProperty('--sc', 'var(' + colourOf(i) + ')');
        labelled(chip, 'Scene ' + (i + 1) + (s.name ? ' ' + s.name : '') + '. Drag it onto the order');
        press(chip, i === cell.scene);
        return el('tr', { className: i === cell.scene ? 'arr-row' : '' }, el('td', {}, chip), ...rows.map((t) => {
          const k = key('arrCell', wordOfCell(s.cells[t]), { scene: i, col: t }, 'arr-cell' + (s.cells[t] < 0 ? ' quiet' : ''));
          labelled(k, said(t) + ' in ' + sceneName(i) + ': ' + sayCell(s.cells[t]));
          press(k, i === cell.scene && t === cell.track);
          return el('td', {}, k);
        }));
      }));
    const s = doc.scenes[cell.scene], play = s.cells[cell.track], there = !!unitAt(cell.track + 1);
    parts.choices.setAttribute('aria-label', 'What ' + said(cell.track) + ' plays in ' + sceneName(cell.scene));
    parts.choices.replaceChildren(el('p', { className: 'quiet' }, said(cell.track) + ' in ' + sceneName(cell.scene) + ' plays'),
      ...[[SILENT, 'Silent'], [ON, 'Goes on'], ...Array.from({ length: SLOTS }, (_, p) => [p, String(p + 1)])].map(([p, words]) => {
        const none = p >= 0 && there && isEmpty(cell.track, p);
        const k = key('arrPlay', words, { play: p }, none ? 'arr-none' : '');
        if (p >= 0) labelled(k, 'Pattern ' + (p + 1) + (none ? ', empty' : ''));
        press(k, p === play);
        return k;
      }));
    fillInput(parts.name, s.name);
    if (again) again[0].querySelector(again[1])?.focus({ preventScroll: true });
  }

  // The lanes, on a canvas as wide as what is seen ------------------------------------------------

  let dirty = true, drawnFor = '', scrolledTo = 0, rulerAt = 0;
  const pictures = new Map();  // by loopId(): the notes of a pattern, once

  const sizes = () => ({ ruler: parts.ruler.offsetHeight, order: parts.order.offsetHeight, lane: parts.heads.lastElementChild?.offsetHeight || 60 });
  const barAt = (x) => Math.floor((x - parts.scroll.getBoundingClientRect().left + parts.scroll.scrollLeft) / ZOOMS[zoom]);
  function entryAt(bar) {
    let e = 0, left = bar;
    while (doc.order[e] && left >= doc.order[e][1]) left -= doc.order[e++][1];
    return bar >= 0 && doc.order[e] ? e : -1;
  }

  function pictureOf(track, slot, tall) {
    const id = loopId(track, slot), p = copyOf(track, slot);
    if (!p || !p.events.length) return null;
    const px = ZOOMS[zoom], sharp = devicePixelRatio || 1, kind = [px, tall, sharp, state.clock.beats].join();
    const have = pictures.get(id);
    if (have?.kind === kind && have.p === p) return have;
    const all = ticksOf(p), wide = p.bars * px;
    const canvas = el('canvas', { width: Math.round(wide * sharp), height: Math.round(tall * sharp) });
    const g = canvas.getContext('2d');
    g.scale(sharp, sharp);
    const notes = p.events.filter((e) => isNote(e) && e.at < all), keys = notes.map((e) => e.a);
    const lowest = Math.min(...keys), highest = Math.max(...keys), span = Math.max(highest - lowest, 6), high = (lowest + highest + span) / 2;
    for (const e of notes) {
      const x = (e.at / all) * wide, w = Math.max(1.5, (Math.min(e.length, all) / all) * wide - 0.5), y = ((high - e.a) / span) * (tall - 2);
      g.fillStyle = colour('--v' + (e.column % 3 + 1));
      g.fillRect(x, y, w, 2);
      if (x + w > wide) g.fillRect(0, y, x + w - wide, 2);  // goes on into the next round
    }
    const made = { kind, p, canvas, wide };
    pictures.set(id, made);
    return made;
  }

  function draw() {
    const { canvas, scroll } = parts, w = scroll.clientWidth, size = sizes(), rows = lanes();
    const h = size.ruler + size.order + rows.length * size.lane, sharp = devicePixelRatio || 1, px = ZOOMS[zoom], from = scroll.scrollLeft;
    if (!w) return;
    canvas.width = Math.round(w * sharp);
    canvas.height = Math.round(h * sharp);
    canvas.style.width = w + 'px';
    canvas.style.height = h + 'px';
    parts.line.style.height = h + 'px';
    const g = canvas.getContext('2d'), font = getComputedStyle(document.body).fontFamily;
    g.scale(sharp, sharp);
    g.font = '12px ' + font;
    const end = total(), every = [1, 2, 4, 8, 16, 32].find((n) => n * px >= 56);
    for (let b = Math.max(0, Math.floor(from / px / every) * every); b < end && b * px < from + w; b += every) {
      const x = Math.round(b * px - from);
      g.fillStyle = colour('--axis');
      g.fillRect(x, size.ruler - 12, 1, 12);
      g.fillStyle = colour('--quiet');
      g.fillText(String(b + 1), x + 4, size.ruler - 6);
    }
    if (document.activeElement === parts.ruler) {
      g.strokeStyle = colour('--accent');
      g.lineWidth = 2;
      g.strokeRect(rulerAt * px - from + 1, 2, px - 2, size.ruler - 4);
    }
    rows.forEach((track, i) => {
      const top = size.ruler + size.order + i * size.lane, y = top + 4, tall = size.lane - 8, there = !!loopAt(track);
      g.fillStyle = colour('--line');
      g.fillRect(0, top, w, 1);
      let bar = 0;
      played(track).forEach((r, e) => {
        const [scene, bars] = doc.order[e], x = bar * px - from + 1, wide = bars * px - 2, start = bar;
        bar += bars;
        if (x > w || x + wide < 0) return;
        const mine = e === entry && track === trackNow();
        g.save();
        g.beginPath();
        g.rect(x, y, wide, tall);
        g.clip();
        if (r.play >= 0) {
          g.fillStyle = colour('--scope');
          g.fillRect(x, y, wide, tall);
          const label = size.lane > 46 ? 15 : 12, picture = there && !isEmpty(track, r.play) ? pictureOf(track, r.play, tall - label - 5) : null;
          if (px >= 14) {
            g.fillStyle = colour('--grid');
            for (let b = 1; b < bars; b++) g.fillRect(Math.round(x - 1 + b * px), y + label, 1, tall);
          }
          if (picture) {
            g.globalAlpha = loopAt(track).mute ? 0.4 : 1;
            for (let at = x - 1 - ((start - r.since) * px) % picture.wide; at < x + wide; at += picture.wide) {
              if (at + picture.wide > 0 && at < w) g.drawImage(picture.canvas, at, y + label + 2, picture.wide, tall - label - 5);
            }
            g.globalAlpha = 1;
          }
          g.fillStyle = colour(colourOf(scene));
          g.fillRect(x, y, wide, 3);
          g.fillStyle = colour('--text');
          g.font = '600 11px ' + font;
          if (wide >= 18) g.fillText((r.on ? '\u2192 ' : 'P') + (r.play + 1) + (there && isEmpty(track, r.play) && wide >= 60 ? ', empty' : ''), x + 5, y + label - 1);
        } else if (r.on && wide >= 18) {
          g.fillStyle = colour('--quiet');
          g.fillText('\u2192', x + 5, y + 14);
        }
        g.restore();
        g.setLineDash(r.play < 0 || r.on ? [3, 3] : []);
        g.lineWidth = mine ? 2 : 1;
        g.strokeStyle = colour(mine ? '--head' : r.play < 0 ? '--axis' : colourOf(scene));
        g.strokeRect(x + 0.5, y + 0.5, Math.max(1, wide - 1), tall - 1);
        g.setLineDash([]);
      });
    });
  }

  function clickLane(e) {
    if (!doc) return;
    const size = sizes(), box = parts.canvas.getBoundingClientRect();
    const track = lanes()[Math.floor((e.clientY - box.top - size.ruler - size.order) / size.lane)], at = entryAt(barAt(e.clientX));
    if (track === undefined || at < 0) return;
    entry = at;
    pickCell(doc.order[at][0], track);
    showPattern(at);
  }

  // Keeps the middle of what is seen
  function zoomTo(to) {
    const { scroll } = parts, middle = (scroll.scrollLeft + scroll.clientWidth / 2) / ZOOMS[zoom];
    zoom = clamp(to, 0, ZOOMS.length - 1);
    remember('song-zoom', zoom + 1);
    pictures.clear();
    show();
    scrollTo_(middle * ZOOMS[zoom] - scroll.clientWidth / 2);
    paintLoops();
  }

  // By the page itself, which is no scrolling by hand
  function scrollTo_(x) {
    parts.scroll.scrollLeft = x;
    scrolledTo = parts.scroll.scrollLeft;
  }

  // To what somebody looks for. The line is not followed from then on, at once and not only when the
  // browser tells of the scrolling, which can be after Play from here has asked to follow
  function seeOther(x) {
    scrollTo_(x);
    follows = false;
  }

  // Where the song is, in bars, or -1
  function songAt() {
    const s = state.loops.song;
    if (!s?.playing || s.entry < 0 || !state.clock.running || !doc?.order[s.entry]) return -1;
    return clamp(startOf(s.entry) + Math.max(0, (bandTick() - s.began) / barTicks()), 0, total());
  }

  let lit = -1, litBar = -1;
  function frame() {
    if (!parts || !doc || parts.time.hidden) return;
    const { scroll } = parts, px = ZOOMS[zoom], at = songAt(), w = scroll.clientWidth;
    parts.line.hidden = at < 0;
    if (at >= 0) {
      const x = at * px;
      parts.line.style.transform = 'translateX(' + x + 'px)';
      if (follows && !drag && (x < scroll.scrollLeft || x > scroll.scrollLeft + w * 0.9)) scrollTo_(x - w * HEAD_AT);
    }
    const now = at < 0 ? -1 : state.loops.song.entry, bar = Math.floor(at);
    if (now !== lit || bar !== litBar) {
      lit = now;
      litBar = bar;
      keysOf().forEach((k, e) => k.classList.toggle('arr-plays', e === lit));
      paintLoops();
    }
    if (drag?.on && drag.kind !== 'edge') {
      const r = scroll.getBoundingClientRect();
      const by = drag.x < r.left + EDGE_PX && drag.x > r.left - EDGE_PX ? -8 : drag.x > r.right - EDGE_PX ? 8 : 0;
      if (by && drag.over) {
        scroll.scrollLeft += by;
        mark();
      }
    }
    const as = [scroll.scrollLeft, w, scroll.scrollHeight, devicePixelRatio, innerHeight, document.activeElement === parts.ruler ? rulerAt : ''].join();
    if (!dirty && as === drawnFor) return;
    dirty = false;
    drawnFor = as;
    draw();
  }

  // Dragging --------------------------------------------------------------------------------------
  // A scene onto the order, a block along it, or its right edge. A mouse drags at once. A finger
  // scrolls, and drags a scene or a block when it was held for a moment. The edge drags at once

  let drag = null;     // { kind: 'scene', 'entry' or 'edge', scene or entry, x, y, on: it moves, held }
  let dragged = false;  // a click that comes from the end of a drag picks nothing

  function down(e) {
    dragged = false;
    if (e.button > 0 || !doc) return;
    if (drag) drop(false);
    const block = e.target.closest('.arr-block'), chip = e.target.closest('.arr-chip');
    if (!block && !chip) return;
    const mine = { id: e.pointerId, x: e.clientX, y: e.clientY, x0: e.clientX, y0: e.clientY, on: false, over: false, node: block || chip, touch: e.pointerType !== 'mouse', held: false };
    if (chip) Object.assign(mine, { kind: 'scene', scene: Number(chip.dataset.scene) });
    else Object.assign(mine, { kind: e.target.closest('.arr-edge') ? 'edge' : 'entry', entry: Number(block.dataset.entry) });
    if (mine.kind === 'edge') mine.bars = mine.was = doc.order[mine.entry][1];
    mine.era = era;
    drag = mine;
    if (mine.touch && mine.kind !== 'edge') mine.timer = setTimeout(() => { if (drag === mine) { mine.held = true; begin(); } }, HOLD_MS);
  }

  function begin() {
    drag.on = true;
    capture(drag.node, drag.id);
    if (drag.kind === 'edge') return;
    const s = drag.kind === 'scene' ? drag.scene : doc.order[drag.entry]?.[0];
    drag.ghost = el('div', { className: 'loop-ghost', 'aria-hidden': 'true' }, sceneName(s));
    looper().append(drag.ghost);
    mark();
  }

  function still(e) {
    if (drag?.on && e.cancelable) e.preventDefault();
  }

  function move(e) {
    const d = drag;
    if (!d || e.pointerId !== d.id) return;
    d.x = e.clientX;
    d.y = e.clientY;
    if (!d.on) {
      if (Math.hypot(d.x - d.x0, d.y - d.y0) < MOVE_PX) return;
      if (d.touch && d.kind !== 'edge' && !d.held) {  // a swipe, which scrolls
        drop(false);
        return;
      }
      begin();
    }
    if (d.kind === 'edge') {
      const bars = clamp(d.was + Math.round((d.x - d.x0) / ZOOMS[zoom]), 1, MOST.bars);
      if (bars === d.bars) return;
      d.bars = bars;
      showBlocks();
      return;
    }
    mark();
  }

  // Where it would go: before entry drag.at. The nearest edge of a block
  function mark() {
    const d = drag, box = parts.time.getBoundingClientRect();
    d.over = !parts.time.hidden && d.x >= parts.scroll.getBoundingClientRect().left - EDGE_PX && d.x <= box.right && d.y >= box.top && d.y <= box.bottom;
    d.ghost.style.left = d.x + 14 + 'px';
    d.ghost.style.top = d.y + 14 + 'px';
    parts.mark.hidden = !d.over;
    if (!d.over) return;
    const bar = (d.x - parts.scroll.getBoundingClientRect().left + parts.scroll.scrollLeft) / ZOOMS[zoom];
    let at = 0, start = 0;
    while (doc.order[at] && bar > start + doc.order[at][1] / 2) start += doc.order[at++][1];
    d.at = at;
    parts.mark.style.left = start * ZOOMS[zoom] + 'px';
  }

  function up(e) {
    if (drag && e.pointerId === drag.id) drop(e.type === 'pointerup');
  }

  function drop(good) {
    const d = drag;
    if (!d) return;
    drag = null;
    clearTimeout(d.timer);
    d.ghost?.remove();
    parts.mark.hidden = true;
    if (!d.on) return;
    dragged = true;
    setTimeout(() => { dragged = false; }, 50);
    const same = good && d.era === era;  // the song was not read anew meanwhile
    if (d.kind === 'edge') {
      if (same && d.bars !== d.was) {
        entry = d.entry;
        setBars(d.entry, d.bars);
      }
      showBlocks();
      dirty = true;
    } else if (same && d.over) {
      if (d.kind === 'scene') addEntry(d.scene, d.at);
      else moveEntry(d.entry, d.at > d.entry ? d.at - 1 : d.at);
    }
  }

  // Keys of the computer ----------------------------------------------------------------------------

  // Those of the notes are not for here: Delete on a block must not delete notes. Undo, the keys F1
  // to F11 and Space work everywhere
  function onKey(e) {
    if (e.key === 'Escape' && drag) drop(false);
    else if (!ownKey(e)) {
      const all = /^F\d+$/.test(e.key) || ((e.ctrlKey || e.metaKey) && /^[zy]$/i.test(e.key)) || e.key === ' ';
      if (!all) e.stopPropagation();
      return;
    }
    e.preventDefault();
    e.stopPropagation();
  }

  function ownKey(e) {
    if (!doc || e.ctrlKey || e.metaKey) return false;
    const block = e.target.closest('.arr-block'), at = e.target.closest('.arr-table [data-do]');
    const side = { ArrowLeft: -1, ArrowRight: 1 }[e.key] || 0, level = { ArrowUp: -1, ArrowDown: 1 }[e.key] || 0;
    if (block) {
      const n = Number(block.dataset.entry);
      if (side && e.altKey) {
        moveEntry(n, n + side);
        keysOf()[entry]?.focus();
      } else if (side) {
        if (doc.order[n + side]) pickEntry(n + side, true);
      } else if (e.key === '+' || e.key === '=') setBars(n, doc.order[n][1] + 1);
      else if (e.key === '-') setBars(n, doc.order[n][1] - 1);
      else if (e.key === 'Delete' || e.key === 'Backspace') {
        if (edit('deleteEntry', { entry: n })) keysOf()[Math.min(n, doc.order.length - 1)]?.focus();
      } else return false;
      return true;
    }
    if (at && (side || level) && !e.altKey) {
      const row = at.closest('tr'), keys = [...row.querySelectorAll('button')], next = level < 0 ? row.previousElementSibling : row.nextElementSibling;
      (side ? keys[keys.indexOf(at) + side] : next?.querySelectorAll('button')[keys.indexOf(at)])?.focus();
      return true;
    }
    if (e.target === parts.ruler) {
      const to = { ArrowLeft: rulerAt - 1, ArrowRight: rulerAt + 1, PageUp: rulerAt - 8, PageDown: rulerAt + 8, Home: 0, End: total() - 1 }[e.key];
      if (e.key === 'Enter') playFrom(rulerAt);
      else if (to === undefined) return false;
      else {
        rulerAt = clamp(to, 0, Math.max(0, total() - 1));
        parts.ruler.setAttribute('aria-valuenow', rulerAt + 1);
        const x = rulerAt * ZOOMS[zoom], { scroll } = parts;
        if (x < scroll.scrollLeft || x + ZOOMS[zoom] > scroll.scrollLeft + scroll.clientWidth) seeOther(x - scroll.clientWidth / 2);
      }
      return true;
    }
    return false;
  }

  return {
    build, show, frame, onPage, wentBack,
    // The counter at the top counts from Run, this one from the start of the song
    where: () => (songAt() < 0 ? '' : ', bar ' + (Math.min(Math.floor(songAt()), total() - 1) + 1) + ' of ' + total()),
    forget: () => { giveUp(); doc = null; number = -1; version++; pictures.clear(); },
    // The notes of a loop are other ones now
    newNotes: (track, slot) => { pictures.delete(loopId(track, slot)); dirty = true; },
    // For the tests: what is shown
    song: () => doc, entry: () => entry, cell: () => cell, waits: () => pending || old,
  };
})();
