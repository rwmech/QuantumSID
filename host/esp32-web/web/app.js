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
let targets = [];     // what else a knob can move, from the firmware
let presets = [];
let midi = null;      // profiles and what each knob does, from /api/midi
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

// Resolves to the text typed, the value chosen, true without either, or null on cancel.
function ask(title, { message = '', value = null, yes = 'OK', max = 100, choices = null } = {}) {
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
  const choice = $('ask-choice');
  choice.hidden = !choices;
  choice.replaceChildren(...(choices || []).map(([id, name]) => el('option', { value: id }, name)));
  dialog.returnValue = '';
  dialog.showModal();
  if (value !== null) input.select();
  return new Promise((resolve) => {
    dialog.addEventListener('close', () => {
      if (dialog.returnValue !== 'yes') resolve(null);
      else if (choices) resolve(choice.value);
      else resolve(value === null ? true : input.value.trim() || null);
    }, { once: true });
  });
}

// What this browser remembers about the page. Storage can be full or switched off, then it
// lasts until the page closes.
const kept = new Map();
function remember(name, value) {
  kept.set(name, value);
  try {
    localStorage.setItem('quantumsid-' + name, value);
  } catch (e) { /* kept has it */ }
}
function recall(name) {
  if (kept.has(name)) return kept.get(name);
  try {
    return localStorage.getItem('quantumsid-' + name);
  } catch (e) {
    return null;
  }
}

const narrow = matchMedia('(max-width: 1080px)');  // the same as in app.css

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
const soundAction = (what, more = {}) => {
  sendWaiting();  // a fader moved just before, or it would leave after this and change the new sound
  return act('/api/sound', { do: what, part, ...more });
};

let socket = null;
const me = 1 + Math.floor(Math.random() * 2147483646);  // so that the board knows whose learning ends with a connection
let retry = 500;
let reload = true;  // the board may have restarted since, and its list numbers with it

function connect() {
  const ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws');
  ws.binaryType = 'arraybuffer';
  ws.onopen = () => {
    socket = ws;
    retry = 500;
    reload = true;
    ws.send(JSON.stringify({ page: me }));
    $('offline').hidden = true;
  };
  ws.onmessage = (e) => {
    if (typeof e.data === 'string') onText(JSON.parse(e.data));
    else onBinary(new Uint8Array(e.data));
  };
  ws.onclose = () => {
    socket = null;
    heldKeys.clear();
    // The small browser a phone opens for a new network may not have live connections, so
    // the setup gets along without
    if (location.hash !== '#setup') $('offline').hidden = false;
    request('/api/state').then((s) => {
      if (!socket) onText(s);
      if (location.hash === '#setup') $('offline').hidden = true;
    }, () => { $('offline').hidden = false; });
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
    const there = (s) => s && ['ready', 'retrying'].includes(s.usb.state);
    if (learnMode && there(before) && !there(state)) {
      setLearnMode(false);
      toast('The keyboard is gone, so learning has ended');
    }
    showState();
    if (all || before.library.serial !== state.library.serial) loadTunes();
    if (all || before.sound.presets !== state.sound.presets) loadPresets();
    if (all || before.midi.serial !== state.midi.serial) loadMidi();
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
    presets.sort((a, b) => !!b.saved - !!a.saved);  // the own ones first, they are the ones people look for
  } catch (e) {
    return;
  }
  fillPresets();
  showSound();
  showMaps();
}

async function loadMidi() {
  const before = midi;
  try {
    midi = await request('/api/midi');
  } catch (e) {
    return;
  }
  if (midi.problem && midi.problem !== before?.problem) toast(midi.problem);
  showProfiles();
  showMaps();
  showMarks();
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
  box.replaceChildren(named(el('label', { htmlFor: id }, label), box.dataset.slider || name), output, input);
  return {
    input,
    show(value) {
      if (performance.now() < busyUntil) return;
      input.value = value;
      paint();
    },
  };
}

// Help -------------------------------------------------------------------

// The texts are in help.js. Pointing at an i, or reaching it with Tab, shows its text for as
// long as that lasts. A click or a tap keeps it open, so that it works without a mouse.
let helpOpen = null;   // the i whose text is on the screen
let helpKept = false;
let helpTimer = 0;

const helpKey = (key) => (HELP[key] ? key : key.replace(/^(osc|step)\d_/, '$1_'));
// The text that covers a setting, its own or that of a neighbour
const helpOf = (key) => (HELP[helpKey(key)] ? helpKey(key) : PLAIN[helpKey(key)] || '');

function dress(button) {
  button.type = 'button';
  button.textContent = 'i';
  button.setAttribute('aria-label', 'Help: ' + HELP[button.dataset.help][0]);
  button.setAttribute('aria-expanded', 'false');
  return button;
}

// A name with its i behind it, if there is a text
function named(name, key) {
  return HELP[helpKey(key)] ? el('span', { className: 'named' }, name, dress(el('button', { className: 'info', data: { help: helpKey(key) } }))) : name;
}

// The controls a text is about. They stay free, and using them does not close it.
function helpedBy(button) {
  const near = button.closest('.group, .step');
  const all = near ? [...near.querySelectorAll('[data-helped="' + button.dataset.help + '"]')] : [];
  return all.length ? all : [button.closest('.field, fieldset, .learn-set, .named') || button];
}

function around(boxes) {
  const all = boxes.map((b) => b.getBoundingClientRect());
  return { left: Math.min(...all.map((r) => r.left)), right: Math.max(...all.map((r) => r.right)), top: Math.min(...all.map((r) => r.top)), bottom: Math.max(...all.map((r) => r.bottom)) };
}

// Beside the controls, else below or above them, and always on the screen
function placeHelp() {
  if (!helpOpen) return;
  const at = helpOpen.getBoundingClientRect();
  const floor = ($('keys').hidden ? document.querySelector('.deck') : $('keys')).getBoundingClientRect().top;
  if (!at.width || at.bottom < 0 || at.top > floor) return hideHelp();
  const box = $('help');
  const w = box.offsetWidth;
  const h = box.offsetHeight;
  const low = Math.max(floor - h - 8, 8);
  const place = (own) => {
    const y = clamp(at.top - 12, 8, low);
    const x = clamp(at.left - 14, 8, innerWidth - w - 8);
    return [[own.right + 10, y], [own.left - w - 10, y], [x, own.bottom + 8], [x, own.top - h - 8]]
      .find(([left, top]) => left >= 8 && left + w <= innerWidth - 8 && top >= 8 && top <= low);
  };
  const own = around([...helpedBy(helpOpen), helpOpen]);
  const line = around([helpOpen.closest('.field, .named') || helpOpen]);
  const [x, y] = place(own) || place(line) || [clamp(at.left - 14, 8, innerWidth - w - 8), low];
  box.style.left = x + 'px';
  box.style.top = y + 'px';
}

function hideHelp() {
  clearTimeout(helpTimer);
  if (!helpOpen) return;
  helpOpen.setAttribute('aria-expanded', 'false');
  helpOpen = null;
  helpKept = false;
  $('help').hidden = true;
  $('help-said').textContent = '';
}

function showHelp(button, keep) {
  clearTimeout(helpTimer);
  if (helpOpen !== button) {
    hideHelp();
    helpOpen = button;
    const [title, words, hint] = HELP[button.dataset.help];
    const [head, body, extra] = $('help').children;
    head.textContent = title;
    body.textContent = words;
    extra.textContent = hint ? 'Try: ' + hint : '';
    extra.hidden = !hint;
    $('help').hidden = false;
    $('help-said').textContent = words + ' ' + extra.textContent;
    button.setAttribute('aria-expanded', 'true');
    placeHelp();
  }
  helpKept = keep;
}

function buildHelp() {
  for (const button of $$('.info')) dress(button);
  const on = (e, what) => e.target.closest?.(what);
  document.addEventListener('pointerover', (e) => {
    if (e.pointerType !== 'mouse' || helpKept) return;
    const button = on(e, '.info');
    clearTimeout(helpTimer);
    if (button) helpTimer = setTimeout(showHelp, helpOpen ? 0 : 120, button, false);
    else if (helpOpen && !on(e, '#help')) helpTimer = setTimeout(hideHelp, 250);
  });
  document.addEventListener('focusin', (e) => {
    const button = on(e, '.info');
    if (button && button !== helpOpen && button.matches(':focus-visible')) showHelp(button, false);
  });
  document.addEventListener('focusout', (e) => { if (on(e, '.info') === helpOpen && !helpKept) hideHelp(); });
  document.addEventListener('click', (e) => {
    const button = on(e, '.info');
    if (!button) return;
    if (button === helpOpen && helpKept) hideHelp();
    else showHelp(button, true);
  });
  document.addEventListener('pointerdown', (e) => {
    if (!helpOpen || on(e, '.info, #help, #keys') || helpedBy(helpOpen).some((b) => b.contains(e.target))) return;
    hideHelp();
  }, true);
  document.addEventListener('keydown', (e) => {
    if (e.key !== 'Escape' || !helpOpen) return;
    e.stopImmediatePropagation();
    e.preventDefault();
    hideHelp();
  }, true);
  addEventListener('scroll', placeHelp, { capture: true, passive: true });
  addEventListener('resize', placeHelp);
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
  [...lanes, ...soundLanes].forEach((lane, i) => {
    const muted = !!(s.mute & (1 << (i % 3)));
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
  showDemo();
  showConnections();
  showMidi();
  showLearning();
  showWifi();
  showSetup();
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
  if (await ask('Erase the storage?', { message: 'Every tune and saved sound on the board is removed. The profiles of your keyboards stay.', yes: 'Erase' })) {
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
const lanes = [];       // of the Player
const soundLanes = [];  // of Sounds, the same three voices
const still = matchMedia('(prefers-reduced-motion: reduce)');

function buildLanes(place, list) {
  for (let i = 0; i < 3; i++) {
    const note = el('span');
    const wave = el('p', { className: 'lane-wave' });
    const use = document.createElementNS('http://www.w3.org/2000/svg', 'use');
    const svg = icon('sound');
    svg.replaceChildren(use);
    const mute = el('button', { className: 'mute', 'aria-label': 'Mute voice ' + (i + 1), title: 'Mute voice ' + (i + 1) }, svg);
    const canvas = el('canvas', { 'aria-hidden': 'true' });
    const number = el('small', {}, String(i + 1));
    const box = el('div', { className: 'lane' }, el('div', { className: 'lane-info' },
      el('p', { className: 'lane-note' }, number, note), wave, mute), canvas);
    box.style.setProperty('--c', 'var(--v' + (i + 1) + ')');
    mute.addEventListener('click', () => {
      setSetting('mute', state.settings.mute ^ (1 << i));
      showSettings();
    });
    place.append(box);
    list.push({ box, number, note, wave, mute, canvas, icon: use });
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
    lane.box.classList.toggle('sounding', sounding);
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

// What the chip's filter does at this moment
function liveFilter(fresh) {
  const r = registers;
  const routed = fresh ? r[2 + 23] & 7 : 0;
  const mode = fresh && routed ? (r[2 + 24] >> 4) & 7 : 0;
  const voices = [1, 2, 3].filter((v) => routed & (1 << (v - 1)));
  return {
    mode, cutoff: fresh ? (r[2 + 21] & 7) | (r[2 + 22] << 3) : 0, resonance: fresh ? r[2 + 23] >> 4 : 0,
    kind: ['Low', 'Band', 'High'].filter((_, i) => mode & (1 << i)).join(' + ') + ' pass',
    voices: 'voice' + (voices.length > 1 ? 's ' : ' ') + voices.join(', '),
  };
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
  const playing = !$('play-screen').hidden;
  if (!playing && $('sounds-screen').hidden) return;
  const fresh = registers !== null && now - registersAt < MONITOR_STALE;
  if (drawnAt === registersAt && fresh === wasFresh) return;
  if (still.matches && fresh && now - wordsAt < 500) return;
  drawnAt = registersAt;
  wasFresh = fresh;
  const words = now - wordsAt > 120 || !fresh;
  if (words) wordsAt = now;
  (playing ? lanes : soundLanes).forEach((lane, i) => drawLane(lane, i, fresh, words));
  const f = liveFilter(fresh);
  drawFilter($(playing ? 'filter-live' : 'sound-filter'), f.mode, f.cutoff / 2047, f.resonance / 15);
  const level = 'Cutoff ' + f.cutoff + ', resonance ' + f.resonance;
  if (!playing) {
    if (words) {
      text($('sound-filter-kind'), f.mode ? f.kind : 'Filter off');
      text($('sound-filter-text'), f.mode ? 'On ' + f.voices + '. ' + level : '');
    }
    return;
  }
  if (filterOn !== !!f.mode) {
    filterOn = !!f.mode;
    if (state) showReady();
  }
  if (words) text($('filter-text'), f.mode ? f.kind + ' on ' + f.voices + '\n' + level : 'Filter off');
}

// Sounds ----------------------------------------------------------------

const controls = {};        // by field key, for the part on the screen
const waitingFields = new Map();
let fieldsTimer = 0;

function sendWaiting() {
  clearTimeout(fieldsTimer);
  fieldsTimer = 0;
  for (const change of waitingFields.values()) if (socket) socket.send(JSON.stringify(change));
  waitingFields.clear();
}

function sendField(key, value) {
  sound.parts[part].values[key] = value;
  sound.parts[part].edited = true;
  waitingFields.set(part + ' ' + key, { part, field: key, value });
  showPatch();
  drawEditor();
  if (!fieldsTimer) fieldsTimer = setTimeout(sendWaiting, 30);
}

function showValue(field, v) {
  if (field.names) return field.names[v - field.min];
  const n = (v / 10 ** field.decimals).toFixed(field.decimals);
  if (field.key.endsWith('pulse_width')) return n + ' (' + Math.round(v / 40.96) + '%)';
  const unit = /_(pitch|cents)$/.test(field.key) ? '' : field.unit;  // little room there
  return (field.min < 0 ? signed(Number(n)) : n) + (unit === '%' ? '%' : unit && ' ' + unit);
}

function buildControl(field, label = field.label) {
  const box = el('div', { className: 'field', data: { map: 'field ' + field.key, helped: helpOf(field.key) } });
  const id = 'f-' + field.key;
  if (field.control === 'toggle') {
    const input = el('input', { type: 'checkbox', id });
    input.addEventListener('change', () => sendField(field.key, input.checked ? 1 : 0));
    controls[field.key] = { show: (v) => { input.checked = !!v; } };
    return named(el('label', { className: 'check', data: { map: 'field ' + field.key, helped: helpOf(field.key) } }, input, el('span', {}, label)), field.key);
  }
  if (field.control === 'select') {
    const select = el('select', { id, 'aria-label': field.group + ': ' + (field.key === 'mode' ? label : field.label) });
    field.names.forEach((name, i) => select.append(el('option', { value: field.min + i }, name)));
    select.addEventListener('change', () => sendField(field.key, Number(select.value)));
    controls[field.key] = { show: (v) => { select.value = v; } };
    box.append(named(el('label', { htmlFor: id }, label), field.key), select);
    return box;
  }
  controls[field.key] = fader(box, {
    name: field.key, label, min: field.min, max: field.max,
    show: (v) => showValue(field, v), send: (v) => sendField(field.key, v),
  });
  controls[field.key].input.setAttribute('aria-label', field.group + ': ' + field.label);
  return box;
}

// How many voices sound for each key, as buttons
function buildEach(field) {
  const radios = field.names.map((_, i) => el('input', { type: 'radio', name: 'each', value: field.min + i }));
  const box = el('fieldset', { className: 'choice', id: 'f-' + field.key, data: { map: 'field ' + field.key }, 'aria-label': 'Voices in each note' }, el('legend', {}, named('Voices in each note', field.key)),
    ...radios.map((radio, i) => el('label', {}, radio, el('span', {}, String(i + 1)))));
  box.addEventListener('change', (e) => sendField(field.key, Number(e.target.value)));
  controls[field.key] = { show: (v) => { for (const radio of radios) radio.checked = Number(radio.value) === v; } };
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
    if (name === 'Sound') {  // next to the words that say how many notes it plays
      $('poly-each').append(...list.map((f) => (f.key === 'mode' ? buildEach(f) : buildControl(f))));
      continue;
    }
    const box = el('section', { className: 'group', 'aria-label': name }, named(el('h2', {}, name), name));
    if (list[0].key.startsWith('osc')) {
      osc++;
      box.classList.add('osc' + osc);
      const canvas = el('canvas', { 'aria-hidden': 'true' });
      oscCanvas.push(canvas);
      box.append(el('p', { className: 'quiet why', hidden: true }, 'Not used while each note has one voice'), canvas,
        el('p', { className: 'shows' }, el('span', {}, 'Wave shape, as set'), named(el('span', {}, 'Loudness over a note, as set'), 'osc_envelope')));
      const toggles = el('div', { className: 'toggles' });
      for (const field of list) {
        const control = buildControl(field, field.key.endsWith('_sustain') ? 'Sustain' : undefined);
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
        box.append(el('canvas', { id: 'filter-edit', 'aria-hidden': 'true' }),
          el('p', { className: 'shows' }, el('span', {}, 'What the filter lets through, as set: low notes left, high ones right')));
      } else {
        box.classList.add('pair-group');
      }
      box.append(...list.map((f) => buildControl(f)));
    }
    $('editor').append(box);
  }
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

// How many notes can sound together, and why
function showPoly(v, voices) {
  const setup = sound.setup;
  const wanted = v.mode + 1;
  let many = v.mode ? 1 : voices;
  let why;
  let chords = '';  // what the button beside it says
  if (setup.mode !== 'single') {
    many = 1;
    why = 'The three parts share the 3 voices of the SID, one each, so each part plays one note at a time.'
      + (v.mode ? ' This sound is made for ' + wanted + ' voices in each note and has 1 here, so it is thinner than alone.' : '');
    chords = 'Use one sound and all 3 voices';
  } else if (v.mode && wanted <= voices) {
    why = (wanted === 3 ? 'Each note takes all 3 voices of the SID for a fuller tone, so none is left for a second note.'
      : 'Each note takes 2 of the 3 voices of the SID for a fuller tone, and a second note would need 2 more.') + ' For chords, set 1 voice in each note.';
  } else if (v.mode) {
    why = 'This sound is made for ' + wanted + ' voices in each note but may take only ' + voices + ', so it is thinner, and it still plays one note.';
  } else if (voices === 3) {
    why = 'The SID has 3 voices and each note takes one. A fourth key takes over the voice of the oldest note.';
  } else {
    why = 'This sound may take only ' + voices + ' of the 3 voices. For ' + (voices === 1 ? 'chords' : 'full chords') + ', let it take all 3.';
  }
  text($('poly-notes'), (setup.mode === 'single' ? '' : 'Part ' + (part + 1) + ': ') + (many > 1 ? 'You can play ' + many + ' notes at once' : 'You can play 1 note at a time'));
  $('poly').classList.toggle('many', many > 1);
  text($('poly-why'), why);
  $('poly-chords').hidden = !chords;
  text($('poly-chords'), chords);
  $('sound-lanes').classList.toggle('parts', setup.mode !== 'single');
  soundLanes.forEach((lane, i) => text(lane.number, setup.mode === 'single' ? String(i + 1) : 'Part ' + (i + 1)));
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
  showPoly(v, voices);
  drawFilter($('filter-edit'), v.filter_mode, v.cutoff / 2047, v.resonance / 15);
  $$('.step').forEach((box, i) => box.classList.toggle('off', i >= v.attack_steps));
}

const presetOf = (id) => presets.find((p) => p.id === id);

// The list of sounds. Every row is built once and then only hidden, so typing in the search
// stays quick with all slots taken.
const MINE = 'Your sounds';
const finding = { words: '', notes: 'all', kind: '' };
const soundRows = new Map();  // by number: { row, pick, demo }
let soundShown = -1;

const presetGroups = () => [...new Set(presets.map((p) => p.group))].sort((a, b) => (b === MINE) - (a === MINE));
const notesOf = (p) => (p.mode ? '1 note, ' + (p.mode + 1) + ' voices' : '3 notes');

// The one a part was loaded from, unless it holds another sound since: one from a file, or one
// that was deleted from the list
function loadedPreset(p) {
  const preset = presetOf(p.preset);
  return preset && preset.name === p.values.name ? preset : undefined;
}

const aboutSound = (p) => (p.saved ? null : SOUND_HELP[p.name]);

// Which keys suit it, for a built-in sound
function bestKeys(p) {
  const about = aboutSound(p);
  return !about ? '' : about.length > 1 ? 'Best from ' + noteName(about[1]) + ' to ' + noteName(about[2]) + '.' : 'Best around middle C.';
}

function foundSounds() {
  const words = finding.words.toLowerCase().split(/\s+/).filter(Boolean);
  return presets.filter((p) => (!finding.kind || p.group === finding.kind)
    && (finding.notes === 'all' || (finding.notes === 'chords') === !p.mode)
    && words.every((w) => (p.name + ' ' + p.group + ' ' + (aboutSound(p)?.[0] || '')).toLowerCase().includes(w)));
}

function buildRow(p) {
  const pick = el('button', { className: 'pick', tabIndex: -1, onclick: () => chooseSound(p.id) },
    el('b', {}, p.name), el('span', { className: p.mode ? 'notes' : 'notes many' }, notesOf(p)));
  const about = aboutSound(p);
  if (about) pick.append(el('span', { className: 'about' }, about[0] + ' ' + bestKeys(p)));
  const demo = el('button', { className: 'key demo', tabIndex: -1, onclick: () => playDemo(p.id) }, icon('play'));
  const row = el('li', { className: 'sound', data: { map: 'sound', sound: p.id } }, pick, demo);
  return { row, pick, demo };
}

function fillPresets() {
  soundRows.clear();
  for (const p of presets) soundRows.set(p.id, buildRow(p));
  const rows = [];
  for (const p of presets) {
    if (rows.at(-1)?.dataset.kind !== p.group) rows.push(el('li', { className: 'kind-head', data: { kind: p.group } }, p.group));
    const { row } = soundRows.get(p.id);
    row.dataset.kind = p.group;
    rows.push(row);
  }
  const at = $('sound-list').scrollTop;
  $('sound-list').replaceChildren(...rows);
  const groups = presetGroups();
  if (!groups.includes(finding.kind)) finding.kind = '';
  $('kind-list').replaceChildren(...['', ...groups].map((g) => el('button', {
    className: 'tag', 'aria-pressed': 'false', data: { kind: g },
    onclick: () => { finding.kind = g; showFound(); },
  }, g || 'All', g ? el('small', {}, String(presets.filter((p) => p.group === g).length)) : '')));
  soundShown = -1;
  showFound();
  $('sound-list').scrollTop = at;
  showDemo();
}

function showFound() {
  const found = foundSounds();
  const ids = new Set(found.map((p) => p.id));
  for (const [id, r] of soundRows) r.row.hidden = !ids.has(id);
  for (const head of $$('.kind-head', $('sound-list'))) head.hidden = !found.some((p) => p.group === head.dataset.kind);
  for (const tag of $('kind-list').children) tag.setAttribute('aria-pressed', tag.dataset.kind === finding.kind);
  text($('kind-now'), finding.kind || 'all');
  text($('find-count'), found.length === presets.length ? presets.length + ' sounds' : found.length + ' of ' + presets.length + ' sounds');
  $('find-none').hidden = found.length > 0;
  $('sound-list').scrollTop = 0;
  rove();
}

// One row at a time can be reached with Tab, the arrow keys go from there
function rove(to = null) {
  const open = [...soundRows.values()].filter((r) => !r.row.hidden);
  const now = to || open.find((r) => r.row.contains(document.activeElement)) || open.find((r) => r.pick.getAttribute('aria-current')) || open[0];
  for (const r of soundRows.values()) r.pick.tabIndex = r.demo.tabIndex = r === now ? 0 : -1;
}

function listKey(e) {
  const open = [...soundRows.values()].filter((r) => !r.row.hidden);
  const at = open.findIndex((r) => r.row.contains(e.target));
  const last = open.length - 1;
  const to = { ArrowDown: at + 1, ArrowUp: at - 1, PageDown: Math.min(at + 8, last), PageUp: Math.max(at - 8, 0), Home: 0, End: last }[e.key];
  if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
    e.preventDefault();
    open[at]?.[e.key === 'ArrowLeft' ? 'pick' : 'demo'].focus();
  } else if (to !== undefined) {
    e.preventDefault();
    if (to < 0) $('find').focus();
    if (!open[to]) return;
    rove(open[to]);
    open[to][e.target.classList.contains('demo') ? 'demo' : 'pick'].focus();
  }
}

function showPreset(id) {
  if (id === soundShown) return;
  soundRows.get(soundShown)?.pick.removeAttribute('aria-current');
  soundShown = id;
  const now = soundRows.get(id);
  if (!now) return;
  now.pick.setAttribute('aria-current', 'true');
  rove();
  // Only the list moves, not the page
  const list = $('sound-list');
  const top = now.row.offsetTop - list.offsetTop;
  const head = 32;  // the name of the kind stays on top of the list
  if (top < list.scrollTop + head || top + now.row.offsetHeight > list.scrollTop + list.clientHeight) list.scrollTop = top - list.clientHeight / 3;
}

// The list goes away as a whole, and the live view and the settings take its room. Held keys
// and a running demo go on.
const listOpen = () => !$('bench').classList.contains('folded');

function openBrowser(open) {
  if (!open && $('browse-box').contains(document.activeElement)) $('browse').focus({ preventScroll: true });
  $('bench').classList.toggle('folded', !open);
  $('browse').setAttribute('aria-expanded', open);
  text($('browse-does'), open ? 'Close the list' : 'Browse sounds');
  if (open && sound) {
    soundShown = -1;  // it could not be scrolled while it was hidden
    showPreset(loadedPreset(sound.parts[part])?.id ?? -1);
  }
  drawEditor();
  registersAt++;  // draws the live view once more, in its new size
  markStuck();
  placeHelp();
}

// What scrolls by under the name needs a ground behind it
function markStuck() {
  const pick = document.querySelector('.patch-pick');
  pick.classList.toggle('stuck', scrollY > 0 && pick.getBoundingClientRect().top <= (learnMode ? 55 : 1));
}

const listKept = () => (narrow.matches ? 'list-narrow' : 'list-wide');

function turnBrowser() {
  const open = !listOpen();
  openBrowser(open);
  remember(listKept(), open ? 'open' : 'closed');
  // Above the page where that is narrow, and maybe scrolled away
  if (open && $('browser').getBoundingClientRect().top < 0) $('browser').scrollIntoView();
}

// As it was left in this browser. The first time it is open where it fits beside the sound.
function layBrowser() {
  openBrowser((recall(listKept()) || (narrow.matches ? 'closed' : 'open')) === 'open');
}

// The one that is loaded already stays as it is
function chooseSound(id) {
  if (sound.parts[part].preset !== id || sound.parts[part].edited) loadPreset(id);
}

// The board plays it. Nothing on this page or in the sound that is loaded changes.
function playDemo(id) {
  releaseAll();
  act('/api/sound', state.sound.demo === id ? { do: 'quiet' } : { do: 'demo', preset: id, page: me });
}


function showDemo() {
  const id = state ? state.sound.demo : -1;
  for (const [n, r] of soundRows) {
    const on = n === id;
    const label = (on ? 'Stop the demo of ' : 'Demo of ') + presetOf(n).name;
    if (r.demo.getAttribute('aria-label') === label) continue;
    r.demo.setAttribute('aria-label', label);
    r.demo.title = label;
    r.demo.replaceChildren(icon(on ? 'stop' : 'play'));
    r.demo.setAttribute('aria-pressed', on);
  }
  text($('demo-now'), id >= 0 ? 'Demo: ' + (presetOf(id)?.name || '') : '');
  $('demo-stop').hidden = id < 0;
}

function showPatch() {
  const p = sound.parts[part];
  const preset = loadedPreset(p);
  showPreset(preset ? preset.id : -1);
  text($('sound-name'), p.values.name);
  const about = preset && aboutSound(preset);
  $('sound-about').hidden = !about;
  text($('sound-about'), about ? about[0] + ' ' + bestKeys(preset) : '');
  text($('patch-state'), (preset ? preset.group + '. ' : '') + (p.edited ? 'Changed and not saved yet' : preset && !preset.saved ? 'Built-in sound' : 'Saved'));
  $('patch-problem').hidden = !p.problem;
  text($('patch-problem'), p.problem || '');
  $('p-save').disabled = $('p-undo').disabled = !p.edited;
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
  $('setup-on').hidden = single;
  $('part-on').checked = !!setup.on[part];
  $('split-2').value = setup.split[0];
  $('split-3').value = setup.split[1];
  $('part-channel').value = setup.channels[part];
  $('part-transpose').value = setup.transpose[part];
  text($('browse-title'), single ? 'Choose a sound' : 'Choose a sound for part ' + (part + 1));
  const tabs = $('part-tabs');
  tabs.hidden = single;
  const hadFocus = tabs.contains(document.activeElement);
  tabs.replaceChildren(...(single ? [] : [0, 1, 2].map((i) => {
    const p = sound.parts[i];
    const tab = el('button', {
      role: 'tab', 'aria-selected': String(i === part), 'aria-controls': 'editor', tabIndex: i === part ? 0 : -1,
      onclick: () => choosePart(i),
    }, 'Part ' + (i + 1) + (setup.on[i] ? ', 1 note' : ', off'), el('small', {}, p.values.name));
    tab.style.setProperty('--c', 'var(--v' + (i + 1) + ')');
    return tab;
  })));
  if (hadFocus && !single) tabs.children[part].focus();
  for (const [key, value] of Object.entries(sound.parts[part].values)) if (controls[key]) controls[key].show(value);
  showPatch();
  drawEditor();
  colourKeys();
  showMarks();
}

function choosePart(i) {
  part = i;
  showSound();
}

// Through the sounds that the search and the filters leave
function stepPreset(step) {
  const list = foundSounds();
  if (!list.length) return;
  const now = list.findIndex((p) => p.id === sound.parts[part].preset);
  const next = now < 0 ? (step > 0 ? 0 : list.length - 1) : (now + step + list.length) % list.length;
  loadPreset(list[next].id);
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
  const preset = loadedPreset(p);
  if (!asNew && preset && preset.saved) {
    if (await soundAction('save', { preset: preset.id })) toast('Saved');
    return;
  }
  const name = await ask('Save this sound', { value: p.values.name, yes: 'Save', max: 15 });
  if (name && await soundAction('save', { name })) toast('Saved as ' + name);
}

function saveFile(name, data) {
  const file = JSON.stringify(data, null, 1) + '\n';
  const link = el('a', { href: URL.createObjectURL(new Blob([file], { type: 'application/json' })), download: name.replace(/[^\w -]/g, '_') + '.json' });
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}

function exportSound() {
  const { name, ...values } = sound.parts[part].values;
  saveFile(name, { format: 'quantumsid-instrument', version: 1, name, values });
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
  $('find').addEventListener('input', () => { finding.words = $('find').value; showFound(); });
  $('find').addEventListener('keydown', (e) => {
    if (e.key !== 'ArrowDown' && e.key !== 'Enter') return;
    e.preventDefault();
    const first = [...soundRows.values()].find((r) => !r.row.hidden);
    if (!first) return;
    rove(first);
    first.pick.focus();
  });
  $('find-notes').addEventListener('change', (e) => { finding.notes = e.target.value; showFound(); });
  $('find-clear').addEventListener('click', () => {
    Object.assign(finding, { words: '', notes: 'all', kind: '' });
    $('find').value = '';
    $('find-notes').querySelector('input').checked = true;
    showFound();
    $('find').focus();
  });
  $('kinds').open = innerHeight >= 900 || innerWidth <= 1080;
  $('sound-list').addEventListener('keydown', listKey);
  $('browse').addEventListener('click', turnBrowser);
  addEventListener('keydown', (e) => {
    if (e.code !== 'KeyB' || e.repeat || e.ctrlKey || e.altKey || e.metaKey || $('sounds-screen').hidden || typing(e.target) || $('ask').open) return;
    turnBrowser();
  });
  // With the list away there is room for the filter beside the voices
  const filter = el('div', { className: 'lane', id: 'sound-filter-box' }, el('div', { className: 'lane-info' },
    el('p', { className: 'lane-note' }, el('span', { id: 'sound-filter-kind' })), el('p', { className: 'lane-wave', id: 'sound-filter-text' })),
  el('canvas', { id: 'sound-filter', 'aria-hidden': 'true' }));
  $('sound-lanes').append(filter);
  addEventListener('scroll', markStuck, { passive: true });
  narrow.addEventListener('change', layBrowser);
  layBrowser();
  $('demo-stop').addEventListener('click', () => act('/api/sound', { do: 'quiet' }));
  $('poly-chords').addEventListener('click', () => soundAction('setup', { mode: 'single', voices: 3 }));
  $('p-undo').addEventListener('click', () => loadPreset(sound.parts[part].preset));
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
  $('part-on').addEventListener('change', (e) => soundAction('setup', { on: replace(sound.setup.on, e.target.checked ? 1 : 0) }));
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

// Where letters are text or pick from a list, and so play nothing
const typing = (t) => t.closest?.('select, dialog, input:not([type="range"], [type="checkbox"], [type="radio"])');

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
}

// What a knob can move, in words. Sound settings take their names from the field table.
const TARGET_NAMES = {
  part: 'Part on or off', volume: 'Volume', chip: 'Chip model', curve: '6581 filter curve', transpose: 'Transpose',
  vibrato: 'Vibrato', bend: 'Pitch bend', sustain: 'Sustain', keyvolume: 'Keyboard volume', brightness: 'Brightness',
  resonance: 'Resonance', octaveup: 'Octave up', octavedown: 'Octave down', nextsound: 'Next sound',
  previoussound: 'Previous sound', sound: 'One sound', panic: 'Stop all sound', play: 'Play or pause', stop: 'Stop',
  nexttune: 'Next tune', previoustune: 'Previous tune', nextsong: 'Next song of the tune',
};
const TARGET_GROUPS = {
  'While playing': ['vibrato', 'bend', 'sustain', 'keyvolume', 'brightness', 'resonance', 'octaveup', 'octavedown', 'transpose', 'panic'],
  'Choosing sounds': ['nextsound', 'previoussound', 'sound', 'part'],
  'Tunes': ['play', 'stop', 'nexttune', 'previoustune', 'nextsong'],
  'Sound chip': ['volume', 'chip', 'curve'],
};

const multi = () => !!sound && sound.setup.mode !== 'single';
const fieldOf = (key) => fields.find((f) => f.key === key);
const targetOf = (m) => targets.find((t) => t.name === m.target);

function targetText(m) {
  const p = multi() && targetOf(m)?.part ? ', part ' + (m.part + 1) : '';
  if (m.target === 'field') {
    const f = fieldOf(m.name);
    return (f ? f.group + ', ' + f.label.toLowerCase() : m.name) + p;
  }
  if (m.target === 'sound') return (presetOf(m.sound)?.name || m.name + ' (not on this board)') + p;
  return (TARGET_NAMES[m.target] || m.target) + p;
}

const isButton = (m) => m.mode !== 'knob' || targetOf(m)?.kind === 'press';

function sourceText(m) {
  if (m.source === 'key') return (m.channel === 10 ? 'Pad ' : 'Key ') + noteName(m.number);
  if (m.source === 'touch') return 'Pressing harder';
  if (m.source === 'bend') return 'Pitch bend wheel';
  if (m.number === 1) return 'Modulation wheel (1)';
  if (m.number === 64) return 'Pedal (64)';
  return (isButton(m) ? 'Button ' : 'Knob ') + m.number;
}

// Short enough for a mark on a button
function sourceMark(m) {
  if (m.source === 'key') return noteName(m.number);
  return { touch: 'Touch', bend: 'Bend' }[m.source] || (m.number === 1 ? 'Wheel' : (isButton(m) ? 'Button ' : 'Knob ') + m.number);
}

function mapValue(m, v) {
  const f = m.target === 'field' && fieldOf(m.name);
  if (f) return f.names && m.adds ? String(v) : showValue(f, v);
  const t = targetOf(m);
  if (m.target === 'chip') return ['From tune', '6581', '8580'][v];
  if (m.target === 'curve') return 'curve ' + (v + 1);
  if (m.target === 'transpose') return signed(v);
  if (m.target === 'part') return v ? 'on' : 'off';
  return Math.round((v / (v < 0 ? -t.low : t.low < 0 ? t.high : t.high - t.low)) * 100) + '%';
}

function mapDetails(m) {
  const out = [m.channel ? 'channel ' + m.channel : 'any channel'];
  if (targetOf(m)?.kind !== 'press') {
    const low = mapValue(m, m.low);
    const high = mapValue(m, m.high);
    if (m.adds) out.push('adds up to ' + high);
    else if (m.mode === 'toggle') out.push('each press changes between ' + low + ' and ' + high);
    else if (m.mode === 'hold') out.push(high + ' while held, else ' + low);
    else out.push(m.reversed ? high + ' to ' + low : low + ' to ' + high);
    if (m.reversed && m.mode !== 'toggle') out.push('backwards');
  }
  return out.join(', ');
}

// Profiles

const profileAction = (what, more = {}) => act('/api/midi', { do: what, ...more });
const activeProfile = () => midi.profiles.find((p) => p.active);

function showProfiles() {
  const here = midi.profiles.filter((p) => p.here);
  const others = midi.profiles.filter((p) => !p.here);
  $('profile').replaceChildren(...here.map((p) => el('option', { value: p.id }, p.name)));
  $('profile').value = activeProfile()?.id;
  $('profile-problem').hidden = !midi.problem;
  text($('profile-problem'), midi.problem || '');
  document.querySelector('[data-profile="delete"]').disabled = here.length < 2;
  document.querySelector('[data-profile="copy"]').disabled = !others.length;
  $('others-box').hidden = !others.length;
  $('others').replaceChildren(...others.map((p) => el('li', {},
    el('span', {}, p.name, p.device && p.device !== p.name ? el('small', { className: 'quiet' }, ' ' + p.device) : ''),
    el('button', { className: 'key', 'aria-label': 'Use ' + p.name + ' here', onclick: () => profileAction('use', { id: p.id }) }, 'Use here'),
    el('button', { className: 'key', 'aria-label': 'Delete ' + p.name, onclick: () => deleteProfile(p) }, 'Delete'))));
}

async function deleteProfile(p) {
  if (await ask('Delete ' + p.name + '?', { message: 'What the knobs do in this profile is gone then.', yes: 'Delete' })) {
    profileAction('delete', { id: p.id });
  }
}

async function workProfile(what) {
  const p = activeProfile();
  if (!p) return;
  if (what === 'rename') {
    const name = await ask('Rename this profile', { value: p.name, yes: 'Rename', max: 31 });
    if (name) profileAction('rename', { id: p.id, name });
  } else if (what === 'duplicate') {
    profileAction('duplicate', { id: p.id });
  } else if (what === 'copy') {
    const others = midi.profiles.filter((o, i, all) => !o.here && all.findIndex((x) => x.device === o.device && x.product === o.product) === i);
    const to = await ask('Copy to which keyboard?', { message: 'It gets a copy of this profile. Its own ones stay.', yes: 'Copy', choices: others.map((o) => [o.id, o.device || o.name]) });
    if (to && await profileAction('copy', { id: p.id, to: Number(to) })) toast('Copied');
  } else if (what === 'reset') {
    if (await ask('Reset ' + p.name + '?', { message: 'Every knob goes back to what a new keyboard starts with, and so do the channel and the transpose. The sounds stay.', yes: 'Reset' })) profileAction('reset');
  } else if (what === 'delete') {
    deleteProfile(p);
  } else if (what === 'export') {
    saveFile(p.name, profileFile(p));
  } else {
    $('profile-file').click();
  }
}

function profileFile(p) {
  return {
    type: 'quantumsid-keyboard', version: 1, name: p.name, device: p.device, vendor: p.vendor, product: p.product,
    channel: state.settings.midichannel, transpose: state.settings.transpose, setup: sound.setup,
    // Another board goes by the name, so it has to be the one the sound has now
    maps: midi.maps.map((m) => (m.target === 'sound' && presetOf(m.sound) ? { ...m, name: presetOf(m.sound).name } : m)),
    sounds: sound.parts.map(({ values: { name, ...values } }) => ({ name, values })),
  };
}

async function importProfile(file) {
  let data;
  try {
    if (file.size > 200000) throw new Error();
    data = JSON.parse(await file.text());
    if (JSON.stringify(data).length > 38000) throw new Error();
  } catch (e) {
    toast(file.name + ' is not a keyboard profile');
    return;
  }
  if (await profileAction('import', { profile: data })) toast('Imported');
}

// The list of what each knob does

let editing = null;  // index in the list, -1 for a new one, null for none
let mapsShown = '';

function showMaps() {
  if (!midi || !fields.length || !state) return;
  const key = JSON.stringify([midi.serial, presets.length, multi(), editing, targets.length]);
  if (key !== mapsShown) {
    mapsShown = key;
    const order = { controller: 0, key: 1, touch: 2, bend: 3 };
    const list = midi.maps.map((m, i) => ({ m, i }))
      .sort((a, b) => order[a.m.source] - order[b.m.source] || a.m.number - b.m.number || a.i - b.i);
    const rows = list.map(({ m, i }) => (i === editing ? mapEditor(m) : el('li', { data: { index: i } },
      el('b', {}, sourceText(m)),
      el('span', {}, targetText(m), el('small', { className: 'quiet' }, mapDetails(m)), el('small', { className: 'waits' })),
      el('button', { className: 'key', 'aria-label': 'Change ' + sourceText(m) + ', ' + targetText(m), onclick: () => editMap(i) }, 'Change'),
      el('button', { className: 'key', 'aria-label': 'Remove ' + sourceText(m) + ', ' + targetText(m), onclick: () => removeMap(i) }, 'Remove'))));
    if (editing === -1) rows.unshift(mapEditor(null));
    $('maps').replaceChildren(...rows);
    $('maps-empty').hidden = rows.length > 0;
  }
  const waiting = state.midi.serial === midi.serial ? state.midi.waiting : [];
  for (const row of $$('li[data-index]', $('maps'))) {
    text(row.querySelector('.waits'), waiting.includes(Number(row.dataset.index)) ? 'Turn it past the value set now to take over' : '');
  }
}

function editMap(i) {
  editing = i;
  showMaps();
  $('maps').querySelector('.editing select')?.focus();
}

function removeMap(i) {
  editing = null;
  return act('/api/midi', { do: 'remove', index: i, serial: midi.serial });
}

// Opens in place of its row. Nothing is sent before Save.
function mapEditor(old) {
  const m = old ? { ...old } : { source: 'controller', number: 20, channel: 0, target: 'field', part, name: 'cutoff', mode: 'knob', low: 0, high: 2047, sound: 0, reversed: false, jump: false };
  const serial = midi.serial;
  const choose = (label, options, value, change) => {
    const select = el('select', {}, ...options);
    select.value = value;
    select.addEventListener('change', () => { change(select.value); draw(); });
    return el('label', {}, el('span', {}, label), select);
  };
  const option = ([value, name]) => el('option', { value }, name);
  const group = ([label, list]) => el('optgroup', { label }, ...list.map(option));
  const tick = (label, on, change) => {
    const input = el('input', { type: 'checkbox', checked: on });
    input.addEventListener('change', () => change(input.checked));
    return el('label', { className: 'check' }, input, el('span', {}, label));
  };
  const numbers = Array.from({ length: 128 }, (_, n) => n);
  const box = el('li', { className: 'editing' });
  const adds = () => (m.source === 'touch' || m.source === 'bend' || (m.source === 'controller' && m.number === 1)) && m.mode === 'knob' && targetOf(m).adds;
  const range = () => {
    const f = m.target === 'field' && fieldOf(m.name);
    return f ? [f.min, f.max] : [targetOf(m).low, targetOf(m).high];
  };
  const fullRange = () => {
    const [low, high] = range();
    m.low = adds() ? 0 : low;
    m.high = adds() ? Math.max(1, targetOf(m).kind === 'direct' && m.target !== 'keyvolume' ? high : Math.ceil((high - low) / 2)) : high;
  };
  function draw() {
    const rests = m.source === 'touch' || m.source === 'bend';
    if (rests) m.mode = 'knob';
    const allowed = (t) => !rests || t.adds;
    if (!allowed(targetOf(m))) Object.assign(m, { target: 'vibrato', name: '', part: 0 });
    if (m.source === 'key' && m.mode === 'knob') m.mode = 'toggle';
    const t = targetOf(m);
    const press = t.kind === 'press';
    m.adds = adds();
    const [low, high] = range();
    if (m.adds ? m.low !== 0 || m.high < 1 || m.high > high - low : m.low < low || m.high > high || m.low >= m.high) fullRange();
    const names = Object.entries(TARGET_GROUPS).map(([label, list]) => [label, list.filter((n) => allowed(targets.find((x) => x.name === n) || {})).map((n) => [n, TARGET_NAMES[n]])]);
    for (const g of new Set(fields.map((f) => f.group))) {
      names.push([g, fields.filter((f) => f.group === g && f.control !== 'text').map((f) => ['field ' + f.key, f.label])]);
    }
    const sliders = [];
    const slider = (label, key, from, to) => {
      const f = fader(el('div', { className: 'field' }), {
        name: 'map-' + key, label, min: from, max: to, show: (v) => mapValue(m, v),
        send: (v) => {
          m[key] = v;
          if (!m.adds && m.low >= m.high) m[key === 'low' ? 'high' : 'low'] = key === 'low' ? Math.min(high, v + 1) : Math.max(low, v - 1);
          if (m.low >= m.high && !m.adds) m[key] = key === 'low' ? high - 1 : low + 1;
          for (const s of sliders) s.f.input.value === String(m[s.key]) || s.f.show(m[s.key]);
        },
      });
      f.show(m[key]);
      sliders.push({ f, key });
      return f.input.parentElement;
    };
    box.replaceChildren(...[
      choose('You move', [['controller', 'A knob, button or pedal'], ['key', 'A key or pad'], ['touch', 'A key pressed harder (aftertouch)'], ['bend', 'The pitch bend wheel']].map(option), m.source, (v) => { m.source = v; }),
      !rests && choose('Number', numbers.map((n) => option([n, m.source === 'key' ? noteName(n) + ' (' + n + ')' : n + ({ 1: ', modulation wheel', 7: ', volume', 64: ', pedal' }[n] || '')])), m.number, (v) => { m.number = Number(v); }),
      choose('Channel', [['0', 'Any'], ...numbers.slice(1, 17).map((n) => [n, String(n)])].map(option), m.channel, (v) => { m.channel = Number(v); }),
      choose('It changes', names.filter(([, list]) => list.length).map(group), m.target === 'field' ? 'field ' + m.name : m.target, (v) => {
        const [target, name = ''] = v.split(' ');
        Object.assign(m, { target, name, sound: 0 });
        if (targetOf(m).kind !== 'press') fullRange();
      }),
      m.target === 'sound' && choose('Sound', presetGroups().map((g) => group([g, presets.filter((p) => p.group === g).map((p) => [p.id, p.name])])), m.sound, (v) => { m.sound = Number(v); }),
      t.part && multi() && choose('Part', [0, 1, 2].map((n) => option([n, String(n + 1)])), m.part, (v) => { m.part = Number(v); }),
      !press && !rests && choose('Works as', [...(m.source === 'key' ? [] : [['knob', 'A knob: follows it']]), ['toggle', 'A button: each press changes it'], ['hold', 'A button: only while held']].map(option), m.mode, (v) => { m.mode = v; }),
      !press && m.adds && slider('Adds up to', 'high', 1, m.target === 'bend' ? high : high - low),
      !press && !m.adds && slider('From', 'low', low, high),
      !press && !m.adds && slider('To', 'high', low, high),
      !press && m.mode !== 'toggle' && tick('Backwards', m.reversed, (v) => { m.reversed = v; }),
      t.kind === 'value' && m.mode === 'knob' && !m.adds && tick('Wait until the knob reaches the value set now', !m.jump, (v) => { m.jump = !v; }),
      el('div', { className: 'bar' },
        el('button', { className: 'key strong', onclick: save }, 'Save'),
        el('button', { className: 'key', onclick: () => editMap(null) }, 'Cancel')),
    ].filter(Boolean));
  }
  async function save() {
    const map = { ...m };
    if (m.target === 'sound') map.name = presetOf(m.sound)?.name || m.name;
    if (await act('/api/midi', old ? { do: 'edit', index: editing, serial, map } : { do: 'add', map })) editMap(null);
  }
  draw();
  return box;
}

// Learning ---------------------------------------------------------------

// With learning on, a click on anything that can be mapped picks it instead of working it.
// The style sheet takes the pointer away from what is inside, so it is the same by touch.
let learnMode = false;
let chosen = null;       // the element waiting for a knob
let learnedSeen = null;  // state.midi.learned when the last one was picked
let learnedText = '';

// The target an element stands for, as the board knows it
function mapTarget(box) {
  const [target, name = ''] = box.dataset.map.split(' ');
  const m = { target, name, part: 0, sound: -1 };
  if (targets.find((t) => t.name === target)?.part) m.part = part;
  if (target === 'sound') {
    m.sound = Number(box.dataset.sound ?? sound?.parts[part].preset ?? -1);
    m.name = presetOf(m.sound)?.name || '';
  }
  return m;
}

const sameTarget = (m, t) => m.target === t.target && (m.part === t.part || !multi() || !targetOf(m)?.part)
  && (m.target === 'field' ? m.name === t.name : m.target !== 'sound' || m.sound === t.sound);
const mapsOf = (box) => (midi && targets.length ? midi.maps.filter((m) => sameTarget(m, mapTarget(box))) : []);

// What moves it, on every control that has something
function showMarks() {
  if (!midi || !state) return;
  const waiting = state.midi.serial === midi.serial ? state.midi.waiting : [];
  for (const box of $$('[data-map]')) {
    const maps = mapsOf(box);
    const mark = maps.map(sourceMark).join(', ');
    const waits = maps.some((m) => waiting.includes(midi.maps.indexOf(m)));
    if ((box.dataset.tie || '') !== mark) {
      if (mark) box.dataset.tie = mark;
      else delete box.dataset.tie;
    }
    box.classList.toggle('waits', waits);
    const title = !mark ? '' : waits ? 'Turn ' + maps.map(sourceText).join(' or ') + ' past the value set now to take over' : 'Moved by ' + maps.map(sourceText).join(', ');
    if (box.title !== title) box.title = title;
  }
}

function showLearning() {
  showMarks();
  showMaps();
  if (!learnMode) return;
  const m = state.midi;
  if (chosen && m.learned !== learnedSeen) {
    const at = m.index;
    if (m.problem) {
      learnedText = m.problem + '.';
      chosen = null;
    } else if (midi && midi.serial === m.serial) {  // the list comes a moment later
      const map = midi.maps[at];
      learnedText = map ? sourceText(map) + ' now moves ' + targetText(map) + '.' : '';
      const also = map ? midi.maps.filter((o) => o !== map && o.source === map.source && o.number === map.number && (o.channel === map.channel || !o.channel || !map.channel)) : [];
      if (also.length) learnedText += ' It also moves ' + also.map(targetText).join(' and ') + '.';
      $('learn-only').hidden = !also.length;
      $('learn-only').onclick = async () => {
        $('learn-only').hidden = true;
        if (await act('/api/midi', { do: 'only', index: at, serial: m.serial })) learnedText = sourceText(map) + ' now moves ' + targetText(map) + ' alone.';
        showLearning();
      };
      chosen = null;
    }
  } else if (chosen && !m.learning && m.learned === learnedSeen && performance.now() - chosenAt > 1500) {
    chosen = null;  // another page or the time limit ended it
    learnedText = 'Nothing was moved.';
  }
  for (const box of $$('.chosen')) if (box !== chosen) box.classList.remove('chosen');
  let words = learnedText ? learnedText + ' Pick the next one, or Done.' : 'Pick a slider or button on any page, then move a knob on your keyboard.';
  $('learn-remove').hidden = true;
  if (chosen) {
    chosen.classList.add('chosen');
    const t = mapTarget(chosen);
    const maps = mapsOf(chosen);
    words = targetText(t) + ': ' + (m.key >= 0 ? 'let go of ' + noteName(m.key) + ' to use it, or press it harder.'
      : targetOf(t)?.kind === 'press' ? 'now press a button, pad or key.'
        : 'now move a knob, or press a button or pad' + (targetOf(t)?.adds ? ', or hold a key and press harder.' : '.'))
      + (maps.length ? ' Now it is ' + maps.map(sourceText).join(', ') + '.' : '');
    $('learn-remove').hidden = !maps.length;
    $('learn-only').hidden = true;
  }
  text($('learn-text'), words);
}

let chosenAt = 0;

async function chooseToLearn(box) {
  if (box === chosen) {
    chosen = null;
    learnedText = '';
    act('/api/midi', { do: 'cancel' });
    showLearning();
    return;
  }
  learnedSeen = state.midi.learned;
  chosenAt = performance.now();
  chosen = box;
  learnedText = '';
  showLearning();
  if (!await act('/api/midi', { do: 'learn', page: me, ...mapTarget(box) })) {
    chosen = null;
    showLearning();
  }
}

function setLearnMode(on) {
  if (chosen) act('/api/midi', { do: 'cancel' });
  learnMode = on;
  chosen = null;
  learnedText = '';
  releaseAll();
  document.body.classList.toggle('learning', on);
  $('learn-bar').hidden = !on;
  $('learn-only').hidden = true;
  for (const b of $$('.learn-key')) b.setAttribute('aria-pressed', on);
  for (const box of $$('.chosen')) box.classList.remove('chosen');
  if (on) showLearning();
}

function buildLearning() {
  for (const b of $$('.learn-key')) b.addEventListener('click', () => setLearnMode(!learnMode));
  $('learn-done').addEventListener('click', () => setLearnMode(false));
  $('learn-remove').addEventListener('click', async () => {
    if (!chosen) return;
    const t = targetText(mapTarget(chosen));
    const list = mapsOf(chosen).map((m) => midi.maps.indexOf(m)).sort((a, b) => b - a);
    act('/api/midi', { do: 'cancel' });
    chosen = null;
    for (const i of list) {
      const serial = midi.serial;
      if (!await removeMap(i)) break;
      for (let n = 0; n < 50 && midi.serial === serial; n++) await new Promise((r) => setTimeout(r, 20));
    }
    learnedText = t + ' is no longer moved by a knob.';
    showLearning();
  });
  const catchIt = (e) => {
    if (!learnMode || e.target.closest?.('.info')) return;
    const box = e.target.closest?.('[data-map]');
    if (!box) return;
    if (e.type === 'keydown' && e.key !== 'Enter' && e.key !== ' ') {
      // Arrow keys move a slider, and letters change a list
      if (/^(Arrow|Page|Home$|End$|.$)/.test(e.key) && !e.ctrlKey && !e.altKey && !e.metaKey) e.preventDefault();
      return;
    }
    e.preventDefault();
    e.stopPropagation();
    chooseToLearn(box);
  };
  document.addEventListener('click', catchIt, true);
  document.addEventListener('keydown', catchIt, true);
  addEventListener('keydown', (e) => { if (learnMode && e.key === 'Escape') setLearnMode(false); });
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
  const shift = (by) => setSetting('transpose', clamp(state.settings.transpose + by, -36, 36));
  $('kb-up').addEventListener('click', () => shift(12));
  $('kb-down').addEventListener('click', () => shift(-12));
  $('profile').addEventListener('change', () => profileAction('use', { id: Number($('profile').value) }));
  for (const b of $$('[data-profile]')) b.addEventListener('click', () => workProfile(b.dataset.profile));
  $('profile-file').addEventListener('change', () => {
    if ($('profile-file').files[0]) importProfile($('profile-file').files[0]);
    $('profile-file').value = '';
  });
  $('map-add').addEventListener('click', () => editMap(-1));
  buildLearning();
}

// Wi-Fi, module and firmware --------------------------------------------

let networksShown = '';

function showWifi() {
  const w = state.wifi;
  const parts = [];
  if (w.joined) parts.push('Connected to ' + w.network + '. This page is at http://' + w.address + ' and http://' + w.host + '.local.');
  else if (w.joining) parts.push('Joining ' + w.network + '.');
  if (w.hotspot) parts.push('The board\'s own network ' + w.hotspotName + ' is on, without a password, at http://192.168.4.1.');
  text($('wifi-now'), parts.join(' '));
  $('wifi-problem').hidden = !w.problem;
  text($('wifi-problem'), w.problem || '');
  $('wifi-forget').hidden = !w.network;
  $('wifi-scan').disabled = w.scanning;
  text($('wifi-scan'), w.scanning ? 'Looking' : 'Look for networks');
  $('fallback').hidden = !(w.hotspot && w.network && !w.joined && !w.joining);
  text($('fallback-text'), 'The board cannot reach ' + w.network + '.');
}

// First setup: #setup shows the Wi-Fi part of the settings alone. The address says it, so
// that it lasts when a phone closes the page and opens it again.
let looked = false;
let opened = false;

function showSetup() {
  const w = state.wifi;
  // On the hotspot someone may come back while the board is joining, or just has. Only right
  // after opening the page: whoever uses it already stays where they are.
  const onHotspot = location.hostname === '192.168.4.1';
  const opening = !opened;
  opened = true;
  if (opening && !location.hash && w.hotspot && (!w.network || (onHotspot && (w.joining || w.joined)))) {
    location.replace('#setup');
    showScreen();
  }
  const on = location.hash === '#setup';
  $('setup').hidden = $('setup-leave').hidden = !on;
  if (!on) {
    delete document.body.dataset.setup;
    return;
  }
  const step = w.joined ? 'done' : w.joining ? 'joining' : 'choose';
  document.body.dataset.setup = step;
  const home = 'http://' + w.host + '.local';
  text($('setup-title'), { choose: 'Connect QuantumSID to your Wi-Fi', joining: 'Joining ' + w.network, done: 'QuantumSID is on your Wi-Fi' }[step]);
  text($('setup-text'), {
    choose: 'Choose your network and type its password. After that, every device on your Wi-Fi can open this page.',
    joining: 'This takes up to 20 seconds. If this page closes, connect this device to ' + w.network + ' and open ' + home + '.',
    done: w.hotspot ? 'Now connect this device to ' + w.network + ' and open one of these:' : 'Every device on ' + w.network + ' can open this page at:',
  }[step]);
  text($('setup-address'), step === 'done' ? home + '\nhttp://' + w.address : '');
  text($('setup-more'), step === 'done' ? 'Some phones only find the second one.' + (w.hotspot ? ' The network ' + w.hotspotName + ' goes off in a minute, and this page with it.' : '') : '');
  text($('setup-leave'), step === 'done' ? 'Open the player' : 'Go on without Wi-Fi');
}

async function showNetworks() {
  let list;
  try {
    list = (await request('/api/wifi')).networks || [];
  } catch (e) {
    return;
  }
  if (!list.length && !looked && location.hash === '#setup') {
    looked = true;
    act('/api/wifi', { do: 'scan' });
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

let reloading = 0;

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
  hideHelp();
  // Another hash, such as the skip link's, stays on the screen that is open
  const open = SCREENS.find((s) => !$(s + '-screen').hidden);
  const asked = location.hash === '#setup' ? 'settings' : location.hash.slice(1);
  const name = SCREENS.includes(asked) ? asked : open || 'play';
  if (state) showSetup();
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
  buildHelp();
  buildLanes($('lanes'), lanes);
  buildLanes($('sound-lanes'), soundLanes);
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
      ({ fields, targets } = await request('/api/fields'));
    } catch (e) {
      await new Promise((r) => setTimeout(r, 2000));
    }
  }
  buildEditor();
  showSound();
  showMaps();
}

start();
