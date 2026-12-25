/*
 * steps.js
 * Description: the cells of the steps, which all three views of the Looper page have, what a screen
 *              reader says of them and of the bar, the keys that go from note to note, and the sheet with
 *              the bars of one loop, below the Looper and the Arranger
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

// For whoever hears the page, in the settings of this browser: Assistance, see ASSIST in app.js. All of it
// is as it was before until somebody changes it
Object.assign(ASSIST, {
  speech: { name: 'Speech in the steps', only: 'loops-screen', choices: { normal: 'Normal', short: 'Short', full: 'Full' },
    help: 'How much a screen reader says of a step, of the bar and of the song in words. Short leaves out the velocity and says nothing of an empty step but its number. Full adds how long a note is, to half a step, and what sounds with it.' },
  hear: { name: 'Hear the note', only: 'loops-screen', choices: { off: 'Off', on: 'On' },
    help: 'Moving onto a note plays it for a moment on its own instrument, while the band stands still. It is not recorded. While the band runs, something records or a tune plays there, the page says once that it is not played.' },
  ear: { name: 'Keys to go by ear', only: 'loops-screen', choices: { off: 'Hidden', on: 'Shown' },
    help: 'Keys on the page for the note before and the next one, the beat, the start of the bar, where the cursor is and what is in the bar. The keys of the computer for that work without them too, wherever letters write notes. They are in the help below the steps, Keys of the computer, and in the Tracker Keys of the rows.' },
  words: { name: 'The song in words', only: 'loops-screen', choices: { off: 'Hidden', on: 'Shown' },
    help: 'A list on the Arranger and the Tracker that says for each block who comes in and who stops. The arrows go through it, and Enter goes to that block.' },
  tones: { name: 'Tones for a take', only: 'loops-screen', choices: { off: 'Off', on: 'On' },
    help: 'A high tone where a take begins after its lead-in, and a low one when it has ended. From this browser, as the metronome.' },
});
let speech = assist('speech'), hears = assist('hear') === 'on';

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
let allUntil = 0;     // another song was opened just now. Its first cell gets its note a moment later, and says all of its place again
let lateName = null;  // a cell with a name that waits, since nothing is said while a take is recorded
function writeCell(node, words, className, name, title = '', at = node.at, nth = 0) {
  const as = [words, className, name, title, at.who, at.again, at.bar, at.step].join('\n');
  if (node.was === as) return;
  node.was = as;
  node.firstElementChild?.remove();
  node.className = className;
  text(node, words);
  if (node.title !== title) node.title = title;
  // Who is on it knows where. But not if the notes came only now: these words cut off the first ones
  if (node.says !== name && ![node.says, name].includes('being read') && node === document.activeElement && performance.now() > allUntil) node.lead = node.tail = '';
  Object.assign(node, { says: name, at, nth });
  nameCell(node);
}
function nameCell(node) {
  const { says, at, nth, lead, tail } = node;
  const name = (lead === undefined ? [says, nth > 1 && 'note ' + nth, at.who, 'bar ' + at.bar, 'beat ' + at.step, at.again && 'repeat'] : [lead, says, tail]).filter(Boolean).join(', ') || 'empty';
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

// The place of a row within its bar: 2, or 2.3 for the third row of that beat. In words it is a beat, as a step
// is a row everywhere else
const stepName = (inBar) => { const beat = TICKS / step, fine = inBar % beat; return Math.floor(inBar / beat) + 1 + (fine ? '.' + (fine + 1) : ''); };

// Where the cell was that had the focus last, as long as it is in the steps
let toldAt = null;
// What is new about a place, for the start and the end of the name. Coming from outside that is all of
// it but the block, which the order says. Full speech has that too
function placeWords(at, was) {
  const bar = was?.bar !== at.bar, who = !!at.who && was?.who !== at.who, whole = /^\d+$/.test(at.step);
  const block = !!at.block && (was ? was.block !== at.block : speech === 'full'), beat = speech === 'short' ? '' : 'beat ';
  return {
    lead: [block && at.block, bar && (block ? 'bar ' : 'Bar ') + at.bar, bar ? beat + at.step : was.step !== at.step && (whole && beat ? 'Beat ' : '') + at.step,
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
  const at = node && { ...node.at, nth: node.nth, block, waits: node.says === 'being read' }, on = !!node && document.activeElement === node;
  if (toldAt?.waits && at && !at.waits && toldAt.bar === at.bar && toldAt.step === at.step) toldAt = null;  // the notes came, in another cell, so it begins with all of the place
  if (node && node.tabIndex) node.tabIndex = 0;
  if (node && !on) {
    const size = focus && anchor ? sizeNews(at.who) : '';
    Object.assign(node, focus && anchor ? { lead: size, tail: '' } : placeWords(at, focus ? toldAt : null), { sizes: focus && !!anchor });
    nameCell(node);
  } else if (on && node.sizes && !anchor) {  // the selection was ended, so the cell says where it is again
    Object.assign(node, placeWords(at, null), { sizes: false });
    nameCell(node);
  }
  if (node && focus && !on) {
    node.focus({ preventScroll: true });
    strayed = false;  // the cell says all of the place
  }
  if (on || focus) toldAt = at;
  if (node && node !== was && (on || focus)) hearSoon();
  if (!was || was === node) return;
  was.tabIndex = -1;
  was.lead = was.tail = undefined;
  if (was.isConnected) nameCell(was);
}
// The focus has left the steps, so whoever comes back is told all of the place
function leftCell(node, stop) {
  toldAt = cameBack = null;
  keysPart = 0;
  clearTimeout(hearTimer);
  heardAt = '';
  if (node !== stop) return;
  Object.assign(node, placeWords({ ...node.at, nth: node.nth }, null));
  nameCell(node);
}

const knobOf = (e) => (e.kind === CONTROL ? CONTROLLERS[e.a] || 'Knob ' + e.a : { 2: 'Bend wheel', 3: 'Pressure', 4: 'Sound number', 5: 'Pressure of a key' }[e.kind] || 'Value');

// How long a note is, to half a step, and what it is off its step
function longWords(ticks) {
  const n = Math.round((2 * ticks) / step) / 2, whole = Math.floor(n), half = n > whole;
  return (!n ? 'less than half a step' : !whole ? 'half a step' : whole + (half ? ' and a half' : '') + (n === 1 ? ' step' : ' steps')) + ' long';
}
const offBy = (off) => (off ? many(Math.abs(off), 'tick') + (off < 0 ? ' early' : ' late') : '');

// What a cell says of a note, by how much somebody wants to hear
function noteSays(e, off, one) {
  const name = spokenNote(e.a), full = speech === 'full';
  if (speech === 'short') return name;
  const others = full ? one.notes.flat().filter((o) => o !== e).map((o) => spokenNote(o.a)) : [];
  return [name, 'velocity ' + e.b].join(', ') + (full ? ', ' + longWords(e.length) : '') + (off ? ', ' + offBy(off) : '') + (others.length ? ', with ' + andList(others) : '');
}

// One row of the notes of p. one: what is in it, from cellsOf(). wide: how many columns of notes there
// are cells for. at: where it is, see writeCell(). empty: what is said where there is none
function writeSteps(cells, p, one, wide, at, empty = 'empty') {
  const brief = speech === 'short';
  if (brief && empty === 'empty') empty = '';
  // Another column of the same step may have a note, which one that is empty or held names
  const besides = !brief && empty === 'empty' && one ? andList(one.notes.slice(0, wide).flatMap((all, n) => (all?.length ? [spokenNote(all[0].a) + ' in note ' + (n + 1)] : []))) : '';
  const beside = besides && ' here, ' + besides;
  for (let n = 0; n < wide; n++) {
    const there = one?.notes[n], e = there?.[0], first = cells[n * 2], vel = cells[n * 2 + 1];
    if (!e) {
      const held = one?.held[n];
      writeCell(first, held ? ' \u2502 ' : DOTS, 'note', (held ? 'held' : empty) + beside, '', at, n + 1);
      writeCell(vel, '\u00b7\u00b7', 'vel', 'no velocity', '', at, n + 1);
      continue;
    }
    const { off } = placeOf(p, e), others = there.length > 1;
    writeCell(first, trackerNote(e.a), 'note v' + (n % 3 + 1), noteSays(e, off, one), '', at, n + 1);
    if (off && !first.firstElementChild) first.append(el('u', { 'aria-hidden': 'true' }));
    if (off) {  // lies over all of the cell. The words for a mouse are on it, since on the cell itself they would be read out a second time
      first.firstElementChild.style.setProperty('--off', 50 + (off / step) * 100 + '%');
      if (first.firstElementChild.title !== offBy(off)) first.firstElementChild.title = offBy(off);
    }
    writeCell(vel, hex(e.b), others ? 'vel full more' : 'vel full', 'velocity ' + e.b + (brief ? '' : ', hex ' + hex(e.b) + ', ' + spokenNote(e.a)), others ? many(there.length, 'note') + ' in this step. A finer step shows them' : '', at, n + 1);
  }
  const v = one?.values, last = cells[wide * 2];
  if (v?.length) writeCell(last, valueText(v[0]), v.length > 1 ? 'value more' : 'value', knobOf(v[0]) + ' ' + valueOf(v[0]) + (brief ? '' : ', hex ' + hex(valueOf(v[0]))), v.length > 1 ? v.map(valueText).join(', ') : '', at);
  else writeCell(last, DOTS + ' \u00b7\u00b7', 'value none', 'no knob value', '', at);
}

// What is selected now, and what was
function markCells(was, now) {
  for (const n of was) if (!now.has(n)) n.removeAttribute('aria-selected');
  for (const n of now) if (!was.has(n)) n.setAttribute('aria-selected', 'true');
  return now;
}

// By ear ------------------------------------------------------------------------------------------
// From note to note, and what somebody asks for: where the cursor is, and what is in the bar. The same
// in all views. sight() says where the cursor is and what is in a bar of what the view shows, which in
// the Tracker is the song:
//   row, bars   the row of the cursor and how many bars there are
//   field       of the cursor. value: it is the one of the knob values
//   rows(b)     the rows of a bar as cellsOf() has them, [] where nothing plays, null while they are read
//   go(row, field)   moves the cursor. A field of -1 is that of the knob values
function sight() {
  if (view === 'tracker') return TRACKER.sight();
  const p = copyNow(), rows = p && cellsOf(p);
  return { row: cursor.row, bars: p?.bars ?? 1, field: cursor.field, value: !!p && cursor.field === valueField(p), rows: (b) => rows?.slice(b * perBar(), (b + 1) * perBar()) ?? null,
    go: (row, field) => moveTo({ row, field: field < 0 ? 1e6 : field }) };
}

// What somebody asks for is said at once, also while a take holds back all else
const sayNow = (words) => (hush() ? sayInTake : say)(words);
const stillRead = () => (hush() ? sayInTake(STILL_READ) : toast(STILL_READ, true));

// The cell says where it is when it gets the focus. If the focus is elsewhere, that is said here
function goBy(s, row, field) {
  s.go(row, field);
  if (inSteps()) return;
  const cell = (view === 'tracker' ? TRACKER.stop() : SHEET.at())?.getAttribute('aria-label');
  if (cell) sayNow(cell);
  hearSoon();
}

// To the note before or behind the cursor, in the order they are read: across a step, then on. From a
// knob value it is the next one of those. Bars that are not read yet are not passed over
function toNote(by) {
  const s = sight(), here = s.value ? 0 : s.field >> 1, long = perBar();
  for (let b = Math.floor(s.row / long); b >= 0 && b < s.bars; b += by) {
    const rows = s.rows(b);
    if (!rows) return stillRead();
    for (let i = by > 0 ? 0 : rows.length - 1; i >= 0 && i < rows.length; i += by) {
      const row = b * long + i, first = row === s.row;
      if ((row - s.row) * by < 0) continue;
      if (s.value) {
        if (!first && rows[i].values.length) return goBy(s, row, -1);
        continue;
      }
      const all = [...rows[i].notes.keys()].filter((c) => rows[i].notes[c]?.length && (!first || (c - here) * by > 0));
      if (all.length) return goBy(s, row, (by > 0 ? all[0] : all[all.length - 1]) * 2 + (s.field & 1));
    }
  }
  sayNow('No ' + (s.value ? 'knob value' : 'note') + (by > 0 ? ' after' : ' before') + ' this');
}
function toBeat(by) {
  const s = sight(), beat = TICKS / step, row = (by > 0 ? Math.floor(s.row / beat) + 1 : Math.ceil(s.row / beat) - 1) * beat;
  if (row < 0 || row >= s.bars * perBar()) sayNow(by > 0 ? 'This is the last beat' : 'This is the first beat');
  else goBy(s, row, s.value ? -1 : s.field);
}
function toBarStart() {
  const s = sight(), row = s.row - (s.row % perBar());
  if (row === s.row) sayNow('Start of the bar');
  else goBy(s, row, s.value ? -1 : s.field);
}

// What plays now, in the bars that the view counts. here: false where the song has nothing for the
// instrument, while its loop may play all the same
function playWords(here) {
  if (songBar()) return 'The song plays, bar ' + songBar();
  const track = trackNow(), head = headOf(track);
  if (head >= 0) return (here ? 'It ' : 'Outside of the song its loop ') + (isOn.record(loopAt(track)) ? 'records' : silent(track) ? 'runs unheard' : 'plays') + ', bar ' + (Math.floor(head / barTicks()) + 1);
  return state.clock.running ? 'The band runs' : speech === 'short' ? '' : 'The band stands still';
}
function sayWhere() {
  const s = sight(), track = trackNow(), why = view === 'tracker' ? TRACKER.why() : '', at = selection(), l = loopAt(track);
  if (why === 'gone' || why === 'left') return sayNow('The ' + (why === 'left' ? 'instrument' : 'block') + ' the cursor was in is gone. Go to a row first');
  const cell = (view === 'tracker' ? TRACKER.stop() : SHEET.at())?.says || 'empty';
  sayNow([s.block, 'Bar ' + (Math.floor(s.row / perBar()) + 1) + ' of ' + s.bars + ', beat ' + stepName(s.row % perBar()),
    nameOf(track) + (why ? ', silent in this block' : ', pattern ' + (slotOf(track) + 1) + (s.again ? ', a repeat' : '')) + (l.mute ? ', muted' : ''), !why && cell, at && sizeOf(at.to - at.from + 1) + ' selected', playWords(!why),
    speech === 'full' && 'Steps of ' + STEPS.find(([n]) => n === step)[1] + ', octave ' + octave].filter(Boolean).join('. '));
}

// What is in the bar of the cursor, in order. A note that goes through the whole bar, as a hi-hat does, is
// said once and first, and so are three or more of the same in a row. And no more than somebody can keep
// in mind
const MOST_SAID = { short: 8, normal: 16, full: 64 };
function sayBar() {
  const s = sight(), b = Math.floor(s.row / perBar()), rows = s.rows(b), beat = TICKS / step, who = 'Bar ' + (b + 1) + ', ' + nameOf(trackNow());
  if (!rows) return stillRead();
  if (!rows.length) return sayNow(who + (view === 'tracker' && TRACKER.why() === 'silent' ? ' is silent' : ' is empty'));
  const every = (far) => ', every ' + (far === beat ? 'beat' : far === 1 ? 'step' : far + ' steps'), on = new Map(), through = new Map();
  rows.forEach((r, i) => { for (const a of new Set(r.notes.flat().map((e) => e.a))) on.set(a, [...(on.get(a) || []), i]); });
  for (const [a, at] of on) {
    const far = at[1] - at[0];
    if (at.length > 3 && at[0] < far && at.every((i, n) => i === at[0] + n * far) && at[at.length - 1] + far >= rows.length) through.set(a, spokenNote(a) + (at[0] ? ' from beat ' + stepName(at[0]) : '') + every(far));
  }
  const all = rows.map((r, i) => ({ i, notes: r.notes.flat().filter((e) => !through.has(e.a)) })).filter((x) => x.notes.length)
    .map(({ i, notes }) => ({ i, count: notes.length, words: andList(notes.map((e) => spokenNote(e.a) + (speech === 'full' ? ' velocity ' + e.b : ''))) }));
  const out = [...through.values()], first = out.length, values = rows.reduce((n, r) => n + r.values.length, 0);
  let left = 0;
  for (let n = 0; n < all.length;) {
    const far = all[n + 1]?.i - all[n].i;
    let last = n;
    while (all[last + 1]?.words === all[n].words && all[last + 1].i - all[last].i === far) last++;
    const run = last - n > 1, upTo = run ? last : n;
    if (out.length >= MOST_SAID[speech]) for (let k = n; k <= upTo; k++) left += all[k].count;
    else out.push((out.length > first ? '' : first ? 'Beat ' : 'beat ') + stepName(all[n].i) + (run ? ' to ' + stepName(all[last].i) + every(far) : '') + ', ' + all[n].words);
    n = upTo + 1;
  }
  const held = rows[0].held.some(Boolean);
  sayNow([who + (out.length ? ', ' + out.shift() : held || values ? ', no new note' : ' is empty'), ...out, left && 'And ' + many(left, 'more note'), values && many(values, 'knob value'),
    held && speech !== 'short' && 'A note goes on from the bar before'].filter(Boolean).join('. '));
}

// Hear the note: the board plays it and ends it by itself. Only the last of a quick run of steps, and
// never while the band runs or something records, or while a tune is on there, which a key would end, also
// one that is paused
const HEAR_MS = 120;
const unheard = (track) => (state.loops.tracks.some((l) => l && isOn.record(l)) ? 'something records' : state.clock.running ? 'the band runs' : ['playing', 'loading', 'waiting', 'paused'].includes(unitAt(track + 1)?.tune?.phase) ? 'a tune is on there' : '');
let quietTold = false;  // that nothing is heard now is said once, until something could be heard again
function hearAgain() {
  if (quietTold && !unheard(trackNow())) quietTold = false;
}
let hearTimer = 0, heardAt = '', hearNext = null, hearing = false;
function hearSoon() {
  if (!hears) return;
  const at = [view, trackNow(), slotOf(trackNow()), sight().row, cursor.field].join();
  if (at === heardAt) return;
  heardAt = at;
  clearTimeout(hearTimer);
  hearTimer = setTimeout(hearNow, HEAR_MS);
}
async function hearNow() {
  const track = trackNow(), e = anchor ? null : targetsNow()[0];
  if (!e || !isNote(e) || !socket || !loopAt(track)?.ready || looper().hidden) return;
  const why = unheard(track);
  if (why) {
    if (!quietTold) sayNow('The note is not played while ' + why);
    quietTold = true;
    return;
  }
  hearNext = { do: 'hear', track, unit: unitOf(track), key: e.a, velocity: e.b, opened: songIs() };
  if (hearing) return;
  hearing = true;
  while (hearNext) {
    const body = JSON.stringify(hearNext);
    hearNext = null;
    try {
      await request('/api/loops', { method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': 'application/json' }, body, signal: AbortSignal.timeout(LIMIT_MS) });
    } catch (e_) { /* then it is not heard, and nothing else depends on it */ }
  }
  hearing = false;
}

// By their place on the keyboard, as the keys of the notes. - and = are the octaves wherever they are
const EAR = { Semicolon: () => toNote(-1), Quote: () => toNote(1), BracketLeft: () => toBeat(-1), BracketRight: () => toBeat(1), Backslash: toBarStart, Backquote: (e) => (e.shiftKey ? sayBar : sayWhere)() };
// Shift and F1 on a step says the help of the keys, a part for each press. For the eye the same list is
// beside the Looper, or behind the i at the line of the cursor
let keysPart = 0;
function sayKeys() {
  const [title, , , all] = HELP[view === 'tracker' ? 'trk_keys' : 'loop_keys'];
  sayNow((keysPart ? '' : title + '. ') + 'Part ' + (keysPart + 1) + ' of ' + all.length + ', ' + all[keysPart] + ' Press again for the ' + (keysPart + 1 < all.length ? 'next.' : 'first.'));
  keysPart = (keysPart + 1) % all.length;
}
function earKey(e) {
  if (e.key === 'F1' && e.shiftKey && !e.ctrlKey && !e.altKey && !e.metaKey && inSteps()) {
    if (!e.repeat) sayKeys();
    return true;
  }
  if (!EAR[e.code] || e.ctrlKey || e.altKey || e.metaKey || ['-', '='].includes(e.key) || (e.shiftKey && e.code !== 'Backquote')) return false;
  if (loopAt(trackNow()) && !(e.repeat && ['Backslash', 'Backquote'].includes(e.code))) EAR[e.code](e);
  return true;
}
Object.assign(DO, { earBack: () => toNote(-1), earNext: () => toNote(1), earBeatBack: () => toBeat(-1), earBeat: () => toBeat(1), earStart: toBarStart, earWhere: sayWhere, earBar: sayBar });
// The same as keys on the page, for whoever has them shown
const earKeys = () => (assist('ear') !== 'on' ? [] : [el('div', { className: 'loop-set', role: 'group', 'aria-label': 'By ear' }, LOOK.editor.small('By ear'),
  ...[['earBack', 'Note before'], ['earNext', 'Next note'], ['earBeatBack', 'Beat before'], ['earBeat', 'Next beat'], ['earStart', 'Start of the bar'], ['earWhere', 'Where am I'], ['earBar', 'What is in this bar']]
    .map(([what, words]) => LOOK.editor.key(what, words)))]);

addEventListener('assist', () => {
  speech = assist('speech');
  hears = assist('hear') === 'on';
  size = editorFor = '';  // all is drawn again when the Looper is shown next
  TRACKER.sayAnew();
});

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
    if (earKey(e)) return true;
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
