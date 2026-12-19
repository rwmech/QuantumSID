/*
 * app.js
 * Description: everything the QuantumSID web page does: player, live view, sound editor, MIDI, settings
 * Status: complete
 * Required: index.html, app.css, the HTTP and WebSocket interface of main/web.cpp
 *
 * Tune titles, authors, file names, sound names and device names come from outside.
 * They are only ever put on the page with textContent, never as HTML.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const $ = (id) => document.getElementById(id);
const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];
const clamp = (v, low, high) => Math.min(high, Math.max(low, v));

function el(tag, props = {}, ...children) {
  const e = document.createElement(tag);
  for (const [key, value] of Object.entries(props)) {
    if (key === 'data') Object.assign(e.dataset, value);
    else if (key in e) e[key] = value;
    else e.setAttribute(key, value);
  }
  e.append(...children);
  return e;
}

function icon(name) {
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  const use = document.createElementNS(ns, 'use');
  use.setAttribute('href', '#i-' + name);
  svg.setAttribute('aria-hidden', 'true');
  svg.append(use);
  return svg;
}

// Only touches the page when something changed, so screen readers stay quiet.
function text(node, value) {
  if (node.textContent !== value) node.textContent = value;
}

const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const noteName = (n) => NOTES[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
const signed = (v) => (v > 0 ? '+' : '') + v;
const minutes = (ms) => {
  const s = Math.floor(ms / 1000);
  return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
};
const bytes = (n) => (n >= 1048576 ? (n / 1048576).toFixed(1) + ' MB' : Math.round(n / 1024) + ' KB');

let state = null;     // last state message
let tunes = [];       // library in playlist order
let fields = [];      // instrument field table from the firmware
let presets = [];
let sound = null;     // parts and their values
let part = 0;         // part shown in the editor
const picked = new Set();

// Messages and questions ------------------------------------------------

let toastTimer = 0;
function toast(message) {
  text($('toast'), message);
  $('toast').classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => $('toast').classList.remove('show'), 4500);
}

// Resolves to the text typed, true without an input, or null on cancel.
function ask(title, { message = '', value = null, yes = 'OK', max = 100 } = {}) {
  const dialog = $('ask');
  const input = $('ask-input');
  text($('ask-title'), title);
  text($('ask-text'), message);
  text($('ask-yes'), yes);
  input.hidden = value === null;
  input.maxLength = max;
  input.required = value !== null;
  input.value = value || '';
  input.setAttribute('aria-labelledby', 'ask-title');
  dialog.returnValue = '';
  dialog.showModal();
  if (value !== null) input.select();
  return new Promise((resolve) => {
    dialog.addEventListener('close', () => {
      if (dialog.returnValue !== 'yes') resolve(null);
      else resolve(value === null ? true : input.value.trim() || null);
    }, { once: true });
  });
}

// Server ----------------------------------------------------------------

async function request(path, options = {}) {
  let reply;
  try {
    reply = await fetch(path, options);
  } catch (e) {
    throw new Error('The board does not answer');
  }
  const data = await reply.json().catch(() => ({}));
  if (!reply.ok) throw new Error(data.error || 'The board could not do that');
  return data;
}

const post = (path, body) => request(path, {
  method: 'POST',
  headers: { 'X-QuantumSID': '1', 'Content-Type': 'application/json' },
  body: JSON.stringify(body),
});

// For buttons: shows what went wrong and returns null.
async function act(path, body) {
  try {
    return await post(path, body);
  } catch (e) {
    toast(e.message);
    return null;
  }
}

const player = (what, more = {}) => act('/api/player', { do: what, ...more });
const soundAction = (what, more = {}) => act('/api/sound', { do: what, part, ...more });

let socket = null;
let retry = 500;
let reload = true;  // the board may have restarted since, and its list numbers with it

function connect() {
  const ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws');
  ws.binaryType = 'arraybuffer';
  ws.onopen = () => {
    socket = ws;
    retry = 500;
    reload = true;
    $('offline').hidden = true;
  };
  ws.onmessage = (e) => {
    if (typeof e.data === 'string') onText(JSON.parse(e.data));
    else onBinary(new Uint8Array(e.data));
  };
  ws.onclose = () => {
    socket = null;
    heldKeys.clear();
    $('offline').hidden = false;
    setTimeout(connect, retry);
    retry = Math.min(retry * 2, 4000);
  };
}

function onText(message) {
  if (message.type === 'state') {
    const before = state;
    const all = reload;
    state = message;
    reload = false;
    showState();
    if (all || before.library.serial !== state.library.serial) loadTunes();
    if (all || before.sound.presets !== state.sound.presets) loadPresets();
  } else if (message.type === 'sound') {
    sound = message;
    showSound();
  } else if (message.type === 'fields' && sound) {
    for (const [p, key, value] of message.set) {
      sound.parts[p].values[key] = value;
      if (p === part && controls[key]) controls[key].show(value);
    }
    drawEditor();
  }
}

function onBinary(data) {
  if (data[0] === 2) {
    registers = data;
    registersAt = performance.now();
  } else if (data[0] === 3) {
    for (let i = 1; i + 3 < data.length; i += 4) received(data[i], data[i + 1], data[i + 2], data[i + 3]);
  }
}

async function loadTunes() {
  try {
    tunes = await request('/api/tunes');
  } catch (e) {
    return;
  }
  for (const id of picked) if (!tunes.some((t) => t.id === id)) picked.delete(id);
  showTunes();
}

async function loadPresets() {
  try {
    presets = await request('/api/presets');
  } catch (e) {
    return;
  }
  fillPresets();
  showSound();
  showControls();
}

// Faders ----------------------------------------------------------------

// A range input with its label and value. While the user moves it, values coming
// back from the board are ignored, or the cap would jump under the finger.
function fader(box, { label, min, max, show, send, name }) {
  const id = 'f-' + (box.dataset.slider || name);
  const input = el('input', { type: 'range', id, min, max, value: min });
  const output = el('output', { htmlFor: id });
  let busyUntil = 0;
  const paint = () => {
    const shown = show(Number(input.value));
    text(output, shown);
    input.setAttribute('aria-valuetext', shown);
    input.style.setProperty('--p', ((input.value - min) / (max - min)) * 100 + '%');
  };
  input.addEventListener('input', () => {
    busyUntil = performance.now() + 700;
    paint();
    send(Number(input.value));
  });
  box.replaceChildren(el('label', { htmlFor: id }, label), output, input);
  return {
    input,
    show(value) {
      if (performance.now() < busyUntil) return;
      input.value = value;
      paint();
    },
  };
}

// Settings --------------------------------------------------------------

const waitingSettings = {};
let settingsTimer = 0;

function setSetting(key, value) {
  waitingSettings[key] = value;
  if (state) state.settings[key] = value;
  if (!settingsTimer) {
    settingsTimer = setTimeout(() => {
      settingsTimer = 0;
      const body = { ...waitingSettings };
      for (const k of Object.keys(body)) delete waitingSettings[k];
      act('/api/settings', body);
    }, 60);
  }
}

const settingFaders = {};

function buildSettings() {
  const faders = {
    curve: { min: 0, max: 19, show: (v) => v + 1 + ' of 20' },
    transpose: { min: -36, max: 36, show: (v) => signed(v) + (Math.abs(v) === 1 ? ' semitone' : ' semitones') },
  };
  for (const box of $$('[data-slider]')) {
    const key = box.dataset.slider;
    settingFaders[key] = fader(box, { ...faders[key], label: box.dataset.label, send: (v) => setSetting(key, v) });
  }
  for (const set of $$('fieldset[data-setting]')) {
    set.addEventListener('change', (e) => setSetting(set.dataset.setting, Number(e.target.value)));
  }
  for (const box of $$('input[data-setting]')) {
    box.addEventListener('change', () => setSetting(box.dataset.setting, box.checked ? 1 : 0));
  }
  const volume = $('volume');
  volume.addEventListener('input', () => {
    volume.dataset.until = performance.now() + 700;
    volume.style.setProperty('--p', volume.value / 2.55 + '%');
    setSetting('volume', Number(volume.value));
  });
  $('songlength').addEventListener('change', () => {
    const match = /^\s*(?:(\d{1,2}):)?(\d{1,4})\s*$/.exec($('songlength').value);
    const seconds = match ? Number(match[1] || 0) * 60 + Number(match[2]) : 0;
    if (seconds < 5 || seconds > 3600) toast('Enter a time from 0:05 to 60:00');
    else setSetting('songlength', seconds);
    showSettings();
  });
  const channel = $('midichannel');
  channel.append(el('option', { value: 0 }, 'All channels'));
  for (let i = 1; i <= 16; i++) channel.append(el('option', { value: i }, 'Channel ' + i));
  channel.addEventListener('change', () => setSetting('midichannel', Number(channel.value)));
  $('shuffle').addEventListener('click', () => {
    setSetting('shuffle', state.settings.shuffle ? 0 : 1);
    showSettings();
  });
  $('repeat').addEventListener('click', () => {
    setSetting('repeat', (state.settings.repeat + 1) % 3);
    showSettings();
  });
}

function showSettings() {
  const s = state.settings;
  for (const key of Object.keys(settingFaders)) settingFaders[key].show(s[key]);
  for (const set of $$('fieldset[data-setting]')) {
    for (const radio of $$('input', set)) radio.checked = Number(radio.value) === s[set.dataset.setting];
  }
  for (const box of $$('input[data-setting]')) box.checked = !!s[box.dataset.setting];
  const volume = $('volume');
  if (performance.now() > Number(volume.dataset.until || 0)) {
    volume.value = s.volume;
    volume.style.setProperty('--p', s.volume / 2.55 + '%');
  }
  if (document.activeElement !== $('songlength')) $('songlength').value = minutes(s.songlength * 1000);
  $('midichannel').value = s.midichannel;
  $('shuffle').setAttribute('aria-pressed', !!s.shuffle);
  const repeat = ['Repeat: off', 'Repeat: whole list', 'Repeat: one song'][s.repeat];
  $('repeat').setAttribute('aria-label', repeat);
  $('repeat').title = repeat;
  $('repeat').classList.toggle('lit', s.repeat > 0);
  $('repeat-one').hidden = s.repeat !== 2;
  lanes.forEach((lane, i) => {
    const muted = !!(s.mute & (1 << i));
    lane.box.classList.toggle('muted', muted);
    lane.mute.setAttribute('aria-pressed', muted);
    lane.icon.setAttribute('href', muted ? '#i-mute' : '#i-sound');
  });
}

// State -----------------------------------------------------------------

let playedAt = 0;  // when state.player.ms was true

function showState() {
  const p = state.player;
  playedAt = performance.now();
  const loaded = p.id || p.demo;
  const title = p.title || p.name || 'Nothing is playing';
  text($('now-title'), loaded ? title : 'Nothing is playing');
  text($('now-by'), loaded ? [p.author, p.year].filter(Boolean).join(', ') : (state.library.count ? 'Choose a tune below' : 'Add a tune below') + ', or play the keyboard under Sounds.');
  text($('now-notice'), !state.module.connected ? 'The sound module does not answer. Settings shows what to check.'
    : state.module.soundOff ? 'Module connected, sound off. Unplug the module to start it again.' : p.notice);
  text($('deck-title'), loaded ? title : 'Nothing is playing');
  const playing = p.state === 'playing' || p.state === 'loading';
  $('toggle-icon').setAttribute('href', playing ? '#i-pause' : '#i-play');
  $('toggle').classList.toggle('lit', playing);
  $('toggle').setAttribute('aria-label', playing ? 'Pause' : 'Play');
  const song = $('song');
  const songs = loaded ? p.songs : 0;
  if (song.options.length !== songs) {
    song.replaceChildren(...Array.from({ length: songs }, (_, i) => el('option', { value: i + 1 }, String(i + 1))));
  }
  song.value = p.song;
  song.disabled = songs < 2;
  text($('chip-mark'), 'QSID ' + ((p.chip || state.settings.chip) === 2 ? '8580' : '6581'));
  showReady();
  document.title = playing ? title + ' - QuantumSID' : 'QuantumSID';
  showSettings();
  showPlayingRow();
  showConnections();
  showMidi();
  showWifi();
  showModule();
  showTime();
}

// The counter in the playback bar, like the one on a tape deck: a drum for each digit.
function turnCounter(ms) {
  const digits = minutes(Math.min(ms, 5999000)).replace(':', '').padStart(4, '0');
  $$('#counter span').forEach((drum, i) => {
    if (drum.textContent === digits[i]) return;
    drum.textContent = digits[i];
    if (!still.matches) drum.animate([{ transform: 'translateY(55%)' }, { transform: 'none' }], 130);
  });
  $('counter').setAttribute('aria-label', 'Played ' + minutes(ms));
}

function showTime() {
  if (!state) return;
  const p = state.player;
  const total = state.settings.songlength * 1000;
  const running = p.state === 'playing' ? performance.now() - playedAt : 0;
  const now = p.state === 'stopped' ? 0 : p.ms + running;
  const automatic = state.settings.autonext && !p.demo;
  turnCounter(now);
  text($('deck-time'), p.state === 'loading' ? 'Loading' : p.state === 'stopped' || !automatic ? '' : 'until ' + minutes(total));
  $('progress').style.width = automatic ? clamp((now / total) * 100, 0, 100) + '%' : '0';
}

function showConnections() {
  const module = state.module.connected && state.module.matches && !state.module.soundOff;
  const keyboard = state.usb.state === 'ready';
  for (const [id, on, yes, no] of [
    ['lamp-module', module, 'Module', !state.module.connected ? 'No module' : state.module.matches ? 'Module sound off' : 'Module does not match'],
    ['lamp-midi', keyboard, 'Keyboard', 'No keyboard'],
  ]) {
    const words = on ? yes + ' connected' : no;
    if ($(id).textContent === words) continue;
    $(id).classList.toggle('on', on);
    $(id).replaceChildren(el('span', {}, on ? yes : no, on ? el('span', { className: 'word' }, ' connected') : ''));
  }
}

// Library ---------------------------------------------------------------

const CHIPS = ['', '6581', '8580', 'Either'];
const CLOCKS = ['', 'PAL', 'NTSC', 'Either'];

function shownTunes() {
  const words = $('search').value.toLowerCase().split(/\s+/).filter(Boolean);
  if (!words.length) return tunes;
  return tunes.filter((t) => {
    const all = (t.title + ' ' + t.author + ' ' + t.year + ' ' + t.name).toLowerCase();
    return words.every((w) => all.includes(w));
  });
}

function showTunes() {
  const list = shownTunes();
  const rows = list.map((t) => {
    const title = t.title || t.name;
    return el('tr', { data: { id: t.id }, draggable: true },
      el('td', { className: 'c-pick' }, el('input', { type: 'checkbox', checked: picked.has(t.id), 'aria-label': 'Select ' + title })),
      el('td', {}, el('button', { className: 'tune', title: title + ' (' + t.name + ')' }, title)),
      el('td', { title: t.author }, t.author), el('td', { title: t.year }, t.year), el('td', { className: 'num' }, String(t.songs)),
      el('td', {}, CHIPS[t.chip] + (t.sids > 1 ? ', ' + t.sids + ' chips' : '')), el('td', {}, CLOCKS[t.clock]));
  });
  $('tunes').tBodies[0].replaceChildren(...rows);
  $('tunes').hidden = !list.length;
  $('empty').hidden = tunes.length > 0 || !state || !state.library.ready;
  $('no-match').hidden = list.length > 0 || !tunes.length;
  text($('tune-count'), tunes.length === list.length ? String(tunes.length) : list.length + ' of ' + tunes.length);
  const lib = state && state.library;
  $('library-problem').hidden = !lib || lib.ok;
  if (lib && !lib.ok) {
    $('library-problem').replaceChildren(
      el('p', {}, 'The tune storage cannot be read, so tunes cannot be added. Erasing it fixes this and removes every tune on the board.'),
      el('button', { className: 'key', onclick: eraseStorage }, 'Erase the storage'));
  }
  showPicked();
  showPlayingRow();
}

function showPlayingRow() {
  for (const row of $('tunes').tBodies[0].rows) {
    const on = Number(row.dataset.id) === state?.player.id && !state.player.demo;
    row.classList.toggle('playing', on);
    if (on) row.setAttribute('aria-current', 'true');
    else row.removeAttribute('aria-current');
  }
}

function showPicked() {
  $('selection').hidden = !picked.size;
  text($('picked-count'), picked.size === 1 ? '1 tune selected' : picked.size + ' tunes selected');
  $('selection').querySelector('[data-pick="rename"]').hidden = picked.size !== 1;
  const list = shownTunes();
  $('pick-all').checked = list.length > 0 && list.every((t) => picked.has(t.id));
}

async function eraseStorage() {
  if (await ask('Erase the storage?', { message: 'Every tune and saved sound on the board is removed.', yes: 'Erase' })) {
    act('/api/tunes/edit', { do: 'erase', confirm: 'erase' });
  }
}

function saveOrder(list) {
  tunes = list;
  showTunes();
  act('/api/tunes/edit', { do: 'order', ids: tunes.map((t) => t.id) });
}

async function pickAction(what) {
  if (what === 'clear') {
    picked.clear();
    showTunes();
  } else if (what === 'rename') {
    const t = tunes.find((x) => picked.has(x.id));
    const name = await ask('Rename the file', { value: t.name, yes: 'Rename' });
    if (name) act('/api/tunes/edit', { do: 'rename', id: t.id, name });
  } else if (what === 'delete') {
    const n = picked.size;
    const one = tunes.find((x) => picked.has(x.id));
    const title = n === 1 ? 'Delete ' + (one.title || one.name) + '?' : 'Delete ' + n + ' tunes?';
    if (await ask(title, { message: 'This removes the file from the board.', yes: 'Delete' })) {
      act('/api/tunes/edit', { do: 'delete', ids: [...picked] });
    }
  } else {
    const list = [...tunes];
    const step = what === 'up' ? -1 : 1;
    const order = list.map((_, i) => i);
    for (const i of step < 0 ? order : order.reverse()) {
      const other = list[i + step];
      if (picked.has(list[i].id) && other && !picked.has(other.id)) [list[i], list[i + step]] = [other, list[i]];
    }
    saveOrder(list);
  }
}

async function upload(files) {
  const box = $('uploads');
  const problems = el('ul');
  const line = el('p');
  box.replaceChildren(line, problems);
  box.hidden = false;
  let added = 0;
  for (const [i, file] of files.entries()) {
    text(line, 'Adding ' + (i + 1) + ' of ' + files.length + ': ' + file.name);
    try {
      if (file.size > 65662) throw new Error('Too large for a SID tune');
      await request('/api/tunes?name=' + encodeURIComponent(file.name.slice(0, 100)), {
        method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': 'application/octet-stream' }, body: file,
      });
      added++;
    } catch (e) {
      problems.append(el('li', {}, file.name + ': ' + e.message));
    }
  }
  text(line, added === 1 ? 'Added 1 tune' : 'Added ' + added + ' tunes');
  if (!problems.children.length) setTimeout(() => { box.hidden = true; }, 4000);
  else box.append(el('button', { className: 'key', onclick: () => { box.hidden = true; } }, 'Close'));
}

function buildLibrary() {
  // Beside the list there is room for these settings, above it they start closed
  const narrow = matchMedia('(max-width: 1080px)');
  const fold = () => { $('chip').open = !narrow.matches; };
  narrow.addEventListener('change', fold);
  fold();
  $('search').addEventListener('input', showTunes);
  $('add').addEventListener('click', () => $('files').click());
  $('files').addEventListener('change', () => {
    if ($('files').files.length) upload([...$('files').files]);
    $('files').value = '';
  });
  $('pick-all').addEventListener('change', () => {
    for (const t of shownTunes()) $('pick-all').checked ? picked.add(t.id) : picked.delete(t.id);
    showTunes();
  });
  $('selection').addEventListener('click', (e) => e.target.dataset.pick && pickAction(e.target.dataset.pick));
  $('demo').addEventListener('click', () => player('demo'));
  $('sort').addEventListener('change', () => {
    const key = $('sort').value;
    if (key) saveOrder([...tunes].sort((a, b) => (a[key] || a.name).localeCompare(b[key] || b.name, undefined, { numeric: true })));
    $('sort').value = '';
  });
  const body = $('tunes').tBodies[0];
  body.addEventListener('click', (e) => {
    if (e.target.matches('.tune')) player('play', { id: Number(e.target.closest('tr').dataset.id) });
  });
  body.addEventListener('change', (e) => {
    const id = Number(e.target.closest('tr').dataset.id);
    e.target.checked ? picked.add(id) : picked.delete(id);
    showPicked();
  });

  // Rows are dragged to change the order, files are dropped anywhere.
  let dragged = null;
  const isFile = (e) => e.dataTransfer && [...e.dataTransfer.types].includes('Files');
  const clearOver = () => $$('.over', body).forEach((r) => r.classList.remove('over'));
  body.addEventListener('dragstart', (e) => {
    dragged = e.target.closest('tr');
    e.dataTransfer.setData('text/plain', dragged.dataset.id);
  });
  body.addEventListener('dragover', (e) => {
    if (!dragged) return;
    e.preventDefault();
    clearOver();
    e.target.closest('tr').classList.add('over');
  });
  body.addEventListener('drop', (e) => {
    if (!dragged) return;
    e.preventDefault();
    const id = Number(dragged.dataset.id);
    const before = Number(e.target.closest('tr').dataset.id);
    if (id !== before) {
      const list = tunes.filter((t) => t.id !== id);
      list.splice(list.findIndex((t) => t.id === before), 0, tunes.find((t) => t.id === id));
      saveOrder(list);
    }
  });
  body.addEventListener('dragend', () => { dragged = null; clearOver(); });

  let depth = 0;
  const hideDrop = () => { depth = 0; $('drop').hidden = true; };
  addEventListener('dragenter', (e) => { if (isFile(e)) { depth++; $('drop').hidden = false; } });
  addEventListener('dragleave', (e) => { if (isFile(e) && --depth <= 0) hideDrop(); });
  addEventListener('dragover', (e) => { if (isFile(e)) e.preventDefault(); });
  addEventListener('drop', (e) => {
    if (!isFile(e)) return;
    e.preventDefault();
    hideDrop();
    location.hash = '#play';
    upload([...e.dataTransfer.files]);
  });
}

// Live view -------------------------------------------------------------

const MONITOR_STALE = 400;
let registers = null;  // last monitor message: 2, sid, 25 registers, 3 envelopes
let registersAt = 0;
const lanes = [];
const still = matchMedia('(prefers-reduced-motion: reduce)');

function buildLanes() {
  for (let i = 0; i < 3; i++) {
    const note = el('span');
    const wave = el('p', { className: 'lane-wave' });
    const use = document.createElementNS('http://www.w3.org/2000/svg', 'use');
    const svg = icon('sound');
    svg.replaceChildren(use);
    const mute = el('button', { className: 'mute', 'aria-label': 'Mute voice ' + (i + 1), title: 'Mute voice ' + (i + 1) }, svg);
    const canvas = el('canvas', { 'aria-hidden': 'true' });
    const box = el('div', { className: 'lane' }, el('div', { className: 'lane-info' },
      el('p', { className: 'lane-note' }, el('small', {}, String(i + 1)), note), wave, mute), canvas);
    box.style.setProperty('--c', 'var(--v' + (i + 1) + ')');
    mute.addEventListener('click', () => {
      setSetting('mute', state.settings.mute ^ (1 << i));
      showSettings();
    });
    $('lanes').append(box);
    lanes.push({ box, note, wave, mute, canvas, icon: use });
  }
}

const WAVES = [[0x10, 'Triangle'], [0x20, 'Saw'], [0x40, 'Pulse'], [0x80, 'Noise']];

function noise(i) {
  const x = Math.sin(i * 127.1) * 43758.5453;
  return (x - Math.floor(x)) * 2 - 1;
}

// One point of a SID waveform, phase 0 to 1, result -1 to 1. Combined waveforms
// are the AND of the two on the chip, the lower one is close enough for a picture.
function wavePoint(control, pulse, phase, seed) {
  if (control & 0x80) return noise(seed);
  let v = 1;
  if (control & 0x10) v = Math.min(v, phase < 0.5 ? phase * 4 - 1 : 3 - phase * 4);
  if (control & 0x20) v = Math.min(v, phase * 2 - 1);
  if (control & 0x40) v = Math.min(v, phase < pulse ? 1 : -1);
  return v;
}

// Sizes a canvas to the screen's own pixels. Returns null while it is not on the screen.
// dot is the length of 3 page pixels, the unit for lines, gaps and meters.
function surface(canvas) {
  const scale = window.devicePixelRatio || 1;
  const w = Math.floor(canvas.clientWidth * scale);
  const h = Math.floor(canvas.clientHeight * scale);
  if (!w || !h) return null;
  if (canvas.width !== w || canvas.height !== h) {
    canvas.width = w;
    canvas.height = h;
  }
  const g = canvas.getContext('2d');
  g.clearRect(0, 0, w, h);
  g.fillStyle = g.strokeStyle = getComputedStyle(canvas).getPropertyValue('--c') || '#fff';
  return { g, w, h, dot: 3 * scale };
}

// Draws y(x) for x from `from` to `to` as a glowing line. y runs from 0 to 1, up.
function plot({ g, h, dot }, from, to, y) {
  const thick = dot * 0.7;
  g.lineWidth = thick;
  g.lineJoin = 'round';
  g.shadowColor = g.strokeStyle;
  g.shadowBlur = dot * 2.3;
  g.beginPath();
  for (let x = from; x < to; x++) g.lineTo(x, thick / 2 + (1 - clamp(y(x), 0, 1)) * (h - thick));
  g.stroke();
  g.shadowBlur = 0;
}

function drawLane(lane, i, fresh, words) {
  const at = 2 + i * 7;
  const r = registers;
  const control = fresh ? r[at + 4] : 0;
  const level = fresh && control & 0xf0 ? r[27 + i] / 255 : 0;
  const clock = state && state.player.clock === 2 ? 1022727 : 985248;
  const hz = fresh ? ((r[at] | (r[at + 1] << 8)) * clock) / 16777216 : 0;
  const pulse = fresh ? (r[at + 2] | ((r[at + 3] & 15) << 8)) / 4096 : 0;
  const s = surface(lane.canvas);
  if (s) {
    const { dot } = s;
    const meter = 5 * dot;
    const width = Math.floor(s.w - meter - 4 * dot);
    const seconds = clamp((width / dot) * 0.00008, 0.008, 0.02);  // less time on a narrow screen, or high notes blur
    plot(s, 0, width, (x) => {
      if (level < 0.01) return 0.5;
      const turns = (x / width) * seconds * hz;
      return 0.5 + 0.44 * level * wavePoint(control, pulse, turns % 1, Math.floor(turns * 8) + Math.floor(registersAt / 40));
    });
    const steps = Math.floor((s.h / dot - 4) / 2);
    for (let k = 0; k < steps; k++) {
      s.g.globalAlpha = k < Math.round(level * steps) ? 1 : 0.22;
      s.g.fillRect(s.w - meter - 2 * dot, s.h - (3 + k * 2) * dot, meter, dot);
    }
    s.g.globalAlpha = 1;
  }
  if (words) {
    const sounding = level >= 0.01 && hz > 0;
    const names = WAVES.filter(([bit]) => control & bit).map(([, name]) => name);
    text(lane.note, sounding ? noteName(Math.round(69 + 12 * Math.log2(hz / 440))) : 'Silent');
    text(lane.wave, sounding ? names.join(' + ') + (control & 0x40 ? ' ' + Math.round(pulse * 100) + '%' : '') : '');
  }
}

// Shape of the filter's response for a picture, x 0 to 1 over the cutoff range.
function response(mode, cutoff, resonance, x) {
  const ratio = Math.pow(2, (x - cutoff) * 8);
  const damping = 1.2 - resonance * 1.02;
  const a = 1 - ratio * ratio;
  const size = Math.sqrt(a * a + damping * damping * ratio * ratio);
  const low = mode & 1 ? 1 : 0;
  const band = mode & 2 ? damping * ratio : 0;
  const high = mode & 4 ? ratio * ratio : 0;
  return Math.hypot(low - high, band) / size;
}

function drawFilter(canvas, mode, cutoff, resonance) {
  const s = surface(canvas);
  if (!s) return;
  const floor = 0.12;
  if (!mode) {
    plot(s, 0, s.w, () => floor);
    return;
  }
  plot(s, 0, s.w, (x) => {
    const db = 20 * Math.log10(response(mode, cutoff, resonance, x / s.w) + 1e-4);
    return floor + ((db + 36) / 54) * (1 - floor);
  });
  s.g.globalAlpha = 0.4;
  const thin = s.dot / 3;
  const line = Math.round(cutoff * (s.w - thin));
  for (let y = 0; y < s.h; y += 3 * thin) s.g.fillRect(line, y, thin, thin);
  s.g.globalAlpha = 1;
}

// The prompt of a computer with nothing to do, on the filter's screen while that is empty.
let filterOn = false;
function showReady() {
  $('ready').hidden = filterOn || state.player.state !== 'stopped';
}

let wordsAt = 0;
let drawnAt = 0;
let wasFresh = true;

function drawLive(now) {
  requestAnimationFrame(drawLive);
  if ($('play-screen').hidden) return;
  const fresh = registers !== null && now - registersAt < MONITOR_STALE;
  if (drawnAt === registersAt && fresh === wasFresh) return;
  if (still.matches && fresh && now - wordsAt < 500) return;
  drawnAt = registersAt;
  wasFresh = fresh;
  const words = now - wordsAt > 120 || !fresh;
  if (words) wordsAt = now;
  lanes.forEach((lane, i) => drawLane(lane, i, fresh, words));
  const r = registers;
  const cutoff = fresh ? (r[2 + 21] & 7) | (r[2 + 22] << 3) : 0;
  const routed = fresh ? r[2 + 23] & 7 : 0;
  const mode = fresh && routed ? (r[2 + 24] >> 4) & 7 : 0;
  const resonance = fresh ? r[2 + 23] >> 4 : 0;
  drawFilter($('filter-live'), mode, cutoff / 2047, resonance / 15);
  if (filterOn !== !!mode) {
    filterOn = !!mode;
    if (state) showReady();
  }
  if (words) {
    const kinds = ['Low', 'Band', 'High'].filter((_, i) => mode & (1 << i));
    const voices = [1, 2, 3].filter((v) => routed & (1 << (v - 1)));
    text($('filter-text'), mode
      ? kinds.join(' + ') + ' pass on voice' + (voices.length > 1 ? 's ' : ' ') + voices.join(', ') + '\nCutoff ' + cutoff + ', resonance ' + resonance
      : 'Filter off');
  }
}

// Sounds ----------------------------------------------------------------

const controls = {};        // by field key, for the part on the screen
const waitingFields = new Map();
let fieldsTimer = 0;

function sendField(key, value) {
  sound.parts[part].values[key] = value;
  sound.parts[part].edited = true;
  waitingFields.set(part + ' ' + key, { part, field: key, value });
  showPatch();
  drawEditor();
  if (!fieldsTimer) {
    fieldsTimer = setTimeout(() => {
      fieldsTimer = 0;
      for (const change of waitingFields.values()) if (socket) socket.send(JSON.stringify(change));
      waitingFields.clear();
    }, 30);
  }
}

function showValue(field, v) {
  if (field.names) return field.names[v - field.min];
  const n = (v / 10 ** field.decimals).toFixed(field.decimals);
  if (field.key.endsWith('pulse_width')) return n + ' (' + Math.round(v / 40.96) + '%)';
  const unit = field.key.endsWith('_pitch') ? '' : field.unit;
  return (field.min < 0 ? signed(Number(n)) : n) + (unit === '%' ? '%' : unit && ' ' + unit);
}

function buildControl(field, label = field.label) {
  const box = el('div', { className: 'field' });
  const id = 'f-' + field.key;
  if (field.control === 'toggle') {
    const input = el('input', { type: 'checkbox', id });
    input.addEventListener('change', () => sendField(field.key, input.checked ? 1 : 0));
    controls[field.key] = { show: (v) => { input.checked = !!v; } };
    return el('label', { className: 'check' }, input, el('span', {}, label));
  }
  if (field.control === 'select') {
    const select = el('select', { id, 'aria-label': field.group + ': ' + (field.key === 'mode' ? label : field.label) });
    field.names.forEach((name, i) => select.append(el('option', { value: field.min + i }, name)));
    select.addEventListener('change', () => sendField(field.key, Number(select.value)));
    controls[field.key] = { show: (v) => { select.value = v; } };
    box.append(el('label', { htmlFor: id }, label), select);
    return box;
  }
  controls[field.key] = fader(box, {
    name: field.key, label, min: field.min, max: field.max,
    show: (v) => showValue(field, v), send: (v) => sendField(field.key, v),
  });
  controls[field.key].input.setAttribute('aria-label', field.group + ': ' + field.label);
  return box;
}

const oscCanvas = [];

function buildEditor() {
  const groups = new Map();
  for (const field of fields) {
    if (field.control === 'text') continue;
    if (!groups.has(field.group)) groups.set(field.group, []);
    groups.get(field.group).push(field);
  }
  let osc = 0;
  for (const [name, list] of groups) {
    const box = el('section', { className: 'group', 'aria-label': name }, el('h2', {}, name));
    if (list[0].key.startsWith('osc')) {
      osc++;
      box.classList.add('osc' + osc);
      const canvas = el('canvas', { 'aria-hidden': 'true' });
      oscCanvas.push(canvas);
      box.append(el('p', { className: 'quiet why', hidden: true }, 'Not used while each note has one voice'), canvas);
      const toggles = el('div', { className: 'toggles' });
      for (const field of list) {
        const control = buildControl(field);
        if (field.control === 'toggle') toggles.append(control);
        else box.append(control);
        if (/_(attack|decay|sustain|release|semitones|cents)$/.test(field.key)) control.classList.add('half');
      }
      box.append(toggles);
    } else if (list.some((f) => f.key.startsWith('step'))) {
      box.classList.add('wide');
      const heads = el('div', { className: 'heads' });
      const steps = el('div', { className: 'steps' });
      box.append(el('p', { className: 'quiet' }, 'A quick run of waveforms and pitches at the start of each note. It gives drums their hit and plucked sounds their bite.'), heads, steps);
      for (const field of list) {
        const n = /^step(\d)_(wave|pitch)$/.exec(field.key);
        if (!n) {
          heads.append(buildControl(field));
        } else if (n[2] === 'wave') {
          steps.append(el('div', { className: 'step' }, buildControl(field, 'Step ' + n[1])));
        } else {
          steps.lastChild.append(buildControl(field, 'Pitch'));
        }
      }
    } else {
      if (name === 'Filter') {
        box.classList.add('filter-group');
        box.append(el('canvas', { id: 'filter-edit', 'aria-hidden': 'true' }));
      } else if (name === 'Sound') {
        box.classList.add('sound-group');
        box.replaceChildren(...list.map((f) => buildControl(f, f.key === 'mode' ? 'Voices in each note' : undefined)),
          el('p', { id: 'voices-text', className: 'quiet' }));
        $('editor').append(box);
        continue;
      } else {
        box.classList.add('pair-group');
      }
      box.append(...list.map((f) => buildControl(f)));
    }
    $('editor').append(box);
  }
  const target = $('l-field');
  for (const [name, list] of groups) {
    target.append(el('optgroup', { label: name }, ...list.map((f) => el('option', { value: f.key }, f.label))));
  }
  target.value = 'cutoff';
}

// Waveform on the left, loudness over time on the right, as the chip will play it.
function drawOscillator(canvas, v, n) {
  const s = surface(canvas);
  if (!s) return;
  const get = (name) => v['osc' + n + '_' + name];
  const control = get('wave') << 4;
  const half = Math.floor(s.w * 0.44);
  const gap = Math.round(6 * s.dot);
  plot(s, 0, half, (x) => {
    const turns = (x / half) * 2;
    return control ? 0.5 + 0.42 * wavePoint(control, get('pulse_width') / 4096, turns % 1, Math.floor(turns * 24)) : 0.5;
  });
  const room = s.w - half - gap;
  const sustain = get('sustain') / 15;
  const a = 1 + (get('attack') / 15) * room * 0.28;
  const d = a + 1 + (get('decay') / 15) * room * 0.28;
  const hold = d + room * 0.14;
  const rel = hold + 1 + (get('release') / 15) * room * 0.28;
  plot(s, half + gap, s.w, (px) => {
    const x = px - half - gap;
    let y = 0;
    if (x < a) y = x / a;
    else if (x < d) y = sustain + (1 - sustain) * Math.exp((-3 * (x - a)) / (d - a));
    else if (x < hold) y = sustain;
    else if (x < rel) y = sustain * Math.exp((-3 * (x - hold)) / (rel - hold));
    return 0.06 + 0.88 * y;
  });
}

function drawEditor() {
  if (!sound || $('sounds-screen').hidden || !fields.length) return;
  const v = sound.parts[part].values;
  const voices = sound.setup.mode === 'single' ? sound.setup.voices : 1;
  oscCanvas.forEach((canvas, i) => {
    const group = canvas.parentElement;
    const reason = i > v.mode ? (v.mode ? 'Not heard in a stack of 2 voices' : 'Not heard while each note has one voice')
      : i >= voices ? 'Not heard, this sound may take ' + (voices > 1 ? '2 voices' : '1 voice') : '';
    group.classList.toggle('off', !!reason);
    const why = group.querySelector('.why');
    why.hidden = !reason;
    text(why, reason);
    drawOscillator(canvas, v, i + 1);
  });
  const each = Math.min(v.mode + 1, voices);
  const many = v.mode ? 1 : voices;
  text($('voices-text'), 'The SID has 3 voices. This sound may take ' + voices + ', and each note uses ' + each
    + (each > 1 ? ' at once for a fuller tone' : '') + ', so you can play ' + (many > 1 ? many + ' notes' : '1 note') + ' at a time.');
  drawFilter($('filter-edit'), v.filter_mode, v.cutoff / 2047, v.resonance / 15);
  $$('.step').forEach((box, i) => box.classList.toggle('off', i >= v.attack_steps));
}

const presetOf = (id) => presets.find((p) => p.id === id);

const presetOption = (p) => el('option', { value: p.id }, p.name);

// The list for a learned button has everything under headings. The one on the Sounds
// screen is worked all the time, so there the group is a choice of its own.
function fillPresets() {
  const groups = [...new Set(presets.map((p) => p.group))];
  const learn = $('l-preset');
  const keep = learn.value;
  learn.replaceChildren(...groups.map((g) => el('optgroup', { label: g }, ...presets.filter((p) => p.group === g).map(presetOption))));
  learn.value = keep;
  $('preset-group').replaceChildren(...groups.map((g) => el('option', {}, g)));
  $('preset').replaceChildren();
}

function showPreset(id) {
  const preset = presetOf(id);
  const group = preset ? preset.group : $('preset-group').value;
  const list = presets.filter((p) => p.group === group);
  const select = $('preset');
  if (select.options.length !== list.length || list.some((p, i) => p.id !== Number(select.options[i].value))) {
    select.replaceChildren(...list.map(presetOption));
  }
  $('preset-group').value = group;
  select.value = id;
}

function showPatch() {
  const p = sound.parts[part];
  const preset = presetOf(p.preset);
  showPreset(p.preset);
  text($('patch-state'), p.edited ? 'Changed and not saved yet' : preset && !preset.saved ? 'Built-in sound' : 'Saved');
  $('p-save').disabled = !p.edited;
  $('p-rename').disabled = !preset || !preset.saved;
  $('p-delete').disabled = !preset || !preset.saved;
}

function showSound() {
  if (!sound || !presets.length || !fields.length) return;
  const setup = sound.setup;
  const single = setup.mode === 'single';
  if (single) part = 0;
  for (const radio of $$('input', $('setup-mode'))) radio.checked = radio.value === setup.mode;
  for (const radio of $$('input', $('setup-voices'))) radio.checked = Number(radio.value) === setup.voices;
  $('setup-voices').hidden = !single;
  $('setup-split').hidden = setup.mode !== 'split';
  $('setup-channel').hidden = setup.mode !== 'channels';
  $('setup-transpose').hidden = single;
  $('split-2').value = setup.split[0];
  $('split-3').value = setup.split[1];
  $('part-channel').value = setup.channels[part];
  $('part-transpose').value = setup.transpose[part];
  const tabs = $('part-tabs');
  tabs.hidden = single;
  const hadFocus = tabs.contains(document.activeElement);
  tabs.replaceChildren(...(single ? [] : [0, 1, 2].map((i) => {
    const p = sound.parts[i];
    const preset = presetOf(p.preset);
    const tab = el('button', {
      role: 'tab', 'aria-selected': String(i === part), 'aria-controls': 'editor', tabIndex: i === part ? 0 : -1,
      onclick: () => choosePart(i),
    }, 'Part ' + (i + 1), el('small', {}, preset ? preset.name : p.values.name));
    tab.style.setProperty('--c', 'var(--v' + (i + 1) + ')');
    return tab;
  })));
  if (hadFocus && !single) tabs.children[part].focus();
  for (const [key, value] of Object.entries(sound.parts[part].values)) if (controls[key]) controls[key].show(value);
  showPatch();
  drawEditor();
  colourKeys();
  showLearn();
}

function choosePart(i) {
  part = i;
  showSound();
}

function stepPreset(step) {
  const now = presets.findIndex((p) => p.id === sound.parts[part].preset);
  const next = presets[(now + step + presets.length) % presets.length];
  loadPreset(next.id);
}

async function loadPreset(id) {
  const p = sound.parts[part];
  if (p.edited && !(await ask('Drop your changes?', { message: 'The changes to this sound are not saved.', yes: 'Drop them' }))) {
    showPatch();
    return;
  }
  if (!await soundAction('load', { preset: id })) showPatch();
}

async function savePreset(asNew) {
  const p = sound.parts[part];
  const preset = presetOf(p.preset);
  if (!asNew && preset && preset.saved) {
    if (await soundAction('save', { preset: preset.id })) toast('Saved');
    return;
  }
  const name = await ask('Save this sound', { value: p.values.name, yes: 'Save', max: 15 });
  if (name && await soundAction('save', { name })) toast('Saved as ' + name);
}

function exportSound() {
  const { name, ...values } = sound.parts[part].values;
  const file = JSON.stringify({ format: 'quantumsid-instrument', version: 1, name, values }, null, 2) + '\n';
  const link = el('a', { href: URL.createObjectURL(new Blob([file], { type: 'application/json' })), download: name.replace(/[^\w -]/g, '_') + '.json' });
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}

async function importSound(file) {
  try {
    if (file.size > 20000) throw new Error();
    const data = JSON.parse(await file.text());
    if (data.format !== 'quantumsid-instrument' || typeof data.values !== 'object') throw new Error();
    const values = {};
    for (const f of fields) if (Number.isFinite(data.values[f.key])) values[f.key] = clamp(Math.round(data.values[f.key]), f.min, f.max);
    await soundAction('import', { name: String(data.name || 'Imported').slice(0, 15), values });
  } catch (e) {
    toast(file.name + ' is not a QuantumSID sound');
  }
}

function buildSounds() {
  $('preset').addEventListener('change', () => loadPreset(Number($('preset').value)));
  $('preset-group').addEventListener('change', () => loadPreset(presets.find((p) => p.group === $('preset-group').value).id));
  $('preset-prev').addEventListener('click', () => stepPreset(-1));
  $('preset-next').addEventListener('click', () => stepPreset(1));
  $('p-save').addEventListener('click', () => savePreset(false));
  $('p-saveas').addEventListener('click', () => savePreset(true));
  $('p-copy').addEventListener('click', async () => {
    const name = await ask('Name of the copy', { value: sound.parts[part].values.name.slice(0, 13) + ' 2', yes: 'Duplicate', max: 15 });
    if (name) soundAction('duplicate', { name });
  });
  $('p-rename').addEventListener('click', async () => {
    const preset = presetOf(sound.parts[part].preset);
    const name = await ask('Rename this sound', { value: preset.name, yes: 'Rename', max: 15 });
    if (name) soundAction('rename', { preset: preset.id, name });
  });
  $('p-delete').addEventListener('click', async () => {
    const preset = presetOf(sound.parts[part].preset);
    if (await ask('Delete ' + preset.name + '?', { message: 'The sound is removed from the board.', yes: 'Delete' })) {
      soundAction('delete', { preset: preset.id });
    }
  });
  $('p-export').addEventListener('click', exportSound);
  $('p-import').addEventListener('click', () => $('p-file').click());
  $('p-file').addEventListener('change', () => {
    if ($('p-file').files[0]) importSound($('p-file').files[0]);
    $('p-file').value = '';
  });
  $('setup-mode').addEventListener('change', (e) => soundAction('setup', { mode: e.target.value }));
  $('setup-voices').addEventListener('change', (e) => soundAction('setup', { voices: Number(e.target.value) }));
  for (const id of ['split-2', 'split-3']) {
    for (let n = 24; n <= 96; n++) $(id).append(el('option', { value: n }, noteName(n)));
    $(id).addEventListener('change', () => {
      const low = Number($('split-2').value);
      const high = Number($('split-3').value);
      soundAction('setup', { split: low <= high ? [low, high] : id === 'split-2' ? [low, low] : [high, high] });
    });
  }
  for (let i = 1; i <= 16; i++) $('part-channel').append(el('option', { value: i }, String(i)));
  for (let i = 36; i >= -36; i--) $('part-transpose').append(el('option', { value: i }, signed(i)));
  const replace = (list, value) => list.map((v, i) => (i === part ? value : v));
  $('part-channel').addEventListener('change', (e) => soundAction('setup', { channels: replace(sound.setup.channels, Number(e.target.value)) }));
  $('part-transpose').addEventListener('change', (e) => soundAction('setup', { transpose: replace(sound.setup.transpose, Number(e.target.value)) }));
  $('part-tabs').addEventListener('keydown', (e) => {
    const step = { ArrowLeft: 2, ArrowRight: 1 }[e.key];
    if (step) choosePart((part + step) % 3);
  });
}

// Piano -----------------------------------------------------------------

const LETTERS = ['KeyA', 'KeyW', 'KeyS', 'KeyE', 'KeyD', 'KeyF', 'KeyT', 'KeyG', 'KeyY', 'KeyH', 'KeyU', 'KeyJ', 'KeyK', 'KeyO', 'KeyL'];
const isBlack = (n) => [1, 3, 6, 8, 10].includes(n % 12);
const heldKeys = new Map();  // what holds it (pointer or computer key): note
const keyOf = new Map();     // note: its element
let lowest = 48;

function sendMidi(...message) {
  if (socket && socket.readyState === 1) socket.send(new Uint8Array([1, ...message]));
}

// In the channel setup the page plays the part it is showing.
const channel = () => (sound && sound.setup.mode === 'channels' ? sound.setup.channels[part] - 1 : 0);

function press(holder, note) {
  if (note > 127) return;
  release(holder);
  heldKeys.set(holder, { note, channel: channel() });
  sendMidi(0x90 | channel(), note, 100);
  keyOf.get(note)?.classList.add('down');
}

function release(holder) {
  const held = heldKeys.get(holder);
  if (!held) return;
  heldKeys.delete(holder);
  if ([...heldKeys.values()].some((h) => h.note === held.note)) return;
  sendMidi(0x80 | held.channel, held.note, 0);
  keyOf.get(held.note)?.classList.remove('down');
}

const releaseAll = () => [...heldKeys.keys()].forEach(release);

function buildPiano() {
  const piano = $('piano');
  const width = piano.clientWidth;
  if (!width) return;
  const whites = clamp(Math.floor(width / 52), 8, 22);
  keyOf.clear();
  const items = [];
  let white = 0;
  for (let n = lowest; white < whites || isBlack(n); n++) {
    if (n > 127) break;
    const letter = LETTERS[n - lowest];
    const label = letter ? el('kbd', {}, letter.slice(3)) : n % 12 === 0 ? noteName(n) : '';
    const key = el('div', { className: isBlack(n) ? 'black' : 'white', data: { note: n } }, label);
    if (isBlack(n)) {
      if (white >= whites) break;
      key.style.left = ((white - 0.31) / whites) * 100 + '%';
      key.style.width = (0.62 / whites) * 100 + '%';
    } else {
      white++;
    }
    keyOf.set(n, key);
    items.push(key);
  }
  piano.replaceChildren(...items);
  text($('oct-text'), noteName(lowest) + ' to ' + noteName(Math.max(...keyOf.keys())));
  colourKeys();
}

function colourKeys() {
  const split = sound && sound.setup.mode === 'split' ? sound.setup.split : null;
  for (const [n, key] of keyOf) {
    if (split) key.style.setProperty('--c', 'var(--v' + (n >= split[1] ? 3 : n >= split[0] ? 2 : 1) + ')');
    else key.style.removeProperty('--c');
  }
}

function buildKeys() {
  const piano = $('piano');
  const under = (e) => document.elementFromPoint(e.clientX, e.clientY)?.closest?.('[data-note]');
  piano.addEventListener('pointerdown', (e) => {
    const key = e.target.closest('[data-note]');
    if (!key || e.button) return;
    e.preventDefault();
    // Without capture, a finger can slide from key to key
    if (e.target.hasPointerCapture(e.pointerId)) e.target.releasePointerCapture(e.pointerId);
    press(e.pointerId, Number(key.dataset.note));
  });
  addEventListener('pointermove', (e) => {
    if (!heldKeys.has(e.pointerId)) return;
    const key = under(e);
    if (!key) release(e.pointerId);
    else if (Number(key.dataset.note) !== heldKeys.get(e.pointerId).note) press(e.pointerId, Number(key.dataset.note));
  });
  for (const name of ['pointerup', 'pointercancel']) addEventListener(name, (e) => release(e.pointerId));

  const typing = (t) => t.closest('select, dialog, input:not([type="range"], [type="checkbox"], [type="radio"])');
  addEventListener('keydown', (e) => {
    const i = LETTERS.indexOf(e.code);
    if (i < 0 || e.repeat || e.ctrlKey || e.altKey || e.metaKey || $('keys').hidden || typing(e.target)) return;
    press(e.code, lowest + i);
  });
  addEventListener('keyup', (e) => release(e.code));
  addEventListener('blur', releaseAll);
  const move = (step) => {
    releaseAll();
    lowest = clamp(lowest + step, 12, 96);
    buildPiano();
  };
  $('oct-down').addEventListener('click', () => move(-12));
  $('oct-up').addEventListener('click', () => move(12));
  const fold = (hide) => {
    releaseAll();
    piano.hidden = hide;
    $('keys-fold').setAttribute('aria-expanded', !hide);
    text($('keys-fold'), hide ? 'Show keys' : 'Hide keys');
    buildPiano();
  };
  $('keys-fold').addEventListener('click', () => fold(!piano.hidden));
  if (matchMedia('(max-width: 720px)').matches) fold(true);  // a phone has no room for them
  addEventListener('resize', () => { releaseAll(); buildPiano(); drawEditor(); registersAt++; });
}

// MIDI ------------------------------------------------------------------

function showMidi() {
  const usb = state.usb;
  const name = usb.name || 'The keyboard';
  const words = {
    empty: usb.ever
      ? ['No keyboard connected', 'Plug it in again at any time.']
      : ['No keyboard connected', 'Plug a USB MIDI keyboard into the port marked USB. Nothing has ever answered on that port. If the keyboard stays dark, the port is not giving it power: most of these boards only do so once the pad marked USB-OTG on the back is bridged with solder. A keyboard with its own power supply works without that.'],
    other: [name + ' is not a MIDI keyboard', 'It is connected, but it has no MIDI port. Plug in a keyboard that offers USB MIDI.'],
    ready: [name, 'Connected and ready. Its keys play what is set up under Sounds. A key press stops a playing tune.'],
    retrying: [name, 'It stopped answering. Trying to bring it back.'],
    stuck: [name, 'It stopped answering and did not come back. Unplug it and plug it in again.'],
    failed: ['The USB port did not start', 'Restart the board. If this stays, its firmware needs to be installed again.'],
  }[usb.state];
  text($('midi-title'), words[0]);
  text($('midi-help'), words[1]);
  showControls();
}

function controlText(c) {
  const p = sound && sound.setup.mode !== 'single' ? ' of part ' + (c.part + 1) : '';
  if (c.action === 'field') {
    const f = fields.find((x) => x.key === c.field);
    return f ? f.group + ', ' + f.label.toLowerCase() + p : c.field;
  }
  if (c.action === 'preset') return (presetOf(c.preset)?.name || 'A deleted sound') + p;
  return { volume: 'Volume', next: 'Next sound' + p, previous: 'Previous sound' + p, panic: 'Stop all sound' }[c.action];
}

let controlsShown = '';
let showLearn = () => {};

function showControls() {
  if (!state) return;
  const m = state.midi;
  text($('l-go'), m.learning ? 'Move a knob or press a button. Cancel' : 'Learn');
  $('l-go').setAttribute('aria-pressed', m.learning);
  const key = JSON.stringify(m.controls) + presets.length + fields.length + (sound ? sound.setup.mode : '');
  if (key === controlsShown) return;
  controlsShown = key;
  $('controls').replaceChildren(...m.controls.map((c, i) => el('li', {},
    el('span', {}, controlText(c)),
    el('span', { className: 'quiet' }, (c.note ? 'Key ' + noteName(c.number) : 'Controller ' + c.number) + ', channel ' + c.channel),
    el('button', { className: 'key', 'aria-label': 'Remove ' + controlText(c), onclick: () => act('/api/midi', { do: 'remove', index: i }) }, 'Remove'))));
}

function describe(status, a, b) {
  switch (status & 0xf0) {
    case 0x80: return 'Key up ' + noteName(a);
    case 0x90: return b ? 'Key down ' + noteName(a) + ', velocity ' + b : 'Key up ' + noteName(a);
    case 0xa0: return 'Key pressure ' + noteName(a) + ', ' + b;
    case 0xb0: return ({ 1: 'Modulation wheel', 7: 'Volume', 64: 'Sustain pedal' }[a] || 'Controller ' + a) + ', value ' + b;
    case 0xc0: return 'Program ' + (a + 1);
    case 0xd0: return 'Pressure ' + a;
    default: return 'Pitch bend ' + signed((a | (b << 7)) - 8192);
  }
}

function received(source, status, a, b) {
  if (source === 0 && (status & 0xe0) === 0x80) {
    keyOf.get(a)?.classList.toggle('down', (status & 0x10) !== 0 && b > 0);
  }
  if (source !== 0) return;
  const list = $('monitor');
  list.prepend(el('li', {}, el('span', {}, describe(status, a, b)), el('span', {}, 'Channel ' + ((status & 15) + 1))));
  while (list.children.length > 100) list.lastChild.remove();
  $('monitor-empty').hidden = true;
}

function buildMidi() {
  $('panic').addEventListener('click', () => act('/api/midi', { do: 'panic' }));
  $('monitor-clear').addEventListener('click', () => {
    $('monitor').replaceChildren();
    $('monitor-empty').hidden = false;
  });
  const needs = { field: ['field', 'part'], preset: ['preset', 'part'], next: ['part'], previous: ['part'] };
  const update = () => {
    const used = needs[$('l-action').value] || [];
    const single = !sound || sound.setup.mode === 'single';
    for (const e of $$('[data-for]')) e.hidden = !used.includes(e.dataset.for) || (e.dataset.for === 'part' && single);
    if (single) $('l-part').value = 0;
  };
  $('l-action').addEventListener('change', update);
  showLearn = update;
  update();
  $('l-go').addEventListener('click', () => {
    if (state.midi.learning) {
      act('/api/midi', { do: 'cancel' });
    } else {
      act('/api/midi', {
        do: 'learn', action: $('l-action').value, part: Number($('l-part').value),
        field: $('l-field').value, preset: Number($('l-preset').value),
      });
    }
  });
}

// Wi-Fi, module and firmware --------------------------------------------

let networksShown = '';

function showWifi() {
  const w = state.wifi;
  const parts = [];
  if (w.joined) parts.push('Connected to ' + w.network + '. This page is at http://' + w.address + ' and http://' + w.host + '.local.');
  else if (w.joining) parts.push('Joining ' + w.network + '.');
  if (w.hotspot) parts.push('The board\'s own network ' + w.hotspotName + ' is on, at http://192.168.4.1.');
  text($('wifi-now'), parts.join(' '));
  $('wifi-problem').hidden = !w.problem;
  text($('wifi-problem'), w.problem || '');
  $('wifi-forget').hidden = !w.network;
  $('wifi-scan').disabled = w.scanning;
  text($('wifi-scan'), w.scanning ? 'Looking' : 'Look for networks');
}

async function showNetworks() {
  let list;
  try {
    list = (await request('/api/wifi')).networks || [];
  } catch (e) {
    return;
  }
  const key = JSON.stringify(list);
  if (key === networksShown) return;
  networksShown = key;
  $('networks').replaceChildren(...list.map((n) => el('li', {},
    el('button', { className: 'plain', onclick: () => chooseNetwork(n) }, n.name),
    el('span', { className: 'quiet' }, (n.secure ? '' : 'Open, ') + (n.signal > -60 ? 'strong' : n.signal > -75 ? 'fair' : 'weak')))));
}

let joining = null;

function chooseNetwork(network) {
  joining = network;
  text($('join-name'), network.name);
  $('join').hidden = false;
  $('join-pass').value = '';
  $('join-pass').disabled = !network.secure;
  $('join-pass').focus();
}

function showModule() {
  const m = state.module;
  const facts = [];
  if (!m.connected) facts.push(['Connection', 'Not answering. Check the two data wires, the ground wire and the module\'s power.']);
  else if (!m.matches) facts.push(['Connection', 'Firmware ' + m.version + ' does not fit this page. Install matching versions on both boards.']);
  else if (m.soundOff) facts.push(['Connection', 'Connected, sound off. The module failed to start its sound three times and stopped trying. Unplug it to start it again.'], ['Firmware', m.version]);
  else {
    facts.push(['Connection', 'Connected'], ['Firmware', m.version], ['Load', m.cpu + '%'], ['Missed audio blocks', String(m.underruns)],
      ['Dropped MIDI messages', String(m.dropped)], ['Slowest key', (m.worstUs / 1000).toFixed(1) + ' ms from keyboard to module']);
  }
  facts.push(['Damaged messages', String(m.badFrames)], ['Unanswered messages', String(m.timeouts)], ['Module restarts', String(m.restarts)]);
  const list = $('module-facts');
  if (list.children.length !== facts.length * 2) {
    list.replaceChildren(...facts.flatMap(() => [el('dt'), el('dd')]));
  }
  facts.forEach(([name, value], i) => {
    text(list.children[i * 2], name);
    text(list.children[i * 2 + 1], value);
  });
  const lib = state.library;
  text($('storage-text'), bytes(lib.used) + ' of ' + bytes(lib.total) + ' used, ' + lib.count + (lib.count === 1 ? ' tune' : ' tunes'));
  $('storage-fill').style.width = (lib.total ? (lib.used / lib.total) * 100 : 0) + '%';
  text($('version'), state.system.version);
}

async function installUpdate(file) {
  if (!(await ask('Install ' + file.name + '?', { message: 'The board restarts afterwards. Tunes, sounds and settings stay.', yes: 'Install' }))) return;
  text($('update-text'), 'Installing. Keep the power on.');
  try {
    await request('/api/update', { method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': 'application/octet-stream' }, body: file });
    text($('update-text'), 'Installed. The board restarts now and this page reloads. Leave the power on for a minute: the board keeps the new '
      + 'firmware once it has run for 30 seconds and can be reached. Until then a restart brings the old one back, and the version above shows it.');
    reloading = setTimeout(() => location.reload(), 9000);
  } catch (e) {
    text($('update-text'), e.message);
  }
}

function buildSystem() {
  $('wifi-scan').addEventListener('click', () => act('/api/wifi', { do: 'scan' }));
  $('wifi-forget').addEventListener('click', async () => {
    if (await ask('Forget ' + state.wifi.network + '?', { message: 'The board goes back to its own network. Connect to that one to reach this page.', yes: 'Forget' })) {
      act('/api/wifi', { do: 'forget' });
    }
  });
  $('join-show').addEventListener('change', () => { $('join-pass').type = $('join-show').checked ? 'text' : 'password'; });
  $('join').addEventListener('submit', async (e) => {
    e.preventDefault();
    const password = $('join-pass').value;
    if (joining.secure && password.length < 8) {
      toast('A Wi-Fi password has at least 8 characters');
      return;
    }
    if (await act('/api/wifi', { do: 'join', name: joining.name, password })) $('join').hidden = true;
  });
  $('update').addEventListener('click', () => $('update-file').click());
  $('update-file').addEventListener('change', () => {
    if ($('update-file').files[0]) installUpdate($('update-file').files[0]);
    $('update-file').value = '';
  });
  setInterval(() => { if (!$('settings-screen').hidden) showNetworks(); }, 2000);
}

// Transport and navigation ----------------------------------------------

function buildDeck() {
  $('toggle').addEventListener('click', () => {
    const p = state.player;
    if (p.state === 'playing' || p.state === 'loading') player('pause');
    else if (p.state === 'paused' || p.id) player('resume');
    else if (p.demo || !tunes.length) player('demo');
    else player('play', { id: tunes[0].id });
  });
  $('stop').addEventListener('click', () => player('stop'));
  $('next').addEventListener('click', () => player('next'));
  $('prev').addEventListener('click', () => player('previous'));
  $('song').addEventListener('change', () => player('song', { song: Number($('song').value) }));
  setInterval(showTime, 250);
}

const SCREENS = ['play', 'sounds', 'midi', 'settings'];

function showScreen() {
  // Another hash, such as the skip link's, stays on the screen that is open
  const open = SCREENS.find((s) => !$(s + '-screen').hidden);
  const name = SCREENS.includes(location.hash.slice(1)) ? location.hash.slice(1) : open || 'play';
  if (name === open) return;
  for (const s of SCREENS) $(s + '-screen').hidden = s !== name;
  for (const link of $$('nav a')) {
    if (link.hash === '#' + name) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
  }
  $('keys').hidden = name !== 'sounds';
  document.body.dataset.screen = name;
  releaseAll();
  if (name === 'sounds') {
    buildPiano();
    drawEditor();
  }
  if (name === 'settings') showNetworks();
  registersAt++;
  scrollTo(0, 0);
}

async function start() {
  buildLanes();
  buildSettings();
  buildLibrary();
  buildSounds();
  buildKeys();
  buildMidi();
  buildSystem();
  buildDeck();
  addEventListener('hashchange', showScreen);
  showScreen();
  connect();
  requestAnimationFrame(drawLive);
  while (!fields.length) {
    try {
      fields = (await request('/api/fields')).fields;
    } catch (e) {
      await new Promise((r) => setTimeout(r, 2000));
    }
  }
  buildEditor();
  showSound();
  showControls();
}

start();
