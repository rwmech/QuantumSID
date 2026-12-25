/*
 * song.js
 * Description: the song of the band on the page: its scenes and their order as the board has them, every
 *              change of them, and what is picked. The Arranger and the Tracker show it
 * Status: complete for scenes and the order
 * Required: base.js, loops.js (the line of requests, DO, SHOW and the patterns), arrange.js and
 *           tracker.js (the views), and GET /api/song with the song edits of POST /api/loops as
 *           main_board/loops/README.md has them
 *
 * The page has a copy of the song. An edit changes the copy at once and goes to the board in the
 * same line as the edits of notes and undo, with the number the song had. If the board refuses it,
 * or an undo changes the song, what was made on the old copy goes and the song is read again.
 *
 * What a view of the song has for this file:
 *   show()             draws what has changed, after every state and every edit
 *   keep(to, entryTo)  the song is another one: scene i is to[i] now and block e entryTo(e), -1 if it
 *                      is gone. Gives what is to be done once the new one is drawn, or null
 *   went(e, focus)     block e was picked
 *   lost()             takes the focus when what had it is gone
 *   drags()            something is being dragged
 *
 * Names of scenes and instruments come from outside. They are only ever put on the page as text.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const MOST = { scenes: 32, entries: 128, bars: 255, name: 23 };  // as common/band_song.h
const SILENT = -1, ON = -2;  // of a cell: nothing, or it goes on with what it plays
const COLOURS = 8;           // --s1 to --s8 of every skin
const PLACES = 12;           // tracks of a song, with an instrument or without

// The one that shows the song, or null on the Looper
const songView = () => ({ arranger: ARRANGE, tracker: TRACKER })[view] || null;

// The song ------------------------------------------------------------------------------

let doc = null;       // as GET /api/song has it, with the edits that are on their way
let songNumber = -1;  // of the song on the board, as it answered last
let songEra = 0;      // another one when the copy is given up: edits made before it are dropped
let songMade = 0;     // another one when the copy is: read anew, or edited here. Numbers of blocks from before do not count then
let songPending = 0;  // edits that have no answer yet
let songOld = true;   // to be read again
let songReading = false;
let entry = -1;       // the block that is picked
let cell = { scene: 0, track: 0 };  // of the scenes, the one that is picked
let songVersion = 0;  // counts what changes the picture
let songPause = 0, songNotBefore = 0;  // after a song that did not come: how long until it is asked for again
let follows = true;    // the view goes with the line that plays, until somebody scrolls

const colourOf = (scene) => '--s' + (scene % COLOURS + 1);
const sceneName = (s) => doc.scenes[s]?.name || 'Scene ' + (s + 1);
const totalBars = () => doc.order.reduce((n, [, b]) => n + b, 0);
const startOf = (e) => doc.order.slice(0, e).reduce((n, [, b]) => n + b, 0);

function songChanged() {
  songVersion++;
  entry = clamp(entry, -1, (doc?.order.length || 0) - 1);
  cell.scene = clamp(cell.scene, 0, Math.max(0, (doc?.scenes.length || 0) - 1));
}

// The board has restarted, and has no scenes until all of its instruments are back. This is what was picked
// before, for when the same song is there again, see followSong(). It ends with the first move, pick or change of view
let awaited = null;  // { entry, scene, rows, due }
function pickAgain() {
  if (!awaited?.due || (!doc.scenes.length && songNumber !== state.loops.song.changed)) return;  // read before they were back
  const { entry: e, scene, rows } = awaited;
  awaited = null;
  if (doc.order[e]) entry = e;
  if (doc.scenes[scene]) cell.scene = scene;
  if (rows && entry === e) TRACKER.goBack(rows);
}

// If it can be seen
function showLater() {
  if (state?.loops && !looper().hidden) songView()?.show();
}

// Another page or an instrument changed the song
function checkSong() {
  if (!songPending && !songOld && state.loops.song.changed !== songNumber && fresh()) songOld = true;
  if (songOld) readSong();
}

// There was no connection, so the board may have restarted, or another song is open. The song of before stays on
// the page until it is read again, so that the picks and the cursor stay with their block, see keepPicks().
// Meanwhile editSong() changes nothing in it, and notYet() no note in the Tracker
function forgetSong() {
  giveUp();
  unread = true;
  songNumber = -1;
  songPause = songNotBefore = 0;
  songVersion++;
}

async function readSong() {
  if (songReading || songPending || performance.now() < songNotBefore) return;
  songReading = true;
  const mine = songEra;
  let then = null;
  try {
    const got = await request('/api/song', { signal: AbortSignal.timeout(LIMIT_MS) });
    songPause = songNotBefore = 0;
    if (mine === songEra && !songPending && !pressed) {
      const now = { repeat: got.repeat, scenes: got.scenes, order: got.order };
      if (doc) then = keepPicks(doc, now);
      doc = now;
      songMade++;
      songNumber = got.changed;
      songOld = unread = false;
      songChanged();
      pickAgain();
    }
  } catch (e) {  // not at once again, and each time a longer pause
    songPause = clamp(songPause * 2, 500, 8000);
    songNotBefore = performance.now() + songPause;
    setTimeout(showLater, songPause + 10);
  }
  songReading = false;
  showLater();
  paintLoops();  // the block that was picked may be gone
  then?.();
}

function giveUp() {
  sendHeld();
  songEra++;
  songOld = true;
}

// Where one of a list is after somebody changed the list. What is the same in front of the change
// and behind it stays. -1 if it is gone, or if that cannot be told
function placeIn(was, now, i, same, near = same) {
  if (!was[i]) return -1;
  if (was.length === now.length) {
    const others = was.filter((one, k) => !same(one, now[k])).length;
    return same(was[i], now[i]) || others === 1 || near(was[i], now[i]) ? i : -1;
  }
  const least = Math.min(was.length, now.length);
  let front = 0, back = 0;
  while (front < least && same(was[front], now[front])) front++;
  while (back < least - front && same(was[was.length - 1 - back], now[now.length - 1 - back])) back++;
  return i < front ? i : i >= was.length - back ? i + now.length - was.length : -1;
}

// The song is another one than the page has: what is picked, what has the focus and a name that is
// being typed stay with their block and scene, wherever these are now. Gives what the view does
// with the focus once the song is drawn, or null
function keepPicks(was, now) {
  const as = (s) => JSON.stringify(s), cells = (s) => s.cells.join();
  const sceneTo = (i) => placeIn(was.scenes, now.scenes, i, (a, b) => as(a) === as(b), (a, b) => cells(a) === cells(b) || (!!a.name && a.name === b.name));
  const to = was.scenes.map((s, i) => sceneTo(i));
  const order = was.order.map(([s, bars]) => [to[s] ?? -1, bars]);
  const entryTo = (i) => placeIn(order, now.order, i, (a, b) => a[0] === b[0] && a[1] === b[1]);
  const then = songView()?.keep(to, entryTo) || null;
  const at = document.activeElement, scene = to[cell.scene] ?? -1;
  const typed = at?.matches?.('[data-do="arrName"]') && at.value.trim() !== was.scenes[cell.scene]?.name;
  if (typed && scene < 0) {
    at.value = now.scenes[clamp(cell.scene, 0, now.scenes.length - 1)]?.name ?? '';
    toast('The scene you were naming was changed or deleted meanwhile, so the name was not set', true);
  }
  if (scene >= 0) cell.scene = scene;
  entry = entryTo(entry);
  return then;
}

// What the board does with an edit, on the copy of the page. As apply() in song_edit.cpp
const APPLY = {
  setCell: (d, b) => { d.scenes[b.scene].cells[b.track] = b.play; },
  addScene: (d, b) => { d.scenes.push({ name: b.name || '', cells: b.cells ? [...b.cells] : Array(PLACES).fill(SILENT) }); },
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

// What a screen reader is told of an edit. The value beside a key is said by that key, see sayValue()
const SAY = {
  addScene: (d) => sceneName(d.scenes.length - 1) + ' added',
  copyScene: (d) => 'Scene ' + d.scenes.length + ' added, a copy of ' + sceneName(d.scenes.length - 1),
  addEntry: (d, b) => 'Block ' + ((b.at ?? d.order.length - 1) + 1) + ' added, ' + sceneName(b.scene),
  copyEntry: (d, b) => 'Block ' + (b.entry + 2) + ' added, ' + sceneName(d.order[b.entry][0]),
  deleteEntry: (d, b) => 'Block ' + (b.entry + 1) + ' taken out',
  deleteScene: () => 'The scene is deleted',
  nameScene: (d, b) => 'Scene ' + (b.scene + 1) + (b.name ? ' is named ' + b.name : ' has no name now'),
};

// What was sent, or null. wait: it goes out after that
function editSong(what, more, wait = null) {
  if (offline()) return null;
  if (!doc || songOld) {
    toast('The song is being read. Try again in a moment', true);
    return null;
  }
  sendHeld();  // that was first
  const body = { do: what, ...more, opened: songIs() }, mine = songEra, was = what === 'deleteScene' && { scenes: [...doc.scenes], order: doc.order };
  APPLY[what](doc, body);
  if (SAY[what]) say(SAY[what](doc, body));
  songMade++;
  if (was) keepPicks(was, doc);
  songPending++;
  songChanged();
  inLine = inLine.then(async () => {
    await wait;
    const other = forOtherSong(body.opened);  // says so
    if (other || mine !== songEra) {
      songPending--;
      if (other && mine === songEra) giveUp();
      if (songOld) readSong();
      return;
    }
    body.changed = songNumber;
    const reply = await send(trackNow(), '/api/loops', JSON.stringify(body));  // what is wrong is said
    songPending--;
    if (reply) songNumber = reply.song;
    else giveUp();
    if (songOld) readSong();
  });
  showLoops();
  return body;
}

// A key of the computer that is held down makes one edit, which grows with each repeat and goes out
// when the key is let go. So it is one request and one step of undo
let heldEdit = null;  // { code, era, body, go }
function sendHeld() {
  heldEdit?.go();
  heldEdit = null;
}
function holdEdit(e, what, more) {
  let go = null;
  const body = editSong(what, more, new Promise((done) => { go = done; }));
  if (body) heldEdit = { code: e.code, era: songEra, body, go };
  return body;
}
const goesOn = (e) => e.repeat && heldEdit?.code === e.code && heldEdit.era === songEra;

function keyBars(e, n, by) {
  const at = goesOn(e) ? heldEdit.body.entry : n, bars = clamp(doc.order[at][1] + by, 1, MOST.bars);
  if (bars === doc.order[at][1]) return;
  if (goesOn(e)) {
    heldEdit.body.bars = bars;
    APPLY.setEntry(doc, heldEdit.body);
    songChanged();
    showLoops();
  } else if (!e.repeat) holdEdit(e, 'setEntry', { entry: n, bars });
}

function keyMove(e, n, by) {
  const from = goesOn(e) ? heldEdit.body.to : n, to = from + by;
  if (to < 0 || to >= doc.order.length) return;
  if (goesOn(e)) {
    APPLY.moveEntry(doc, { entry: from, to });
    heldEdit.body.to = to;
  } else if (e.repeat || !holdEdit(e, 'moveEntry', { entry: n, to })) return;
  pickEntry(to, true);
}

// Undo and redo may have changed the song. What was made after that was made on what is gone
function wentBack(song) {
  if (song === songNumber || !doc) return;
  if (songPending) toast('The song was changed back first, so what came after it was not done. Try again', true);
  giveUp();
  readSong();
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
  const more = doc ? Array.from({ length: PLACES }, (_, t) => t).filter((t) => !there.includes(t) && doc.scenes.some((s) => s.cells[t] !== SILENT)) : [];
  return [...there, ...more].sort((a, b) => a - b);
}

const barsOf = (track, slot) => copyOf(track, slot)?.bars ?? (slot === openSlot(track) && loopAt(track) ? loopAt(track).bars : patternAt(track, slot)?.[1]);
const isEmpty = (track, slot) => !patternAt(track, slot) && !(slot === openSlot(track) && loopAt(track)?.events);
// An entry begins as long as the longest pattern of its scene
const lengthOf = (scene) => Math.max(0, ...doc.scenes[scene].cells.map((play, t) => (play >= 0 && !isEmpty(t, play) ? barsOf(t, play) || 0 : 0))) || 4;

function entryAt(bar) {
  let e = 0, left = bar;
  while (doc.order[e] && left >= doc.order[e][1]) left -= doc.order[e++][1];
  return bar >= 0 && doc.order[e] ? e : -1;
}

// Where the song is, in bars, or -1
function songAt() {
  const s = state.loops.song;
  if (!s?.playing || s.entry < 0 || !state.clock.running || !doc?.order[s.entry]) return -1;
  return clamp(startOf(s.entry) + Math.max(0, (bandTick() - s.began) / barTicks()), 0, totalBars());
}

// Where the song brings an instrument back that was stopped by hand: the first block behind the one that
// plays with a pattern of its own for it, as cue_after() in common/band_song.cpp. From 0, -1 if there is
// none, or null while the page does not know the song
function songBack(track) {
  if (songOld || songAt() < 0) return null;
  const { order } = doc, now = state.loops.song.entry;
  for (let e = now + 1; e <= now + order.length && (e < order.length || doc.repeat); e++) {
    if (doc.scenes[order[e % order.length][0]].cells[track] >= 0) return startOf(e % order.length);
  }
  return -1;
}

// The same as a bar from 1, or 0. The counter at the top counts from Run, this one from the start of the song
const songBar = () => (songAt() < 0 ? 0 : Math.min(Math.floor(songAt()), totalBars() - 1) + 1);
const songWhere = () => (songBar() ? ', bar ' + songBar() + ' of ' + totalBars() : '');

// What the keys do ------------------------------------------------------------------------

// The instrument the keyboard plays is the one that is edited, as on the Looper
function choose(track) {
  if (track !== trackSoon() && unitAt(track + 1)) DO.choose(track);
}

function pickCell(scene, track) {
  awaited = null;  // see pickAgain()
  cell = { scene, track };
  const play = doc.scenes[scene].cells[track];
  choose(track);
  if (play >= 0 && loopAt(track)) pickPattern(track, play);
  songChanged();
  showLoops();
}

// The pattern that an instrument plays in an entry, also if it goes on with it. The track is named,
// since the editor has the one before until the board says that another one is chosen
function showPattern(e, track) {
  const r = played(track)[e];
  if (r?.play >= 0 && loopAt(track)) pickPattern(track, r.play);
}

function pickEntry(e, focus = false) {
  awaited = null;
  entry = e;
  if (doc.order[e]) cell = { scene: doc.order[e][0], track: trackSoon() };
  showPattern(e, trackSoon());
  songChanged();
  showLoops();
  songView()?.went(e, focus);
}

function addEntry(scene, at) {
  if (!doc?.scenes[scene]) return;
  if (doc.order.length >= MOST.entries) toast('The order of a song has ' + MOST.entries + ' blocks at most');
  else if (editSong('addEntry', { scene, bars: lengthOf(scene), at })) pickEntry(at);
}
const behind = () => (entry < 0 ? doc.order.length : entry + 1);

function moveEntry(from, to) {
  if (!doc?.order[from] || to === from || to < 0 || to >= doc.order.length) return;
  if (!editSong('moveEntry', { entry: from, to })) return;
  pickEntry(to);
  say('Block ' + (to + 1) + ' of ' + doc.order.length);
}

function setBars(e, bars) {
  const now = clamp(bars, 1, MOST.bars);
  if (doc?.order[e] && now !== doc.order[e][1]) editSong('setEntry', { entry: e, bars: now });
}

function addScene(more) {
  if (!doc) return;
  if (doc.scenes.length >= MOST.scenes) {
    toast('A song has ' + MOST.scenes + ' scenes at most');
    return;
  }
  const at = doc.scenes.length;
  if (editSong(more.scene === undefined ? 'addScene' : 'copyScene', more)) {
    cell = { ...cell, scene: at };
    songChanged();
    showLoops();
  }
}

// The pattern that is open on each instrument, if it has notes
const openCells = () => Array.from({ length: PLACES }, (_, t) => (loopAt(t)?.events && unitAt(t + 1) ? openSlot(t) : SILENT));

// From a bar of the whole song. The band runs if it stands still, as with Play song
async function playFrom(bar) {
  let e = 0, left = bar;
  while (doc?.order[e] && left >= doc.order[e][1]) left -= doc.order[e++][1];
  if (!doc?.order[e] || offline()) return;
  const mine = songEra, opened = songIs();
  inLine = inLine.then(async () => {
    if (mine !== songEra || forOtherSong(opened)) return null;
    return send(trackNow(), '/api/loops', JSON.stringify({ do: 'song', play: e, bar: left, changed: songNumber, opened }));
  });
  if (!await inLine) return;
  follows = true;
  if (state.clock.running || await clock('run')) say('Plays from bar ' + (bar + 1));
}

// The song in words ---------------------------------------------------------------------------------
// A list with a line for each block, for who can not see the lanes: who comes in there, who changes, who
// stops and who goes on. Shown on the Arranger and the Tracker if somebody has switched it on under Assistance. It
// has one stop for Tab. Its lines stay and get other words, so that the focus stays where it is

function wordsOf() {
  const all = lanes().map((t) => ({ who: unitAt(t + 1) ? nameOf(t) : 'Place ' + (t + 1), plays: played(t) })), brief = speech === 'short';
  let bar = 0;
  return doc.order.map(([scene, long], e) => {
    const news = [], on = [], turns = [];
    for (const { who, plays } of all) {
      const now = plays[e].play, was = e ? plays[e - 1].play : SILENT;
      if (now === was) {
        if (now >= 0) on.push(who + (speech === 'full' ? ' goes on with pattern ' + (now + 1) : ''));
      } else if (now < 0) news.push(who + (brief ? ' out' : ' stops'));
      else if (was < 0) news.push(who + (brief ? ' in' : ' comes in with pattern ' + (now + 1)));
      else if (brief) turns.push(who);
      else news.push(who + ' changes to pattern ' + (now + 1));
    }
    const none = all.every(({ plays }) => plays[e].play < 0), from = bar + 1;
    bar += long;
    return ['Block ' + (e + 1) + ', ' + sceneName(scene) + (brief ? '' : long > 1 ? ', bars ' + from + ' to ' + bar : ', bar ' + from), ...news,
      turns.length === 1 ? turns[0] + ' changes' : turns.length && turns.length + (news.length ? ' others' : '') + ' change', ...(speech === 'full' ? on : [!brief && on.length && andList(on) + (on.length > 1 ? ' go on' : ' goes on')]),
      none && 'Nobody plays', !brief && e === doc.order.length - 1 && (doc.repeat ? 'Then it starts again' : 'The song ends there')].filter(Boolean).join('. ');
  });
}

let wordsAs = '';
function drawWords() {
  const box = boxOf('words'), shown = !!songView() && assist('words') === 'on';
  const as = !shown ? '' : [songVersion, songMade, songEra, entry, speech, view, !!doc, ...units().map((u) => u.place + nameOf(u.place - 1))].join('/');
  if (as === wordsAs) return;
  wordsAs = as;
  const had = box.contains(document.activeElement);
  box.hidden = !shown;
  if (shown && !box.children.length) {
    box.append(el('h2', {}, 'The song in words'), el('p', { className: 'quiet' }, 'The song has no order yet. Scenes go into it on the Arranger and the Tracker.'), el('div', { role: 'listbox', 'aria-label': 'The song in words' }));
    box.addEventListener('keydown', wordsKey);
    box.addEventListener('click', (e) => { const n = [...box.lastChild.children].indexOf(e.target.closest('[role="option"]')); if (n >= 0) toBlock(n); });
  }
  if (!shown) {
    if (had) songView()?.lost();
    return;
  }
  const [, none, list] = box.children, all = doc?.order.length ? wordsOf() : [], old = [...list.children].findIndex((n) => n.tabIndex === 0);
  none.hidden = !doc || !!all.length;
  list.hidden = !all.length;
  while (list.children.length > all.length) list.lastChild.remove();
  while (list.children.length < all.length) list.append(el('div', { role: 'option', tabIndex: -1 }));
  all.forEach((words, e) => {
    text(list.children[e], words);
    list.children[e].setAttribute('aria-selected', e === entry);
  });
  toLine(clamp(had ? old : entry, 0, Math.max(0, all.length - 1)), had);
  if (had && !all.length) songView().lost();
}
// Where Tab comes to, and with focus the focus too
function toLine(to, focus = true) {
  [...boxOf('words').lastChild.children].forEach((n, i) => { n.tabIndex = i === to ? 0 : -1; if (i === to && focus && document.activeElement !== n) n.focus(); });
}
function toBlock(e) {
  if (!doc?.order[e]) return;
  if (view === 'arranger') cursor.field = 0;
  pickEntry(e, view === 'arranger');
  if (view !== 'tracker') return;
  sight().go(sight().row, 0);  // to the notes. On a velocity the letters would be numbers
  toSteps();
}
function wordsKey(e) {
  if (covered || e.key === 'Tab' || forReader(e)) return;
  const all = [...boxOf('words').lastChild.children], n = all.indexOf(e.target), alone = !e.ctrlKey && !e.altKey && !e.metaKey && !e.shiftKey;
  const to = alone ? { ArrowUp: n - 1, ArrowDown: n + 1, PageUp: n - 8, PageDown: n + 8, Home: 0, End: all.length - 1 }[e.key] : undefined;
  if (to !== undefined && n >= 0) toLine(clamp(to, 0, all.length - 1));
  else if (e.key === 'Enter' && alone && n >= 0) { if (!e.repeat) toBlock(n); }
  else {  // no key of the notes works here
    if (!forAll(e) && e.key !== 'Escape') e.stopPropagation();
    return;
  }
  e.preventDefault();
  e.stopPropagation();
}

// A key can be pressed when the block or the scene it is for is gone. Then it does nothing
const onBlock = (act) => () => { if (doc?.order[entry]) act(); };
const onScene = (act) => (track, node) => { if (doc?.scenes[cell.scene]) act(track, node); };
Object.assign(DO, {
  arrRepeat: () => { if (doc) editSong('repeatSong', { on: !doc.repeat }); },
  arrFollow: () => { follows = !follows; paintLoops(); },
  arrTo: (track, node) => { if (doc?.order[entry]) editSong('setEntry', { entry, scene: Number(node.value) }); },
  arrLess: onBlock(() => setBars(entry, doc.order[entry][1] - 1)),
  arrMore: onBlock(() => setBars(entry, doc.order[entry][1] + 1)),
  arrBack: () => moveEntry(entry, entry - 1),
  arrForth: () => moveEntry(entry, entry + 1),
  arrCopy: onBlock(() => {
    if (doc.order.length >= MOST.entries) toast('The order of a song has ' + MOST.entries + ' blocks at most');
    else if (editSong('copyEntry', { entry })) pickEntry(entry + 1);
  }),
  arrDelete: onBlock(() => editSong('deleteEntry', { entry })),
  arrHere: onBlock(() => playFrom(startOf(entry))),
  arrEnd: onScene(() => addEntry(cell.scene, doc.order.length)),
  arrCell: (track, node) => { if (doc?.scenes[node.dataset.scene]) pickCell(Number(node.dataset.scene), Number(node.dataset.col)); },
  arrPlay: onScene((track, node) => {
    const play = Number(node.dataset.play);
    if (doc.scenes[cell.scene].cells[cell.track] !== play && !editSong('setCell', { ...cell, play })) return;
    pickCell(cell.scene, cell.track);
  }),
  arrNew: () => addScene({}),
  arrFromLoops: () => addScene({ cells: openCells() }),
  arrAdd: onScene(() => addEntry(cell.scene, behind())),
  arrCopyScene: onScene(() => addScene({ scene: cell.scene })),
  arrDeleteScene: onScene(() => editSong('deleteScene', { scene: cell.scene })),
  arrName: onScene((track, node) => {
    const name = node.value.replace(/[\ud800-\udbff](?![\udc00-\udfff])|(^|[^\ud800-\udbff])[\udc00-\udfff]/g, '$1').trim();  // no half of a character
    if (new TextEncoder().encode(name).length > MOST.name) toast('That name is too long. ' + MOST.name + ' letters at most, fewer with accents');
    else if (name !== doc.scenes[cell.scene].name) editSong('nameScene', { scene: cell.scene, name });
  }),
});

const withEntry = (n) => setOff(n, !doc?.order[entry]);
Object.assign(SHOW, {
  arrRepeat: (n) => { setOff(n, !doc); press(n, doc?.repeat); },
  arrFollow: (n) => press(n, follows),
  arrBars: (n) => text(n, doc?.order[entry] ? many(doc.order[entry][1], 'bar') : '...'),
  arrLess: (n) => setOff(n, !(doc?.order[entry]?.[1] > 1)),
  arrMore: (n) => setOff(n, !(doc?.order[entry]?.[1] < MOST.bars)),
  arrBack: (n) => setOff(n, !(entry > 0)),
  arrForth: (n) => setOff(n, !(entry >= 0 && entry < doc?.order.length - 1)),
  arrCopy: withEntry, arrDelete: withEntry, arrHere: withEntry,
});
// These work at a place without an instrument too
const freeKeys = (start) => { for (const name of [...Object.keys(DO), ...Object.keys(SHOW)]) if (name.startsWith(start)) FREE.add(name); };
freeKeys('arr');

// What is pressed ---------------------------------------------------------------------------------
// The browser makes a click only if what went down is still there when it comes up. So while a key,
// a block, a lane or a row of a list is held, by mouse, finger or Space, nothing is made again and the song stays as it
// is on the page. A drag is such a press too. If the song was changed elsewhere meanwhile, what comes
// of it has the old number, and the board refuses it in words

// The parts of the views that have keys of their own, what in them is pressed, and what takes the focus
const HOMES = '.arr, .trk-side, .song-words';
const HELD = HOMES + ', .trk-heads';  // the heads of the Tracker only while they are pressed: their keys are for the notes
const PRESSED = 'button, canvas, .arr-ruler, .trk-list, .trk-grid';
const FOCUSED = 'button, input, select, .arr-ruler, .arr-order, .arr-empty, .trk-side, [role="option"]';

let pressed = false, missed = false, freed = 0;

function firstDown(e) {
  sendHeld();
  const on = e.target.closest?.(HELD) && e.target.closest(PRESSED);
  inside = !!e.target.closest?.(HOMES) && !!e.target.closest(FOCUSED);
  if (!on || e.button > 0) return;
  clearTimeout(freed);
  pressed = true;
}

// The click comes right behind, with a finger a little later. Space or another finger that comes up
// while something is dragged does not end that
function comesUp(ms) {
  if (!pressed || songView()?.drags()) return;
  clearTimeout(freed);
  freed = setTimeout(free, ms);
}
function free() {
  clearTimeout(freed);
  pressed = false;
  if (missed) showLater();
}
function clicked() {
  if (!pressed || songView()?.drags()) return;
  pressed = false;
  clearTimeout(freed);
  if (missed) setTimeout(showLater);
}

// Keys of the computer ----------------------------------------------------------------------------

// Those of the notes are not for here: Delete on a block must not delete notes. Undo, the keys F1
// to F11 and Space work everywhere
const forAll = (e) => /^F\d+$/.test(e.key) || ((e.ctrlKey || e.metaKey) && /^[zy]$/i.test(e.key)) || e.key === ' ';
let inside = false;        // the last thing that had the focus is here
const began = new Set();   // the keys that went down here and are still down

// Before anybody else gets a key. If what had the focus is gone, or was disabled, the browser gives
// the keys to the page, where they would be for the notes
function firstKey(e) {
  if (heldEdit && e.code !== heldEdit.code && !['Shift', 'Alt', 'Control', 'Meta'].includes(e.key)) sendHeld();
  const here = !!e.target.closest?.(HOMES), fell = !here && inside && e.target === document.body && !!songView() && !looper().hidden && !covered && e.key !== 'Escape';
  if (!e.repeat) began.delete(e.code);
  if (!e.repeat && (here || fell)) began.add(e.code);
  if (here || (!fell && !(e.repeat && began.has(e.code)))) return;
  if (fell) songView().lost();
  if (forAll(e) || e.key === 'Tab') return;
  e.preventDefault();
  e.stopPropagation();
}

function keyUp(e) {
  began.delete(e.code);
  if (heldEdit?.code === e.code) sendHeld();
  if (e.key === ' ') comesUp(0);
}

function guardSong() {
  for (const box of $$(HELD, looper())) box.addEventListener('click', clicked, true);
  addEventListener('pointerdown', firstDown, true);
  addEventListener('keydown', firstKey, true);
  addEventListener('keyup', keyUp, true);
  addEventListener('focusin', (e) => { inside = !!e.target.closest?.(HOMES); });
}
