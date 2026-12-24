/*
 * main.js
 * Description: the page of the main board: the clock, the instruments, the knobs that stay put, settings.
 *              The Looper is in loops.js
 * Status: complete for live playing and loops, without the tracker
 * Required: index.html, help.js, base.js (cut out of web/app.js by tools/web_parts.py), the
 *           HTTP and WebSocket interface in main_board/web_band.inc
 *
 * Names of units, settings, tunes and keyboards come from outside. They are only ever put on
 * the page with textContent, never as HTML.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

// What base.js wants to know ----------------------------------------------

const US = { name: 'QuantumBand', keeps: 'Instruments, knobs and settings stay.', start: 'Open the band', hotspotStays: true, looks: false };
const heldKeys = new Map();  // this page has no keys to play
const tab = 'knobs';

let state = null;    // last state message
let targets = [];    // what a knob can do here, from the firmware
let midi = null;     // the knobs that stay put, from /api/midi
const lists = new Map();  // by the id of a unit: the settings it has told, { serial, rows }

const units = () => state.band.units;
const unitAt = (place) => state?.band.units.find((u) => u.place === place);
const unitName = (place) => unitAt(place)?.name || 'Instrument ' + place;
const ownerOf = (m) => units().find((u) => u.id === m.unit);  // whose knob it is, if that one is in the band
const ownerName = (m) => ownerOf(m)?.name
  || (state.band.known.find((k) => k.id === m.unit)?.name || 'Instrument ' + m.unit.slice(-4)) + ', not in the band';
const band = (what, more = {}) => act('/api/band', { do: what, ...more });
// With its id, so that nothing reaches another unit that has its place by now
const tell = (u, what, more = {}) => band(what, { place: u.place, id: u.id, ...more });
const clock = (what, more = {}) => act('/api/clock', { do: what, ...more });

// The numbers that mean the same on every unit, see common/band_protocol.h
const VOLUME = 1;
const MUTE = 2;
const VOICES = [3, 4, 5];
const SHARES = 6;  // the band uses the keyboard plugged into the instrument, docs/band-protocol.md
const FULL = 16383;

// Messages from the board ---------------------------------------------------

function onText(message) {
  if (message.type !== 'state') return;
  const all = reload;
  const before = state;
  state = message;
  cameAt = performance.now();
  reload = false;
  if (!plugged() || before?.usb.name !== state.usb.name) lastIn.clear();
  if (all) lists.clear();
  showState();
  if (all || before.midi.serial !== state.midi.serial) loadMidi();
  if (all || before.setups?.serial !== state.setups?.serial) loadSetups();
}

function onBinary(data) {
  if (data[0] === 3) {
    for (let i = 1; i + 3 < data.length; i += 4) received(data[i + 1], data[i + 2], data[i + 3]);
  } else if (data[0] === 4) {  // a bit for each unit that has started a note
    for (const card of $('units').children) if (data[1] >> (card.dataset.place - 1) & 1) flash(card);
  }
}

async function loadMidi() {
  try {
    midi = await request('/api/midi');
  } catch (e) {
    return;
  }
  knobsShown = '';
  showMarks();
  followMapper();
}

// The settings a unit has told the board about. Asked for when its card shows them or a knob
// is mapped to one.
const asking = new Set();
async function loadSettings(u) {
  if (!u.settings || lists.get(u.id)?.serial === u.settings || asking.has(u.id)) return;
  asking.add(u.id);
  try {
    const list = await request('/api/unit?place=' + u.place);
    lists.set(list.id, { serial: list.serial, rows: list.rows });  // whoever is there by now
    drawSettings(u.place);
    knobsShown = '';
    showMarks();
  } catch (e) { /* the next state message tries again */ }
  asking.delete(u.id);
}

function showState() {
  showClock();
  showUnits();
  showDevices();
  showLoops();
  showFound();
  showNear();
  showConnections();
  showMarks();
  followMapper();
  showWifi();
  showSetup();
  showStats();
  wifiNews();
  lightFader.show(state.settings.light);
  SKIN.band(state.settings.skin);
  showFirmware(state.system);
}

function showConnections() {
  const here = units().filter((u) => u.here).length;
  const all = units().length;
  const keyboard = state.usb.state === 'ready', lost = !$('offline').hidden;
  for (const [id, on, words] of [
    ['lamp-units', here > 0, lost ? 'Instruments' : !all ? 'No instruments' : (here === all ? here : here + ' of ' + all) + (all === 1 ? ' instrument' : ' instruments')],
    ['lamp-midi', keyboard, keyboard || lost ? 'Keyboard' : 'No keyboard'],
  ]) {
    const more = lost ? UNKNOWN : id === 'lamp-midi' && on ? ' connected' : '';  // the lamp says that to the eye
    $(id).classList.toggle('on', on && !lost);
    if ($(id).textContent !== words + more) $(id).replaceChildren(words, ...(more ? [el('span', { className: 'sr' }, more)] : []));
  }
  const problem = {
    empty: 'No keyboard connected. Plug a USB MIDI keyboard into the main board', other: 'What is plugged in is not a MIDI keyboard',
    retrying: state.usb.name + ' does not answer, trying again', stuck: state.usb.name + ' has stopped. Unplug it and plug it in again',
    failed: 'The USB port did not start. Unplug the board and plug it in again',
  }[state.usb.state];
  text($('knob-from').querySelector('b'), problem || state.usb.name);
  $('knob-from').querySelector('.lamp').classList.toggle('bad', !keyboard);
}

// The clock -------------------------------------------------------------------

let beatZero = 0;  // when beat 0 was, on the clock of this browser
let ticking = '';
let beatShown = '';
let tempoFader;

const beatMs = () => 6e6 / state.clock.tempo;

function showClock() {
  const c = state.clock;
  const zero = performance.now() - c.ms - c.beat * beatMs();
  // A message can be late, the beat is not. So small differences are left alone
  const kind = [c.running, c.tempo].join(' ');
  if (kind !== ticking || Math.abs(zero - beatZero) > 60) beatZero = zero;
  ticking = kind;
  $('run').classList.toggle('lit', c.running);
  $('run').setAttribute('aria-pressed', c.running);
  setOff($('halt'), !c.running);
  tempoFader.show(Math.round(c.tempo / 100));
  if (document.activeElement !== $('tempo-type')) $('tempo-type').value = (c.tempo / 100).toFixed(c.tempo % 100 ? 2 : 0);
  $('beats-in-bar').value = c.beats;
  setOff($('beats-in-bar'), c.running);
  if ($('beats').children.length !== c.beats) $('beats').replaceChildren(...Array.from({ length: c.beats }, () => el('li')));
  drawBeat();
}

function drawBeat() {
  if (!state) return;
  const c = state.clock;
  const beat = c.running ? Math.floor((performance.now() - beatZero) / beatMs()) : 0;
  const at = Math.max(beat, 0);
  const on = c.running && beat >= 0;
  const bar = Math.floor(at / c.beats) + 1;
  const inBar = (at % c.beats) + 1;
  const key = [on, bar, inBar, c.beats].join(' ');
  if (key === beatShown) return;
  beatShown = key;
  const digits = String(bar % 1000).padStart(3, '0') + (inBar % 10);
  $$('#counter span').forEach((drum, i) => text(drum, digits[i]));
  $('counter').setAttribute('aria-label', 'Bar ' + bar + ', beat ' + inBar);
  [...$('beats').children].forEach((lamp, i) => lamp.classList.toggle('now', on && i === inBar - 1));
}

function typedTempo() {
  const value = Number($('tempo-type').value.trim().replace(',', '.'));
  if (value >= 30 && value <= 300) clock('tempo', { tempo: Math.round(value * 100) });
  else {
    toast('Enter a tempo from 30 to 300 beats a minute', true);
    $('tempo-type').value = state.clock.tempo / 100;
  }
}

function buildClock() {
  let due = 0;
  let last = 0;
  const send = (tempo) => {  // a slider sends faster than the board wants to hear
    last = tempo;
    due = due || setTimeout(() => { due = 0; clock('tempo', { tempo: last }); }, 60);
  };
  tempoFader = fader($('tempo-fader'), { label: 'Tempo', name: 'tempo', id: 'tempo', min: 30, max: 300, show: (v) => v + ' a minute', send: (v) => send(v * 100) });
  $('run').addEventListener('click', () => clock('run'));
  $('halt').addEventListener('click', () => clock('stop'));
  // On the way down, or the time between two taps would depend on how long the finger stays
  $('tap').addEventListener('pointerdown', (e) => { if (e.button === 0) clock('tap'); });
  $('tap').addEventListener('keydown', (e) => { if (!e.repeat && (e.key === 'Enter' || e.key === ' ')) clock('tap'); });
  const step = (by) => clock('tempo', { tempo: clamp(Math.round(state.clock.tempo / 100) + by, 30, 300) * 100 });
  $('slower').addEventListener('click', () => step(-1));
  $('faster').addEventListener('click', () => step(1));
  $('tempo-type').addEventListener('change', typedTempo);
  $('beats-in-bar').append(...Array.from({ length: 9 }, (_, i) => el('option', { value: i + 1 }, String(i + 1))));
  $('beats-in-bar').addEventListener('change', () => clock('beats', { beats: Number($('beats-in-bar').value) }));
  const frame = () => { drawBeat(); requestAnimationFrame(frame); };
  requestAnimationFrame(frame);
}

// Instruments -------------------------------------------------------------------

const KINDS = { sid: 'SID', sampler: 'Drums', synth: 'Synth', gear: 'MIDI bridge', other: 'Instrument' };
const NAME_BYTES = 23;
const KNOB_PAGE = '#midi';  // where an instrument shows what the knobs of a keyboard do
// How an instrument is, and what comes next. Here it says who plays it instead
const STATES = {
  here: ['in the band', ''],
  joining: ['joining', 'This takes a few seconds'],
  away: ['lost, looking for it', 'It comes back by itself when it is on and near'],
  late: ['it did not come', 'Is it still on? Bring it closer and try again'],
  elsewhere: ['plays in another band', 'Remove it here, or add it again when it is free'],
};
const PLAYERS = { here: 'You, from here', keyboard: 'Its own keyboard', page: 'Its own page', tune: 'A tune', demo: 'The demo' };
const cards = new Map();  // by place: the parts of the card that change
const unfolded = new Set();  // ids of the units whose settings are shown
let unitsShown = '';

// A slider sends faster than the radio should
const moved = new Map();
let movedTimer = 0;

function setValue(u, number, value) {
  moved.set(u.id + ' ' + number, { u, number, value });
  movedTimer = movedTimer || setTimeout(() => {
    movedTimer = 0;
    const all = [...moved.values()];
    moved.clear();
    for (const one of all) tell(one.u, 'set', { number: one.number, value: one.value });
  }, 50);
}

function flash(card) {
  const lamp = card.querySelector('.notes');
  lamp.classList.add('on');
  clearTimeout(lamp.timer);
  lamp.timer = setTimeout(() => lamp.classList.remove('on'), 130);
}

// A button that shows whether a setting with two values is on
function switchKey(u, number, className, label) {
  const key = el('button', { className: 'key ' + className, data: { map: 'setting ' + u.place + ' ' + number } }, label);
  key.addEventListener('click', () => tell(u, 'set', { number, value: key.getAttribute('aria-pressed') === 'true' ? 0 : 1 }));
  return key;
}

function buildCard({ place, id }) {
  const u = { place, id };
  const c = { u, rows: new Map() };
  c.pick = el('button', { className: 'key number', data: { map: 'unit ' + place }, onclick: () => turnTo('choose', { place }) }, el('b', {}, String(place)), el('span'));
  c.name = el('input', { type: 'text', className: 'name', 'aria-label': 'Name of instrument ' + place, autocomplete: 'off', spellcheck: false });
  c.name.addEventListener('input', () => { c.name.value = fitted(c.name.value); });
  const rename = () => {
    const now = unitAt(place);
    if (now?.id !== id || c.name.value === now.name) return;
    c.renamed = [c.name.value, now.name];
    tell(u, 'rename', { name: c.name.value });  // empty: by its kind again
  };
  c.name.addEventListener('keydown', (e) => {
    if (e.key !== 'Escape' && e.key !== 'Enter') return;
    if (e.key === 'Escape') c.name.value = unitName(place);
    e.preventDefault();  // or Enter would press the key that has the focus now
    goTo(usable(c.pick) ? c.pick : c.card);  // leaves the field, which sends the name and closes the keyboard of a tablet
  });
  c.name.addEventListener('blur', rename);
  c.always = el('input', { type: 'checkbox', onchange: () => tell(u, 'always', { on: c.always.checked }) });
  c.shares = el('input', { type: 'checkbox', onchange: () => tell(u, 'set', { number: SHARES, value: c.shares.checked ? 1 : 0 }) });
  c.about = el('p', { className: 'quiet' });
  c.who = el('p', { className: 'who' });
  c.play = el('button', { className: 'key', data: { map: 'tune ' + place }, onclick: () => askTune(u, { what: 'toggle' }) }, icon('play'));
  c.halt = el('button', { className: 'key', data: { map: 'tunestop ' + place }, onclick: () => askTune(u, { what: 'stop' }) }, icon('stop'));
  c.title = el('button', { className: 'tune-name', onclick: () => {
    tuneLists.delete(id);
    c.near = null;
    const opens = !showsTunes.delete(id);
    if (opens) showsTunes.add(id);
    showUnits();
    if (opens) goTo(cards.get(place).tunes.querySelector('h3'));  // the list is at the end of the card
  } });
  c.time = el('span', { className: 'time' });
  c.progress = el('i');
  c.voices = VOICES.map((number, i) => {
    const key = switchKey(u, number, 'voice', String(i + 1));
    key.style.setProperty('--c', 'var(--v' + (i + 1) + ')');
    return key;
  });
  c.voiceBox = el('div', { className: 'pair voices', role: 'group', 'aria-label': 'Voices of the tune' }, named('Voices', 'voices'), ...c.voices);
  const song = (by) => {
    const t = unitAt(place)?.tune;
    if (t) askTune(u, { what: 'play', tune: t.id, song: clamp(t.song + by, 1, t.songs) });
  };
  c.songBack = el('button', { className: 'key', onclick: () => song(-1) }, icon('prev'));
  c.songOn = el('button', { className: 'key', onclick: () => song(1) }, icon('next'));
  c.songBox = el('div', { className: 'pair songs' }, c.songBack, c.song = el('span'), c.songOn);
  c.tune = el('div', { className: 'tune-box' },
    el('div', { className: 'pair' }, c.play, c.halt, el('div', { className: 'track' }, el('p', {}, c.title, c.time), el('div', { className: 'raster', 'aria-hidden': 'true' }, c.progress))),
    el('div', { className: 'pair under' }, c.voiceBox, c.songBox));
  c.tunes = el('div', { className: 'unit-tunes', hidden: true });
  c.volumeBox = el('div', { className: 'field', data: { map: 'setting ' + place + ' ' + VOLUME } });
  c.mute = switchKey(u, MUTE, 'mute-key', 'Mute');
  c.page = el('a', { className: 'key', target: '_blank', rel: 'noopener' }, 'Open its page');
  c.knobs = el('a', {}, 'Set up its knobs');
  c.more = el('button', { className: 'key', onclick: () => { if (!unfolded.delete(id)) unfolded.add(id); showUnits(); } }, 'Settings');
  c.again = el('button', { className: 'key strong', onclick: () => band('add', { id }) }, 'Try again');
  c.remove = el('button', { className: 'key', onclick: () => remove(u) }, 'Remove from the band');
  c.settings = el('div', { className: 'unit-settings', hidden: true });
  // A group with the name of the instrument, or every card has the same Volume, Mute and Settings
  c.card = el('li', { className: 'unit', data: { place, key: id } }, c.group = el('div', { className: 'unit-group', role: 'group' },
    c.head = el('h3', { className: 'sr' }), c.pick, el('div', { className: 'who-box' }, el('div', { className: 'named' }, el('i', { className: 'notes', 'aria-hidden': 'true' }), c.name), c.about, c.who,
      c.knobLine = el('p', { className: 'quiet' }, c.knobs, ' on its own page'),
      named(el('label', { className: 'check always' }, c.always, el('span', {}, 'Always connect this instrument')), 'always'),
      c.sharesBox = named(el('label', { className: 'check shares' }, c.shares, el('span', {}, 'The band uses the keyboard plugged into it')), 'shares')),
    c.tune, el('div', { className: 'level-box' }, c.volumeBox, c.mute), el('div', { className: 'links' }, c.again, c.page, c.more, c.remove), c.tunes, c.settings));
  return c;
}

// As much of a text as the board can keep
function fitted(name) {
  const letters = [...name];
  while (new TextEncoder().encode(letters.join('')).length > NAME_BYTES) letters.pop();
  return letters.join('');
}

async function remove(u) {
  const is = unitAt(u.place)?.is;
  const then = is === 'elsewhere' ? 'It stays in the other band. This only clears its place here.'
    : is === 'here' ? 'It then plays on its own, and shows up under Instruments nearby again.'
      : 'As soon as it is on and near, it plays on its own and shows up under Instruments nearby again.';
  if (await ask('Remove ' + unitName(u.place) + ' from the band?', { message: then + ' This board forgets its name and place. Its knobs stay, and work again when you add it.', yes: 'Remove' })) {
    unfolded.delete(u.id);
    toldNear.add(u.id);  // that it is gone is said, not also that it is nearby
    removed = u.id;
    goTo($('plays'));  // and not on to the next instrument, whose key says Remove as well
    tell(u, 'remove');
  }
}

function showUnits() {
  const key = JSON.stringify(units().map((u) => [u.place, u.id, u.volume && u.volume.high - u.volume.low]));
  if (key !== unitsShown) {
    unitsShown = key;
    cards.clear();
    const rows = units().map((u) => {
      const c = buildCard(u);
      cards.set(u.place, c);
      if (u.volume) {
        const steps = u.volume.high - u.volume.low;
        c.volume = fader(c.volumeBox, { name: 'volume', id: 'volume-' + u.place, label: 'Volume', min: 0, max: steps, show: (v) => Math.round((v / steps) * 100) + '%', send: (v) => setValue(c.u, VOLUME, v) });
      }
      return c.card;
    });
    drawAgain($('units'), () => $('units').replaceChildren(...rows), $('scan'));
    // Whoever has pressed Add goes on at the card of the new one, unless they went elsewhere since
    const fresh = added && units().find((u) => u.id === added), at = document.activeElement;
    if (fresh && (at === document.body || at === $('scan') || at.closest('#near, #found'))) goTo(cards.get(fresh.place).pick);
  }
  for (const u of units()) showUnit(u, cards.get(u.place));
  const chosen = unitAt(state.band.chosen);
  text($('plays'), chosen ? 'You play ' + chosen.name + (chosen.here ? '' : ', which is not here') : units().length ? 'Press Play this on one of them' : 'Nobody is in the band yet');
  $('live-screen').classList.toggle('no-band', !units().length);
  for (const id of ['unit-prev', 'unit-next']) setOff($(id), units().length < 2);
  if (state.band.chosen !== playsNow && turned) say($('plays').textContent);
  if (state.band.chosen !== playsNow) turned = false;
  playsNow = state.band.chosen;
  tellUnits();
}

// Another instrument for the keyboard. It is said once the board has done it, and only to who asked
let playsNow = 0;
let turned = false;
function turnTo(what, more) {
  turned = true;
  return band(what, more);
}

// What a screen reader is told about who comes and goes. A gap in the radio is not said before it
// lasts GONE_AFTER, and nothing is said about what was so when the page was opened
const GONE_AFTER = 5000;
const met = new Map();        // by id: what it was told to be, its name, and since when it is away
const toldNear = new Set();   // ids that were said to be nearby
let metAll = false;           // the first state has been seen
let added = '';               // id of the one that Add was pressed for on this page
let removed = '';             // and Remove

function tellUnits() {
  const now = performance.now(), news = [], loud = assist('spoken') === 'all';
  for (const u of units()) {
    let m = met.get(u.id);
    if (!m) met.set(u.id, m = { is: metAll ? 'new' : u.is, name: u.name, since: 0 });
    m.name = u.name;
    m.since = u.is === 'away' ? m.since || now : 0;
    const is = u.is === 'joining' || (u.is === 'away' && now - m.since < GONE_AFTER) ? m.is : u.is;
    if (is === m.is) continue;
    const mine = u.id === added;  // the result of Add
    if (is === 'here' && (loud || mine)) news.push(u.name + (m.is === 'away' ? ' is back' : ' has joined as instrument ' + u.place));
    else if (is === 'away' && loud) news.push(u.name + ' has gone');
    else if (is === 'late' && (loud || mine)) news.push(u.name + ' did not come. Is it still on?');
    else if (is === 'elsewhere' && loud) news.push(u.name + ' plays in another band');
    m.is = is;
    if (mine && is !== 'away') added = '';
  }
  for (const [id, m] of met) {
    if (units().some((u) => u.id === id)) continue;
    met.delete(id);
    if (loud || id === removed) news.push(m.name + ' is out of the band');
  }
  const keys = keyboardNews(), tune = tuneNews();
  if (keys) news.push(keys);
  if (tune) news.push(tune);
  metAll = true;
  if (news.length) say(news.join('. '));
}

// A tune that was started, paused or stopped on this page: '' or what is said once the instrument has done it
let tuneAsked = null;
async function askTune(u, more) {
  const mine = tuneAsked = { id: u.id, ...more, was: PLAYING.includes(unitAt(u.place)?.tune?.phase), until: Infinity };
  const done = await tell(u, 'tune', more);
  if (done) mine.until = performance.now() + 4000;
  else if (tuneAsked === mine) tuneAsked = null;  // and the toast says why
}
function tuneNews() {
  const a = tuneAsked, u = a && units().find((x) => x.id === a.id), t = u?.tune;
  if (!t) return '';
  const plays = t.phase === 'playing';
  const done = a.what === 'stop' ? t.phase === 'none' : a.what === 'toggle' ? (a.was ? !PLAYING.includes(t.phase) : plays) : plays && t.id === a.tune && (!a.song || t.song === a.song);
  if (!done && performance.now() < a.until) return '';
  tuneAsked = null;
  const title = t.name || 'a tune';
  return t.phase === 'none' ? 'Stopped on ' + u.name : plays ? u.name + ' plays ' + title + (a.song ? ', song ' + t.song + ' of ' + t.songs : '') : t.phase === 'paused' ? 'Paused on ' + u.name + ', ' + title : '';
}

const PLAYING = ['playing', 'loading', 'waiting'];
function showTune(u, c) {
  const t = u.tune;
  const none = t.phase === 'none';
  const playing = PLAYING.includes(t.phase);
  c.play.querySelector('use').setAttribute('href', playing ? '#i-pause' : '#i-play');
  c.play.classList.toggle('lit', playing);
  c.play.setAttribute('aria-label', (playing ? 'Pause' : 'Play') + ' the tune on ' + u.name);
  c.halt.setAttribute('aria-label', 'Stop the tune on ' + u.name);
  setOff(c.play, !u.here);
  setOff(c.halt, !u.here || none);
  text(c.title, t.name || (none ? 'Choose a tune' : 'A tune'));
  const open = showsTunes.has(u.id);
  c.title.setAttribute('aria-expanded', open);
  c.title.setAttribute('aria-label', (t.name ? t.name + '. ' : '') + 'Choose a tune on ' + u.name);
  setHidden(c.songBox, none || !t.id || t.songs < 2, c.title);
  text(c.song, 'Song ' + t.song + ' of ' + t.songs);
  setOff(c.songBack, !u.here || t.song <= 1);
  setOff(c.songOn, !u.here || t.song >= t.songs);
  c.songBack.setAttribute('aria-label', 'Previous song of this tune on ' + u.name);
  c.songOn.setAttribute('aria-label', 'Next song of this tune on ' + u.name);
  const ms = t.ms + (t.phase === 'playing' && u.here ? performance.now() - cameAt : 0);
  text(c.time, none ? '' : t.phase === 'loading' ? 'Loading' : minutes(t.length ? Math.min(ms, t.length) : ms) + (t.length ? ' / ' + minutes(t.length) : ''));
  c.progress.style.width = t.length && !none ? clamp((ms / t.length) * 100, 0, 100) + '%' : '0';
  c.voiceBox.hidden = !u.voices;
  (u.voices || []).forEach((on, i) => {
    c.voices[i].setAttribute('aria-pressed', !!on);
    c.voices[i].setAttribute('aria-label', 'Voice ' + (i + 1) + ' of the tune on ' + u.name);
    setOff(c.voices[i], !u.here);
  });
}

// The tunes on an instrument. This board keeps none of it and asks the instrument each time

const showsTunes = new Set();  // ids of the units whose tunes are shown
const sharesKnown = new Map();  // by the id of a unit: the last switch of its keyboard it told, 0 or 1
const tuneLists = new Map();  // by the id of a unit: { tunes, lengths, problem, asking }
const MOST_TUNES = 200;  // shown at once

async function loadTunes(u) {
  const list = { tunes: null, lengths: new Map(), problem: '', asking: true };
  const wanted = () => tuneLists.get(u.id) === list;  // it was not closed meanwhile
  const where = '?place=' + u.place + '&id=' + u.id;
  tuneLists.set(u.id, list);
  try {
    const got = await request('/api/unit/tunes' + where);
    if (!Array.isArray(got)) throw new Error('The list came only in part. Load it again');  // request() makes {} of it
    list.tunes = got.filter((t) => t && typeof t === 'object');
  } catch (e) {
    list.problem = e.message;
  }
  list.asking = false;
  if (!wanted()) return;
  drawTunes(u.place);
  if (!list.tunes) return;
  try {  // without them the list is as good
    for (const [tune, ms, how] of (await request('/api/unit/lengths' + where)).tunes) list.lengths.set(tune, [KNOWN_LENGTH.has(how) ? clamp(Number(ms) || 0, 0, LONGEST) : 0, how]);
    if (wanted()) drawTunes(u.place);
  } catch { /* it is working them out, or too busy */ }
}

const tuneTitle = (t) => String(t.title || t.name || 'A tune');
// A length the SID has worked out, about where only the notes repeat, or one somebody typed. Never
// a guess: the page shows no other
const KNOWN_LENGTH = new Set(['known', 'about', 'typed']);
const LONGEST = 100 * 3600000;  // ms, more than any tune. What a unit says beyond it is cut there
const MOST_SONGS = 255;  // songs of one file, as TUNE carries them in a byte
const listText = (v) => (typeof v === 'string' || typeof v === 'number' ? String(v) : '');
const songsOf = (n) => (Number.isInteger(n) && n > 1 && n <= MOST_SONGS ? n : 1);
const MOST_SONG_KEYS = 24;  // a file with more songs gets a field for the number: 255 keys took 1,400 px

function tuneRow(u, t, [ms, how] = [0, '']) {
  const songs = songsOf(t.songs);
  return el('li', {}, el('button', { data: { tune: t.id }, onclick: () => askTune(u, { what: 'play', tune: t.id, song: 0 }) },
    el('span', {}, el('b', {}, tuneTitle(t)), el('small', { className: 'quiet' }, [listText(t.author), listText(t.year), songs > 1 ? songs + ' songs' : ''].filter(Boolean).join(', '))),
    el('span', { className: 'time' }, ms ? (how === 'about' ? 'about ' : '') + minutes(ms) : '')));
}

// Under the tune that plays, a key for each of its songs, the one that plays lit. With many songs
// a field for the number of the song instead, which plays it once it is typed
function songKeys(u, t, songs) {
  const box = el('div', { className: 'tune-songs', role: 'group', 'aria-label': 'Songs of the tune that plays' }, named('Song', 'tunesongs'));
  if (songs <= MOST_SONG_KEYS) {
    box.append(...Array.from({ length: songs }, (_, i) => el('button', {
      className: 'key', data: { song: i + 1 }, 'aria-pressed': i + 1 === t.song, 'aria-label': 'Song ' + (i + 1) + ' of ' + songs + ' on ' + u.name,
      onclick: () => askTune(u, { what: 'play', tune: t.id, song: i + 1 }),
    }, String(i + 1))));
    return box;
  }
  const field = el('input', { type: 'number', min: 1, max: songs, step: 1, value: t.song, inputMode: 'numeric', 'aria-label': 'Song of ' + songs + ' on ' + u.name });
  field.addEventListener('change', () => {
    const n = Number(field.value);
    if (Number.isInteger(n) && n >= 1 && n <= songs) askTune(u, { what: 'play', tune: t.id, song: n });
    else field.value = unitAt(u.place)?.tune?.song ?? t.song;
  });
  box.append(field, el('span', {}, 'of ' + songs));
  return box;
}

// The song that plays now, in the keys or the field that are there, which keep the focus
function lightSong(c, song) {
  for (const k of c.tuneRows.querySelectorAll('.tune-songs .key')) k.setAttribute('aria-pressed', Number(k.dataset.song) === song);
  const field = c.tuneRows.querySelector('.tune-songs input');
  if (field && document.activeElement !== field) field.value = song;
}

function drawTunes(place) {
  const c = cards.get(place);
  const u = unitAt(place);
  if (!c || !u) return;
  const why = !u.here ? 'The tunes are on the instrument, and it is away at the moment.'
    : !u.address ? 'This instrument plays by radio, but is not on the network of this board yet, so its list is not here. Play starts the tune that was chosen last.' : '';
  const list = tuneLists.get(u.id);
  if (!c.find) {
    c.find = el('input', { type: 'search', placeholder: 'Search title or author', 'aria-label': 'Search the tunes on ' + u.name, autocomplete: 'off', oninput: () => {
      drawTunes(place);
      sayFound(() => c.found && (c.found === 1 ? '1 tune' : c.found + ' tunes') + ' found' + (c.found > MOST_TUNES ? ', the first ' + MOST_TUNES + ' are listed' : ''));
    } });
    c.tuneRows = el('ol', { className: 'tune-list', 'aria-label': 'Tunes on ' + u.name });
    c.tuneWords = el('p', { className: 'quiet', role: 'status' });
    c.reload = el('button', { className: 'key', onclick: () => { loadTunes(c.u); drawTunes(place); } }, 'Load the list again');
    c.tunes.replaceChildren(named(el('h3', { 'aria-level': 4, tabIndex: -1 }, 'Tunes on ' + u.name), 'tunes'), el('div', { className: 'pair' }, c.find, c.reload), c.tuneWords, c.tuneRows);
  }
  const words = c.find.value.toLowerCase().split(/\s+/).filter(Boolean);
  const all = why ? [] : list?.tunes || [];
  const fits = all.filter((t) => {
    const about = [t.title, t.author, t.year, t.name].map(listText).join(' ').toLowerCase();
    return words.every((w) => about.includes(w));
  });
  c.found = fits.length;
  setHidden(c.find, !all.length, c.title);
  setHidden(c.reload, !!why || !!list?.asking, c.title);
  text(c.tuneWords, why || (list?.asking ? 'Asking the instrument' : list?.problem ? list.problem + '. Play starts the tune that was chosen last.'
    : !all.length ? 'There is no tune on it yet. Put some there on its own page.' : !fits.length ? 'No tune matches that search.'
      : fits.length > MOST_TUNES ? 'The first ' + MOST_TUNES + ' of ' + fits.length + ' tunes. Search to find the others.' : ''));
  c.tuneWords.setAttribute('aria-live', fits.length ? 'off' : 'polite');  // how many is said by the search
  const rows = fits.slice(0, MOST_TUNES).map((t) => tuneRow(c.u, t, list.lengths.get(t.id)));
  drawAgain(c.tuneRows, () => c.tuneRows.replaceChildren(...rows), c.title);
  c.plays = null;
  followTunes(u, c);
}

// The list comes when the instrument can be asked, and the one that plays is marked in it
function followTunes(u, c) {
  const near = u.here && !!u.address;
  if (near !== c.near) {
    c.near = near;
    if (near && !tuneLists.has(u.id)) loadTunes(c.u);
    drawTunes(u.place);
  }
  const t = u.tune;
  const plays = t.phase === 'none' ? 0 : t.id;
  const songs = plays ? songsOf(t.songs) : 1;
  const now = plays + ' ' + songs;
  if (now === c.plays) {  // another song of the same tune: the keys stay, and the focus with them
    lightSong(c, t.song);
    return;
  }
  c.plays = now;
  c.tuneRows.querySelector('.tune-songs')?.remove();
  for (const row of c.tuneRows.querySelectorAll('li > button')) {
    const on = Number(row.dataset.tune) === plays;
    row.setAttribute('aria-current', on);
    if (on && songs > 1) row.after(songKeys(u, t, songs));
  }
}

let cameAt = 0;  // when the state that is shown arrived

// An instrument is on the network of this board, and nothing passes its page on from another one
function linkTo(link, u, page, from = location.hostname) {
  const near = from === '192.168.4.1';
  link.href = near ? 'http://' + u.address + '/' + page : '#live';
  link.target = near ? '_blank' : '';
  link.rel = 'noopener';
  link.classList.toggle('far', !near);
  link.onclick = near ? null : (e) => {
    e.preventDefault();
    toast('Join the network ' + state.wifi.hotspotName + ' with this device, open http://192.168.4.1 and press this again. The page of an instrument is only there.');
  };
}

function showUnit(u, c) {
  const chosen = state.band.chosen === u.place;
  c.card.classList.toggle('chosen-unit', chosen);
  c.card.classList.toggle('away', !u.here);
  c.pick.setAttribute('aria-pressed', chosen);
  const words = chosen ? 'You play this' : 'Play this';
  text(c.pick.querySelector('span'), words);
  c.pick.setAttribute('aria-label', words + ', ' + u.name);  // with the words that are on it, the heading of the list names them
  c.group.setAttribute('aria-label', u.name);
  for (const n of [c.remove, c.more, c.again, c.page]) n.setAttribute('aria-label', n.textContent + ', ' + u.name);  // every card has them
  text(c.head, u.name);
  c.pick.classList.toggle('lit', chosen);
  // Not while somebody types there. After Enter it shows the name that the board has made of it
  const [typed, old] = c.renamed || [];
  if ((document.activeElement !== c.name || (c.name.value === typed && u.name !== old)) && c.name.value !== u.name) c.name.value = u.name;
  const [is, next] = STATES[u.is];
  text(c.about, KINDS[u.kind] + ' ' + u.mark + ', ' + is);
  text(c.who, u.here ? u.players.map((p) => PLAYERS[p]).join(', ') || (chosen ? 'Waits for you' : 'Nobody plays it') : u.is === 'away' && !u.always ? 'Not always connected. If it was switched off, add it again' : next);
  c.card.dataset.is = u.is;
  c.always.checked = u.always;
  // Only one with a port offers it. While its list is read again it shows the last it had
  // (kept by its id, since the card is made again when its volume goes while the list is read)
  if (u.shares === 0 || u.shares === 1) sharesKnown.set(u.id, u.shares);
  else if (u.settings) sharesKnown.delete(u.id);  // its list is in, and has no switch
  c.sharesBox.hidden = !sharesKnown.has(u.id);
  c.shares.checked = sharesKnown.get(u.id) === 1;
  setOff(c.shares, !u.here || u.shares === null || u.shares === undefined);
  setHidden(c.again, u.is !== 'late', c.pick);
  c.tune.hidden = !u.tune;
  if (u.tune) showTune(u, c);
  c.tunes.hidden = !u.tune || !showsTunes.has(u.id);
  if (!c.tunes.hidden) followTunes(u, c);
  c.volumeBox.hidden = !u.volume;
  if (u.volume) {
    c.volume.show(u.volume.value);
    setOff(c.volume.input, !u.here);
  }
  (c.mute.closest('.map-frame') || c.mute).hidden = u.mute === null;
  setOff(c.mute, !u.here);
  c.mute.setAttribute('aria-pressed', !!u.mute);

  for (const n of [c.page, c.knobLine]) setHidden(n, !u.address || !u.here, c.pick);
  linkTo(c.page, u, '');
  linkTo(c.knobs, u, KNOB_PAGE);
  const shown = unfolded.has(u.id) && !!u.settings;  // some units have none to tell
  c.more.hidden = !u.settings;
  c.more.setAttribute('aria-expanded', shown);
  c.more.classList.toggle('lit', shown);
  c.settings.hidden = !shown;
  if (shown || (midi?.maps || []).some((m) => m.target === 'setting' && m.unit === u.id)) loadSettings(u);
  if (shown && !c.settings.children.length) drawSettings(u.place);
  for (const [number, value] of u.changed || []) {
    const row = settingOf(u.place, number);
    if (row) row.value = value;
    c.rows.get(number)?.(value);
  }
}

// The settings of one unit, without those that are on its card already
const listOf = (place) => lists.get(unitAt(place)?.id);
const settingOf = (place, number) => listOf(place)?.rows.find((r) => r.number === number);
const settingFor = (m) => lists.get(m.unit)?.rows.find((r) => r.number === m.sound);  // also of one that has left
const onCard = (number) => number === VOLUME || number === MUTE || VOICES.includes(number) || number === SHARES;
const settingWords = (r, value) => (r.kind === 'switch' ? (value ? 'on' : 'off') : String(r.low + value));

function settingRow(place, r) {
  const { number } = r;
  const c = cards.get(place);
  const map = 'setting ' + place + ' ' + number;
  if (r.kind === 'press') return el('div', {}, el('button', { className: 'key', data: { map }, onclick: () => tell(c.u, 'set', { number, value: 1 }) }, r.name));
  if (r.kind === 'switch') {
    const input = el('input', { type: 'checkbox', checked: !!r.value });
    input.addEventListener('change', () => tell(c.u, 'set', { number, value: input.checked ? 1 : 0 }));
    c.rows.set(number, (v) => { input.checked = !!v; });
    return el('div', { className: 'named', data: { map } }, el('label', { className: 'check' }, input, el('span', {}, r.name)));
  }
  const box = el('div', { className: 'field', data: { map } });
  const f = fader(box, { name: 'unit', id: 'set-' + place + '-' + number, label: r.name, min: 0, max: Math.max(1, r.high - r.low), show: (v) => settingWords(r, v), send: (v) => setValue(c.u, number, v) });
  f.show(r.value);
  c.rows.set(number, f.show);
  return box;
}

function drawSettings(place) {
  const c = cards.get(place);
  if (!c) return;
  c.rows.clear();
  const rows = listOf(place)?.rows.filter((r) => !onCard(r.number));
  c.settings.replaceChildren(named(el('h3', { 'aria-level': 4 }, 'Settings of ' + unitName(place)), 'unit_settings'),
    rows ? el('div', { className: 'setting-list' }, ...rows.map((r) => settingRow(place, r))) : el('p', { className: 'quiet' }, 'Asking the instrument'));
  showMarks();
}

let foundShown = '';
function showFound() {
  const { full } = state.band;
  const found = state.band.found.filter((f) => !f.free);  // it has chosen this band on its own page
  $('found-box').hidden = !found.length;
  const key = JSON.stringify([found, full]);
  if (key === foundShown) return;
  foundShown = key;
  drawAgain($('found'), () => $('found').replaceChildren(...found.map((f) => foundRow(f, full))), $('scan'));
}

// name: what it was called here before, if it ever was
function foundRow(f, full) {
  const name = f.name || KINDS[f.kind];
  const add = () => {
    added = f.id;
    toldNear.delete(f.id);
    band('add', { id: f.id });
  };
  return el('li', { data: { id: f.id } },
    el('span', {}, el('b', {}, name), el('small', { className: 'quiet' }, KINDS[f.kind] + ' ' + f.mark + ', firmware ' + f.version)),
    full ? el('span', { className: 'quiet' }, 'The band is full. Remove an instrument first')
      : el('button', { className: 'key strong', 'aria-label': 'Add ' + name + ' ' + f.mark + ' to the band', onclick: add }, 'Add to the band'));
}

const LOOKING = 2000;
let nearShown = '';
let lookedAt = -Infinity;  // when Scan now was pressed
let scanAsked = false;     // and nobody has heard what it found yet. What changes later is only shown

function showNear() {
  const { full } = state.band;
  const near = state.band.found.filter((f) => f.free);
  const since = performance.now() - lookedAt;
  const looking = since < LOOKING, scanned = since < 15000;
  const asks = state.band.found.filter((f) => !f.free);  // the list below, Wants to join
  const result = [near.length && near.length + (near.length === 1 ? ' instrument found' : ' instruments found'),
    asks.length && (asks.length === 1 ? (asks[0].name || KINDS[asks[0].kind]) + ' ' + asks[0].mark + ' wants to join' : asks.length + ' instruments want to join')]
    .filter(Boolean).join('. ') || 'No instruments found. Is it switched on, near, and in no other band?';
  text($('scan-text'), looking ? 'Looking for instruments' : scanned ? result : '');
  setOff($('scan'), looking);
  const tells = scanAsked && !looking;
  if (tells) {
    scanAsked = false;
    if (scanned) say(result);
  }
  const fresh = near.filter((f) => !toldNear.has(f.id));
  for (const f of fresh) toldNear.add(f.id);
  if (fresh.length && nearShown && !looking && !tells && assist('spoken') === 'all') say(fresh.map((f) => f.name || KINDS[f.kind]).join(' and ') + (fresh.length > 1 ? ' are nearby' : ' is nearby'));
  $('near-none').hidden = near.length > 0 || !!$('scan-text').textContent;
  const key = JSON.stringify([near, full]);
  if (key === nearShown) return;
  nearShown = key;
  drawAgain($('near'), () => $('near').replaceChildren(...near.map((f) => foundRow(f, full))), $('scan'));
}

async function scan() {
  lookedAt = performance.now();
  scanAsked = true;
  say('Looking for instruments');
  showNear();
  setTimeout(showNear, LOOKING);
  if (await band('scan') === null) lookedAt = -Infinity;  // and the toast says why
}

function buildUnits() {
  $('scan').addEventListener('click', scan);
  $('unit-prev').addEventListener('click', () => turnTo('step', { by: -1 }));
  $('unit-next').addEventListener('click', () => turnTo('step', { by: 1 }));
  addEventListener('keydown', (e) => {  // 1 to 8 on the computer keyboard. From anywhere, or only in the list: Assistance
    if (e.repeat || e.ctrlKey || e.altKey || e.metaKey || $('live-screen').hidden || $('ask').open || !$('mapper').hidden) return;
    if (e.target.closest?.('select, input:not([type="range"], [type="checkbox"])')) return;
    if (assist('digits') === 'list' && !$('units').contains(e.target)) return;
    const place = Number(e.key);
    if (place && unitAt(place)) turnTo('choose', { place });
  });
  setInterval(() => {  // the time of a tune goes on between two messages
    if (!state) return;
    for (const u of units()) if (u.tune?.phase === 'playing') showTune(u, cards.get(u.place));
    if (socket) tellUnits();
  }, 250);
}

// Keyboards and pads ------------------------------------------------------------
// What the keys of each device play: parts of the keys, each to up to 4 instruments. The board
// checks it all again, see devices.h

const MOST_PARTS = 4;
const MOST_TO = 4;
const MOST_TRANSPOSE = 48;
let devicesShown = '';

function showDevices() {
  const devices = state.band.devices || [];
  $('devices-box').hidden = !devices.length;
  const key = JSON.stringify([devices, units().map((u) => [u.id, u.name])]);
  if (key === devicesShown) return;
  devicesShown = key;
  drawAgain($('devices'), () => $('devices').replaceChildren(...devices.map(deviceRow)), $('scan'));
}

const partsOf = (d) => d.parts.map((p) => ({ low: p.low, high: p.high, to: p.to.map((t) => ({ id: t.id, transpose: t.transpose })) }));
const plays = (d, parts) => band('plays', { device: d.device, parts });

// Where a part is split in two: at C4 if that is inside it, else in its middle
function splitAt(p) {
  return p.low < 60 && p.high >= 60 ? 60 : Math.ceil((p.low + p.high) / 2);
}

function deviceRow(d) {
  const parts = partsOf(d);
  const widest = parts.reduce((best, p, i) => (p.high - p.low > parts[best].high - parts[best].low ? i : best), 0);
  const split = el('button', { className: 'key', disabled: parts.length >= MOST_PARTS || parts[widest].high === parts[widest].low, onclick: () => {
    const p = parts[widest];
    const at = splitAt(p);
    parts.splice(widest + 1, 0, { low: at, high: p.high, to: p.to.map((t) => ({ ...t })) });
    p.high = at - 1;
    plays(d, parts);
  } }, 'Split the keys');
  return el('li', { className: 'device', data: { device: d.device } },
    el('span', {}, el('b', {}, d.name || 'A MIDI device'),
      el('small', { className: 'quiet' }, d.device === 0 ? 'On this board. Its knobs go to the instrument you play'
        : d.home ? 'Plugged into ' + unitName(d.home) + '. Its knobs work there while its keys play it' : 'Keys, wheels and pedal. Its knobs do nothing yet')),
    ...parts.map((p, i) => partRow(d, parts, i)),
    el('div', { className: 'pair' }, split));
}

function targetPick(parts, p, t, send) {
  const pick = el('select', { 'aria-label': 'Plays', onchange: () => { t.id = pick.value; send(); } },
    el('option', { value: 'chosen' }, 'The one you play'),
    ...units().map((u) => el('option', { value: u.id }, u.name)));
  if (t.id !== 'chosen' && !units().some((u) => u.id === t.id)) pick.append(el('option', { value: t.id }, 'One that is not in the band'));
  for (const o of pick.options) o.disabled = o.value !== t.id && takenIn(p, t, o.value, t.transpose);
  pick.value = t.id;
  return pick;
}

// The same instrument may be in a part twice, but not with the same transpose
const takenIn = (p, t, id, move) => p.to.some((other) => other !== t && other.id === id && other.transpose === move);

function transposePick(p, t, send) {
  const pick = el('select', { 'aria-label': 'Transpose', onchange: () => { t.transpose = Number(pick.value); send(); } });
  for (let n = MOST_TRANSPOSE; n >= -MOST_TRANSPOSE; n--) {
    pick.append(el('option', { value: String(n), disabled: n !== t.transpose && takenIn(p, t, t.id, n) }, n > 0 ? '+' + n : n < 0 ? '\u2212' + -n : 'Not moved'));
  }
  pick.value = String(t.transpose);
  return pick;
}

function partRow(d, parts, i) {
  const p = parts[i];
  const send = () => plays(d, parts);
  const head = [el('span', { className: 'range' }, parts.length === 1 ? 'All keys' : noteName(p.low) + ' to ' + noteName(p.high))];
  if (i > 0) {
    const before = parts[i - 1];
    const from = el('select', { 'aria-label': 'Split at', onchange: () => {
      before.high = Number(from.value) - 1;
      p.low = Number(from.value);
      send();
    } });
    for (let n = before.low + 1; n <= p.high; n++) from.append(el('option', { value: String(n) }, noteName(n)));
    from.value = String(p.low);
    head.push(el('label', { className: 'quiet' }, 'Split at ', from),
      el('button', { className: 'key', onclick: () => { before.high = p.high; parts.splice(i, 1); send(); } }, 'Join with the keys below'));
  }
  const free = ['chosen', ...units().map((u) => u.id)].find((id) => !p.to.some((t) => t.id === id));
  const add = el('button', { className: 'key', disabled: p.to.length >= MOST_TO || !free, onclick: () => { p.to.push({ id: free, transpose: 0 }); send(); } }, 'Add an instrument');
  const names = p.to.map((t) => (t.id === 'chosen' ? 'the one you play' : units().find((u) => u.id === t.id)?.name || 'one that is not in the band'));
  return el('div', { className: 'part', role: 'group', 'aria-label': (d.name || 'A MIDI device') + ', ' + head[0].textContent }, el('div', { className: 'pair' }, ...head),
    ...(p.to.length ? p.to.map((t, n) => el('div', { className: 'pair to' }, targetPick(parts, p, t, send), transposePick(p, t, send),
      el('button', { className: 'key', 'aria-label': 'Remove ' + names[n], onclick: () => { p.to.splice(n, 1); send(); } }, 'Remove'))) : [el('p', { className: 'quiet' }, 'These keys play nothing')]),
    el('div', { className: 'pair' }, add));
}

// Setups ------------------------------------------------------------------------
// Several texts of the mapper on the board, one in use. The board checks names and texts again,
// see main_board/setups.h. A text that comes back with mistakes changes nothing there

const SETUP_NAME = /^[A-Za-z0-9_-]{1,24}$/;
const SETUP_BYTES = 32768;
let setups = null;  // from /api/setups

async function loadSetups() {
  try {
    setups = await request('/api/setups');
  } catch (e) {
    return;
  }
  showSetups();
}

// A name the board takes, made from the name of a file
function setupName(file) {
  const name = file.replace(/\.[^.]*$/, '').replace(/[^A-Za-z0-9_-]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 24);
  return name || 'Loaded';
}

function setupLine(l) {
  return el('li', { className: 'setup-line ' + l.is },
    el('span', {}, 'Line ' + l.at + ': ' + l.why), el('code', {}, l.text));
}

function showSetups() {
  if (!setups) return;
  const pick = $('setups-pick');
  pick.replaceChildren(...setups.names.map((n) => el('option', { value: n }, n)));
  pick.value = setups.active;
  setOff(pick, !setups.ok);
  for (const id of ['setups-new', 'setups-load']) setOff($(id), !setups.ok);
  setOff($('setups-drop'), !setups.ok || setups.names.length < 2);
  $('setups-get').href = setups.ok ? '/api/setup.txt?name=' + encodeURIComponent(setups.active) : '#';
  $('setups-get').hidden = !setups.ok;
  const lines = setups.lines.map(setupLine);
  if (setups.more) lines.push(el('li', { className: 'quiet' }, 'And ' + setups.more + ' more lines'));
  if (!setups.ok) {
    text($('setups-text'), 'The storage of this board does not work, so it keeps no setups. Keyboards and pads play as you set them until it is switched off.');
  } else if (setups.broken) {
    text($('setups-text'), setups.active + ' has mistakes, so nothing of it plays. Load it again without them, or use another one.');
    lines.splice(0, lines.length, ...setups.mistakes.map((m) => el('li', { className: 'setup-line notbuilt' }, (m.line ? 'Line ' + m.line + ': ' : '') + m.what)));
  } else {
    text($('setups-text'), (setups.lines.length ? 'The lines below are kept in the file and do not play yet.' : 'Every line of it plays.')
      + (setups.unstored ? ' The last change plays, but the board could not store it yet. It tries again, and a restart before that loses it.' : ''));
  }
  $('setups-lines').replaceChildren(...lines);
}

const setupAction = (what, name) => act('/api/setups', { do: what, name });

// What a file does not do, said as the board says it: the first mistakes with their lines
function mistakesOf(answer) {
  return (answer.mistakes || []).map((m) => (m.line ? 'line ' + m.line + ': ' : '') + m.what).join('; ');
}

async function loadSetupFile(file) {
  if (file.size > SETUP_BYTES) {
    toast('A setup is 32 KB at most');
    return;
  }
  // Byte for byte, as docs/mapper.md says, only without a byte order mark at the start
  const bytes = new Uint8Array(await file.arrayBuffer());
  const body = bytes.length >= 3 && bytes[0] === 0xef && bytes[1] === 0xbb && bytes[2] === 0xbf ? bytes.subarray(3) : bytes;
  const name = setupName(file.name);
  if (setups.names.some((n) => n.toLowerCase() === name.toLowerCase())
    && !await ask('Replace ' + name + '?', { message: 'The setup of that name on the board is replaced by this file.', yes: 'Replace' })) return;
  let answer = {};
  let ok = false;
  try {
    const reply = await fetch('/api/setup?name=' + encodeURIComponent(name), { method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': 'text/plain' }, body });
    answer = await reply.json().catch(() => ({}));
    ok = reply.ok;
  } catch (e) {
    answer = { error: 'The board does not answer' };
  }
  if (!ok) {
    toast((answer.error || 'The board could not do that') + (answer.count ? ': ' + mistakesOf(answer) : ''));
    return;
  }
  await setupAction('use', name);
}

function buildSetups() {
  $('setups-pick').onchange = () => setupAction('use', $('setups-pick').value);
  $('setups-new').onclick = async () => {
    const name = await ask('Save as a new setup', { message: 'A copy of ' + setups.active + ', which is used from then on. 1 to 24 letters A to Z, digits, - and _.', value: '', yes: 'Save', max: 24 });
    if (name === null) return;
    if (!SETUP_NAME.test(name)) toast('A name has 1 to 24 letters A to Z, digits, - and _');
    else setupAction('new', name);
  };
  $('setups-drop').onclick = async () => {
    const others = setups.names.filter((n) => n !== setups.active);
    const name = await ask('Delete a setup', { message: 'It is gone from the board for good. ' + setups.active + ' is in use and cannot be deleted.', choices: others.map((n) => [n, n]), yes: 'Delete' });
    if (name) setupAction('delete', name);
  };
  $('setups-load').onclick = () => $('setups-file').click();
  $('setups-file').onchange = () => {
    const file = $('setups-file').files[0];
    $('setups-file').value = '';
    if (file) loadSetupFile(file);
  };
}

// Knobs that stay put -----------------------------------------------------------

const TARGET_NAMES = {
  nextunit: 'Next instrument', previousunit: 'Previous instrument', tune: 'Play or pause the tune', tunestop: 'Stop the tune',
  tempo: 'Tempo', tap: 'Tap the tempo', run: 'Run or stop the clock', stop: 'Stop the clock',
  looprecord: 'Record a loop, or end it', loopstop: 'Play or stop a loop', loopmute: 'Mute a loop, or not',
  looptake: 'Take a loop over, or give it back', loopundo: 'Undo in a loop',
};

const targetOf = (m) => {
  const t = targets.find((x) => x.name === m.target);
  return t && m.target === 'setting' && settingFor(m)?.kind === 'press' ? { ...t, kind: 'press' } : t;
};
const plainName = (m) => ({ 1: 'volume', 2: 'mute', 3: 'voice 1 of the tune', 4: 'voice 2 of the tune', 5: 'voice 3 of the tune' }[m.sound]
  || settingFor(m)?.name || m.name || 'setting ' + m.sound);

function targetText(m) {
  if (m.target === 'unit') return 'Play ' + ownerName(m);
  if (m.target === 'setting') return ownerName(m) + ', ' + plainName(m);
  const loop = m.target.startsWith('loop');
  return TARGET_NAMES[m.target] + (m.unit ? ', ' + ownerName(m) : loop ? ', of the instrument you play' : '');
}

const rangeOf = (m) => [targetOf(m).low, targetOf(m).high];

// The board keeps the ends of a knob as positions, so that they also fit a unit that is away
function mapValue(m, v) {
  if (m.target === 'tempo') return String(v);
  if ([MUTE, ...VOICES].includes(m.sound)) return v > FULL / 2 ? 'on' : 'off';
  const r = settingFor(m);
  if (m.sound === VOLUME || !r) return Math.round((v / FULL) * 100) + '%';
  return settingWords(r, Math.round((v / FULL) * (r.high - r.low)));
}

// "setting 2 17": what, the unit at which place, which of its settings. A knob belongs to that
// unit, so from here on it goes by its id
function mapTarget(box) {
  const [target, place = 0, number = 0] = box.dataset.map.split(' ');
  return { target, unit: unitAt(Number(place))?.id || '', sound: Number(number), name: settingOf(Number(place), Number(number))?.name || '' };
}

const sameTarget = (m, t) => m.target === t.target && m.unit === t.unit && m.sound === t.sound;

const knobsSoon = () => { knobsDue = knobsDue || requestAnimationFrame(showKnobs); };

function showKnobs() {
  knobsDue = 0;
  if (!midi || !state || !targets.length || $('knobs-screen').hidden) return;
  const chosen = unitAt(state.band.chosen);
  text($('others-go'), 'What is not in the list goes to ' + (chosen ? chosen.name : 'the instrument you play') + ', along with the keys.');
  $('others-set').hidden = !chosen?.address || !chosen.here;
  if (!$('others-set').hidden) {
    text($('others-link'), 'Set up the knobs of ' + chosen.name);
    linkTo($('others-link'), chosen, KNOB_PAGE);
  }
  const key = JSON.stringify([midi.serial, units().map((u) => [u.id, u.name]), state.band.known, [...lists].map(([id, l]) => [id, l.serial])]);
  if (key !== knobsShown) {
    knobsShown = key;
    drawAgain($('knob-list'), () => $('knob-list').replaceChildren(...sortedMaps().map(knobRow)), $('panic'));
    $('knob-none').hidden = midi.maps.length > 0;
  }
  for (const row of $('knob-list').children) {
    const seen = lastIn.get(row.dataset.source);
    row.querySelector('.level i').style.width = clamp(seen?.at || 0, 0, 1) * 100 + '%';
    row.classList.toggle('moved', !!seen && performance.now() - seen.when < MOVED);
  }
}

function knobRow({ m, i }) {
  const name = targetText(m);
  const label = (what) => what + ' ' + sourceText(m) + ', ' + name;
  const change = el('button', { className: 'mini', 'aria-label': label('Change'), title: 'Change' }, knob());
  const row = el('li', { data: { key: sourceKey(m) + ' ' + name, source: sourceKey(m) } },
    el('div', { className: 'go' }, el('span', { className: 'tie', title: sourceText(m) }, sourceMark(m)),
      el('span', {}, el('b', {}, name), el('small', { className: 'quiet' }, mapDetails(m))), el('span'), el('span', { className: 'level' }, el('i'))),
    change,
    el('button', { className: 'mini', 'aria-label': label('Remove'), title: 'Remove', onclick: () => act('/api/midi', { do: 'remove', index: i, serial: midi.serial }) }, '\u00d7'));
  change.addEventListener('click', () => openMapper(
    (now) => [...$('knob-list').children].find((r) => r.dataset.key === sourceKey(now.from) + ' ' + targetText(now.what)), change,
    { target: m.target, name: m.name, unit: m.unit, sound: m.sound }, m));
  marks.set(row, change);
  return row;
}

function received(status, a, b) {
  cameIn(status, a, b);
  const kind = status & 0xf0;
  if (mapper?.step === 'wait' && kind !== 0x80 && (kind !== 0x90 || b)) {
    mapper.came = kind === 0xb0 && ![1, 7, 64].includes(a) ? 'Knob ' + a + ' at ' + b : describe(status, a, b);
    drawMapper();
  }
  const list = $('monitor');
  list.prepend(el('li', {}, el('span', {}, describe(status, a, b)), el('span', {}, 'Channel ' + ((status & 15) + 1))));
  while (list.children.length > 100) list.lastChild.remove();
  $('monitor-empty').hidden = true;
}

function buildKnobs() {
  $('panic').addEventListener('click', () => band('panic'));
  $('monitor-clear').addEventListener('click', () => {
    $('monitor').replaceChildren();
    $('monitor-empty').hidden = false;
  });
  buildMapper();
}

// Settings ------------------------------------------------------------------------

let lightFader;

function buildLight() {
  let due = 0;
  let last = 0;
  lightFader = fader($('light'), { label: 'Brightness', name: 'light', min: 0, max: 100, show: (v) => (v ? v + '%' : 'Off'), send: (v) => {
    last = v;
    due = due || setTimeout(() => { due = 0; act('/api/settings', { light: last }); }, 60);
  } });
  SKIN.mainBoard((number) => act('/api/settings', { skin: number }));  // Use this skin on every instrument
}

let figures = null;  // the last answer of /api/stats, asked for only while Settings is open
let figuresAsked = false;

function statRow(list, name, label, help, value, words = '', bad = false) {
  let row = $$('li', list).find((r) => r.dataset.stat === name);
  if (!row) {
    row = el('li', { data: { stat: name } }, el('i', { className: 'lamp' }), el('span', {}, help ? named(label, help) : label), el('b'), el('small'));
    list.append(row);
  }
  row.hidden = value === undefined || value === null;
  if (row.hidden) return;
  row.querySelector('.lamp').classList.toggle('bad', !!bad);
  text(row.querySelector('b'), value);
  text(row.querySelector('small'), words);
}

async function askStats() {
  if (figuresAsked || document.hidden || $('settings-screen').hidden || document.body.dataset.setup) return;
  figuresAsked = true;
  try {
    figures = await request('/api/stats', { signal: AbortSignal.timeout(4000) });
  } catch (e) {
    figures = null;
  }
  figuresAsked = false;
  showStats();
}

const inTime = (ms) => (ms < 59950 ? (ms / 1000).toFixed(1) + ' s' : minutes(ms) + ' min');
const inMs = (us) => (us / 1000).toFixed(1) + ' ms';

function showStats() {
  if (!state || $('settings-screen').hidden) return;
  const radio = $('stat-radio');
  const rows = figures?.units || [];
  $('stat-none').hidden = units().length > 0;
  const names = JSON.stringify(rows.map((r) => [r.place, unitName(r.place)]));
  if (radio.dataset.names !== names) {
    radio.dataset.names = names;
    radio.replaceChildren();
  }
  for (const r of rows) {
    const here = unitAt(r.place)?.here;
    const lost = r.sent ? (r.lost / r.sent) * 100 : 0;
    const name = unitName(r.place);
    statRow(radio, 'delay ' + r.place, name + ', delay', 'stat_delay', !here ? 'Away' : r.delay ? inMs(r.delay) : '...', r.worst ? 'Worst ' + inMs(r.worst) : '', !here || r.delay > 10000);
    statRow(radio, 'lost ' + r.place, name + ', lost', 'stat_lost', r.sent ? lost.toFixed(lost && lost < 1 ? 2 : 1) + '%' : undefined,
      r.lost + ' of ' + r.sent + ' sent. From the instrument ' + r.missed + ' were missed, ' + r.repeated + ' came twice', lost > 2);
    statRow(radio, 'drops ' + r.place, name + ', drops', 'stat_drops', String(r.drops), r.drops ? 'Longest ' + inTime(r.longest) : 'Always in reach');
  }
  const b = figures?.board;
  if (!b) return;
  const board = $('stat-board');
  (b.load || []).forEach((n, i) => statRow(board, 'core' + i, 'Load of core ' + i, 'stat_cores', n < 0 ? '...' : n + '%', ['Page and Wi-Fi', 'Keyboard and radio'][i], n >= 95));
  statRow(board, 'key', 'Slowest key', '', b.slowestKey ? inMs(b.slowestKey) : 'None yet', 'From your keyboard to the radio', b.slowestKey >= 5000);
  const hot = b.temperature >= 800;
  statRow(board, 'heat', 'Chip temperature', 'stat_heat', typeof b.temperature === 'number' ? Math.round(b.temperature / 10) + ' \u00b0C (' + Math.round(b.temperature * 0.18 + 32) + ' \u00b0F)' : undefined, hot ? 'Hot. Give it some air' : '', hot);
  statRow(board, 'memory', 'Free memory', '', bytes(b.heap), 'Never below ' + bytes(b.heapLow), b.heapLow < 20000);
  statRow(board, 'bad', 'Damaged messages', '', String(figures.bad), 'Dropped, whoever sent them', figures.bad > 100);
  statRow(board, 'restarts', 'Radio started again', 'stat_restarts', figures.restarts ? String(figures.restarts) : undefined, 'It did not send any more', true);
  statRow(board, 'devices', 'On the hotspot', '', b.hotspotDevices < 0 ? 'Off' : b.hotspotDevices + (b.hotspotRoom ? ' of ' + b.hotspotRoom : ''), 'Instruments, phones and computers', b.hotspotDevices < 0 || (b.hotspotRoom > 0 && b.hotspotDevices >= b.hotspotRoom));
  const start = { crash: 'After a crash', hang: 'After it got stuck', power: 'After a power dip' }[b.restart] || (b.trace ? 'After a crash' : '');
  statRow(board, 'up', 'Running for', '', Math.floor(b.uptime / 3600) + ' h ' + (Math.floor(b.uptime / 60) % 60) + ' min', start + (b.trace ? '. It was version ' + b.trace.build : ''), !!start);
}

// Navigation ------------------------------------------------------------------------

const SCREENS = ['live', 'loops', 'knobs', 'settings'];

function showScreen() {
  hideHelp();
  const now = SCREENS.find((s) => !$(s + '-screen').hidden);
  const at = location.hash.slice(1), wanted = at === 'setup' ? 'settings' : VIEWS.includes(at) ? 'loops' : at;
  if (VIEWS.includes(at)) {  // #looper, #arranger and #tracker, as the guide and the manual go there
    setView(at);
    history.replaceState(null, '', '#loops');  // the same address is a change again the next time
  }
  const name = SCREENS.includes(wanted) ? wanted : now || 'live';
  if (state) showSetup();
  if (name === now) return;
  if (now) quietFor(1500);
  closeMapper();
  for (const s of SCREENS) $(s + '-screen').hidden = s !== name;
  for (const link of $$('nav a')) {
    if (link.hash === '#' + name) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
  }
  document.body.dataset.screen = name;
  if (name === 'settings') {
    showNetworks();
    askStats();
  }
  knobsSoon();
  scrollTo(0, 0);
}

async function start() {
  $('setup-leave').href = '#live';
  buildHelp();
  buildClock();
  buildUnits();
  buildKnobs();
  buildSetups();
  buildSystem();
  buildLight();
  buildLoops();
  setInterval(askStats, 1000);
  addEventListener('hashchange', showScreen);
  showScreen();
  connect();
  while (!targets.length) {
    try {
      ({ targets } = await request('/api/fields'));
    } catch (e) {
      await new Promise((r) => setTimeout(r, 2000));
    }
  }
  showMarks();
}

start();
