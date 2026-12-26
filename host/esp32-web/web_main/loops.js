/*
 * loops.js
 * Description: the Looper page: records, plays and edits the loops of each instrument
 * Status: complete for loops, songs kept on the board and a song as a MIDI file. The other views of the
 *         song on this page, arrange.js and tracker.js, use the editor of this file. The song itself,
 *         its scenes and their order, is in song.js
 * Required: base.js, help.js, loops_look.js (the layout), song.js, click.js, main.js (state, units(), clock(), band(),
 *           beatZero, beatMs()), and /api/loop and /api/loops as main_board/loops/loop_json.h has them,
 *           /api/song and /api/song.mid as main_board/loops/song_json.h, /api/songs as
 *           main_board/loops/README.md
 *
 * The board has the loops and plays them. This page shows a copy, changes it at once when
 * somebody edits, sends the same change, and takes what the board has after that. Every change
 * names the instrument and the number the loop had when it was made, so that it never lands in
 * another loop or on what another page has done meanwhile: the board refuses it then.
 *
 * Each instrument has 16 patterns, and one of them is open: the one the board records into and
 * plays by itself. The editor shows the open one, or another that was picked to look at or edit,
 * see picks. Picking changes nothing on the board.
 *
 * Names of units come from outside. They are only ever put on the page with textContent.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

Object.assign(HELP, {
  'loop_views': ['Views of the song', 'Looper has a loop for each instrument, to record and to play by hand. Arranger puts them in order: scenes say who plays what, and the song goes through the scenes. Tracker shows the song as rows of steps, a column for each instrument, and is made for the computer keyboard. The notes, the clock and the song are the same in all of them, and playing and recording go on when you change.'],
  'loop_pattern': ['Patterns', 'Each instrument has 16 loops of its own, called patterns, and a scene of the song picks one of them. These keys show those with notes, and + the next empty one. Picking one only shows it, so you can edit it while something else plays.', 'Use this one makes it the pattern that Play starts and Record records into.'],
  'loop_tempo': ['Tempo', 'Beats in a minute, for the whole band. All loops follow it at once, also while they play.', 'Record slowly, then play it faster.'],
  'loop_start': ['Recording starts', 'On the next bar line, at least a beat away, or with the first key you press. The first key is beat 1 then, and it starts the band if it stands still. If the band stands still, Record starts it and gives you one bar to get ready, with a click.', 'Use the first key for a part that you know by heart.'],
  'loop_lead': ['Lead-in', 'Records after the bars you pick beside it, counted from the next bar line, and clicks on every beat of them, so that you are in the beat when the take starts. The first beat of a bar clicks higher. The board keeps the number of bars.', 'Shift F9 on the computer keyboard.'],
  'loop_retry': ['Retry', 'Throws the take away, so that the loop is as it was before it, and records again from the same bar of the loop, with the lead-in again if it had one. A take and its retries are one step for Undo.', 'Ctrl F9 on the computer keyboard.'],
  'loop_new': ['Length of a new loop', 'How many bars a loop gets that has nothing in it yet. Until I stop makes it as long as you play, to the nearest bar. When it is full it starts over, and what you play then is added to it, or recording ends there.', 'Take 4 bars for chords and 1 for drums.'],
  'loop_step': ['Step', 'How fine the rows are, and what Quantise moves notes to. A sixteenth fits most music. Notes between two rows keep their exact time and have a small orange mark: above the middle is early, below is late.'],
  'loop_voices': ['Notes at once', 'How many notes of this loop may sound together. With 1 a new note ends the one before, so the loop leaves the other voices of a SID free for you or for a tune.'],
  'loop_metronome': ['Metronome', 'Clicks on every beat while the clock of the band runs, recording or not. The click sounds in this browser, from the speakers of this computer or tablet, and is never recorded. With it off, the page clicks only during a lead-in.', 'A browser sounds only after you have pressed something on the page.'],
  'loop_song': ['Song', 'All loops of all instruments, with their scenes and the order in which the scenes play. Play song goes through that order from the start.'],
  'loop_shelf': ['File', 'A song is all loops of all instruments. Save keeps it on the main board under its name, Save as under another, and Open brings one back. Export MIDI gives you the song as a file, to keep or to open in another program. Import MIDI takes one from this computer or tablet and puts its parts on the instruments you choose.', 'Changes that are not saved are copied to the board every 30 seconds, so that a restart does not lose them. After Don\'t save a line above the loops still offers them.'],
  'loop_bars': ['Bars', 'Click a bar above a loop to pick it. Shift-click another, or hold a finger on one and then tap another, to pick the bars between. Drag them onto any bar of any loop: they move there and take the place of what was there. A loop that is too short for them gets longer.', 'Hold Alt or Ctrl while you drag, or switch on Copy, and they stay where they were too. Undo takes back the move in both loops at once.'],
  'loop_barquantise': ['Quantise the bars', 'Moves the start of every note in these bars to the nearest line of the grid. 50% moves it half the way, which keeps some of the feel. How long the notes are stays.'],
  'loop_barlength': ['Length of the bars', 'Shorter takes the last bar off what is picked and empties it. Longer repeats what was picked into the bar after it. At the end of the loop the loop gets shorter or longer with them.'],
  'loop_barnudge': ['Move the bars', 'Moves all that starts in these bars a little earlier or later, knob values too. What goes past the end of the loop comes in at its start. Presses within a second of each other are one step for Undo.'],
  'loop_early': ['Earlier', 'Some sounds need time before you hear them. Set how many milliseconds earlier the notes of this loop leave. Less than 0 makes them later.', 'Raise it until a slow pad sits on the beat.'],
});

const TICKS = 960;        // of a beat, as in common/band_pattern.h
const MOST_EDITS = 256;   // in one request, the same
const LIMIT_MS = 5000;    // an answer that takes longer does not come
const NUMBER_MS = 1500;   // the number of a loop after a drop holds up the line no longer, see numberNow()
const FETCH_MS = 250;     // between two loops fetched, it shares the radio with the keys
const LATE_MS = 1000;     // a loop that has not come by then holds up the others no longer
const LIST_MS = 1000;     // between two lists of the patterns
const SLOTS = 16;         // patterns of an instrument, as band::kSlots
const PUSH_MS = 400;      // the board tells what a change did within this time
const COLUMNS = 8;
const NOTE = 0;
const CONTROL = 1;
const ONE_BYTE = [3, 4];  // pressure and program
const STEPS = [[480, '1/8'], [320, '1/8 triplet'], [240, '1/16'], [160, '1/16 triplet'], [120, '1/32']];
const VALUE_NAMES = { 2: 'BND', 3: 'PRS', 4: 'PRG', 5: 'KPR' };
const CONTROLLERS = { 1: 'Mod wheel', 7: 'Volume', 10: 'Pan', 11: 'Expression', 64: 'Pedal', 71: 'Resonance', 72: 'Release', 73: 'Attack', 74: 'Filter' };

const hex = (v) => v.toString(16).toUpperCase().padStart(2, '0');
const mod = (a, b) => ((a % b) + b) % b;
const many = (n, what) => n + ' ' + what + (n === 1 ? '' : 's');
const trackerNote = (n) => noteName(n).replace(/^(.)(?!#)/, '$1-');  // C-4 and C#4
const spokenNote = (n) => noteName(n).replace('#', ' sharp').replace(/(-?\d+)$/, ' $1');  // C 4 and C sharp 4, for a screen reader

// What the board has --------------------------------------------------------------

const loopAt = (track) => state?.loops?.tracks[track] || null;  // null where nobody is
const unitOf = (track) => unitAt(track + 1)?.id || '';
// The instrument that is chosen: on the board, where the keyboard plays it, and on this page. In the
// Tracker that is the column with the cursor, and the board is told once the cursor rests there
const trackOnBoard = () => (state.band.chosen || units()[0]?.place || 1) - 1;
const trackNow = () => (view === 'tracker' && loopAt(TRACKER.track()) ? TRACKER.track() : trackOnBoard());
const barTicks = () => state.clock.beats * TICKS;
// The one that was chosen on this page last, as long as the board has not said yet that it is
let chose = null;
const trackSoonOnBoard = () => (chose && performance.now() < chose.until ? chose.track : trackOnBoard());
const trackSoon = () => (view === 'tracker' ? trackNow() : trackSoonOnBoard());

// The pattern of a track that is open on the board, and the one the page shows and edits: the open
// one unless another is picked. While a song plays the open one is the one the song plays
const picks = new Map();  // by track
const loopId = (track, slot) => slot * 16 + track;
const openSlot = (track) => loopAt(track)?.slot ?? 0;
const slotOf = (track) => picks.get(track) ?? openSlot(track);

// By loopId(): { slot, changed, asked, bars, events }. An event is { at, length, kind, column, a, b }
const copies = new Map();
const copyOf = (track, slot = slotOf(track)) => copies.get(loopId(track, slot));
// Nothing plays where the cursor is, in the Tracker only. Then there is nothing to edit
const nowhere = () => view === 'tracker' && !TRACKER.playsHere();
const copyNow = () => (nowhere() ? undefined : copyOf(trackNow()));

// Which patterns have notes, as GET /api/patterns has them: by track, [slot, bars, events, changed]
let patterns = { changed: -1, tracks: [] };
const patternAt = (track, slot) => patterns.tracks[track]?.find((p) => p[0] === slot);
// Length and events of the pattern that is shown. The state has them only of the open one
function shownAt(track) {
  const l = loopAt(track), slot = slotOf(track);
  if (!l || slot === l.slot) return l;  // none in a place without an instrument
  const p = copyOf(track), row = patternAt(track, slot);
  return { bars: p?.bars ?? row?.[1] ?? 1, events: p ? p.events.length : row?.[2] ?? 0 };
}
const ticksOf = (p) => p.bars * barTicks();
const alike = (x, y) => ['at', 'length', 'kind', 'column', 'a', 'b'].every((k) => x[k] === y[k]);

// Eight bytes, see put_event() in common/band_pattern.cpp
function readEvent(view, at) {
  const low = view.getUint32(at, true);
  const high = view.getUint32(at + 4, true);
  return { at: low & 0x1fffff, length: (low >>> 21) | ((high & 0x3ff) << 11), kind: (high >>> 10) & 7, column: (high >>> 13) & 7, a: (high >>> 16) & 127, b: (high >>> 23) & 127 };
}

const stepsLong = (ticks) => (ticks % step ? (ticks / step).toFixed(2) + ' steps' : many(ticks / step, 'step'));

function writeEvent(view, at, e) {
  view.setUint32(at, (e.at | (e.length << 21)) >>> 0, true);
  view.setUint32(at + 4, ((e.length >>> 11) | (e.kind << 10) | (e.column << 13) | (e.a << 16) | (e.b << 23)) >>> 0, true);
}

const unsent = new Map();  // by loopId(), as those below: edits on their way
const fetching = new Set();
const answered = new Map();  // the number the board gave in its last answer
const askedAt = new Map();   // when it was asked for last
let fetchedAt = 0;
let fetchLater = 0;

// The number of a loop as this page knows it. The board counts up with every change
const known = (track, slot) => (slot === openSlot(track) ? loopAt(track)?.changed : patternAt(track, slot)?.[3]) ?? 0;
function numberOf(track, slot = slotOf(track)) {
  const p = copyOf(track, slot);
  return p && p.changed >= 0 ? p.changed : Math.max(answered.get(loopId(track, slot)) ?? 0, known(track, slot));
}

// The copy is not what the board has any more
function stale(track, slot = slotOf(track)) {
  const p = copyOf(track, slot);
  if (p) p.changed = p.asked = -1;
  loadLoops();
}

// All that came from the board goes: it has restarted, or another instrument has a place now
function forgetLoops() {
  for (const m of [copies, answered, askedAt, picks]) m.clear();
  patterns = { changed: -1, tracks: [] };
}

// The loops that are on the page now, the one with the steps first
function onPage() {
  const all = units().length ? units().map((u) => u.place - 1) : [0];
  return [[trackNow(), slotOf(trackNow())], ...(songView()?.onPage() ?? all.map((track) => [track, openSlot(track)]))];
}

function isDue([track, slot]) {
  const id = loopId(track, slot), have = copies.get(id);
  if (!loopAt(track) || fetching.has(id) || unsent.get(id)) return false;
  return !have || have.changed < 0 || known(track, slot) > Math.max(have.changed, have.asked);
}

// One after the other, FETCH_MS apart, and not two at once, which costs the board memory. Only when
// an answer takes longer than LATE_MS, or never comes, one more is asked for meanwhile. The one that
// was asked for longest ago comes first, or a loop that records, of which there is always more, would
// keep all others away
function loadLoops() {
  if (fetchLater || fetching.size > 1) return;
  const due = onPage().filter(isDue);
  if (!due.length) return;
  const wait = fetchedAt + (fetching.size ? LATE_MS : FETCH_MS) - performance.now();
  if (wait > 0) {
    fetchLater = setTimeout(() => { fetchLater = 0; if (state?.loops) loadLoops(); }, wait);
    return;
  }
  const when = ([track, slot]) => askedAt.get(loopId(track, slot)) ?? 0;
  loadLoop(...due.sort((a, b) => when(a) - when(b))[0]);  // it asks for the next one when it has come
}

async function loadLoop(track, slot = slotOf(track)) {
  const id = loopId(track, slot);
  if (fetching.has(id)) return;
  fetchedAt = performance.now();
  askedAt.set(id, fetchedAt);
  fetching.add(id);
  const asked = known(track, slot), from = linked, opened = songIs();
  let came = false;
  try {
    const reply = await fetch('/api/loop?track=' + track + '&slot=' + slot, { signal: AbortSignal.timeout(LIMIT_MS) });
    if (!reply.ok) throw new Error();
    const bytes = new DataView(await reply.arrayBuffer());
    const p = { slot, asked, changed: bytes.getUint32(0, true), bars: bytes.getUint8(6), events: [] };
    for (let i = 0; i < bytes.getUint16(4, true); i++) p.events.push(readEvent(bytes, 8 + i * 8));
    came = true;
    if (!unsent.get(id) && from === linked && opened === songIs() && !(copies.get(id)?.changed > p.changed)) {  // or it is older than what is on the page
      copies.set(id, p);
      drawLoop(track, slot);
    }
  } catch (e) { /* the next state message tries again */ }
  fetching.delete(id);
  if (!came) return;  // what waits for LATE_MS goes on by itself
  clearTimeout(fetchLater);
  fetchLater = 0;
  loadLoops();
}

// The list of the patterns, again when the state says that one of them has changed. While
// something records that is 4 times a second, so it is asked for only every LIST_MS
let listing = false, listedAt = -1e9;
async function loadPatterns() {
  if (listing || state.loops.patterns === patterns.changed) return;
  listing = true;
  const wait = listedAt + LIST_MS - performance.now(), from = linked;
  if (wait > 0) await new Promise((done) => setTimeout(done, wait));
  listedAt = performance.now();
  try {
    const got = await request('/api/patterns', { signal: AbortSignal.timeout(LIMIT_MS) });
    if (from === linked) patterns = got;
  } catch (e) { /* the next state message tries again */ }
  listing = false;
  if (state?.loops) showLoops();
}

// Requests ----------------------------------------------------------------------------

function offline() {
  if (socket) return false;
  refuse('The board is not connected, so nothing was changed');
  return true;
}

// Said at once, or it would be heard after what a later key has done. The same again only after 3 s
let refused = '', refusedAt = 0;
function refuse(words) {
  const now = performance.now();
  if (words === refused && now < refusedAt + 3000) return;
  if (refused && $('alarm').textContent === refused) alarmUntil = 0;
  refused = words;
  refusedAt = now;
  toast(words, true);
}
function noMore() {
  toSay.alarm = toSay.alarm.filter((w) => w !== refused);
  refused = '';
}

// With a time limit, or one that never answers would hold up all that come after it
// slot: the loop that the number in the answer is of. Without it, it is of none that counts here
async function send(track, path, body, slot, type = 'application/json') {
  const sent = pushes, past = state.loops?.past?.changes, from = songIs();
  try {
    const reply = await request(path, { method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': type }, body, signal: AbortSignal.timeout(LIMIT_MS) });
    if (reply.changed && slot !== undefined) answered.set(loopId(track, slot), reply.changed);
    return reply;
  } catch (e) {
    toast(e.message, true);
    if (e.message.startsWith('Another song was opened')) lostFrom = from;
    stale(track, slot);  // what the page shows may not have happened
    return null;
  } finally {
    pushesAtReply = pushes;
    repliedAt = performance.now();
    pushesAtSend = sent;
    pastAtSend = past;
  }
}

// Another page may open another song while a request waits for its turn or is on its way. What was asked
// for is for the song before then. So it names that one, and if the page knows by then it is not sent
const songIs = () => songNow().opened;
let toldSong, lostFrom;  // the song that needs no news any more, and the one before it if the board has told it
function lostTo(what, tell = (words) => toast(words, true)) {
  if (toldSong !== songIs()) refusedAt = -3000;  // it is news, even if the words are the same
  toldSong = songIs();
  tell('Another song was opened meanwhile, ' + (songNow().name || UNTITLED) + ', so ' + what);
}
function forOtherSong(opened) {
  if (songIs() === opened) return false;
  lostTo('the last change was not made');
  loadLoops();
  return true;
}

// The rows of the Tracker are the song, with the notes of its patterns. After a loss, or with another song, the
// notes are here before the song is, and a note would go into a pattern that does not play there. So none is
// changed until it is read. Not after an edit of one's own, or fast typing would lose notes. And in no
// view after another page has opened a song, until a second after that was told and after the last key that was
// refused: who types did not know it yet. Nor while a request of this page may have opened it
let unread = false, strange = 0;
function notYet() {
  const now = performance.now(), held = now < strange;
  if (held && !opening) {
    lostTo('the last change was not made', refuse);
    strange = now + 1000;
  } else if (held || (view === 'tracker' && (!doc || unread))) refuse(SONG_READ);
  else return false;
  return true;
}
const SONG_READ = 'The song is being read. Try again in a moment';

// One after the other, so that an undo never comes before the change it is for. content: it
// changes the notes, so it names the number of the loop it was made on, and the notes come again
let inLine = Promise.resolve();
let repeating = false;  // a key of the computer is held down, so this goes on with the last change
function command(what, track, more = {}, content = false) {
  const l = loopAt(track);
  if (offline() || !l || ((content || ['record', 'retry', 'openPattern', 'sound'].includes(what)) && notYet())) return Promise.resolve(null);
  if (!l.ready) {
    toast('The loops of this instrument are still being read. Try again in a moment');
    return Promise.resolve(null);
  }
  const slot = more.slot ?? (content ? slotOf(track) : undefined);
  const body = { do: what, track, unit: unitOf(track), slot, ...more }, opened = songIs(), any = ['stop', 'cut'].includes(what);
  if (!any) body.opened = opened;
  const asked = inLine.then(async () => {
    if (!any && forOtherSong(opened)) return null;
    if (content) body.changed = numberOf(track, slot);
    const reply = await send(track, '/api/loops', JSON.stringify(body), slot);
    if (reply && content) stale(track, slot);
    return reply;
  });
  inLine = asked;
  return asked;
}
const after = (what, more = {}) => (nowhere() ? Promise.resolve(null) : command(what, trackNow(), more, true));

// Undo and redo are of the whole song, for every page and knob. They go after what is on its
// way and name how many changes the past had as the board told it after that, so that the board
// refuses them when somebody else changed the song meanwhile. A state is fresh when it came after
// the last answer, or after the last request and with another past than before it
let pushes = 0, pushed = null, pushesAtReply = 0, repliedAt = 0, pushesAtSend = 0, pastAtSend = 0;
const fresh = () => pushes > pushesAtReply || (pushes > pushesAtSend && state.loops.past?.changes !== pastAtSend);
function backOrForth(what) {
  if (offline() || notYet()) return Promise.resolve(null);
  const opened = songIs();
  const asked = inLine.then(async () => {
    if (forOtherSong(opened)) return null;
    while (!fresh() && performance.now() < repliedAt + PUSH_MS) await new Promise((done) => setTimeout(done, 20));
    const track = trackNow(), slot = slotOf(track), about = state.loops.past?.[what];
    const words = pastWords(what), was = about && asItWas(about);
    const reply = await send(track, '/api/loops', JSON.stringify({ do: what, past: state.loops.past?.changes ?? 0, track, slot, opened }), slot);
    if (reply) {
      stale(track, slot);  // with the number of its loop as the board answered
      wentBack(reply.song);
      tellPast(what === 'undo' ? 'Undone' : 'Redone', words, about, was);
    }
    return reply;
  });
  inLine = asked;
  return asked;
}
const PAST_WORDS = { take: 'the take', edit: 'the edit', quantise: 'Quantise', transpose: 'the change of pitch', length: 'the length', twice: 'Double',
  copy: 'the copy', clear: 'Clear', mute: 'Mute', solo: 'Only', tempo: 'the tempo', beats: 'the beats in a bar', title: 'the name of the song',
  move: 'the move of bars', nudge: 'the move of bars off the beat', openPattern: 'the change of pattern', setCell: 'the pattern in a scene',
  addScene: 'the new scene', copyScene: 'the copy of a scene', deleteScene: 'Delete of a scene', nameScene: 'the name of a scene',
  addEntry: 'the new block', copyEntry: 'the copy of a block', deleteEntry: 'Delete of a block', moveEntry: 'the move of a block',
  setEntry: 'the change of a block', repeatSong: 'Repeat' };
// What the next step back or forth is about
function pastWords(way) {
  const s = state.loops.past?.[way];
  return s ? (PAST_WORDS[s.what] || 'a change') + (s.track >= 0 && unitAt(s.track + 1) ? ' of ' + nameOf(s.track) : '') : '';
}
// The board says which kind of step it was and of whom, and not what was in it. So the page looks at the
// notes or the song before and after. If it can not see the difference, it says what the board said
const OF_NOTES = ['take', 'edit', 'quantise', 'transpose', 'length', 'twice', 'copy', 'clear', 'move', 'nudge'];
const TOLD_MS = 1500;  // the notes or the song are here again by then, or it is said without them
let pastTold = 0;
// The board calls a paste an edit, since it is one. This page knows better what it has made: by
// loopId() and the number that the loop had after it, and the same for what can be redone
const pasted = new Map(), unpasted = new Map();
function keepWords(map, id, changed, words) {
  map.set(id + '/' + changed, words);
  if (map.size > 100) map.delete(map.keys().next().value);
}
function asItWas({ what, track }) {
  if (!OF_NOTES.includes(what)) return doc && !songOld ? { doc, copy: JSON.parse(JSON.stringify(doc)) } : {};
  const loops = [];
  for (const [id, p] of copies) if (id % 16 === track && p.changed >= 0) loops.push({ id, p, changed: p.changed, bars: p.bars, events: p.events.map((e) => ({ ...e })) });
  return { loops };
}
async function tellPast(done, words, about, was) {
  const mine = ++pastTold, name = about?.track >= 0 ? nameOf(about.track) : '';
  let more = '';
  for (const limit = performance.now() + TOLD_MS; about && !more && mine === pastTold && performance.now() < limit;) {
    await new Promise((next) => setTimeout(next, 20));
    if (was.loops) for (const old of was.loops) {
      const now = copies.get(old.id);
      if (!now || now === old.p || now.changed < 0) continue;
      const found = changeOf(old, now);
      if (!found) continue;
      const at = barsOfPast(about.track, now.slot, found), undone = done === 'Undone';
      const own = about.what === 'edit' && (undone ? pasted : unpasted).get(old.id + '/' + old.changed);
      if (own) {
        found.words = own;
        keepWords(undone ? unpasted : pasted, old.id, now.changed, own);
      }
      if (about.what === 'edit') words = '';
      more = [...(words ? [words, found.words] : [found.words, name]), at].filter(Boolean).join(', ');
      break;
    } else if (was.doc && doc && doc !== was.doc && !songOld) {
      more = songChange(about.what, was.copy, doc) || words;
    } else if (fresh()) {  // with a song open too, whose scenes such a step does not change
      const now = { tempo: () => state.clock.tempo / 100, beats: () => state.clock.beats, mute: () => (loopAt(about.track)?.mute ? 'on' : 'off'), solo: () => (loopAt(about.track)?.solo ? 'on' : 'off'),
        openPattern: () => 'pattern ' + (openSlot(about.track) + 1) }[about.what];
      if (now || !was.doc) more = words + (now ? ', now ' + now() : '');
    }
    if (!more && fresh() && nothingComes(was)) break;
  }
  words = more || words;
  say(done + (words && ': ' + words));
}
// Nothing that the page shows of it is still on its way, so the page can not see what it was
function nothingComes(was) {
  if (was.doc) return !songOld && !songReading && !songPending;
  if (!was.loops || patterns.changed !== state.loops.patterns) return false;
  const shown = new Set(onPage().map(([track, slot]) => loopId(track, slot)));
  return !was.loops.some(({ id }) => shown.has(id) && (fetching.has(id) || unsent.get(id) || isDue([id % 16, id >> 4])));
}
const amountOf = (events) => {
  const notes = events.filter(isNote).length, values = events.length - notes;
  return [notes && many(notes, 'note'), values && many(values, 'knob value')].filter(Boolean).join(' and ');
};
// What of the second list is not in the first
function newOnes(was, now, what = ['at', 'length', 'kind', 'column', 'a', 'b']) {
  const as = (e) => what.map((k) => e[k]).join(), left = new Map();
  for (const e of was) left.set(as(e), (left.get(as(e)) || 0) + 1);
  return now.filter((e) => {
    const n = left.get(as(e)) || 0;
    left.set(as(e), n - 1);
    return n < 1;
  });
}
// From one state of a pattern to another: { words, events }, or null if they are the same
function changeOf(was, now) {
  const inside = (p) => p.events.filter((e) => e.at < ticksOf(p));
  const gone = newOnes(inside(now), inside(was)), came = newOnes(inside(was), inside(now));
  if (was.bars !== now.bars) return { words: 'now ' + many(now.bars, 'bar'), events: [], bars: now.bars };
  if (!gone.length && !came.length) return null;
  const which = (all) => (all.length === 1 && isNote(all[0]) ? spokenNote(all[0].a) : amountOf(all)), events = [...gone, ...came];
  if (!gone.length) return { words: which(came) + ' back', events };
  if (!came.length) return { words: which(gone) + ' gone', events };
  // All that is new is an old one with one thing changed
  const same = ['at', 'length', 'kind', 'column', 'a', 'b'];
  for (const [words, but] of [['velocity', 'b'], ['pitch', 'a'], ['length', 'length'], ['time', 'at']]) {
    if (gone.length !== came.length || newOnes(gone, came, same.filter((k) => k !== but)).length) continue;
    const word = gone.every((e) => !isNote(e)) && 'ab'.includes(but) ? 'value' : words;
    return { words: word + ' of ' + which(came), events };
  }
  return { words: amountOf(gone.length > came.length ? gone : came) + ' changed', events };
}
// Where that is, in bars as the view counts them
function barsOfPast(track, slot, { events, bars: all }) {
  if (!events.length) return '';
  const p = copyOf(track, slot), rows = events.map((e) => Math.floor(placeOf(p, e).row / perBar()));
  const first = Math.min(...rows), last = Math.max(...rows), on = view === 'tracker' ? TRACKER.barOf(track, slot, first) : slot === slotOf(track) ? first : -1;
  const from = on < 0 ? first : on, to = from + last - first;
  return (on < 0 ? 'pattern ' + (slot + 1) + ', ' : '') + (from === to ? 'bar ' + (from + 1) : 'bars ' + (from + 1) + ' to ' + (to + 1));
}
function songChange(what, was, now) {
  const nameIn = (i) => now.scenes[i]?.name || 'Scene ' + (i + 1);
  if (what === 'setCell') for (const [i, s] of now.scenes.entries()) for (const [t, play] of s.cells.entries()) {
    if (was.scenes[i] && was.scenes[i].cells[t] !== play) return nameOf(t) + ' in ' + nameIn(i) + ', now ' + (play === SILENT ? 'silent' : play === ON ? 'goes on' : 'pattern ' + (play + 1));
  }
  if (what === 'nameScene') for (const [i, s] of now.scenes.entries()) if (was.scenes[i] && was.scenes[i].name !== s.name) return 'the name of scene ' + (i + 1) + ', now ' + (s.name || 'none');
  if (what === 'setEntry') for (const [e, [scene, long]] of now.order.entries()) {
    if (was.order[e] && was.order[e][0] !== scene) return 'block ' + (e + 1) + ', now ' + nameIn(scene);
    if (was.order[e] && was.order[e][1] !== long) return 'block ' + (e + 1) + ', now ' + many(long, 'bar');
  }
  if (what === 'repeatSong') return 'Repeat, now ' + (now.repeat ? 'on' : 'off');
  if (was.order.length !== now.order.length && !/Scene$/.test(what)) return PAST_WORDS[what] + ', now ' + many(now.order.length, 'block');
  if (was.scenes.length !== now.scenes.length) return PAST_WORDS[what] + ', now ' + many(now.scenes.length, 'scene');
  return '';
}
function showPast(n, way) {
  const p = state.loops.past || {}, about = pastWords(way);
  const coming = [...unsent.values()].some(Boolean);  // an edit on its way is undone too
  setOff(n, way === 'undo' ? !p.undos && !coming : !p.redos);
  const words = (way === 'undo' ? 'Undo' : 'Redo') + (about && ' ' + about);
  n.title = words;
  n.setAttribute('aria-label', words);
}
const options = (more) => (offline() ? null : act('/api/loops', { do: 'options', ...more }));

// Record, mute, solo and take over say on or off. The page may be behind, so a second press
// does nothing until the board has said what it did with the first
const waits = new Map();
// Nothing is said by a screen reader while a take runs or is counted in, see say() in app.js. One that
// waits for the first key can wait for long, and what is said then disturbs nobody
const taking = () => !!socket && !!state?.loops && state.clock.running && state.loops.tracks.some((l) => l && isOn.record(l) && !l.key);
hush = taking;
// But that it is counted in or waits for the first key, and that the take has begun, once each
function sayInTake(words) {
  const later = toSay.said.splice(0);  // what waits for the end of the take goes on waiting
  hush = () => false;
  if ($('said').textContent === words) words += '\u00a0';  // after Retry the same is said again
  say(words);
  hush = taking;
  toSay.said.push(...later);
}
// A take has ended. Who does not see the page is told what it has become, once its notes are here
const takes = new Map();  // by track: 0 while it records, then until when the notes are waited for
const counted = new Set();  // the tracks of which it was told that they lead in or wait
const untaken = new Map();  // by track: the notes before the take, or null if the page does not have them
function heardTakes() {
  state.loops.tracks.forEach((l, track) => {
    if (l && isOn.record(l) && !untaken.has(track)) {
      const p = copies.get(loopId(track, l.slot));
      untaken.set(track, p && p.changed >= 0 ? p.events.filter((e) => e.at < ticksOf(p)) : l.events ? null : []);
    } else if (!l || (!isOn.record(l) && !takes.has(track))) untaken.delete(track);
    const waits_ = l?.state !== 'armed' ? '' : l.key ? wordOf(track) : l.lead > 0 ? 'Lead-in' : '';
    if (waits_ && !counted.has(track)) sayInTake(waits_);
    if (waits_) counted.add(track);
    else if (counted.delete(track) && l && !isOn.record(l)) say('Nothing recorded on ' + nameOf(track));  // ended before it began
    if (l && ['recording', 'over'].includes(l.state)) {
      if (takes.get(track) !== 0) sayInTake('Recording');
      takes.set(track, 0);
    } else if (!l || l.state === 'armed') takes.delete(track);  // thrown away, and begins again
    else if (takes.get(track) === 0) {
      takes.set(track, performance.now() + LIMIT_MS);
      if (assist('tones') === 'on') CLICK.end();
    }
    if (!takes.get(track) || hush()) return;
    const p = copies.get(loopId(track, l.slot));
    if ((!p || p.changed !== l.changed) && !looper().hidden && performance.now() < takes.get(track)) return;
    takes.delete(track);
    const was = untaken.get(track), all = p && p.changed === l.changed ? p.events.filter((e) => e.at < ticksOf(p)) : null;
    untaken.delete(track);
    const added = was && all ? newOnes(was, all, ['at', 'kind', 'a', 'b']) : null;
    const what = !l.events || (added && !added.length) ? 'Nothing recorded' : 'Recorded' + (!added ? '' : ' ' + (was.length ? '' : many(l.bars, 'bar') + ', ') + amountOf(added));
    const words = what + ' on ' + nameOf(track);
    say([words, ...toSay.said].join('. '));  // before what waited for the end of the take
  });
}
const isOn = {
  record: (l) => ['armed', 'recording', 'over'].includes(l.state),
  take: (l) => l.state === 'taken',
  mute: (l) => l.mute,
  solo: (l) => l.solo,
};
// Gives the answer of the board, or nothing if nothing was asked
function toggle(what, track, more = {}) {
  const l = loopAt(track);
  if (!l) return undefined;
  const key = what + track, w = waits.get(key), was = isOn[what](l);
  if (w && w.was === was && performance.now() < w.until) return undefined;
  const until = { was, until: Infinity };
  waits.set(key, until);
  return command(what, track, { on: !was, ...(was ? {} : more) }).then((reply) => {
    until.until = performance.now() + 600;
    return reply;
  });
}

// The click of the page, see click.js: on every beat with the metronome, else in the bars of a
// lead-in. A beat of the band is TICKS of its ticks, as the origin of a loop counts them
function clickOf(beat) {
  const c = state?.clock, loops = state?.loops;
  if (!c?.running || !loops) return 0;
  const kind = mod(beat, c.beats) === 0 ? 2 : 1, tick = beat * TICKS;
  if (tick === takeAt && assist('tones') === 'on') return 3;
  if (loops.metronome) return kind;
  return loops.tracks.some((l) => l && l.state === 'armed' && l.lead > 0 && !l.key && tick < l.origin && tick >= l.origin - l.lead * barTicks()) ? kind : 0;
}
let clickPlan = '';
let takeAt = -1;  // the tick where the take begins that was counted in last. Kept until it has ended, as the board says a moment before that it records
function planClicks() {
  const lead = state.loops.tracks.find((l) => l?.state === 'armed' && l.lead > 0 && !l.key);
  if (lead) takeAt = lead.origin;
  else if (!state.loops.tracks.some((l) => l && isOn.record(l))) takeAt = -1;
  // With the metronome every beat clicks, so what the tracks do changes nothing but where the tone is
  const tone = assist('tones') === 'on' ? takeAt : -1;
  const plan = state.loops.metronome ? 'every beat' + tone : JSON.stringify([tone, ...state.loops.tracks.map((l) => l && l.state === 'armed' && [l.origin, l.lead, l.key])]);
  if (plan !== clickPlan) CLICK.again();
  clickPlan = plan;
}

// A list of { out, in }: takes one event out, puts one in, or both. All of it is one step for undo.
// words: what undo calls it
function change(list, words = '') {
  const track = trackNow();
  const p = copyNow();
  if (!p || !list.length || offline() || notYet()) return false;
  if (list.length > MOST_EDITS) {
    toast('That is more than ' + MOST_EDITS + ' at once. Select less');
    return false;
  }
  if (!loopAt(track)?.ready) {
    toast('The loops of this instrument are still being read. Try again in a moment');
    return false;
  }
  noMore();
  // track, slot, how many, the number of the loop, the instrument, 1 if it goes on, 0
  const data = new DataView(new ArrayBuffer(16 + list.length * 17));
  data.setUint8(0, track);
  data.setUint8(1, p.slot);
  data.setUint16(2, list.length, true);
  const id = unitOf(track);
  for (let i = 0; i < 6; i++) data.setUint8(8 + i, parseInt(id.slice(2 * i, 2 * i + 2), 16) || 0);
  data.setUint8(14, repeating ? 1 : 0);
  const opened = songIs();
  if (opened !== undefined) data.setUint8(15, opened % 255 + 1);  // as song_byte() in loop_json.h
  list.forEach((e, i) => {
    const at = 16 + i * 17;
    data.setUint8(at, (e.out ? 1 : 0) | (e.in ? 2 : 0));
    if (e.out) {
      writeEvent(data, at + 1, e.out);
      p.events.splice(p.events.findIndex((x) => alike(x, e.out)), 1);
    }
    if (e.in) writeEvent(data, at + 9, e.in);
  });
  for (const e of list) {
    if (!e.in) continue;
    const behind = p.events.findIndex((x) => x.at > e.in.at);
    p.events.splice(behind < 0 ? p.events.length : behind, 0, { ...e.in });
  }
  const { slot } = p, mine = loopId(track, slot);
  unsent.set(mine, (unsent.get(mine) || 0) + 1);
  inLine = inLine.then(async () => {
    if (songIs() !== opened) unsent.set(mine, unsent.get(mine) - 1);  // so that it may be read again
    if (forOtherSong(opened)) return;
    data.setUint32(4, numberOf(track, slot), true);  // after the change before it
    const reply = await send(track, '/api/loop', data.buffer, slot, 'application/octet-stream');
    unsent.set(mine, unsent.get(mine) - 1);
    const now = copyOf(track, slot);
    if (reply && words) keepWords(pasted, mine, reply.changed, words);
    if (reply && now && now.changed >= 0) now.changed = now.asked = reply.changed;  // it has this now, no need to ask
  });
  drawLoop(track, slot);
  return true;
}

// Where things are ------------------------------------------------------------------

let step = STEPS.some(([n]) => n === Number(recall('loop-step'))) ? Number(recall('loop-step')) : 240;
let octave = 4;
let follow = true;  // the bars shown go with the loop while it plays
let cursor = { row: 0, field: 0 };  // fields of a row: note and velocity of each column, then the value
let anchor = null;                  // the other end of what is selected
let velocity = 100;                 // of the next note that is typed
let picking = false;                // a touch or click selects, as Shift does with the keys
let clip = null;

const perBar = () => barTicks() / step;
const rowsOf = (p) => p.bars * perBar();

// The row of an event, and how far it is from it. The last half step belongs to the first row, as
// it does when the board quantises
function placeOf(p, e) {
  const row = Math.floor((e.at + step / 2) / step);
  return row >= rowsOf(p) ? { row: 0, off: e.at - ticksOf(p) } : { row, off: e.at - row * step };
}

const isNote = (e) => e.kind === NOTE;
const columnsOf = (p) => p.events.reduce((n, e) => (isNote(e) ? Math.max(n, e.column + 1) : n), 3);
const valueField = (p) => columnsOf(p) * 2;

function cellsOf(p) {
  const rows = Array.from({ length: rowsOf(p) }, () => ({ notes: [], held: [], values: [] }));
  const all = ticksOf(p);
  for (const e of p.events) {
    if (e.at >= all) continue;
    const { row } = placeOf(p, e);
    if (!isNote(e)) {
      rows[row].values.push(e);
      continue;
    }
    (rows[row].notes[e.column] ||= []).push(e);
    const end = row + Math.round(Math.min(e.length, all) / step);
    for (let r = row + 1; r < end; r++) rows[r % rows.length].held[e.column] = true;
  }
  return rows;
}

function selection() {
  if (!anchor) return null;
  return { from: Math.min(anchor.row, cursor.row), to: Math.max(anchor.row, cursor.row), left: Math.min(anchor.field, cursor.field), right: Math.max(anchor.field, cursor.field) };
}

function within(p, e, s) {
  if (e.at >= ticksOf(p)) return false;
  const { row } = placeOf(p, e);
  const field = isNote(e) ? e.column * 2 : valueField(p);
  return row >= s.from && row <= s.to && field + (isNote(e) ? 1 : 0) >= s.left && field <= s.right;
}

// What a command is for: all that is selected, or the one event under the cursor
function targetsNow(p = copyNow()) {
  if (!p) return [];
  const s = selection();
  const found = p.events.filter((e) => within(p, e, s || { from: cursor.row, to: cursor.row, left: cursor.field, right: cursor.field }));
  return s ? found : found.slice(0, 1);
}

function keepInside(p) {
  const limit = (c) => c && { row: clamp(c.row, 0, rowsOf(p) - 1), field: clamp(c.field, 0, valueField(p)) };
  cursor = limit(cursor);
  anchor = limit(anchor);
}

// Editing ---------------------------------------------------------------------------

const each = (make, only = () => true) => {
  const list = targetsNow().filter(only).map((e) => ({ out: e, in: { ...e, ...make(e) } }));
  return change(list.filter((x) => !alike(x.out, x.in)));
};

// A cell says itself what has become of it. What a key did to all that is selected is said here
const selectedSize = () => { const s = selection(); return s ? ', ' + sizeOf(s.to - s.from + 1) : ''; };
// at: what it did to the one note at the cursor, where the cell has no words for that
function edited(did, what, words, at = '') {
  if (!what.length && !repeating) say('Nothing to change here');
  if (did && !anchor && at && inSteps()) say(at);
  if (did && anchor && !repeating) say(amountOf(what) + ' ' + words);
}

function moveTime(by, words = many(Math.abs(by), 'tick') + (by < 0 ? ' earlier' : ' later')) {
  const p = copyNow();
  if (!p) return;
  const all = ticksOf(p), what = targetsNow();
  edited(each((e) => ({ at: mod(e.at + by, all) })), what, words, speech === 'short' && by % step ? words : '');
}

function moveRows(by) {
  const p = copyNow();
  if (!p) return;
  if (!targetsNow().length) return edited(false, []);
  if (notYet()) return;
  const rows = rowsOf(p);
  const last = anchor && { ...anchor, row: anchor.row + by };
  moveTime(by * step, 'a step ' + (by < 0 ? 'earlier' : 'later'));
  moveTo({ row: mod(cursor.row + by, rows), field: cursor.field });
  if (last && last.row >= 0 && last.row < rows && Math.abs(last.row - cursor.row) < rows) {
    anchor = last;
    showCursor();
  }
}

function movePitch(by) {
  const p = copyNow();
  const notes = targetsNow().filter(isNote);
  const keys = notes.map((e) => e.a + by), words = (Math.abs(by) === 12 ? 'an octave' : 'a semitone') + (by < 0 ? ' lower' : ' higher');
  if (keys.some((k) => k < 0 || k > 127)) toast('One of the notes would leave the keyboard, so none was moved');
  else if (notes.length <= MOST_EDITS) edited(each((e) => ({ a: e.a + by }), isNote), notes, words);
  // That many the board moves itself, but only all of them
  else if (p && notes.length === p.events.filter((e) => isNote(e) && e.at < ticksOf(p)).length) after('transpose', { by, more: repeating }).then((reply) => { if (reply) say(amountOf(notes) + ' ' + words); });
  else toast('More than ' + MOST_EDITS + ' notes move only all together. Select all of the loop with Ctrl A');
}

function moveLength(by) {
  const p = copyNow();
  if (!p) return;
  // To whole steps. Shorter than one it goes by halves
  const longer = (n) => (n < step ? Math.min(n * 2, step) : (Math.floor(n / step) + 1) * step);
  const shorter = (n) => (n > step ? (Math.ceil(n / step) - 1) * step : Math.max(10, n >> 1));
  const what = targetsNow().filter(isNote), did = each((e) => ({ length: Math.min((by > 0 ? longer : shorter)(e.length), ticksOf(p)) }), isNote);
  edited(did, what, by > 0 ? 'longer' : 'shorter', speech !== 'full' && did ? longWords(targetsNow()[0].length) : '');
}

const valueOf = (e) => (ONE_BYTE.includes(e.kind) ? e.a : e.b);
const withValue = (e, v) => (ONE_BYTE.includes(e.kind) ? { a: v } : { b: clamp(v, isNote(e) ? 1 : 0, 127) });

function moveValue(by) {
  const only = targetsNow().some(isNote) ? isNote : () => true, what = targetsNow().filter(only);
  edited(each((e) => withValue(e, clamp(valueOf(e) + by, 0, 127)), only), what, only === isNote ? (by > 0 ? 'louder' : 'softer') : by > 0 ? 'higher' : 'lower');
  const one = targetsNow()[0];
  if (one && isNote(one)) velocity = one.b;
}

// quiet: it was said already
function removeNotes(quiet = false) {
  const what = targetsNow(), size = selectedSize(), did = change(what.map((e) => ({ out: e })));
  if (quiet || repeating) return;
  if (!what.length) say('Nothing to delete' + size);
  else if (did) say((size ? amountOf(what) : isNote(what[0]) ? spokenNote(what[0].a) : knobOf(what[0])) + ' deleted' + size);
}
const inSteps = () => (view === 'tracker' ? TRACKER : SHEET).here();

let strayed = false;  // a bar was picked that the steps do not show, so the next note says where it went

function putNote(key, more) {
  const p = copyNow();
  if (!p || key < 0 || key > 127 || notYet()) return;
  const cell = cellsOf(p)[cursor.row];
  let column = cursor.field === valueField(p) ? 0 : cursor.field >> 1;
  if (more) {
    column = Array.from({ length: COLUMNS }, (_, c) => c).find((c) => !cell.notes[c] && !cell.held[c]);
    if (column === undefined) {
      toast('There is room for ' + COLUMNS + ' notes beside each other');
      return;
    }
  }
  const there = cell.notes[column]?.[0];
  const note = { at: cursor.row * step, length: step, kind: NOTE, column, a: key, b: velocity };
  if (there?.a === key || change([there ? { out: there, in: { ...there, a: key } } : { in: note }])) {
    const old = there && there.a !== key ? ' in place of ' + spokenNote(there.a) : '';
    if (view === 'tracker' && !more) {
      TRACKER.next(column * 2, key, old);
      return;
    }
    const place = view === 'tracker' ? TRACKER.inRepeat() : strayed ? ', bar ' + (barNow() + 1) + ', beat ' + stepName(cursor.row % perBar()) + ', ' + nameOf(trackNow()) + ', pattern ' + (slotOf(trackNow()) + 1) : '';
    strayed = false;
    say(spokenNote(key) + old + place);  // the cursor goes on, or the note is in another column
    moveTo({ row: more ? cursor.row : (cursor.row + 1) % rowsOf(p), field: column * 2 });
  }
}

function putValue() {
  const p = copyNow();
  if (!p || notYet()) return;
  const last = p.events.filter((e) => e.kind === CONTROL && e.at <= cursor.row * step).pop();
  change([{ in: { at: cursor.row * step, length: 0, kind: CONTROL, column: 0, a: last ? last.a : 74, b: last ? last.b : 64 } }]);
  moveTo({ row: cursor.row, field: valueField(p) });
}

// Two digits after each other, as the numbers are shown
function typeDigit(digit) {
  anchor = null;
  const e = targetsNow()[0];
  if (!e) return;
  const v = ((valueOf(e) << 4) | digit) & 127;
  each(() => withValue(e, v));
  if (isNote(e)) velocity = Math.max(v, 1);
}

function copySelected(s = selection(), did = 'copied') {
  const p = copyNow();
  if (!p) return false;
  const area = s || { from: cursor.row, to: cursor.row, left: cursor.field & ~1, right: cursor.field | 1 };
  const events = p.events.filter((e) => within(p, e, area));
  if (!events.length) {
    toast('There is nothing to copy here');
    return false;
  }
  const from = area.from * step;
  clip = { ticks: (area.to - area.from + 1) * step, left: Math.min(area.left >> 1, COLUMNS - 1), right: Math.min(area.right >> 1, columnsOf(p) - 1), values: area.right >= valueField(p),
    events: events.map((e) => { const { row, off } = placeOf(p, e); return { ...e, at: row * step + off - from }; }) };
  toast(amountOf(events) + ' ' + did + (s ? ', ' + sizeOf(s.to - s.from + 1) : ''));
  return true;
}

// What was there goes, in the same columns
function paste(row = cursor.row, left = cursor.field >> 1) {
  const p = copyNow();
  if (!p) return;
  if (!clip) {
    toast('Copy something first');
    return;
  }
  const all = ticksOf(p);
  const from = row * step, until = from + clip.ticks;
  const shift = clamp(left - clip.left, -clip.left, COLUMNS - 1 - Math.max(clip.right, clip.left));
  const gone = p.events.filter((e) => {
    const at = placeOf(p, e).row * step;
    return e.at < all && at >= from && at < until && (isNote(e) ? e.column >= clip.left + shift && e.column <= clip.right + shift : clip.values);
  });
  const fresh = clip.events.filter((e) => from + e.at < all)
    .map((e) => ({ ...e, at: mod(from + e.at, all), column: isNote(e) ? e.column + shift : 0, length: Math.min(e.length, all) }));
  const list = Array.from({ length: Math.max(gone.length, fresh.length) }, (_, i) => ({ out: gone[i], in: fresh[i] }));
  const less = clip.events.length - fresh.length, over = less ? 'The loop ends there, so ' + less + ' did not fit' : '';
  if (!list.length) toast(over || 'There is nothing to paste');
  const amount = amountOf(fresh);
  if (!change(list, 'paste of ' + (amount || 'nothing'))) return;
  const { bar, again } = view === 'tracker' ? TRACKER.writesAt(row) : { bar: Math.floor(row / perBar()), again: false }, inBar = row % perBar();
  const words = 'Pasted ' + (amount || 'nothing') + ' at bar ' + (bar + 1) + (inBar ? ', beat ' + stepName(inBar) : '') + (again ? ', and in its repeats' : '');
  if (over) toast(words + '. ' + over);
  else say(words);
}

const barNow = () => Math.floor(cursor.row / perBar());
const wholeBar = (b) => ({ from: b * perBar(), to: (b + 1) * perBar() - 1, left: 0, right: copyNow() ? valueField(copyNow()) : 0 });

// Moving the cursor -------------------------------------------------------------------

// Follow goes off when the cursor goes elsewhere by hand while the loop plays. That is said, but not into a take
const followIsOff = () => { if (!hush()) say('Follow is off'); };
function followOrNot() {
  if (!chasing() || inWindow(barNow())) return;
  follow = false;
  followIsOff();
}

function moveTo(to, select = false) {
  const p = copyNow();
  if (!p) return;
  const from = cursor;
  awaited = null;
  anchor = select ? anchor || cursor : null;
  cursor = to;
  keepInside(p);
  if (view === 'tracker') TRACKER.rowTo(from, cursor);  // its cursor is a place in the song
  else {
    followOrNot();
    showCursor();
  }
  if (!select || inSteps()) return;  // the cell says how much it is when it gets the focus
  const size = sizeNews();
  if (size) say(size);
}

function moveBy(rows, fields, select) {
  const p = copyNow();
  if (!p) return;
  const row = select ? cursor.row + rows : mod(cursor.row + rows, rowsOf(p));
  moveTo({ row, field: cursor.field + fields }, select);
}

// Shift with Page up and down. From the first step of a bar, and from bars that are selected already, it
// goes by whole bars, or a copy would have a step of the next one too. first and last are the lines
// between the steps where the selection stands still and where it moves
function selectBar(by) {
  const p = copyNow(), long = perBar(), a = anchor?.row ?? cursor.row, c = cursor.row;
  if (!p) return;
  const first = a > c ? a + 1 : a, last = a < c ? c + 1 : c, to = clamp(last + by * long, 0, rowsOf(p));
  if (first % long || last % long) moveBy(by * long, 0, true);
  else if (to === first) {  // nothing is left of it
    if (to !== last) moveTo({ row: first, field: cursor.field });
  } else {
    anchor = { row: to > first ? first : first - 1, field: (anchor || cursor).field };
    moveTo({ row: to > first ? to - 1 : to, field: cursor.field }, true);
  }
}

// What a key does ------------------------------------------------------------------------

const tempoTo = (bpm) => clock('tempo', { tempo: Math.round(clamp(bpm, 30, 300) * 100) });
let stopped = { track: -1, when: 0 };
const stopsNow = (track) => stopped.track === track && performance.now() - stopped.when < state.clock.beats * beatMs();
// What Enter has done, in words. A song cues what it plays next by itself, so it can be stopped by hand
// only until the next block with a pattern for it, and Enter does not start it before that
function stopWords(track) {
  const who = nameOf(track), song = !!state.loops.song?.playing && state.clock.running, back = song ? songBack(track) : null;
  const did = song && loopAt(track).state === 'waiting' ? ' is silent' : stopsNow(track) ? ' is silent now' : song ? ' stops at the next bar' : ' stops';
  return who + did + (!song ? '' : back === null ? '. The song may bring it back' : back < 0 ? '. The song does not bring it back' : '. The song brings it back at bar ' + (back + 1));
}

const DO = {
  run: () => clock('run'),
  halt: async () => {
    const at = songBar();  // where the song was. It starts again where it was started, and Space says where that is
    if (await clock('stop')) say('Stopped' + (at ? ' at bar ' + at : ''));
  },
  slower: () => tempoTo(Math.ceil(state.clock.tempo / 100) - 1),
  faster: () => tempoTo(Math.floor(state.clock.tempo / 100) + 1),
  tap: () => clock('tap'),
  tempo: (track, node) => {
    const value = Number(node.value.trim().replace(',', '.'));
    if (value >= 30 && value <= 300) tempoTo(value);
    else toast('Enter a tempo from 30 to 300 beats a minute');
  },
  beatsInBar: (track, node) => clock('beats', { beats: Number(node.value) }),
  start: (track, node) => options({ firstKey: node.value === 'key' }),
  leadBars: (track, node) => options({ leadIn: Number(node.value) }),
  metronome: () => options({ metronome: !state.loops.metronome }),
  newBars: (track, node) => options({ newBars: Number(node.value) }),
  stay: (track, node) => options({ stay: node.value === 'over' }),
  step: (track, node) => {
    const at = cursor.row * step;
    step = Number(node.value);
    remember('loop-step', step);
    cursor.row = Math.floor(at / step);
    anchor = null;
    showAllLoops();
  },
  choose: (track) => {
    awaited = null;
    return view === 'tracker' ? TRACKER.toTrack(track) : chooseOnBoard(track);
  },
  // The board gives the keyboard to that instrument too
  record: (track) => record(track),
  lead: (track) => record(track, { lead: true }),
  retry: (track) => command('retry', track),
  main: (track) => {
    const now = loopAt(track).state;
    if (now === 'taken' || now === 'playing' || now === 'over') toggle('take', track);
    else if (now === 'armed') toggle('record', track);
    else if (now === 'waiting') command('stop', track);
    else play(track);
  },
  view: (track, node) => setView(node.dataset.view),
  pattern: (track, node) => pickPattern(track, Number(node.dataset.slot)),
  usePattern: (track) => use(track),
  mute: (track) => toggle('mute', track),
  solo: (track) => toggle('solo', track),
  // On the bar line. Pressed again within a bar: at once
  stop: (track) => {
    const again = stopsNow(track);
    stopped = { track, when: performance.now() };
    return command(again ? 'cut' : 'stop', track);
  },
  pick: () => {
    picking = !picking;
    if (!picking) anchor = null;
    showCursor();
    paintLoops();
  },
  undo: () => backOrForth('undo'),
  redo: () => backOrForth('redo'),
  quantise: async () => {
    const off = offStep(copyNow()), to = STEPS.find(([s]) => s === step)[1];
    if (!off) say('All on a step');
    else if (await after('quantise', { step })) say('Quantised ' + many(off, 'note') + ' to ' + to);
  },
  clear: async () => { if (await after('clear')) toast('The loop is empty. Undo brings it back'); },
  previousBars: () => turnPage(-1),
  nextBars: () => turnPage(1),
  follow: () => { follow = !follow; showSheet(); },
  lower: () => movePitch(-1),
  higher: () => movePitch(1),
  softer: () => moveValue(-4),
  louder: () => moveValue(4),
  earlier: () => moveTime(-10),
  later: () => moveTime(10),
  shorter: () => moveLength(-1),
  longer: () => moveLength(1),
  remove: () => removeNotes(),
  add: () => putNote(12 * (octave + 1), false),
  addValue: () => putValue(),
  controller: (track, node) => each(() => ({ a: Number(node.value) }), (e) => e.kind === CONTROL),
  lessBars: (track) => after('length', { bars: Math.max(1, shownAt(track).bars - 1) }),
  moreBars: (track) => after('length', { bars: Math.min(64, shownAt(track).bars + 1) }),
  twice: () => { tellBars(); after('twice'); },
  half: (track) => { tellBars(); after('length', { bars: Math.max(1, shownAt(track).bars >> 1) }); },
  copyBar: () => copySelected(wholeBar(barNow())),
  pasteBar: () => paste(barNow() * perBar(), 0),
  voices: (track, node) => command('sound', track, { voices: Number(node.value), early: loopAt(track).early }),
  early: (track, node) => {
    const early = Number(node.value.trim());
    if (Number.isInteger(early) && Math.abs(early) <= 500) command('sound', track, { voices: loopAt(track).voices, early });
    else toast('Enter milliseconds from -500 to 500');
  },
  songOpen: () => looper().querySelector('[data-do="songFile"]').click(),
  shelf: () => openShelf(!shelfOpen),
  shelfClose: () => openShelf(false),
  shelfNew: () => unlessUnsaved('a new song begins', (lead, way) => shelfAct({ do: 'new', ...way }, 'A new song is open', lead)),
  shelfSave: () => saveOnBoard(),
  shelfSaveAs: () => askName('Save as', suggestedName(), 'Save', (name) => shelfAct({ do: 'saveAs', name, date: now() }, 'Saved as '), sameSong()),
  shelfOpen: (track, node) => {
    const { name } = node.dataset, open = name.toLowerCase() === (songNow().name || '').toLowerCase();
    unlessUnsaved((open ? 'the saved ' : '') + name + ' is opened', (lead, way) => shelfAct({ do: 'open', name, ...way }, 'Opened ', lead), open ? undefined : sameRow(name));
  },
  shelfRename: (track, node) => {
    const { name } = node.dataset;
    askName('Rename ' + name, name, 'Rename', async (to) => {
      renamed = [name, to];  // the focus stays in its row
      const reply = await shelfAct({ do: 'rename', name, to }, 'Renamed to ' + to);
      renamed = null;
      return reply;
    }, sameRow(name));
  },
  shelfDuplicate: (track, node) => shelfAct({ do: 'duplicate', name: node.dataset.name }, 'Copied as '),
  shelfExport: (track, node) => download('/api/songs/file?name=' + encodeURIComponent(node.dataset.name), node.dataset.name),
  shelfDelete: (track, node) => askNow({ words: 'Delete ' + node.dataset.name + '? This can not be undone.', still: sameRow(node.dataset.name),
    keys: [['Delete', () => shelfAct({ do: 'delete', name: node.dataset.name }, 'Deleted ' + node.dataset.name), 'lit'], ['Cancel', null]] }),
  shelfAnswer: (track, node) => answer(Number(node.dataset.answer)),
  recoverOpen: (track, node) => {
    const copy = Number(node.dataset.copy), it = copyWords(copyOfId(copy));
    unlessUnsaved(it + ' is opened', (lead, way) => shelfAct({ do: 'recover', copy, ...way }, 'Opened ' + it, lead), () => !!copyOfId(copy), copy);
  },
  // For good, no step of undo brings it back, so it asks as Delete does. Its key goes with it, and the
  // focus is in the sheet then, which stays open
  recoverDrop: (track, node) => {
    const copy = Number(node.dataset.copy), it = copyWords(copyOfId(copy));
    askNow({ words: 'Throw away ' + it + '? This can not be undone.', still: () => !!copyOfId(copy),
      keys: [['Throw away', () => { openShelf(true); shelfAct({ do: 'forget', copy }, 'Thrown away ' + it); }, 'lit'], ['Cancel', null]] });
  },
  songFile: (track, node) => { const file = node.files[0]; node.value = ''; sendSong(file); },
  songSave: () => saveSong(),
  // From its beginning, and the band runs if it stands still (decided by the lane, open for the owner)
  songPlay: async () => { if (await act('/api/loops', { do: 'song', play: 0 }) && !state.clock.running) clock('run'); },
  songStop: () => act('/api/loops', { do: 'song', stop: true }),
  songTo: (track, node) => { if (offer) offer.parts[Number(node.dataset.part)].to = Number(node.value); },
  songPrograms: (track, node) => { if (offer) offer.programs = node.checked; },
  songLoad: () => {
    const file = offer;
    if (file) unlessUnsaved(file.file + ' is imported', loadSong, () => offer === file);
  },
  songCancel: () => { offer = null; showOffer(); },
  barClose: () => dropBars(),
  barGrid: (track, node) => { barGrid = Number(node.dataset.grid); remember('loop-bar-grid', barGrid); paintLoops(); },
  barStrength: (track, node) => { barStrength = Number(node.dataset.strength); remember('loop-bar-strength', barStrength); paintLoops(); },
  barBy: (track, node) => { barBy = Number(node.dataset.by); remember('loop-bar-by', barBy); paintLoops(); },
  barCopy: () => { barCopy = !barCopy; remember('loop-bar-copy', barCopy ? '1' : '0'); paintLoops(); },
  barQuantise: async () => {
    if (!bars) return;
    const reply = await barsCommand('quantiseBars', bars, { step: barGrid, strength: barStrength });
    if (reply && reply.changed === reply.from) toast('Nothing to move: the notes that start in these bars are on the grid already');
  },
  barShorter: () => sizeBars(-1),
  barLonger: () => sizeBars(1),
  barEarlier: () => nudgeBars(-1),
  barLater: () => nudgeBars(1),
  octaveDown: () => { octave = Math.max(0, octave - 1); paintLoops(); },
  octaveUp: () => { octave = Math.min(8, octave + 1); paintLoops(); },
};

const tellBars = () => tellOf(boxOf('editor').querySelector('[data-show="bars"]'));
const offStep = (p) => (p ? p.events.filter((e) => isNote(e) && e.at < ticksOf(p) && placeOf(p, e).off !== 0).length : 0);

// Space, from anywhere. A song that was playing when the band was stopped goes on from the bar where it
// was started, and which one that is the board says only once it plays
async function runOrStop() {
  if (state.clock.running) return DO.halt();
  const song = !!state.loops.song?.playing;
  if (!await clock('run')) return;
  if (song && songView()) await until(() => songAt() >= 0, 1500);
  say(!song ? 'The band runs' : songView() && songBar() ? 'Plays from bar ' + songBar() : 'The song plays');
}

async function chooseOnBoard(track) {
  const mine = chose = { track, until: performance.now() + LIMIT_MS };
  if (!await band('choose', { place: track + 1 }) && chose === mine) chose = null;
}

// Another pattern than the open one ---------------------------------------------------------------

// To look at and to edit. On the Looper the open one is shown as it comes, also while a song turns
// it, and so does the Tracker while there is no order. On the Arranger a pick stays, since the song
// would take it away under the hand, and in the Tracker the row of the song says which one it is
const asOpen = () => view === 'looper' || (view === 'tracker' && !TRACKER.inSong());
function pickPattern(track, slot) {
  awaited = null;
  if (asOpen() && slot === openSlot(track)) picks.delete(track);
  else if (view !== 'tracker' || asOpen()) picks.set(track, slot);
  anchor = null;
  showLoops();
}

// Opens the pattern that is shown, so that Play starts it and Record goes into it. A step of undo.
// True when it is open
async function use(track) {
  const slot = slotOf(track), was = openSlot(track);
  if (slot === was) return true;
  if (!await command('openPattern', track, { slot, was })) return false;
  if (asOpen()) await until(() => openSlot(track) === slot);  // told by the next state
  if (asOpen() && picks.get(track) === slot) picks.delete(track);
  return true;
}
async function until(done, ms = LIMIT_MS) {
  for (const limit = performance.now() + ms; !done() && performance.now() < limit;) await new Promise((next) => setTimeout(next, 20));
}

// Record and Play are for the pattern that is shown. Stop and the rest are for what plays
async function record(track, more = {}) {
  if (nowhere() && loopAt(track) && !isOn.record(loopAt(track))) {
    toast(nameOf(track) + ' plays nothing where the cursor is. Give it a pattern there first');
    return;
  }
  if (loopAt(track) && !isOn.record(loopAt(track)) && slotOf(track) !== openSlot(track) && !await use(track)) return;
  toggle('record', track, more);
}
function play(track) {
  const slot = slotOf(track);
  return command('play', track, slot === openSlot(track) ? {} : { slot });
}

// The view of the song: the Looper, the Arranger or the Tracker. What plays, what is picked and the
// keys at the top stay as they are, and the browser remembers it
const VIEWS = ['looper', 'arranger', 'tracker'];
let view = VIEWS.includes(recall('song-view')) ? recall('song-view') : 'looper';
function setView(to) {
  if (!VIEWS.includes(to) || to === view) return;
  awaited = null;
  const ready = !!state?.loops;
  if (view === 'tracker' && ready) TRACKER.open(false);
  view = to;
  looper().dataset.view = view;
  remember('song-view', view);
  if (!ready) return;  // the address said so before the board told anything
  dropBars();
  if (view === 'tracker') TRACKER.open(true);
  if (trackNow() !== shownTrack) anchor = null;
  if (asOpen()) for (const [track, slot] of picks) if (slot === openSlot(track)) picks.delete(track);
  size = '';  // all is drawn again
  showLoops();
}

// A song as a MIDI file ---------------------------------------------------------------------

const MOST_FILE = 512 * 1024;  // as band::kMostFile
const SONG_MS = 30000;         // half a megabyte over a weak radio, and the board reads it
let offer = null;              // what the board found in the file that was sent, until it is loaded

async function sendSong(file) {
  if (!file || offline()) return;
  if (!file.size || file.size > MOST_FILE) {
    toast('This is not a MIDI file, or it is larger than 512 KB', true);
    return;
  }
  const from = document.activeElement;
  offer = null;
  try {
    const body = await file.arrayBuffer();
    offer = await request('/api/song', { method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': 'audio/midi' }, body, signal: AbortSignal.timeout(SONG_MS) });
    offer.file = file.name;
    offer.programs = false;
  } catch (e) {
    toast(e.message, true);
  }
  showOffer(from);
}

// The parts of the file, and where each goes. Names come from the file, so only as text. from: what
// had the focus when the file was chosen
function showOffer(from = null) {
  const box = boxOf('song');
  box.hidden = !offer;
  stir();
  checkQuestion();
  if (!offer) {
    if (box.contains(document.activeElement)) fileKey().focus({ preventScroll: true });  // its keys go
    box.replaceChildren();
    return;
  }
  const o = offer;
  const facts = [(o.tempo / 100).toFixed(o.tempo % 100 ? 2 : 0) + ' beats a minute', o.beats + ' beats in a bar', many(o.bars, 'bar')];
  const lines = [el('h2', { tabIndex: -1 }, o.file + (o.title ? ': ' + o.title : '')), el('p', { className: 'quiet' }, facts.join(', '))];
  if (o.ours) lines.push(el('p', {}, 'Saved by a band like this one. Its loops go back to the places they came from, with their scenes and order.'));
  if (o.changed) lines.push(el('p', {}, 'Saved here, but its notes were changed elsewhere since, so its parts are chosen here like those of any file.'));
  if (o.cut) lines.push(el('p', {}, 'Part of the file could not be read or is more than fits. What was read can be imported.'));
  if (!o.ours) {
    const choices = [[-1, 'Leave out'], ...units().map((u) => [u.place - 1, unitName(u.place)])];
    const row = (p, i) => {
      const to = el('select', { 'aria-label': 'Instrument for ' + (p.name || 'part ' + (i + 1)), data: { do: 'songTo', part: i } });
      fillSelect(to, choices, choices.some(([v]) => v === p.to) ? p.to : -1);
      p.to = Number(to.value);
      const range = p.notes ? noteName(p.lowest) + ' to ' + noteName(p.highest) : '';
      return el('tr', {}, el('td', {}, p.name || 'Part ' + (i + 1)), el('td', { className: 'num' }, String(p.channel)), el('td', { className: 'num' }, String(p.notes)),
        el('td', {}, range), el('td', { className: 'num' }, String(p.atOnce)), el('td', {}, to));
    };
    lines.push(el('table', {}, el('tr', {}, ...['Part', 'Channel', 'Notes', 'Range', 'At once', 'Goes to'].map((h, i) => el('th', { className: [1, 2, 4].includes(i) ? 'num' : '' }, h))), ...o.parts.map(row)));
    const programs = el('input', { type: 'checkbox', checked: o.programs, 'aria-label': 'Take its sounds too', data: { do: 'songPrograms' } });
    lines.push(el('label', {}, programs, 'Take its sounds too'));
  }
  lines.push(el('p', { className: 'quiet' }, 'Importing stops what plays and puts the song in place of all loops.'),
    LOOK.editor.set(LOOK.editor.key('songLoad', 'Import', {}, 'lit'), LOOK.editor.key('songCancel', 'Cancel')));
  box.replaceChildren(...lines);
  // To what came in, and from there on to where its parts go. Not away from what somebody does by now
  const at = document.activeElement;
  if (at === from || at === document.body || at?.dataset.do === 'songOpen') lines[0].focus();
  else say(o.file + ' can be imported now');
}

async function loadSong(lead, way) {
  if (!offer || offline()) return;
  const { file } = offer;
  const left = await opensHere('/api/song/load', { serial: offer.serial, to: offer.ours ? [] : offer.parts.map((p) => p.to), programs: !!offer.programs, ...way });
  if (!left) {  // what was wrong is said, and the file can be imported again
    if (lead) say(lead);
    return;
  }
  offer = null;
  picks.clear();
  showOffer();
  const out = [[left.notes, 'note'], [left.values, 'knob value'], [left.bars, 'bar at the end'], [left.parts, 'part with notes'], [left.crowded, 'note cut short for want of voices'],
    [left.tempos, 'change of tempo'], [left.beats, 'change of beats in a bar']].filter(([n]) => n > 0).map(([n, what]) => many(n, what));
  if (left.programs) out.push('its sounds');
  toast(lead + 'Imported ' + file + (out.length ? '. Left out: ' + out.join(', ') : ''));
}

const now = () => Math.floor(Date.now() / 1000);
const saveSong = () => download('/api/song.mid?date=' + now(), state.loops.song?.name || state.loops.song?.title);

// A MIDI file from the board to this computer, named after the song
async function download(path, name) {
  try {
    const reply = await fetch(path, { signal: AbortSignal.timeout(SONG_MS) });
    if (!reply.ok) throw new Error((await reply.json().catch(() => ({}))).error || 'The board could not do that');
    const link = el('a', { href: URL.createObjectURL(await reply.blob()), download: ((name || '').replace(/[^\w .-]+/g, '').trim() || 'Song') + '.mid' });
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 60000);
    toast('Exported as ' + link.download);
  } catch (e) {
    toast(e.name === 'TimeoutError' ? 'The board does not answer' : e.message, true);
    if (shelfOpen) listSongs();  // it may be gone
  }
}

// Songs kept on the board -----------------------------------------------------------------
// The File key at the top has the name of the open song beside it, and * while it is not saved. It
// opens a sheet from the top: what can be done with the open song, and the songs to open. Before
// something takes the place of a song that is not saved, the sheet asks: Save, Don't save or
// Cancel. The board keeps a recovery copy of it, and offers what was not saved when another song was
// opened, or before a restart, above the loops. Names come from outside, so they are only put on the page as text and in
// attributes.
// The sheet is a dialog that is not modal, so the clock and the loops can be used while it is open.
// The focus goes into it, stays at its key when it is drawn again, and goes back to the File key. Tab
// stays in it, and a question keeps the focus until it is answered, see holdFocus()

let shelfOpen = false;
let shelfList = null;  // { songs: [{ name, size, date }], free } as the board listed them
let question = null;   // what the sheet asks: { words, value (a name to type) or undefined, keys: [[words, then, 'lit']], the last
                       // of them changes nothing, still(): false once it would be about something else, from: where the
                       // focus was }
let renamed = null;    // [from, to], the song that gets another name
let lastOpen = '';       // the open song when the page was drawn last
let acting = 0;        // requests about the songs on their way
let drawnRows = '';    // the question and the songs that were drawn last
let calm = 0;          // until then a press may be meant for what was there before all moved, see stir()
let under = null;      // where the key of the sheet lay that was pressed last
const CALM_MS = 400;

const songNow = () => state.loops.song || {};
const UNTITLED = 'Untitled';  // the open song, until it is saved under a name
const fileKey = () => looper().querySelector('[data-do="shelf"]');
const rowOf = (name) => JSON.stringify(shelfList?.songs.find((s) => s.name === name));
// For still() of a question
const sameSong = () => { const { opened, name } = songNow(); return () => songNow().opened === opened && songNow().name === name; };
const sameRow = (name) => { const row = rowOf(name); return () => rowOf(name) === row; };
const stir = () => { calm = performance.now() + CALM_MS; };
const copyOfId = (id) => songNow().copies?.find((c) => c.id === id);
// Both copies may be of the same song. Then each is called by what came between, or by which one is newer
const twinOf = (c) => songNow().copies?.find((o) => c && o.id !== c.id && o.name === c.name);
const ageOf = (c) => (twinOf(c)?.dropped === c?.dropped && twinOf(c) ? (c.id > twinOf(c).id ? 'newer' : 'older') : '');
const keptWhy = (c) => (c.dropped ? 'kept when another song was opened' : 'from before the restart');
function copyWords(c) {
  const age = ageOf(c);
  return 'the ' + (age && age + ' ') + 'copy of ' + (c?.name || UNTITLED) + (twinOf(c) && !age ? ' ' + keptWhy(c) : '');
}
const andList = (names) => names.join(', ').replace(/, ([^,]*)$/, ' and $1');
const suggestedName = () => songNow().name || (songNow().title && songNow().title !== 'Song' ? songNow().title : '');

async function openShelf(open) {
  const inside = boxOf('shelf').contains(document.activeElement);
  shelfOpen = open;
  if (open) hideHelp();  // the sheet is over it, so Escape is for the sheet first
  if (!open) question = null;
  showShelf(open ? { first: true } : null);
  if (open) await listSongs();
  else if (inside) fileKey().focus({ preventScroll: true });
}

// Where the focus is in the sheet, or null
function focusIn(box) {
  const n = document.activeElement;
  if (!box.contains(n)) return null;
  if (n === box) return { first: true };
  return { what: n.dataset.do, name: n.dataset.name, answer: n.dataset.answer, field: n.matches('input') && [n.selectionStart, n.selectionEnd] };
}

// Puts it there after the sheet was drawn again. first: the open song, or New if it is not on the
// board, and the sheet itself until the list has come. With its row gone the next one has it, the one
// before, or New
function focusAt(box, at, before) {
  const songs = shelfList?.songs.map((s) => s.name) || [];
  const find = (what, name, answer) => $$('[data-do="' + what + '"]', box).find((k) => k.dataset.name === name && k.dataset.answer === answer);
  let to = null;
  if (at.field) {
    to = box.querySelector('.loop-ask input');
    to?.focus({ preventScroll: true });
    to?.setSelectionRange(...at.field);
    if (to) return;
  } else if (at.first) {
    to = shelfList || at.tried ? find('shelfOpen', songNow().name) : box;
  } else {
    to = find(at.what, at.name, at.answer) || (renamed && renamed[0] === at.name && find(at.what, renamed[1]));
    if (!to && at.name !== undefined) {
      const i = Math.max(before.indexOf(at.name), 0);
      to = find('shelfOpen', [...before.slice(i + 1), ...before.slice(0, i).reverse()].find((n) => songs.includes(n)) ?? '');
    }
  }
  (to || find('shelfNew')).focus({ preventScroll: !at.first });
}

async function listSongs() {
  try {
    shelfList = await request('/api/songs', { signal: AbortSignal.timeout(LIMIT_MS) });
  } catch (e) {
    toast(e.message, true);
  }
  checkQuestion();
  showShelf(document.activeElement === boxOf('shelf') ? { first: true, tried: true } : null);
}

// Sends one request about the songs, says how it went, and lists them again, also when it did not
// work, as another page may have changed them. lead: what was done before it, said with it. The
// answer, or null
async function shelfAct(body, said = '', lead = '') {
  if (offline()) return null;
  acting++;
  const opens = ['open', 'new', 'recover'].includes(body.do), reply = await (opens ? opensHere : act)('/api/songs', body);
  if (reply) {
    if (opens) picks.clear();  // another song
    const away = reply.missing?.length ? ' without the loops of ' + andList(reply.missing) + ', which are not here' : '';
    if (said) toast(lead + said + (said.endsWith(' ') ? reply.name || '' : '') + away);
  } else if (lead) say(lead);
  if (shelfOpen) await listSongs();
  acting--;
  return reply;
}

// Save into the open song, or ask for a name when it has none. The file of the song can have loops of
// an instrument that is not here. Save would drop them from it, so that is asked first. next: what comes after it, in words,
// then: does it, still(): false once it is something else
function saveOnBoard(next = '', then = null, still = () => true, opens = 0) {
  const go = async (name, without = false) => {
    const { opened } = songNow();
    const reply = await shelfAct(name === null ? { do: 'save', date: now(), ...(without && { without }) } : { do: 'saveAs', name, date: now() }, then ? '' : 'Saved as ');
    if (!reply || !then) return reply;
    const saved = 'Saved as ' + reply.name + '. ';
    // What was changed while the save was on its way is not in it. The board tells after the last change
    await inLine;
    const from = pushes, limit = performance.now() + PUSH_MS;
    while (pushes === from && performance.now() < limit) await new Promise((done) => setTimeout(done, 20));
    if (songNow().opened !== opened || !still()) say(saved);
    else if (songNow().unsaved) {
      toast(saved + 'It was changed since then');
      unlessUnsaved(next, then, still, opens);
    } else then(saved, SAVED);
    return reply;
  };
  const { name, missing = [] } = songNow(), away = missing.join('\n'), same = sameSong();
  if (name && missing.length) {
    askNow({
      words: name + ' has loops of ' + andList(missing) + ' that are not here. Saving it' + (next ? ' before ' + next : '') + ' drops them from it. Save as leaves it as it is and keeps what is here under another name.',
      keys: [['Save as', () => askName(next ? 'Name of this song, before ' + next : 'Save as', name + ' 2', 'Save', go, () => same() && still()), 'lit'],
        ['Save without them', () => go(null, true)], ['Cancel', null]],
      still: () => same() && (songNow().missing || []).join('\n') === away && still(),
    });
  } else if (name) go(null);
  else askName(next ? 'Name of this song, before ' + next : 'Save this song as', suggestedName(), 'Save', go, sameSong());
}

// What would take the place of the open song waits until it is saved, or the player says not to. The
// board keeps a copy of what was not saved then, and the question says so, or that there is no room
// for one, or which copy it takes the place of. next: what takes its place, in words. then: does it,
// with what was done before it and what the board may do with the open song. It does nothing if that
// is not so any more. still(): false once next is something else. opens: the number of the copy that
// is opened, which stays
const SAVED = { unsaved: false };
function whatIsLost(opens) {
  const { name, keeps, over, copies } = songNow();
  if (!keeps) return { way: { unsaved: 'lose' }, words: (name ? 'they are' : 'it is') + ' lost, as the board has no room for a copy.' };
  const goes = over && copies.find((c) => (opens ? c.id !== opens : c.id === over));
  return { way: { unsaved: 'copy', over: goes ? goes.id : 0 }, words: 'the board keeps a copy' + (goes ? ' in place of ' + copyWords(goes) + ' that waits.' : '.') };
}
function unlessUnsaved(next, then, still = () => true, opens = 0) {
  const s = songNow(), same = sameSong();
  if (!s.unsaved) {
    then('', SAVED);
    return;
  }
  const { way, words } = whatIsLost(opens), way_ = () => whatIsLost(opens).way;
  askNow({
    words: (s.name ? s.name + ' has changes that are not saved. Save them' : 'The open song is not saved and has no name yet. Save it') + ' before ' + next + '?'
      + ' If not, ' + words,
    keys: [['Save', () => saveOnBoard(next, then, still, opens), 'lit'], ["Don't save", () => then('', way)], ['Cancel', null]],
    // When the board has written its own copy no other one goes any more, and that takes nothing back
    still: () => same() && songNow().unsaved && still() && way_().unsaved === way.unsaved && [way.over, 0, undefined].includes(way_().over),
  });
}

// then: gets the name, and answers null if it did not work. It is asked again then, with what was typed
function askName(words, value, yes, then, still) {
  const again = (typed) => {
    const at = document.activeElement;
    if (!question && still() && (!shelfOpen || boxOf('shelf').contains(at) || at === document.body)) askName(words, typed, yes, then, still);
  };
  askNow({ words, value, still, keys: [[yes, async (typed) => {
    const name = typed.trim();
    if (!name) toast('A song needs a name', true);
    if (!name || !await then(name)) again(name);
  }, 'lit'], ['Cancel', null]] });
}

// A question about a song that is not the open one any more, or whose row has changed, would do
// something else than it says
function checkQuestion() {
  if (!question?.still || question.still()) return;
  answer(question.keys.length - 1);
  toast('The songs have changed meanwhile, so the question was taken back', true);
}

function askNow(q) {
  const at = focusIn(boxOf('shelf'));
  q.from = at?.field || at?.answer ? question?.from : at || document.activeElement;
  q.alone = question ? question.alone : !shelfOpen;  // it comes from the page, and the sheet is open for it only
  boxOf('shelf').querySelector('.loop-ask')?.remove();  // a question before it, and what was typed there
  question = q;
  hideHelp();
  shelfOpen = true;
  showShelf();
  if (!shelfList) listSongs();
  const box = boxOf('shelf').querySelector('.loop-ask'), field = box.querySelector('input');
  box.scrollIntoView({ block: 'nearest' });
  // The key that changes nothing, so that a key pressed too often does no harm
  (field || box.querySelector('.key:last-of-type')).focus({ preventScroll: true });
  field?.select();
}

function answer(i) {
  const [, then] = question?.keys[i] || [], from = question?.from, alone = question?.alone;
  const typed = boxOf('shelf').querySelector('.loop-ask input')?.value ?? '';
  question = null;
  const outside = from instanceof Element && from !== document.body && from.isConnected;  // Import of a file, or a recovery copy
  if (alone) shelfOpen = false;
  showShelf(alone ? null : from && !(from instanceof Element) ? from : { what: 'shelfNew' });
  if (outside) from.focus({ preventScroll: true });
  else if (alone) fileKey().focus({ preventScroll: true });
  if (then) then(typed);
}

// The sheet ends above the end of the window and scrolls in itself
function roomForShelf() {
  if (shelfOpen) boxOf('shelf').style.setProperty('--shelf-high', Math.max(200, innerHeight - boxOf('shelf').parentElement.getBoundingClientRect().bottom - 8) + 'px');
}

// to: where the focus goes. Without it, it stays where it is
function showShelf(to = null) {
  const box = boxOf('shelf');
  if (!box) return;
  box.open = shelfOpen;  // not show(), which moves the focus itself
  fileKey().setAttribute('aria-expanded', shelfOpen);
  if (!shelfOpen) {
    box.replaceChildren();
    if (drawnRows) stir();
    drawnRows = '';
    return;
  }
  const { key: k, set, small } = LOOK.editor;
  const s = songNow(), list = shelfList?.songs || [];
  box.setAttribute('aria-label', 'File, ' + (s.name || UNTITLED));  // not by its heading, which a question puts out of reach
  const at = to || focusIn(box), before = $$('.loop-name', box).map((n) => n.dataset.name);
  const head = el('div', { className: 'loop-shelf-head' }, el('h2', { className: 'loop-title' }, el('span', { className: 'sr' }, 'File, '), s.name || UNTITLED),
    s.unsaved ? small('not saved') : '',
    set(k('shelfNew', 'New'), k('shelfSave', 'Save', {}, s.unsaved || !s.name ? 'lit' : ''), k('shelfSaveAs', 'Save as')),
    set(k('songOpen', 'Import MIDI'), el('input', { type: 'file', accept: '.mid,.midi,audio/midi', hidden: true, 'aria-label': 'MIDI file', data: { do: 'songFile' } }),
      k('songSave', 'Export MIDI')),
    el('div', { className: 'loop-push' }, k('shelfClose', 'Close')));
  // What the board keeps of the instruments with the song, see band::in_song() in common/band_song.h
  const kept = s.sounds ? 'Keeps the sounds of ' + many(s.sounds, 'instrument') + '. Open and Play song set them again.' : 'Save keeps the sounds of every instrument with the song.';
  const parts = [head, el('p', { className: 'quiet loop-kept' }, kept)];
  if (s.missing?.length) parts.push(el('p', { className: 'loop-missing' }, 'Loops of ' + andList(s.missing) + ' in this song are not here. To have them, bring the instrument into the band and open the song again.'));
  const typing = box.querySelector('.loop-ask input');  // drawn again while somebody types: what is typed stays
  if (question) {
    const ask = el('div', { className: 'loop-ask', role: question.value === undefined ? 'alertdialog' : 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'shelf-asks' }, el('p', { id: 'shelf-asks' }, question.words));
    if (question.value !== undefined) ask.append(el('input', { type: 'text', maxLength: 47, value: typing ? typing.value : question.value, 'aria-label': 'Name', autocomplete: 'off' }));
    ask.append(...question.keys.map(([words, , lit], i) => k('shelfAnswer', words, { answer: i }, lit || '')));
    parts.push(ask);
  }
  const open = (name) => s.name && name.toLowerCase() === s.name.toLowerCase();
  const when = (date) => (date ? new Date(date * 1000).toLocaleString([], { dateStyle: 'medium', timeStyle: 'short' }) : '');
  // Its words come first in the name of a key, then the song
  const of = (what, words, name, lit) => {
    const b = k(what, words, { name }, lit);
    b.setAttribute('aria-label', words + ' ' + name);
    return b;
  };
  // Open on the open song goes back to the saved one. Without changes it still sets the sounds of the
  // instruments again, which a knob recorded in a loop may have moved, so it stays on
  const row = (song) => {
    const { name } = song, now = open(name), line = el('tr', { className: now ? 'loop-open' : '' });
    const go = now ? of('shelfOpen', s.unsaved ? 'Open saved' : 'Open again', name) : of('shelfOpen', 'Open', name, 'lit');
    const by = k('shelfOpen', name, { name }, 'loop-name');  // the same with the mouse or a finger
    by.tabIndex = -1;
    if (now) for (const n of [line, go]) n.setAttribute('aria-current', 'true');
    line.append(el('td', {}, go), el('td', {}, el('div', { className: 'loop-set' }, by, now ? small(s.unsaved ? 'open, not saved' : 'open') : '')),
      el('td', { className: 'num' }, (song.size / 1024).toFixed(1) + ' KB'), el('td', {}, when(song.date)),
      el('td', {}, set(of('shelfRename', 'Rename', name), of('shelfDuplicate', 'Duplicate', name), of('shelfExport', 'Export', name), of('shelfDelete', 'Delete', name))));
    return line;
  };
  parts.push(el('div', { className: 'loop-shelf-head loop-songs-head' }, el('h2', { id: 'shelf-songs' }, 'Open a song'),
    small(shelfList ? list.length + ' of 64 songs on the board, ' + (shelfList.free / 1048576).toFixed(1) + ' MB free' : 'Reading the list')));
  if (shelfList?.error) parts.push(el('p', { className: 'quiet' }, String(shelfList.error)));
  if (shelfList && !list.length) parts.push(el('p', { className: 'quiet' }, 'Songs you save on the board come up here to be opened. Import MIDI brings one from this computer or tablet.'));
  if (list.length) {
    const heads = ['Open', 'Song', 'Size', 'Saved', 'Change'].map((h, i) => el('th', { scope: 'col', className: i === 2 ? 'num' : '' }, i % 4 ? h : el('span', { className: 'sr' }, h)));
    parts.push(el('table', { className: 'loop-songs', 'aria-labelledby': 'shelf-songs' }, el('tr', {}, ...heads),
      ...list.map(row)));
  }
  if (question) for (const part of parts) part.inert = !part.matches('.loop-ask');  // it is answered first
  const scrolled = box.scrollTop;
  box.replaceChildren(...parts);
  roomForShelf();
  box.scrollTop = scrolled;
  const rows = JSON.stringify([question?.words, list.map((song) => song.name)]);
  if (rows !== drawnRows) stir();
  drawnRows = rows;
  if (!at) return;
  focusAt(box, at, before);
  // Not each time it is drawn, or it would jump back under who has scrolled on by hand
  if ((to || at.first) && box.contains(document.activeElement)) document.activeElement.scrollIntoView({ block: 'nearest' });
}

// Both places for copies wait for an answer, and what is open needs one. The board writes over the
// older one once a page has known for 30 s, so it is said once, on whatever screen is shown
let warned = 0;
function warnOfCopy() {
  const { over, unsaved } = songNow(), goes = unsaved ? over || 0 : 0;
  if (goes && goes !== warned) tellNews(() => {
    const { over: now_, unsaved: is, copies } = songNow(), c = copyOfId(goes);
    if (now_ !== goes || !is || !c) return '';
    return 'To keep ' + (twinOf(c) ? copyWords(c) : 'the ' + (copies.some((o) => o.id > c.id) ? 'older' : 'newer') + ' copy, of ' + (c.name || UNTITLED)) + ', open it within 30 seconds or save the open song. The next copy takes its place';
  });
  warned = goes;
}

// While the open song is not saved, closing the page asks first. What a browser shows then is its own
addEventListener('beforeunload', (e) => {
  if (!state?.loops?.song?.unsaved) return;
  e.preventDefault();
  e.returnValue = '';
});

// What is shown --------------------------------------------------------------------------

const WORDS = { empty: 'Empty', stopped: 'Stopped', waiting: 'Starts next bar', playing: 'Playing', armed: 'Get ready', recording: 'Recording', over: 'Playing over', taken: 'You play it' };

function fillSelect(node, options, value) {
  if (!node.options.length) node.append(...options.map(([v, words]) => el('option', { value: v }, String(words))));
  const wanted = String(value);
  if (![...node.options].some((o) => o.value === wanted)) node.append(el('option', { value: wanted }, wanted));
  if (node.value !== wanted) node.value = wanted;
}
const press = (node, on) => node.setAttribute('aria-pressed', !!on);
const fillInput = (node, value) => { if (document.activeElement !== node) node.value = value; };
const nameOf = (track) => unitName(track + 1);
// These work without a loop. The rest wait until the board has one for the instrument
const FREE = new Set(['shelf', 'shelfClose', 'shelfNew', 'shelfSave', 'shelfSaveAs', 'shelfOpen', 'shelfRename', 'shelfDuplicate', 'shelfExport', 'shelfDelete',
  'shelfAnswer', 'recoverOpen', 'recoverDrop', 'songOpen', 'songFile', 'songSave', 'songPlay', 'songStop', 'songPlace', 'songTo', 'songPrograms', 'songLoad', 'songCancel', 'run', 'halt', 'counter', 'beats', 'tempo', 'beatsInBar', 'start', 'leadBars', 'metronome', 'newBars', 'stay', 'step', 'follow', 'octave', 'kept', 'slower', 'faster', 'tap', 'octaveDown', 'octaveUp', 'pick', 'view', 'viewName', 'undo', 'redo']);

function wordOf(track) {
  const l = loopAt(track);
  if (l.state === 'armed') {
    const beats = Math.ceil((l.origin - bandTick()) / TICKS);
    if (l.key) return 'Waits for your first key';
    return !state.clock.running || beats <= 0 ? 'Get ready' : (l.lead ? 'Lead-in, starts in ' : 'Starts in ') + beats;
  }
  if (l.lost && (l.state === 'over' || l.state === 'recording')) return 'Full, notes are lost';
  if (!l.ready) return 'Its loops are being read';
  const word = l.state === 'waiting' && !state.clock.running ? 'Starts with the band' : WORDS[l.state];
  return (unitAt(track + 1)?.here ? word : 'Away, ' + word.toLowerCase()) + (l.mute && l.state !== 'empty' ? ', muted' : '');
}

const agree = (all, what, show) => {
  const first = all.length ? what(all[0]) : null;
  return all.length && all.every((e) => what(e) === first) ? show(first) : '...';
};
const notesNow = () => targetsNow().filter(isNote);
const twoWays = (v) => hex(v) + ' ' + String(v).padStart(3);

const SHOW = {
  view: (n) => press(n, n.dataset.view === view),
  viewName: (n) => {
    const name = view[0].toUpperCase() + view.slice(1);
    text(n, name);
    if (looper().getAttribute('aria-label') !== name) looper().setAttribute('aria-label', name);
  },
  // Those with notes, the open one, the one that is shown, and the next empty one
  patterns: (n, track) => {
    const slot = slotOf(track), open = openSlot(track), has = (s) => (s === open ? loopAt(track).events > 0 : !!patternAt(track, s));
    const all = Array.from({ length: SLOTS }, (_, s) => s), mine = all.filter((s) => has(s) || s === slot || s === open);
    const free = all.find((s) => !mine.includes(s)), words = [track, slot, open, free, ...mine].join();
    if (n.dataset.was === words) return;
    n.dataset.was = words;
    const { key } = LOOK.editor, focused = n.contains(document.activeElement) ? document.activeElement.dataset.slot : '';
    n.replaceChildren(...mine.map((s) => {
      const k = key('pattern', String(s + 1), { slot: s }, s === open ? 'loop-isopen' : '');
      press(k, s === slot);
      k.setAttribute('aria-label', 'Pattern ' + (s + 1) + (s === open ? ', the one that Play and Record use' : ''));
      return k;
    }));
    if (free !== undefined) {
      n.append(key('pattern', '+', { slot: free }));
      n.lastElementChild.setAttribute('aria-label', 'Pattern ' + (free + 1) + ', the next empty one');
    }
    if (focused) n.querySelector('[data-slot="' + focused + '"]')?.focus({ preventScroll: true });
  },
  usePattern: (n, track) => {
    n.hidden = slotOf(track) === openSlot(track);
    setOff(n, isOn.record(loopAt(track)));
    n.title = 'Play and Record use pattern ' + (openSlot(track) + 1) + ' now. This makes it pattern ' + (slotOf(track) + 1);
  },
  shelf: (n) => {
    const s = songNow(), name = s.name || UNTITLED, words = name + (s.unsaved ? ' *' : '');
    if (!n.querySelector('span')) n.append(el('span', {}));
    text(n.querySelector('span'), words);
    n.setAttribute('aria-label', 'File, ' + name + (s.unsaved ? ', not saved' : s.name ? ', saved' : ''));
    n.setAttribute('aria-haspopup', 'dialog');
    n.setAttribute('aria-expanded', shelfOpen);
    const was = words + '/' + (s.sounds || 0) + '/' + (s.missing || []).join('/');  // the open one is marked in the list, with what it keeps
    if (shelfOpen && n.dataset.was !== was) showShelf();
    n.dataset.was = was;
    checkQuestion();
    const open = JSON.stringify([s.opened, s.name]), saved = n.dataset.unsaved === 'true' && !s.unsaved;
    if (shelfOpen && !acting && (open !== lastOpen || saved)) listSongs();  // done on another page
    lastOpen = open;
    n.dataset.unsaved = !!s.unsaved;
  },
  recover: (n) => {
    const { copies = [], over, unsaved } = songNow(), { key } = LOOK.editor;
    const rows = copies.map((c) => [c.id, 'Unsaved changes of ' + (c.name || UNTITLED) + (c.dropped ? ', ' : ' ') + keptWhy(c) + (ageOf(c) && ', the ' + ageOf(c) + ' ones')
      + (unsaved && c.id === over ? '. The next copy of the open song takes its place, within 30 seconds:' : ':')]);
    const was = JSON.stringify(rows), at = n.contains(document.activeElement) ? document.activeElement.dataset : null;
    n.hidden = !rows.length;
    if (n.dataset.was === was) return;
    if (n.dataset.was) stir();  // the line below may lie where the one that went was
    n.dataset.was = was;
    n.replaceChildren(...rows.map(([copy, words]) => {
      const row = el('div', { className: 'loop-copy' }, el('span', {}, words), key('recoverOpen', 'Open', { copy }, 'lit'), key('recoverDrop', 'Throw away', { copy }));
      for (const k of $$('button', row)) k.setAttribute('aria-label', k.textContent + ' ' + copyWords(copyOfId(copy)));
      return row;
    }));
    // Its key is gone. If the sheet is open the focus goes there, or Escape would be for the page behind it
    if (at) ($$('button', n).find((k) => k.dataset.do === at.do && k.dataset.copy === at.copy) || (shelfOpen && boxOf('shelf').querySelector('[data-do="shelfNew"]')) || fileKey()).focus({ preventScroll: true });
  },
  // Stopped with the clock the song stands ready, which the words beside it say, but it does not play
  songPlay: (n) => { const s = state.loops.song, on = !!s?.playing && state.clock.running; setOff(n, !s?.entries); press(n, on); n.classList.toggle('lit', on); },
  songStop: (n) => setOff(n, !state.loops.song?.playing),
  songPlace: (n) => {
    const s = state.loops.song;
    text(n, !s?.entries ? 'No order of scenes yet' : !s.playing ? many(s.bars, 'bar') : s.entry < 0 ? 'Starts with the clock' : 'Block ' + (s.entry + 1) + ' of ' + s.entries + (songView() ? songWhere() : ''));
  },
  run: (n) => { n.classList.toggle('lit', state.clock.running); press(n, state.clock.running); },
  halt: (n) => setOff(n, !state.clock.running),
  counter: () => {},  // in every frame, see drawFrame()
  beats: (n) => { if (n.children.length !== state.clock.beats) n.replaceChildren(...Array.from({ length: state.clock.beats }, () => el('i'))); },
  tempo: (n) => fillInput(n, (state.clock.tempo / 100).toFixed(state.clock.tempo % 100 ? 2 : 0)),
  beatsInBar: (n) => { fillSelect(n, Array.from({ length: 9 }, (_, i) => [i + 1, i + 1]), state.clock.beats); setOff(n, state.clock.running); },
  start: (n) => fillSelect(n, [['bar', 'On the next bar'], ['key', 'With the first key']], state.loops.firstKey ? 'key' : 'bar'),
  leadBars: (n) => fillSelect(n, [1, 2, 3, 4].map((b) => [b, many(b, 'bar')]), state.loops.leadIn),
  metronome: (n) => {
    const on = !!state.loops.metronome;
    press(n, on);
    n.classList.toggle('lit', on);
    n.title = on && state.clock.running && !CLICK.sounds() ? 'The browser lets the page sound once you press something on it' : on ? 'Clicks on every beat' : 'Clicks only during a lead-in';
  },
  newBars: (n) => fillSelect(n, [...[1, 2, 3, 4, 6, 8, 12, 16, 32].map((b) => [b, many(b, 'bar')]), [0, 'Until I stop']], state.loops.newBars),
  stay: (n) => fillSelect(n, [['over', 'then play over it'], ['once', 'then stop recording']], state.loops.stay ? 'over' : 'once'),
  step: (n) => fillSelect(n, STEPS, step),
  choose: (n, track) => {
    press(n, track === trackNow());
    n.setAttribute('aria-label', 'Choose ' + nameOf(track));
    n.closest('[data-track]').classList.toggle('loop-mine', track === trackNow());
  },
  name: (n, track) => text(n, unitAt(track + 1) ? nameOf(track) : 'No instrument yet'),
  about: (n, track) => {
    const l = shownAt(track), { voices } = loopAt(track);
    const p = copyOf(track);
    const notes = p ? p.events.filter((e) => isNote(e) && e.at < ticksOf(p)).length : 0;
    const values = p ? p.events.filter((e) => !isNote(e) && e.at < ticksOf(p)).length : 0;
    const words = [many(l.bars, 'bar'), many(notes, 'note'), values && many(values, 'knob value'), voices && many(voices, 'note') + ' at once'];
    text(n, !unitAt(track + 1) ? 'Add one on the Live page, then record here' : notes + values ? words.filter(Boolean).join(', ')
      : 'Nothing recorded yet. Press Record and play on the keyboard of the main board');
  },
  short: (n, track) => text(n, loopAt(track).events ? many(loopAt(track).bars, 'bar') : 'No loop yet'),
  word: (n, track) => {
    text(n, wordOf(track));
    n.closest('[data-track]').dataset.state = loopAt(track).mute ? 'muted' : loopAt(track).state;
  },
  record: (n, track) => {
    const on = ['armed', 'recording', 'over'].includes(loopAt(track).state);
    press(n, on);
    n.setAttribute('aria-label', 'Record ' + nameOf(track));  // aria-pressed says that it does
    n.title = on ? 'Stop recording' : 'Record what you play on the keyboard of the main board';
  },
  main: (n, track) => {
    const now = loopAt(track).state;
    const words = { playing: 'Take over', over: 'Take over', recording: 'Take over', taken: 'Give back', waiting: 'Cancel', armed: 'Cancel' }[now] || 'Play';
    text(n, words);
    n.setAttribute('aria-label', words + ', ' + nameOf(track));
    n.title = { 'Take over': 'The loop goes silent, you play', 'Give back': 'The loop plays again' }[words] || '';
    setOff(n, now === 'recording' || (now === 'empty' && !(n.closest('.loop-one') && shownAt(track).events)));
    n.classList.toggle('lit', now === 'playing' || now === 'over');
    n.classList.toggle('loop-yours', now === 'taken');
  },
  lead: (n, track) => {
    const l = loopAt(track), on = isOn.record(l);
    press(n, on && l.lead > 0);
    n.setAttribute('aria-label', 'Record after a lead-in, ' + nameOf(track));
    n.title = on ? 'Stop recording' : 'Record after ' + many(state.loops.leadIn, 'bar') + ' of clicks';
  },
  retry: (n, track) => {
    setOff(n, !['recording', 'over'].includes(loopAt(track).state));
    n.setAttribute('aria-label', 'Retry ' + nameOf(track));
    n.title = 'Throw this take away and record again from the same bar';
  },
  mute: (n, track) => { press(n, loopAt(track).mute); n.setAttribute('aria-label', 'Mute ' + nameOf(track) + inHead(n, track)); },
  solo: (n, track) => { press(n, loopAt(track).solo); n.setAttribute('aria-label', 'Only ' + nameOf(track) + inHead(n, track)); },
  undo: (n) => showPast(n, 'undo'),
  redo: (n) => showPast(n, 'redo'),
  stop: (n, track) => {
    setOff(n, !['playing', 'over', 'recording', 'taken', 'waiting'].includes(loopAt(track).state));
    n.classList.toggle('loop-gone', n.disabled && !!n.closest('.loop-pads'));  // on a row only while it plays
    n.setAttribute('aria-label', 'Stop ' + nameOf(track));
  },
  kept: (n) => { n.hidden = state.loops.kept; },
  pick: (n) => press(n, picking),
  quantise: (n) => {
    const off = offStep(copyNow());
    text(n, off ? 'Quantise ' + many(off, 'note') + ' to ' + STEPS.find(([s]) => s === step)[1] : 'All on a step');
    setOff(n, !off);
  },
  clear: (n, track) => setOff(n, !shownAt(track).events),
  follow: (n) => press(n, follow),
  where: (n) => {  // the cells say it themselves, and call it a beat, so a screen reader finds that here too
    const at = cursor.row % perBar(), beat = TICKS / step;
    text(n, anchor ? targetsNow().length + ' selected' : view === 'tracker' ? TRACKER.where() : 'Bar ' + (barNow() + 1) + ', step ' + (Math.floor(at / beat) + 1) + '.' + (at % beat + 1));
    n.setAttribute('aria-label', n.textContent.replace(' step ', ' beat '));
  },
  pitch: (n) => text(n, agree(notesNow(), (e) => e.a, trackerNote)),
  velocity: (n) => text(n, agree(notesNow(), (e) => e.b, twoWays)),
  time: (n) => text(n, agree(targetsNow(), (e) => placeOf(copyNow(), e).off, (off) => offBy(off) || 'on the step')),
  length: (n) => text(n, agree(notesNow(), (e) => e.length, (l) => stepsLong(l))),
  value: (n) => text(n, agree(targetsNow(), valueOf, twoWays)),
  controller: (n) => {
    const one = targetsNow()[0];
    const other = one?.kind !== CONTROL;
    setOff(n, other);
    if (other) n.replaceChildren(el('option', {}, { 2: 'Bend wheel', 3: 'Pressure', 4: 'Sound number', 5: 'Pressure of a key' }[one?.kind] || ''));
    else {
      if (n.options.length < 120) n.replaceChildren(...Array.from({ length: 120 }, (_, i) => el('option', { value: i }, i + (CONTROLLERS[i] ? ' ' + CONTROLLERS[i] : ''))));
      n.value = one.a;
    }
  },
  bars: (n, track) => text(n, many(shownAt(track).bars, 'bar')),
  voices: (n, track) => fillSelect(n, [[0, 'all'], ...Array.from({ length: 8 }, (_, i) => [i + 1, i + 1])], loopAt(track).voices),
  early: (n, track) => fillInput(n, loopAt(track).early),
  octave: (n) => text(n, String(octave)),
  previousBars: (n) => setOff(n, page.first === 0 || chasing()),
  nextBars: (n) => setOff(n, page.first + page.bars >= shownAt(trackNow()).bars || chasing()),
  half: (n, track) => setOff(n, shownAt(track).bars < 2),
  barsWhat: (n) => text(n, bars ? barWords(bars) + ' of ' + nameOf(bars.track) : ''),
  barCount: (n) => text(n, bars ? many(bars.count, 'bar') : ''),
  barShorter: (n) => setOff(n, !bars || bars.count < 2),
  barLonger: (n) => setOff(n, !bars || bars.from + bars.count >= MOST_BARS),
  barGrid: (n) => press(n, Number(n.dataset.grid) === barGrid),
  barStrength: (n) => press(n, Number(n.dataset.strength) === barStrength),
  barBy: (n) => {
    press(n, Number(n.dataset.by) === barBy);
    n.title = ((Number(n.dataset.by) / TICKS) * beatMs()).toFixed(1) + ' ms at this tempo';
  },
  barMs: (n) => text(n, ((barBy / TICKS) * beatMs()).toFixed(1) + ' ms at ' + Math.round(state.clock.tempo / 100) + ' bpm'),
  barCopy: (n) => press(n, barCopy),
};

const OF_SELECTION = ['pitch', 'velocity', 'time', 'length', 'value'];
const looper = () => $('loops-screen');
// Keeps the focus in a sheet over the page, for any sheet of it. box(): what is open now, or null. Tab
// goes round in there, also when the focus was lost, and Escape leaves. firm(): what gets the focus
// outside gives it back, for a question that has to be answered first. Without it the mouse can go
// out, and Tab and Escape are then those of the page
function holdFocus(box, leave, firm = () => false) {
  const keys = (n) => $$('button, input, select, textarea, a[href], [tabindex]', n).filter((k) => k.tabIndex >= 0 && !k.disabled && !k.closest('[inert]') && k.getClientRects().length);
  const lost = () => !document.activeElement || document.activeElement === document.body;
  let last = null;
  document.addEventListener('keydown', (e) => {
    const n = box(), at = document.activeElement;
    if (!n || e.defaultPrevented || !(lost() || n.contains(at))) return;
    if (e.key === 'Escape') {
      e.preventDefault();
      e.stopPropagation();
      leave();
    } else if (e.key === 'Tab' && !e.altKey && !e.ctrlKey && !e.metaKey) {
      const all = keys(n), next = e.shiftKey ? Node.DOCUMENT_POSITION_PRECEDING : Node.DOCUMENT_POSITION_FOLLOWING;
      if (!lost() && all.some((k) => at.compareDocumentPosition(k) & next)) return;  // the browser goes there
      e.preventDefault();
      (all.at(e.shiftKey ? -1 : 0) || n).focus();
    }
  });
  document.addEventListener('focusin', (e) => {
    const n = box();
    if (n?.contains(e.target)) last = e.target;
    else if (n && firm()) (n.contains(last) ? last : keys(n)[0])?.focus({ preventScroll: true });
  });
}

const boxOf = (name) => looper().querySelector('[data-box="' + name + '"]');
const trackOf = (node) => Number(node.closest('[data-track]')?.dataset.track ?? trackNow());
// The small pictures of the list are of the open loops, the big one of what is shown
const slotIn = (node) => (node.closest('[data-draw]')?.dataset.draw === 'mini' ? openSlot : slotOf)(trackOf(node));

function paintLoops() {
  if (!state?.loops || looper().hidden) return;
  for (const n of $$('[data-show]', looper())) {
    const track = trackOf(n);
    if (loopAt(track) || FREE.has(n.dataset.show)) SHOW[n.dataset.show](n, track);
  }
  sayValue();
  drawWords();
}

// What a key has made of the value beside it is said by a screen reader, once the value is another one
let telling = null;  // { value, was, until }
const inWords = (value) => value.dataset.say || (value.dataset.show === 'pitch' ? value.textContent.replace('#', ' sharp ').replace('-', ' ') : value.textContent);
const tellOf = (value) => { telling = { value, was: inWords(value), until: performance.now() + LIMIT_MS }; };
function sayValue() {
  if (!telling) return;
  const { value, was, until: limit } = telling, now = inWords(value);
  if (value.isConnected && now === was && performance.now() < limit) return;
  telling = null;
  if (value.isConnected && now !== was) say(now);
}

let listed = '';
let linked = null;
let shownSong;        // the number of the open song
let shownName = '';   // and the last name it had
let comesBack = false;  // the board has restarted, and the song of before may get its name again
let songWent = '';    // 'other' or 'maybe', until the loops are seen: what of the song before must not go on
let shownTrack = -1;
let shownSlots = '';  // which patterns were drawn
let size = '';  // of the window, when all was drawn

// Is it still the song that the page has? Its number goes up by one with each that is opened. When the board
// starts, the number begins at a random one, and the song of before is open again, without its name until
// all of its instruments are back. All of that can happen while there is no connection
const MOST_OPENED = 1000;
function followSong() {
  const { opened, name = '' } = songNow(), was = shownSong;
  if (socket && socket !== link) {
    link = socket;
    noMore();
  }
  if (opened !== was) {
    shownSong = opened;
    if (was !== undefined) {
      const restarted = !(opened > was && opened - was < MOST_OPENED);
      const own = !restarted && ownSong === name;
      const same = (restarted || (comesBack && !own && !opening)) && !!name && name === shownName;
      const maybe = restarted && !name;  // nobody can tell yet
      forgetSong();
      strange = same || maybe || own ? 0 : Infinity;
      if (own) toldSong = opened;
      ownSong = null;
      if (restarted) tellRestart(songBefore);
      else if (same) tellNews(() => (toldName === name ? '' : name + ' is open again'));
      else tellOpened(was, opened, name);
      if (!same) songWent = maybe && songWent !== 'other' ? 'maybe' : 'other';
      if (maybe && songView()) awaited ??= { entry, scene: cell.scene, rows: TRACKER.place() };
      else if (!same || maybe) awaited = null;
      else if (awaited) awaited.due = true;
      comesBack = maybe;
      if (!maybe) shownName = name;
    }
  }
  songBefore = songNow();
  if (name || !comesBack) shownName = name;
  if (!name) return;
  comesBack = false;
  if (!awaited?.due) awaited = null;  // it was saved under a name before the one of before came back
}

// What has become of the open song without this page. It is for everybody, on whatever screen, so it is a toast.
// One after the other, so that each can be read, and after an error and "Connected again". Another song at once,
// the rest once what was said has stood for a moment, or after 5 s as an error, which no note replaces.
// words(): what is true when its turn comes, '' if it was told meanwhile
const NEWS_MS = 3000;
const news = [];
let newsTimer = 0, newsAt = 0;
let link = null;  // the connection
let songBefore;             // as the last state had it
let toldName = '';          // the name that was told with the last restart
let opening = 0;            // requests of this page that open a song
let ownSong = null;         // the name of what the last one opened, until that is here
function tellNews(words) {
  words.at = performance.now();
  news.push(words);
  newsTimer ||= setTimeout(nextNews, 0);  // after what this state takes away, which may say it already
}
function nextNews() {
  const now = performance.now(), stood = (sayAt.said || 0) + 1500 - now, calm = strange < Infinity;
  const wait = opening || !$('offline').hidden ? 300 : Math.max($('said').textContent === 'Connected again' ? stood : calm ? Math.min(stood, news[0].at + 5000 - now) : 0, newsAt + NEWS_MS - now, alarmUntil + 2000 - now);
  newsTimer = 0;
  if (wait <= 0) {
    const words = news.shift()();
    if (words) {
      newsAt = now;
      toast(words, calm && stood > 0);
    }
    if (!news.length) toldNow();
  }
  if (news.length) newsTimer = setTimeout(nextNews, Math.max(wait, 20));
}
// A song that comes before the answer may be of another page
async function opensHere(path, body) {
  const from = songIs(), asked = act(path, body);
  opening++;
  await Promise.race([asked, new Promise((late) => setTimeout(late, SONG_MS))]);
  opening--;
  const reply = await asked, name = reply?.name || '';
  if (reply && songIs() === from) ownSong = name;
  else if (reply && (songNow().name || '') === name) {
    toldSong = songIs();
    strange = 0;
  }
  return reply;
}
// See notYet()
const toldNow = () => { strange = Math.min(strange, performance.now() + 1000); };
// before: the song of then. If it was not saved, there may be a copy that was not there before
function tellRestart(before) {
  toldName = '';
  tellNews(() => {
    const kept = before.unsaved && songNow().copies?.find((c) => c.name === (before.name || '') && !before.copies?.some((o) => o.id === c.id));
    toldName = songNow().name || '';
    toldSong = songIs();
    toldNow();
    return 'The board has restarted. ' + (toldName || UNTITLED) + ' is open' + (kept ? ', and a copy of ' + (kept.name || 'the song before it') + ' is under File' : '');
  });
}
function tellOpened(was, opened, name) {
  tellNews(() => {
    if (opened !== songIs()) return '';  // the one after it is still to be told
    toldNow();
    return opened === toldSong || was === lostFrom ? '' : (name || (songNow().unsaved ? 'A song without a name' : 'A new song')) + ' was opened on another page';
  });
}

// Another song is open. What is picked was in the one before, and Delete is for that. The clipboard stays
function leaveSong() {
  const naming = document.activeElement, was = doc?.scenes[cell.scene]?.name ?? '';
  if (naming?.matches?.('[data-do="arrName"]') && naming.value.trim() !== was) {
    naming.value = was;
    lostTo('the name was not set');
  }
  cursor = { row: 0, field: 0 };  // or a melody would go on in the column of notes of before
  page.first = 0;
  strayed = false;
  toldAt = null;  // so all of the place is said, and once more with the notes
  allUntil = performance.now() + 2000;
  TRACKER.anew();
  ARRANGE.drop();
  forgetLoops();  // the picture stays until the new ones are here, so that the focus does too
}

function showLoops() {
  if (state !== pushed) {
    pushed = state;
    pushes++;
  }
  if (state?.loops) {  // also while another screen is shown
    planClicks();
    heardTakes();
    hearAgain();
    followSong();
    warnOfCopy();
  }
  if (!state?.loops || looper().hidden) return;
  if (socket && socket !== linked) {  // the board may have restarted, and its numbers begin at a random one then
    linked = socket;
    const were = [...picks];
    forgetLoops();
    for (const [track, slot] of were) picks.set(track, slot);  // or Delete would be for another pattern than what is selected
    forgetSong();
    ARRANGE.forget();
  }
  if (songWent) {
    anchor = null;
    dragging = false;
    dropBars();
    if (songWent === 'other') leaveSong();
    songWent = '';
  }
  const key = JSON.stringify(units().map((u) => [u.place, u.id]));
  if (key !== listed) {
    listed = key;
    forgetLoops();  // another instrument has the loops of a place now
    const most = Math.max(8, ...units().map((u) => u.place));
    boxOf('list').replaceChildren(...Array.from({ length: most }, (_, i) => (unitAt(i + 1) ? LOOK.track(i) : LOOK.free(i))));
    size = '';
  }
  // What records is shown, whoever started it: its pattern is the open one
  if (view !== 'tracker' || asOpen()) for (const track of picks.keys()) if (loopAt(track) && isOn.record(loopAt(track))) picks.delete(track);
  looper().dataset.view = view;
  if (chose?.track === trackOnBoard()) chose = null;
  if (trackNow() !== shownTrack) {
    shownTrack = trackNow();
    shownSlots = '';
    if (view !== 'tracker') anchor = null;  // there the cursor went over long ago, and something may be selected since
    follow = true;
  }
  const slots = [slotOf(trackNow()), ...units().map((u) => openSlot(u.place - 1))].join();
  if (slots !== shownSlots) {
    shownSlots = slots;
    showAllLoops();
  }
  loadPatterns();
  loadLoops();
  songView()?.show();
  paintLoops();
}

function drawLoop(track, slot = slotOf(track)) {
  ARRANGE.newNotes(track, slot);  // also while they are not shown, or they would come back with the old ones
  TRACKER.newNotes(track, slot);
  if (looper().hidden) return;
  if (view === 'tracker') {
    if (track === trackNow() && slot === slotOf(track)) showEditor();
    else paintLoops();
    return;
  }
  const p = copyOf(track, slot);
  if (track === trackNow() && slot === slotOf(track)) {
    keepInside(p);
    showSheet();
  }
  for (const r of $$('[data-draw]', looper())) if (trackOf(r) === track && slotIn(r) === slot) drawRoll(r, p);
  paintLoops();
}

function showAllLoops() {
  if (looper().hidden || !state?.loops) return;
  if (view === 'tracker') {
    TRACKER.again();
    showEditor();
    return;
  }
  const p = copyNow();
  if (p) {
    keepInside(p);
    showSheet();
  } else {
    const had = boxOf('editor').contains(document.activeElement) || boxOf('pager').contains(document.activeElement);
    for (const name of ['pager', 'editor']) boxOf(name).replaceChildren();
    showSheet();
    if (had) SHEET.place(true);
  }
  for (const r of $$('[data-draw]', looper())) drawRoll(r, copyOf(trackOf(r), slotIn(r)));
  paintLoops();
}

// The notes of a loop as a picture ---------------------------------------------------------

const ink = new Map();
function colour(name) {
  if (!ink.has(name)) ink.set(name, getComputedStyle(document.documentElement).getPropertyValue(name).trim());
  return ink.get(name);
}
addEventListener('skin', () => { ink.clear(); showAllLoops(); });  // see skin.js
const silent = (track) => ['stopped', 'waiting', 'taken', 'empty'].includes(loopAt(track)?.state) || loopAt(track)?.mute;

let keysShown = null;  // where the keys are on the big picture, for a click on a note

function drawRoll(node, p) {
  const canvas = node.querySelector('canvas');
  const big = node.dataset.draw === 'roll';
  const w = node.clientWidth, h = node.clientHeight, sharp = devicePixelRatio || 1;
  if (!w || !h) return;
  canvas.width = Math.round(w * sharp);
  canvas.height = Math.round(h * sharp);
  const g = canvas.getContext('2d');
  g.scale(sharp, sharp);
  g.fillStyle = colour('--scope');
  g.fillRect(0, 0, w, h);
  if (big) keysShown = null;
  showBarKeys(node, p);
  if (!p) return;
  const all = ticksOf(p), inBar = state.clock.beats;
  const x = (t) => (t / all) * w;
  const strip = big ? node.querySelector('.loop-bars').offsetHeight : 0;
  const under = big ? 44 : 0, top = big ? strip + 4 : 2, tall = h - under - top - 2;
  for (let b = 0; b < p.bars * inBar; b++) {
    const first = b % inBar === 0;
    if (!first && w / (p.bars * inBar) < 4) continue;
    g.fillStyle = colour(first ? '--axis' : '--grid');
    g.fillRect(Math.round(x(b * TICKS)), big ? top : 0, 1, h);
  }
  if (big) {
    g.font = '12px ' + getComputedStyle(document.body).fontFamily;
    g.fillStyle = colour('--axis');
    g.fillRect(0, h - under, w, 1);
  }
  const notes = p.events.filter((e) => isNote(e) && e.at < all);
  if (!notes.length) return;
  const lowest = Math.min(...notes.map((e) => e.a)), highest = Math.max(...notes.map((e) => e.a));
  const span = Math.max(highest - lowest + 3, big ? 15 : 10);
  const high = (lowest + highest + span) / 2;
  const thick = clamp(tall / span - 1, big ? 4 : 2, big ? 12 : 3);
  const y = (key) => top + ((high - key) / span) * (tall - thick);
  const octaves = [];
  for (let k = 0; k < 128; k += 12) if (k > high - span && k < high) octaves.push(k);
  if (big) {
    keysShown = { key: (at) => high - ((at - top - thick / 2) / (tall - thick)) * span };
    g.fillStyle = colour('--grid');
    for (const k of octaves) g.fillRect(0, Math.round(y(k) + thick), w, 1);
  }
  const grey = !big && silent(trackOf(node));
  const marked = big ? targetsNow(p) : [];
  for (const e of notes) {
    g.fillStyle = grey ? colour('--axis') : colour('--v' + (e.column % 3 + 1));
    g.globalAlpha = big ? 0.45 + e.b / 230 : 1;
    const left = x(e.at), wide = Math.max(2, x(Math.min(e.length, all)) - 1);
    g.fillRect(left, y(e.a), wide, thick);
    if (left + wide > w + 1) g.fillRect(0, y(e.a), left + wide - w, thick);  // goes on into the next round
    if (big) g.fillRect(left, h - (e.b / 127) * (under - 5), 3, (e.b / 127) * (under - 5));
    g.globalAlpha = 1;
    if (!marked.includes(e)) continue;
    g.strokeStyle = colour('--head');
    g.lineWidth = 2;
    g.strokeRect(left - 1, y(e.a) - 2, wide + 2, thick + 4);
  }
  if (!big) return;
  g.fillStyle = colour('--quiet');
  for (const k of octaves) g.fillText(noteName(k), 4, y(k) + thick - 2);
}

function clickRoll(node, e) {
  const p = copyNow();
  if (!p || e.target.closest('.loop-bars')) return;  // a bar, see below
  const r = node.getBoundingClientRect();
  const at = clamp((e.clientX - r.left) / r.width, 0, 0.9999) * ticksOf(p);
  const key = keysShown ? keysShown.key(e.clientY - r.top) : -9;
  const far = (n) => Math.abs(n.a - key);
  const near = p.events.filter((n) => isNote(n) && at >= n.at - 60 && at <= n.at + n.length + 60 && far(n) < 1.5).sort((a, b) => far(a) - far(b))[0];
  moveTo(near ? { row: placeOf(p, near).row, field: near.column * 2 } : { row: Math.floor(at / step), field: cursor.field });
}

// Bars: picked on a picture, dragged to any bar of any loop, and edited in a panel beside them ---

const LONG_MS = 500;   // a finger held this long on a bar, and the next tap picks up to there
const DRAG_PX = 8;     // a press that moves less is a click
const MOST_BARS = 64;  // as band::kMaxPatternBars
const GRID_TICKS = [960, 480, 240, 120, 320, 160];
const BY_TICKS = [1, 10, 30];
const recalled = (name, all, otherwise) => (all.includes(Number(recall(name))) ? Number(recall(name)) : otherwise);
let bars = null;     // what is picked: { track, slot, from, count, anchor, period }, period: the bars Longer repeats
let stretch = null;  // { track, slot, bar } after a long press
let grab = null;     // a press on a bar, until it lets go
let panelIn = '';    // the picture the panel was opened from: 'roll' or 'mini'
let nudged = { what: '', at: 0 };
let barGrid = recalled('loop-bar-grid', GRID_TICKS, 240);
let barStrength = recalled('loop-bar-strength', [100, 50], 100);
let barBy = recalled('loop-bar-by', BY_TICKS, 10);
let barCopy = recall('loop-bar-copy') === '1';

const barWords = (s) => (s.count > 1 ? 'Bars ' + (s.from + 1) + ' to ' + (s.from + s.count) : 'Bar ' + (s.from + 1));
const sameLoop = (s, track, slot) => !!s && s.track === track && s.slot === slot;
const picked = (track, slot, bar) => sameLoop(bars, track, slot) && bar >= bars.from && bar < bars.from + bars.count;
const barPanel = () => boxOf('barpanel');

// A key for each bar of the loop, over its picture. Made again only when the number of bars
// changes, so that a key that is being dragged stays
function showBarKeys(node, p) {
  const box = node.querySelector('.loop-bars');
  if (!box) return;
  const track = trackOf(node), slot = slotIn(node), big = node.dataset.draw === 'roll', n = p ? p.bars : 0;
  if (box.children.length !== n) box.replaceChildren(...Array.from({ length: n }, (_, b) => el('button', { type: 'button', className: 'loop-barkey', data: { bar: b } })));
  const skip = big ? Math.max(1, Math.ceil(48 / (node.clientWidth / Math.max(n, 1)))) : 0;
  for (const k of box.children) {
    const b = Number(k.dataset.bar);
    if (big) text(k, b % skip === 0 ? 'Bar ' + (b + 1) : '');
    const words = 'Bar ' + (b + 1) + ' of ' + nameOf(track);
    if (k.getAttribute('aria-label') !== words) k.setAttribute('aria-label', words);
    k.setAttribute('aria-pressed', picked(track, slot, b));
    k.classList.toggle('loop-stretch', sameLoop(stretch, track, slot) && stretch.bar === b);
  }
}

function showAllBarKeys() {
  for (const r of $$('[data-draw]', looper())) showBarKeys(r, copyOf(trackOf(r), slotIn(r)));
  if (!barPanel().hidden) placePanel();
}

function pickBars(track, one, other, slot = slotOf(track)) {
  const p = copyOf(track, slot);
  if (!p || !loopAt(track)) return;
  const a = clamp(one, 0, p.bars - 1), b = clamp(other, 0, p.bars - 1);
  const count = Math.abs(a - b) + 1;
  bars = { track, slot, from: Math.min(a, b), count, anchor: a, period: count };
  showAllBarKeys();
  paintLoops();
}

// By a press or by Enter. The cursor of the steps goes to the first step of it, or what is typed next goes
// into another bar than the one that was just picked. Not if the steps show another loop
function pickBar(track, one, other, slot) {
  pickBars(track, one, other, slot);
  strayed = !!bars && !sameLoop(bars, trackNow(), slotOf(trackNow()));
  if (!bars || strayed) return false;
  anchor = null;
  cursor = { row: bars.from * perBar(), field: cursor.field };
  followOrNot();
  showCursor(false);
  return true;
}

// A press on a bar ends here, without a drop
function letGo() {
  if (!grab) return;
  clearTimeout(grab.timer);
  grab.ghost?.remove();
  grab = null;
  markDrop(null);
}

function dropBars() {
  letGo();
  bars = stretch = null;
  barPanel().hidden = true;
  showAllBarKeys();
}

// Beside the first bar that is picked, inside the window
function placePanel() {
  const panel = barPanel();
  const roll = !bars ? null : panelIn === 'mini' ? looper().querySelector('.loop-list [data-track="' + bars.track + '"] [data-draw="mini"]') : looper().querySelector('[data-draw="roll"]');
  const k = roll?.querySelector('.loop-barkey[data-bar="' + bars.from + '"]');
  if (!k || !k.getClientRects().length || !sameLoop(bars, trackOf(k), slotIn(k))) {  // or another pattern is shown now
    panel.hidden = true;
    return;
  }
  panel.hidden = false;
  const r = k.getBoundingClientRect(), base = looper().getBoundingClientRect();
  const w = panel.offsetWidth, h = panel.offsetHeight;
  const below = r.bottom + 6 + h <= innerHeight || r.top - 6 - h < 0;
  panel.style.left = clamp(r.left, 8, Math.max(8, innerWidth - w - 8)) - base.left + 'px';
  panel.style.top = (below ? r.bottom + 6 : r.top - 6 - h) - base.top + 'px';
}

function openPanel(node) {
  panelIn = node.closest('[data-draw]')?.dataset.draw || 'roll';
  barPanel().hidden = false;
  paintLoops();
  placePanel();
}

// The edits of bars go one after the other with the rest, each with the number of the loop it
// was made on, and of the loop where they go
function barsCommand(what, s, more = {}) {
  const l = loopAt(s.track), to = more.toTrack, { toSlot } = more;
  if (offline() || !l || notYet()) return Promise.resolve(null);
  if (!l.ready || (to !== undefined && !loopAt(to)?.ready)) {
    toast('The loops of this instrument are still being read. Try again in a moment');
    return Promise.resolve(null);
  }
  const body = { do: what, track: s.track, unit: unitOf(s.track), slot: s.slot, from: s.from, bars: s.count, ...more };
  if (to !== undefined) body.toUnit = unitOf(to);
  body.opened = songIs();
  const asked = inLine.then(async () => {
    if (forOtherSong(body.opened)) return null;
    body.changed = numberOf(s.track, s.slot);
    if (to !== undefined) body.toChanged = numberOf(to, toSlot);
    const reply = await send(s.track, '/api/loops', JSON.stringify(body), s.slot);
    if (reply) {
      reply.from = body.changed;  // the same number in the answer: nothing was changed
      stale(s.track, s.slot);
      if (to !== undefined && !sameLoop(s, to, toSlot)) {
        stale(to, toSlot);
        await numberNow(to, toSlot);  // the answer has only the number of the loop they came from
      }
    }
    return reply;
  });
  inLine = asked;
  return asked;
}

// The number a loop has on the board now, from the head of the loop. What comes after this in
// line names it, though the state that says it may not be here yet. It waits in line, so not long.
// Without it the next edit of that loop may be refused as changed meanwhile, which is said
async function numberNow(track, slot) {
  if (!loopAt(track)) return;
  try {
    const reply = await fetch('/api/loop?track=' + track + '&slot=' + slot, { signal: AbortSignal.timeout(NUMBER_MS) });
    if (!reply.ok) throw new Error();
    answered.set(loopId(track, slot), new DataView(await reply.arrayBuffer()).getUint32(0, true));
  } catch (e) {
    toast('The board did not say in time how the loop of ' + nameOf(track) + ' is now. If the next change there is refused, try it again');
  }
}

async function moveBars(to, copy) {
  const s = bars;
  if (!s || (!copy && sameLoop(s, to.track, to.slot) && to.bar === s.from)) return;
  if (!await barsCommand('moveBars', s, { toTrack: to.track, toSlot: to.slot, to: to.bar, copy })) return;
  bars = { track: to.track, slot: to.slot, from: to.bar, count: s.count, anchor: to.bar, period: s.period };
  showAllBarKeys();
  paintLoops();
}

async function sizeBars(by) {
  const s = bars;
  if (!s) return;
  const count = s.count + by;
  if (count < 1 || s.from + count > MOST_BARS) return;
  const period = Math.min(s.period, s.count);
  if (!await barsCommand('sizeBars', s, { was: s.count, bars: count, period })) return;
  if (bars === s) bars = { ...s, count, period: Math.min(period, count) };
  showAllBarKeys();
  paintLoops();
}

// Presses within a second are one step for undo
function nudgeBars(way) {
  const s = bars;
  if (!s) return;
  const what = [s.track, s.slot, s.from, s.count].join(), now = performance.now();
  const more = nudged.what === what && now - nudged.at < 1000;
  nudged = { what, at: now };
  barsCommand('nudgeBars', s, { by: way * barBy, more });
}

const copying = (e) => barCopy || e.altKey || e.ctrlKey || e.metaKey;
function dropTarget(e) {
  const k = document.elementFromPoint(e.clientX, e.clientY)?.closest?.('.loop-barkey');
  return k && looper().contains(k) && loopAt(trackOf(k)) ? { track: trackOf(k), slot: slotIn(k), bar: Number(k.dataset.bar) } : null;
}

// Where they would go: the key under the finger and those after it
function markDrop(to) {
  for (const k of $$('.loop-barkey.loop-drop', looper())) k.classList.remove('loop-drop');
  if (!to || !bars) return;
  for (const r of $$('[data-draw]', looper())) {
    if (!sameLoop(to, trackOf(r), slotIn(r))) continue;
    for (const k of r.querySelectorAll('.loop-barkey')) if (Number(k.dataset.bar) >= to.bar && Number(k.dataset.bar) < to.bar + bars.count) k.classList.add('loop-drop');
  }
}

function barDown(e) {
  const k = e.target.closest?.('.loop-barkey');
  if (!k || e.button > 0 || (grab && grab.id === e.pointerId)) return;
  const track = trackOf(k), slot = slotIn(k), bar = Number(k.dataset.bar);
  if (!loopAt(track) || !copyOf(track, slot)) return;
  letGo();  // one whose end never came, or a second finger: this one counts
  // A finger on a small picture may be scrolling the list: there it drags only after a long press.
  // A pen too, which the browser takes for a finger where it may scroll
  const scrolls = (e.pointerType === 'touch' || e.pointerType === 'pen') && !k.closest('.loop-one');
  if (!scrolls) {
    e.preventDefault();  // no text is selected, and the page does not scroll under the mouse
    capture(k, e.pointerId);
  }
  const mine = { track, slot, bar, x: e.clientX, y: e.clientY, id: e.pointerId, key: k, drag: false, long: false, ghost: null, scrolls };
  grab = mine;
  mine.timer = setTimeout(() => {
    if (grab !== mine || mine.drag) return;
    mine.long = true;
    if (scrolls) capture(k, mine.id);
    stretch = { track, slot, bar };
    pickBar(track, bar, bar, slot);
  }, LONG_MS);
}

function capture(k, id) {
  try {
    k.setPointerCapture(id);  // the finger may leave the key while it drags
  } catch (x) { /* a pointer that is not down, as in a test */ }
}

// Once a long press has taken a finger, the page does not scroll under it. On the list of the
// small pictures only, where such a press begins, so that touches elsewhere never wait for this
function holdStill(e) {
  if (grab && (grab.long || grab.drag) && grab.scrolls && e.cancelable) e.preventDefault();
}

// A press whose end never came, as a finger the browser lost: another pointer that goes down, or
// the page put away, ends it, so that it holds up no scrolling
function otherDown(e) {
  if (grab && e.pointerId !== grab.id) letGo();
}

function barMove(e) {
  const g = grab;
  if (!g || e.pointerId !== g.id) return;
  if (!g.drag && Math.hypot(e.clientX - g.x, e.clientY - g.y) < DRAG_PX) return;
  if (!g.drag && g.scrolls && !g.long) {  // a swipe over the list, which never edits a song
    letGo();
    return;
  }
  if (!g.drag) {
    clearTimeout(g.timer);
    g.drag = true;
    stretch = null;
    if (!picked(g.track, g.slot, g.bar)) pickBars(g.track, g.bar, g.bar, g.slot);
    if (!picked(g.track, g.slot, g.bar)) {  // its loop is gone
      letGo();
      return;
    }
    barPanel().hidden = true;
    g.ghost = el('div', { className: 'loop-ghost', 'aria-hidden': 'true' });
    looper().append(g.ghost);
  }
  if (!bars) {  // put away meanwhile, with Escape
    letGo();
    return;
  }
  const to = dropTarget(e);
  text(g.ghost, (copying(e) ? 'Copy ' : 'Move ') + barWords(bars).toLowerCase() + (to ? ' to bar ' + (to.bar + 1) + (to.track !== bars.track ? ' of ' + nameOf(to.track) : '') : ''));
  g.ghost.style.left = e.clientX + 14 + 'px';
  g.ghost.style.top = e.clientY + 14 + 'px';
  markDrop(to);
}

function barUp(e) {
  const g = grab;
  if (!g || e.pointerId !== g.id) return;
  grab = null;
  clearTimeout(g.timer);
  if (g.drag) {
    g.ghost?.remove();
    markDrop(null);
    const to = e.type === 'pointerup' && bars ? dropTarget(e) : null;
    if (to) moveBars(to, copying(e));
    return;
  }
  if (e.type !== 'pointerup' || g.long) return;  // the long press has picked it
  const from = sameLoop(stretch, g.track, g.slot) ? stretch.bar : e.shiftKey && sameLoop(bars, g.track, g.slot) ? bars.anchor : g.bar;
  stretch = null;
  pickBar(g.track, from, g.bar, g.slot);
  openPanel(g.key);
}

// Enter or Space on a bar key, with Shift too. A press of the mouse or a finger is done by then
function barClick(e) {
  const k = e.target.closest?.('.loop-barkey');
  if (!k) return;
  if (e.detail > 0) {
    toSteps();
    return;
  }
  const track = trackOf(k), slot = slotIn(k), bar = Number(k.dataset.bar);
  const there = pickBar(track, e.shiftKey && sameLoop(bars, track, slot) ? bars.anchor : bar, bar, slot);
  openPanel(k);
  if (bars) say(there ? 'The cursor is at bar ' + (barNow() + 1) + ', beat 1' : 'The steps stay at ' + nameOf(trackNow()) + ', pattern ' + (slotOf(trackNow()) + 1));
}

// The steps ------------------------------------------------------------------------------------

// The bars shown are a window over the loop. While it plays the window goes with it a bar at a
// time, with the bar that plays the last but one, so that the next one is in sight too. At the
// end of the loop it starts again at bar 1. By hand it moves a window at a time
let page = { first: 0, bars: 1 };
// The Tracker has Mute and Only over each column and in the line of the cursor. So the first ones say their column
const inHead = (n, track) => (n.closest('.trk-head') ? ', column ' + (track + 1) : '');
let rowLit = -1;

const lastFirst = (p) => Math.max(0, p.bars - page.bars);
const windowAt = (bar, p) => clamp(bar - Math.max(0, page.bars - 2), 0, lastFirst(p));
const inWindow = (bar) => bar >= page.first && bar < page.first + page.bars;
const chasing = () => follow && headOf(trackNow()) >= 0;  // the window goes with the loop
let chased = false;  // what chasing() was at the last frame

function turnPage(by) {
  const p = copyNow();
  if (!p || chasing()) return;
  page.first = clamp(page.first + by * page.bars, 0, lastFirst(p));
  cursor = { row: page.first * perBar() + (cursor.row % perBar()), field: cursor.field };
  anchor = null;
  keepInside(p);
  showSheet();  // the cursor is inside the new window, so showCursor alone would not draw it
  showCursor();
}

function valueText(e) {
  if (!e) return '\u00b7\u00b7\u00b7 \u00b7\u00b7';
  return (e.kind === CONTROL ? 'C' + String(e.a).padStart(2, '0') : VALUE_NAMES[e.kind]).padEnd(3) + ' ' + hex(valueOf(e));
}

// How many bars there is room for
function pageOf(p) {
  const room = boxOf('rows').clientWidth / ((p ? columnsOf(p) : 1) * 64 + 130);
  page.bars = room >= 4 ? 4 : room >= 2 ? 2 : 1;
}

function showSheet() {
  const p = copyNow();
  if (looper().hidden || view === 'tracker') return;
  if (!p) {  // they are being read, or there is no loop here
    pageOf(null);
    const all = shownAt(trackNow())?.bars;
    if (all) SHEET.show(null, page.first = clamp(page.first, 0, Math.max(0, all - page.bars)), page.bars, all);
    else {
      const had = SHEET.here();
      SHEET.clear();
      if (had) SHEET.place(true);
    }
    return;
  }
  pageOf(p);
  const head = follow ? headOf(trackNow()) : -1;
  if (head >= 0) page.first = windowAt(Math.min(Math.floor(head / barTicks()), p.bars - 1), p);
  else if (barNow() < page.first) page.first = barNow();
  else if (barNow() >= page.first + page.bars) page.first = barNow() - page.bars + 1;
  page.first = clamp(page.first, 0, lastFirst(p));
  SHEET.show(p, page.first, page.bars, p.bars);
  rowLit = -1;
  showWindow(p);
  showPager(p);
  showEditor();
}

// The same bars, marked on the roll above
function showWindow(p) {
  const last = Math.min(page.first + page.bars, p.bars);
  for (const r of $$('[data-draw="roll"]', looper())) {
    const band = r.querySelector('.loop-window');
    band.hidden = p.bars <= page.bars;
    band.dataset.from = page.first + 1;
    band.dataset.to = last;
    band.style.left = (page.first / p.bars) * 100 + '%';
    band.style.width = ((last - page.first) / p.bars) * 100 + '%';
  }
}

function showPager(p) {
  const pager = boxOf('pager');
  pager.hidden = p.bars <= page.bars;
  if (pager.hidden) return;
  const { key } = LOOK.editor;
  if (!pager.children.length) {
    pager.append(key('previousBars', 'Earlier bars', { show: 'previousBars' }), el('span', { className: 'loop-label' }), key('nextBars', 'Later bars', { show: 'nextBars' }), key('follow', 'Follow the loop', { show: 'follow' }));
  }
  const last = Math.min(page.first + page.bars, p.bars);
  text(pager.children[1], (last - page.first > 1 ? 'Bars ' + (page.first + 1) + ' to ' + last : 'Bar ' + last) + ' of ' + p.bars);
}

function showCursor(see = true) {
  if (view === 'tracker') {
    TRACKER.again();
    showEditor();
    return;
  }
  const p = copyNow();
  if (!p) return;
  if (!inWindow(barNow())) showSheet();
  else {
    SHEET.mark();
    SHEET.place(SHEET.here());
    showEditor();
  }
  for (const r of $$('[data-draw="roll"]', looper())) drawRoll(r, p);
  if (see) SHEET.at()?.scrollIntoView({ block: 'nearest' });
}

const SPOKEN = { slower: 'A beat a minute slower', faster: 'A beat a minute faster', lower: 'A semitone lower', higher: 'A semitone higher', softer: 'Less', louder: 'More', earlier: 'A little earlier', later: 'A little later', shorter: 'Shorter', longer: 'Longer', lessBars: 'A bar less', moreBars: 'A bar more', octaveDown: 'An octave lower', octaveUp: 'An octave higher',
  remove: 'Delete at the cursor', copyBar: 'Copy the bar', pasteBar: 'Paste the bar', arrCopy: 'Copy the block', arrDelete: 'Delete the block', arrCopyScene: 'Copy the scene', arrDeleteScene: 'Delete the scene' };

function nameKeys(box) {
  for (const k of $$('button[data-do]:not([aria-label])', box)) if (SPOKEN[k.dataset.do]) k.setAttribute('aria-label', SPOKEN[k.dataset.do]);
}

// The line for the cursor has other keys for a note, for a knob and for nothing
let editorFor = '';
function showEditor() {
  const p = copyNow();
  const all = targetsNow(p);
  const what = !p ? TRACKER.why() || 'waits' : all.length ? (all.some(isNote) ? 'notes' : 'value') : anchor ? 'nothing' : cursor.field === valueField(p) ? 'no value' : 'no note';
  if (what + view !== editorFor || !boxOf('editor').children.length) {
    editorFor = what + view;
    const { set, small, key, pick, show, value } = LOOK.editor;
    // The values are not live, they are others at each step of the cursor. What a key makes of one is told by sayValue()
    const sign = (label, what_, words) => { const k = key(what_, words); k.setAttribute('aria-label', label + ', ' + SPOKEN[what_].toLowerCase()); return k; };
    const row = (label, less, shown, more) => set(small(label), sign(label, less, '\u2212'), value(shown), sign(label, more, '+'));
    const box = boxOf('editor'), had = box.contains(document.activeElement) ? document.activeElement.dataset.do || '-' : '';
    const parts = {
      notes: () => [row('Note', 'lower', 'pitch', 'higher'), row('Velocity', 'softer', 'velocity', 'louder'), row('Time', 'earlier', 'time', 'later'), row('Length', 'shorter', 'length', 'longer'), key('remove', 'Delete')],
      value: () => [set(small('Knob'), pick('controller', 'Which knob')), row('Value', 'softer', 'value', 'louder'), row('Time', 'earlier', 'time', 'later'), key('remove', 'Delete')],
      nothing: () => [],
      'no note': () => [key('add', 'Put a note here')],
      'no value': () => [key('addValue', 'Put a knob value here')],
      // Only in the Tracker: nothing plays there, the block or the instrument is gone, or the notes are not here yet
      silent: () => [el('span', { className: 'loop-label' }, 'Nothing plays here.'), key('trkNew', 'New pattern here')],
      gone: () => [el('span', { className: 'loop-label' }, 'The block that was picked here is gone. Click a row to go on')],
      left: () => [el('span', { className: 'loop-label' }, 'The instrument that was picked here is gone. Click a row to go on')],
      waits: () => [el('span', { className: 'loop-label' }, 'These notes are being read')],
    }[what]();
    const where = el('h2', { data: { show: 'where' } });
    if (view === 'tracker') {
      boxOf('editor').replaceChildren(where, small('Keys', 'trk_keys'), show('trkAlso', 'span', 'loop-label trk-same'), ...parts, ...(p ? [row('Loop', 'lessBars', 'bars', 'moreBars')] : []),
        row('Octave', 'octaveDown', 'octave', 'octaveUp'), set(small('Edit step', 'trk_skip'), pick('trkSkip', 'Edit step')), TRACKER.keys(), ...earKeys());
    } else boxOf('editor').replaceChildren(
      where, el('div', { className: 'loop-keyshelp' }, small('Keys', 'loop_keys')), ...parts,
      row('Loop', 'lessBars', 'bars', 'moreBars'), set(key('twice', 'Double'), key('half', 'Halve', { show: 'half' })),
      set(small('Bar'), key('copyBar', 'Copy'), key('pasteBar', 'Paste')),
      row('Octave of the keys', 'octaveDown', 'octave', 'octaveUp'),
      set(small('Notes at once', 'loop_voices'), pick('voices', 'Notes at once')),
      set(small('Earlier', 'loop_early'), el('input', { type: 'text', inputMode: 'numeric', size: 4, 'aria-label': 'Milliseconds earlier', data: { do: 'early', show: 'early' } }), el('span', { className: 'loop-label' }, 'ms')), ...earKeys());
    nameKeys(box);
    if (had) {  // the key that was pressed, or the cell, as the focus must not fall to the page
      const same = box.querySelector('[data-do="' + had + '"]');
      if (same) same.focus();
      else toSteps();
    }
  }
  paintLoops();
}

// In every frame ----------------------------------------------------------------------------

const bandTick = () => (state.clock.running ? ((performance.now() - beatZero) / beatMs()) * TICKS : -1);

// Where a loop is, in ticks, or -1 while it does not play
function headOf(track, slot = slotOf(track)) {
  const l = loopAt(track);
  if (!l || slot !== l.slot || !state.clock.running || !['playing', 'over', 'recording', 'taken'].includes(l.state)) return -1;
  const at = bandTick() - l.origin;
  return at < 0 ? -1 : at % (l.bars * barTicks());
}

let wasAway = true;
function drawFrame() {
  requestAnimationFrame(drawFrame);
  const away = !state?.loops || looper().hidden;
  if (!away && wasAway) {  // opened just now
    size = '';
    showLoops();
  }
  wasAway = away;
  if (away) return;
  const now = innerWidth + ' ' + innerHeight + ' ' + devicePixelRatio;
  if (now !== size) {
    size = now;
    showAllLoops();
    showAllBarKeys();
  }
  const tick = bandTick(), at = Math.max(tick, 0), beat = Math.floor(at / TICKS), { beats } = state.clock;
  for (const n of $$('[data-show="counter"]', looper())) {
    const words = 'Bar ' + (Math.floor(beat / beats) % 999 + 1) + ', beat ' + (beat % beats + 1);
    if (n.getAttribute('aria-label') !== words) n.setAttribute('aria-label', words);
    text(n, String(Math.floor(beat / beats) % 999 + 1).padStart(3, '0') + '.' + (beat % beats + 1) + '.' + (Math.floor((at % TICKS) / 240) + 1));
  }
  for (const n of $$('[data-show="beats"]', looper())) [...n.children].forEach((lamp, i) => lamp.classList.toggle('on', tick >= 0 && i === beat % beats));
  sayLateName();
  if (view === 'tracker') {
    TRACKER.frame();
    return;
  }
  for (const r of $$('[data-draw]', looper())) {
    const track = trackOf(r), head = headOf(track, slotIn(r)), hand = r.lastElementChild;
    hand.hidden = head < 0;
    if (head >= 0) hand.style.transform = 'translateX(' + (head / (loopAt(track).bars * barTicks())) * r.clientWidth + 'px)';
  }
  for (const n of $$('[data-show="word"]', looper())) if (loopAt(trackOf(n))?.state === 'armed') text(n, wordOf(trackOf(n)));
  songView()?.frame();
  const p = copyNow();
  const head = headOf(trackNow());
  if (chasing() !== chased && p) {
    chased = !chased;
    if (!chased && !inWindow(barNow())) {
      if (!SHEET.here() || (cameBack?.row === cursor.row && cameBack.field === cursor.field)) {
        cursor = { row: page.first * perBar() + (cursor.row % perBar()), field: cursor.field };
        anchor = null;
        keepInside(p);
      }  // with the focus in it the cell stays, and the page goes back to it
      showSheet();
    }
    showPager(p);
    paintLoops();  // its keys go on and off with that
  }
  const row = head < 0 || !p ? -1 : Math.floor(head / step);
  if (row === rowLit) return;
  if (follow && row >= 0 && row < rowsOf(p) && windowAt(Math.floor(row / perBar()), p) !== page.first) showSheet();
  for (const n of $$('.loop-row.playing', boxOf('rows'))) n.classList.remove('playing');
  boxOf('rows').querySelector('[data-row="' + row + '"]')?.classList.add('playing');
  rowLit = row;
}

// Keys of the computer, and the mouse ----------------------------------------------------------

const LOW_KEYS = ['KeyZ', 'KeyS', 'KeyX', 'KeyD', 'KeyC', 'KeyV', 'KeyG', 'KeyB', 'KeyH', 'KeyN', 'KeyJ', 'KeyM'];
const HIGH_KEYS = ['KeyQ', 'Digit2', 'KeyW', 'Digit3', 'KeyE', 'KeyR', 'Digit5', 'KeyT', 'Digit6', 'KeyY', 'Digit7', 'KeyU', 'KeyI', 'Digit9', 'KeyO', 'Digit0', 'KeyP'];

function selectAll() {
  const p = copyNow();
  if (!p) return;
  moveTo({ row: 0, field: 0 });
  sized = { rows: rowsOf(p), columns: valueField(p) + 1 };  // that is said below, and not by the cell too
  moveTo({ row: rowsOf(p) - 1, field: valueField(p) }, true);
  say((amountOf(targetsNow()) || 'Nothing') + ' selected, ' + sizeOf(rowsOf(p)));
}

// With Ctrl, with Alt, and alone. Those in ONCE do nothing while the key is held down
const CTRL = {
  ArrowUp: (e) => movePitch(e.shiftKey ? 12 : 1), ArrowDown: (e) => movePitch(e.shiftKey ? -12 : -1), ArrowRight: () => moveLength(1), ArrowLeft: () => moveLength(-1),
  Home: (e) => moveTo({ row: cursor.row, field: 0 }, e.shiftKey), End: (e) => moveTo({ row: cursor.row, field: 1e6 }, e.shiftKey),
  z: (e) => (e.shiftKey ? DO.redo : DO.undo)(), y: () => DO.redo(), F9: () => DO.retry(trackNow()), k: () => DO.quantise(), c: () => copySelected(), x: () => { if (!notYet() && copySelected(selection(), 'cut')) removeNotes(true); }, v: () => paste(), a: selectAll,
};
const ALT = { ArrowUp: () => moveRows(-1), ArrowDown: () => moveRows(1), ArrowLeft: () => moveTime(-10), ArrowRight: () => moveTime(10) };
const ALONE = {
  ArrowUp: (e) => moveBy(-1, 0, e.shiftKey), ArrowDown: (e) => moveBy(1, 0, e.shiftKey), ArrowLeft: (e) => moveBy(0, -1, e.shiftKey), ArrowRight: (e) => moveBy(0, 1, e.shiftKey),
  PageUp: (e) => (e.shiftKey ? selectBar(-1) : moveBy(-perBar(), 0)), PageDown: (e) => (e.shiftKey ? selectBar(1) : moveBy(perBar(), 0)),
  Home: (e) => moveTo({ row: 0, field: cursor.field }, e.shiftKey), End: (e) => moveTo({ row: 1e6, field: cursor.field }, e.shiftKey),
  Delete: () => removeNotes(), Backspace: () => removeNotes(), '-': () => sayOctave(DO.octaveDown), '=': () => sayOctave(DO.octaveUp),
  Escape: () => {
    const had = barPanel().contains(document.activeElement);
    if (anchor) say('Nothing is selected');
    picking = false;
    anchor = null;
    if (bars) dropBars();
    showCursor();  // not moveTo(), which may turn Follow off while it plays
    if (had) toSteps();  // the panel with the focus is gone
  },
  ' ': () => runOrStop(),
  // The key for it may be far from the steps, so what it did is said. What a take has become is told by heardTakes()
  Enter: () => {
    const track = trackNow(), begins = ['stopped', 'empty'].includes(loopAt(track).state), takes_ = isOn.record(loopAt(track)), words = begins ? '' : stopWords(track);
    Promise.resolve(begins ? play(track) : DO.stop(track)).then((reply) => {
      if (reply && !takes_) say(words || nameOf(track) + (state.clock.running ? ' plays' : ' waits for the band'));
    });
  },
  F9: (e) => (e.shiftKey ? DO.lead : DO.record)(trackNow()),
  F10: () => { if (!['empty', 'recording'].includes(loopAt(trackNow()).state)) DO.main(trackNow()); },
  F11: () => { const track = trackNow(), on = loopAt(track).mute; DO.mute(track)?.then((reply) => { if (reply) say(nameOf(track) + (on ? ' is heard again' : ' is muted')); }); },
};
const sayOctave = (go) => { go(); say('Octave ' + octave); };
// In the Tracker the cell says the name, as the cursor goes there
for (let n = 1; n <= 8; n++) ALONE['F' + n] = () => {
  if (!unitAt(n)) return;
  DO.choose(n - 1);
  if (view !== 'tracker' || !inSteps()) say(nameOf(n - 1));
};
const ONCE = [' ', 'Enter', 'k', 'c', 'x', 'v', 'a', 'F9', 'F10', 'F11'];

// The keys that write or take away by themselves. Under Assistance somebody may have them only in the steps
const writes = (e) => !e.ctrlKey && !e.altKey && !e.metaKey && ((e.key.length === 1 && e.key !== ' ') || ['Delete', 'Backspace', 'Insert', 'Dead'].includes(e.key));

// A key that types a note, a velocity or a value
const isTyping = (e) => !e.altKey && !e.ctrlKey && !e.metaKey && !e.repeat && (LOW_KEYS.includes(e.code) || HIGH_KEYS.includes(e.code) || /^[0-9a-f]$/i.test(e.key));
const STILL_READ = 'These notes are still being read. Try again in a moment';

// True if the key was for the loops
function loopKey(e) {
  const name = e.key.length === 1 ? e.key.toLowerCase() : e.key;
  const command = e.ctrlKey || e.metaKey;
  const run = (command && e.altKey ? {} : command ? CTRL : e.altKey ? ALT : ALONE)[name];
  if (run && !loopAt(trackNow()) && name !== ' ') return true;  // the board has no loop for it yet
  if (run) {
    repeating = e.repeat;  // a held key is one step for undo, however often it comes
    if (!e.repeat || !ONCE.includes(name)) run(e);
    repeating = false;
    return true;
  }
  const p = copyNow();
  if (command || e.altKey || !p) return false;
  if (cursor.field % 2 || cursor.field === valueField(p)) {  // a number
    if (!/^[0-9a-f]$/.test(name)) return false;
    if (!e.repeat) typeDigit(parseInt(name, 16));
    return true;
  }
  const low = LOW_KEYS.indexOf(e.code), high = HIGH_KEYS.indexOf(e.code);
  if (low < 0 && high < 0) return false;
  if (!e.repeat) putNote(12 * (octave + 1) + (low >= 0 ? low : 12 + high), e.shiftKey);
  return true;
}

// A finger can select too: with Select, or by dragging with the mouse
let dragging = false;
function cellAt(e) {
  const cell = (e.type === 'pointerdown' ? e.target : document.elementFromPoint(e.clientX, e.clientY))?.closest?.('[data-field]');
  return cell && boxOf('rows').contains(cell) ? { row: Number(cell.closest('.loop-row').dataset.row), field: Number(cell.dataset.field) } : null;
}

const toSteps = () => (view === 'tracker' ? TRACKER.focus() : SHEET.place(true));

// Escape in a control around the steps, in the top of the page or with the focus nowhere goes back to the
// cursor. A field gets back what was in it. Not from what lies over the page or asks something, which
// closes itself, and not from a list that is open. In the Tracker what is selected stays. In the other
// views Escape on a key ends that first, as it always did, and the bars that are picked
let fieldWas = null;  // { node, value } when it got the focus
// With the focus nowhere nothing scrolls, and the bars that are shown stay when the band stops: this is where the
// cursor was then. It is as if the focus was still nowhere, until the cursor moves or the focus leaves the steps
let cameBack = null;
const isNow = (n, what) => { try { return n.matches(what); } catch (e) { return false; } };  // older browsers do not know them all
const isOpenList = (n) => isNow(n, 'select:open');
// What lies over the page: a question, the skins, the window of a knob, a guide or a list of them. While it
// does no key is for the song behind it. Seen when the key goes down, since the same key may close it. The
// sheet of the songs is looked at apart, as the steps can have the focus beside it
let covered = false;
// With the focus nowhere the browser scrolls what the mouse was pressed in last. What is open itself
// may scroll. Alt with Arrow down is a page down for the browser, with the other two it goes back and forth
let pressedIn = null;
function scrollsBehind(e) {
  const from = e.target === document.body ? pressedIn : e.target;
  return /^(Page|Arrow|Home$|End$)/.test(e.key) && !(e.altKey && /Left|Right/.test(e.key)) && !from?.closest?.('input, select, textarea, dialog, #guide-card, #mapper, [popover], .loop-offer');
}
const isCovered = () => !!document.querySelector('dialog[open]:not(.loop-shelf), #guide-card:not([hidden])') || !$('mapper').hidden || $$('[popover]').some((n) => isNow(n, ':popover-open'));
function backToRows(e) {
  const n = e.target === document.body ? e.target : e.target.closest?.('button, input, select, a, [role="gridcell"], [role="option"], .trk-side');
  if (!n || e.defaultPrevented || !(n === document.body || n.closest('header.top') || looper().contains(n)) || n.closest('.loop-shelf, .loop-offer, .loop-barpanel, .loop-sheet, .trk-body') || isOpenList(n)) return false;
  if ((view !== 'tracker' || !looper().contains(n)) && (anchor || bars || picking) && !n.matches('input, select')) return false;
  if (n === fieldWas?.node) n.value = fieldWas.value;
  const nowhere = n === document.body;
  if (view === 'tracker' && !nowhere) TRACKER.back();
  else toSteps();
  if (nowhere) cameBack = { ...cursor };
  return true;
}

function buildLoops() {
  const all = looper();
  all.append(...LOOK.page());
  all.dataset.view = view;  // the styles go by it, also before the board has told anything
  ARRANGE.build();
  TRACKER.build();
  SHEET.build();
  addEventListener('keydown', (e) => { covered = isCovered() || isOpenList(e.target); }, true);  // before all others
  addEventListener('pointerdown', (e) => { pressedIn = e.target; }, true);
  guardSong();
  for (const b of $$('.info', all)) dress(b);
  nameKeys(all);
  const run = (e) => {
    const node = e.target.closest('[data-do]');
    if (!node || node.disabled || !state?.loops) return;
    if (!loopAt(trackOf(node)) && !FREE.has(node.dataset.do)) return;
    const field = node.matches('select, input');
    if (field !== (e.type === 'change') || node.dataset.do === 'tap') return;
    const value = node.matches('button') && [node.nextElementSibling, node.previousElementSibling].find((n) => n?.matches('.loop-value'));
    if (value && !(anchor && OF_SELECTION.includes(value.dataset.show))) tellOf(value);  // see edited()
    DO[node.dataset.do](trackOf(node), node);
    // Who picks an instrument or a pattern with the mouse or a finger goes on in the steps. Any other
    // key, and a list, keeps the focus
    if (e.detail > 0 && ['choose', 'pattern'].includes(node.dataset.do)) toSteps();
  };
  // The second of two quick presses is not for what has moved there after the first, and on a key of
  // the sheet it is none at all. That goes for the sheet, the lines and the box that belong to it and
  // what lay under the key. All else counts, Record too. The focus stays where the first one has put
  // it. A press from the keyboard has a detail of 0
  const second = (e) => {
    if (!e.detail || e.target.closest('input, select')) return;
    const sheet = e.target.closest('.loop-shelf, .loop-recover, .loop-offer'), key = sheet && e.target.closest('button');
    const there = under && e.clientX >= under.left && e.clientX < under.right && e.clientY >= under.top && e.clientY < under.bottom;
    if (!(performance.now() < calm && (sheet || there)) && !(key && !key.closest('.loop-offer') && e.detail > 1)) {
      if (key && e.type === 'click') {
        under = key.getBoundingClientRect();
        stir();
      }
      return;
    }
    e.preventDefault();
    if (e.type === 'click') e.stopPropagation();
  };
  all.addEventListener('mousedown', second, true);
  all.addEventListener('click', second, true);
  all.addEventListener('click', run);
  all.addEventListener('change', run);
  // Not every browser gives the focus to a key that is pressed, and a question goes back to it
  boxOf('shelf').addEventListener('click', (e) => e.target.closest('button')?.focus({ preventScroll: true }), true);
  // Enter in a name answers yes
  boxOf('shelf').addEventListener('keydown', (e) => {
    if (e.key === 'Enter' && e.repeat) e.preventDefault();  // held, it would press what gets the focus next
    else if (e.key === 'Enter' && e.target.matches('.loop-ask input')) {
      e.preventDefault();
      answer(0);
    }
  });
  holdFocus(() => (shelfOpen ? boxOf('shelf').querySelector('.loop-ask') || boxOf('shelf') : null),
    () => { if (question) answer(question.keys.length - 1); else openShelf(false); }, () => !!question);
  // On the way down, or the time between two taps would depend on how long the finger stays
  for (const tap of $$('[data-do="tap"]', all)) {
    tap.addEventListener('pointerdown', (e) => { if (e.button === 0) DO.tap(); });
    tap.addEventListener('keydown', (e) => { if (!e.repeat && (e.key === 'Enter' || e.key === ' ')) DO.tap(); });
  }
  boxOf('rows').addEventListener('pointerdown', (e) => {
    const to = cellAt(e);
    if (!to) return;
    SHEET.place(true);
    if (picking && !anchor) {  // the first touch is where it begins
      moveTo(to);
      anchor = { ...cursor };
      showCursor();
    } else moveTo(to, e.shiftKey || picking);
    dragging = e.pointerType === 'mouse' && e.button === 0;
  });
  boxOf('rows').addEventListener('pointermove', (e) => {
    if (!dragging || !(e.buttons & 1)) return;
    const to = cellAt(e);
    if (to && (to.row !== cursor.row || to.field !== cursor.field)) moveTo(to, true);
  });
  addEventListener('pointerup', () => { dragging = false; });
  for (const roll of $$('[data-draw="roll"]', all)) {
    roll.addEventListener('pointerdown', (e) => clickRoll(roll, e));
    roll.addEventListener('click', (e) => { if (!e.target.closest('.loop-barkey')) toSteps(); });
  }
  all.addEventListener('pointerdown', barDown);
  // On the window, as a finger may be let go anywhere, also where a key it held is gone
  addEventListener('pointermove', barMove);
  addEventListener('pointerup', barUp);
  addEventListener('pointercancel', barUp);
  addEventListener('pointerdown', otherDown, true);
  addEventListener('resize', roomForShelf);
  addEventListener('scroll', roomForShelf, { passive: true });
  addEventListener('blur', letGo);
  document.addEventListener('visibilitychange', letGo);
  boxOf('list').addEventListener('touchmove', holdStill, { passive: false });
  all.addEventListener('click', barClick);
  // The help that shows by itself while the focus is on its i says nothing, so Escape is not only for that
  addEventListener('keydown', (e) => { if (e.key === 'Escape' && !helpKept && e.target === helpOpen && all.contains(helpOpen) && !helpOpen.closest('.loop-shelf, .loop-barpanel')) hideHelp(); }, true);
  addEventListener('keydown', (e) => {
    if (all.hidden || !state?.loops) return;
    if (covered || (shelfOpen && !inSteps()) || e.target.closest?.('.loop-offer')) {
      if (e.key === 'Escape' && shelfOpen && !covered) openShelf(false);
      // Those that the browser would take now, to load the page anew or to scroll what is behind
      if (/^F([1-9]|1[01])$/.test(e.key) || (e.key === ' ' && !e.target.closest?.('button, a, input, select')) || scrollsBehind(e)) e.preventDefault();
      return;
    }
    if (e.key === 'Escape' && (shelfOpen || ARRANGE.drags())) {  // one thing at a time
      e.preventDefault();
      if (shelfOpen) openShelf(false);
      else ARRANGE.drop();
      return;
    }
    if (e.key === 'Escape' && backToRows(e)) {
      e.preventDefault();
      return;
    }
    if (e.target.closest?.('input, select') && !/^F\d+$/.test(e.key)) return;
    if (e.target.closest?.('button, a') && (e.key === ' ' || e.key === 'Enter')) return;
    if (assist('steps') === 'steps' && writes(e) && !e.target.closest?.('.loop-sheet, .trk-body')) return;
    if ((view === 'tracker' ? TRACKER : SHEET).key(e)) e.preventDefault();
  });
  all.addEventListener('focusin', (e) => { fieldWas = e.target.matches('input[type="text"]') ? { node: e.target, value: e.target.value } : null; });
  requestAnimationFrame(drawFrame);
  CLICK.start(clickOf);
}
