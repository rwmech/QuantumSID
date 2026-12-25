/*
 * app.js
 * Description: everything the QuantumSID web page does: player, live view, sound editor, MIDI, settings
 * Status: complete
 * Required: index.html, app.css, the HTTP and WebSocket interface of main/web.cpp
 *
 * Tune titles, authors, file names, sound names and device names come from outside.
 * They are only ever put on the page with textContent, never as HTML.
 *
 * What stands between "shared: on" and "shared: off" is also part of the page of the main board.
 * tools/build_web.py cuts it out, web_main/main.js brings the names it needs.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

// shared: on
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

// The focus. A control that is hidden, switched off or drawn again while it has the focus drops it to
// nothing, and a screen reader is at the top of the page then. The next five keep it on something

const usable = (e) => !!e && e.isConnected && !e.disabled && e.checkVisibility();
// Somebody at the keys sees where the focus goes. For somebody with a mouse the page does not move
const goTo = (e) => e?.focus({ preventScroll: !document.activeElement?.matches(':focus-visible') });
const goToFirst = (...nodes) => goTo(nodes.find(usable) || $('main'));

// Draws the rows of a list again. The focus stays on the same control of the same row (data-key, or all
// of its data). If that row is gone it goes to the first control of the one that stands there now, and
// not to the same one, which may be Remove. Else to the first of the others
function drawAgain(list, draw, ...others) {
  const at = document.activeElement;
  const row = [...list.children].findIndex((r) => r.contains(at));
  if (row < 0) return draw();
  const controls = (box) => $$('a[href], button, input, select', box).filter(usable);
  const words = (e) => e.getAttribute('aria-label') || e.labels?.[0]?.textContent || e.textContent;
  const key = (r) => r.dataset.key || JSON.stringify(r.dataset);
  const mine = key(list.children[row]), nth = controls(list.children[row]).indexOf(at), said = words(at);
  draw();
  if (usable(at)) return goTo(at);
  const same = [...list.children].find((r) => mine !== '{}' && key(r) === mine);
  const there = controls(same || list.children[Math.min(row, list.children.length - 1)] || list);
  const alike = there.filter((e) => words(e) === said).sort((a, b) => Math.abs(there.indexOf(a) - nth) - Math.abs(there.indexOf(b) - nth));
  goToFirst((same || mine === '{}') && alike[0], same && there[nth], there[0], ...others);
}

function setHidden(node, hidden, ...others) {
  const held = hidden && !node.hidden && node.contains(document.activeElement);
  node.hidden = hidden;
  if (held) goToFirst(...others);
}

// Off, but not gone from under who is on it: until they leave, it only says that it is off
function setOff(node, off) {
  if (off && !node.disabled && node === document.activeElement) {
    node.setAttribute('aria-disabled', 'true');
    return;
  }
  node.removeAttribute('aria-disabled');
  node.disabled = off;
}
const isOff = (e) => e.target.closest?.('[aria-disabled="true"]');
addEventListener('focusout', (e) => {
  if (isOff(e) === e.target && document.activeElement !== e.target) setOff(e.target, true);
});
addEventListener('click', (e) => {
  if (!isOff(e)) return;
  e.preventDefault();
  e.stopImmediatePropagation();
}, true);
addEventListener('keydown', (e) => {  // a list or a fader moves with other keys than Enter. No press reaches them, see app.css
  if (isOff(e) && e.target.matches('select, input') && !['Tab', 'Escape'].includes(e.key)) e.preventDefault();
}, true);

const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const noteName = (n) => NOTES[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
const signed = (v) => (v > 0 ? '+' : '') + v;
const minutes = (ms) => {
  const s = Math.floor(ms / 1000);
  return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
};
// What somebody types for a time, "4:37" or "277". 0 if it is none.
const typedSeconds = (value) => {
  const match = /^\s*(?:(\d{1,2}):)?(\d{1,4})\s*$/.exec(value);
  return match ? Number(match[1] || 0) * 60 + Number(match[2]) : 0;
};
const bytes = (n) => (n >= 1048576 ? (n / 1048576).toFixed(1) + ' MB' : Math.round(n / 1024) + ' KB');
// shared: off

// What the shared parts say about this board
const US = { name: 'QuantumSID', keeps: 'Tunes, sounds and settings stay.', start: 'Open the player', hotspotStays: false, looks: true };

let state = null;     // last state message
let tunes = [];       // library in playlist order
let lengths = new Map();  // by tune, [ms, how] of the song that starts first. See how_name() in main/length.cpp
let lengthsAt = 0;    // the board's number for that list
let fields = [];      // instrument field table from the firmware
let targets = [];     // what else a knob can move, from the firmware
let presets = [];
let midi = null;      // profiles and what each knob does, from /api/midi
let sound = null;     // parts and their values
let part = 0;         // part shown in the editor
const picked = new Set();

// shared: on
// Messages and questions ------------------------------------------------

// For a screen reader: what the toast says, in a region that is on the page from the start, since one
// that only becomes visible with its words is mostly not read. bad: an error, read at once. Results and
// errors have a region each, and of two results at the same moment the later one is said. An error is
// never lost: it waits until the one before it has stood for a second, and errors that wait are said
// together. While hush() is true both wait: the page of the main board has it so while a take is
// counted in or runs, see loops.js
let hush = () => false;
const toSay = { said: [], alarm: [] }, sayTimers = {}, sayAt = {}, sayWas = {};
let alarmUntil = 0;  // the last error has stood for a second then
function say(message, bad = false) {
  const id = bad ? 'alarm' : 'said', list = toSay[id];
  if (!bad) list.length = 0;
  if (!list.includes(message)) list.push(message);
  if (!bad || performance.now() >= alarmUntil) tellNow(id);
}
function tellNow(id) {
  clearTimeout(sayTimers[id]);
  const list = toSay[id], next = (ms, then) => { sayTimers[id] = setTimeout(then, ms); };
  if (!list.length) return next(9000, () => text($(id), ''));
  if (hush()) return next(300, () => tellNow(id));
  const words = list.map((w, i) => (i < list.length - 1 ? w.replace(/\.$/, '') + '. ' : w)).join('');
  if ($(id).textContent === words) {  // the same words twice, or they are read once
    text($(id), '');
    return next(100, () => tellNow(id));
  }
  // Back after others that stood for a moment only, the words of before would be no change, and neither is read
  if (words === sayWas[id] && performance.now() < sayAt[id] + 100) return next(100, () => tellNow(id));
  list.length = 0;
  sayAt[id] = performance.now();
  sayWas[id] = $(id).textContent;
  text($(id), words);
  if (id === 'alarm') alarmUntil = performance.now() + 1000;
  next(1000, () => tellNow(id));
}

let toastTimer = 0;
// What a page fills in when it is opened, and what stands on a screen that somebody goes to, is no news.
// So the regions of the page are silent until the board has told the page what is, and for a moment after
// a change of the screen. What sets aria-live itself is not for this
let early = [], earlyTimer = 0;
function speakFromNow() {
  clearTimeout(earlyTimer);
  for (const e of early) e.removeAttribute('aria-live');
  early = [];
}
function quietFor(ms) {
  for (const e of $$('main [role="status"]:not([aria-live]), #keys [role="status"]:not([aria-live])')) {
    e.setAttribute('aria-live', 'off');
    early.push(e);
  }
  clearTimeout(earlyTimer);
  earlyTimer = setTimeout(speakFromNow, ms);
}
quietFor(6000);  // the connection ends it earlier

// How many a search has found, once whoever types it has stopped for a moment
let foundTimer = 0;
function sayFound(count) {
  clearTimeout(foundTimer);
  foundTimer = setTimeout(() => { const words = count(); if (words) say(words); }, 700);
}

// The keyboard on the port of this board: '' or what is to be said, once. Not what was so at first, and
// not a gap of less than 1.5 s
let keysSaid = null, keysLast = '', keysOff = 0;
function keyboardNews() {
  const on = state.usb.state === 'ready', now = performance.now();
  if (on) keysLast = state.usb.name || 'The keyboard';
  keysOff = on ? 0 : keysOff || now;
  if (keysSaid === null) keysSaid = on;
  if (on === keysSaid || (!on && now - keysOff < 1500)) return '';
  keysSaid = on;
  return assist('spoken') === 'all' ? keysLast + (on ? ' is connected' : ' is unplugged') : '';
}

function toast(message, bad = false) {
  say(message, bad);
  text($('toast'), message);
  $('toast').classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => $('toast').classList.remove('show'), 4500);
}

// Resolves to the text typed, the value chosen, true without either, or null on cancel. With
// both it is { choice, value }: `chosen` is told of each choice and may set the input, which can
// then be left empty.
function ask(title, { message = '', value = null, yes = 'OK', max = 100, choices = null, chosen = null } = {}) {
  const dialog = $('ask');
  const input = $('ask-input');
  text($('ask-title'), title);
  text($('ask-text'), message);
  text($('ask-yes'), yes);
  input.hidden = value === null;
  input.maxLength = max;
  input.required = value !== null && !chosen;
  input.placeholder = '';
  input.value = value || '';
  input.setAttribute('aria-labelledby', 'ask-title');
  $('ask-no').onclick = () => dialog.close();
  const choice = $('ask-choice');
  choice.hidden = !choices;
  choice.replaceChildren(...(choices || []).map(([id, name]) => el('option', { value: id }, name)));
  choice.onchange = chosen && (() => chosen(choice.value, input));
  if (chosen) chosen(choice.value, input);
  dialog.returnValue = '';
  dialog.showModal();
  if (value !== null) input.select();
  return new Promise((resolve) => {
    dialog.addEventListener('close', () => {
      if (dialog.returnValue !== 'yes') resolve(null);
      else if (chosen) resolve({ choice: choice.value, value: input.value.trim() });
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

// Assistance, a part of the settings, for whoever hears the page or uses only the keys. This browser
// remembers it. An entry here is all that a new setting needs: its name, its choices, the first one is
// how it is from the start, and a line of help. only: it is shown where this is on the page.
// assist('letters') is the choice now, and the event "assist" says that one was changed
const ASSIST = {
  spoken: { name: 'Spoken messages', choices: { all: 'Results, and who joins or leaves', results: 'Results only' },
    help: 'For a screen reader. A result is what comes of your own keys, such as an instrument that you add. Errors and a lost connection are always said.' },
  letters: { name: 'Letters play notes', only: 'piano', choices: { anywhere: 'From anywhere', piano: 'Only in the piano' },
    help: 'The letters A to L. In the piano means after a click on it, or once Tab has reached it. B, which folds the list of sounds away, does the same.' },
  digits: { name: 'Digits choose an instrument', only: 'units', choices: { anywhere: 'From anywhere on Live', list: 'Only in the list' },
    help: 'The digits 1 to 8. In the list means while the focus is on one of the instruments.' },
  steps: { name: 'Letters write notes', only: 'loops-screen', choices: { anywhere: 'Anywhere on Looper, Arranger, Tracker', steps: 'Only in the steps' },
    help: 'All letters, digits and signs, Delete, Backspace and Insert, on the Looper, the Arranger and the Tracker. In the steps means while the focus is on one of them. The arrows, Space, Enter, the F keys and those with Ctrl or Alt work as before.' },
  tabs: { name: 'Fewer stops for Tab', choices: { off: 'Off', on: 'On' },
    help: 'Tab leaves out the small knobs, the i and the guide marks. On a control, Shift and F1 then reads its help, and pressed again what is next if there is more. Shift and F2 maps a knob to it. All guides are behind Guide at the top.' },
};
function assist(name) {
  const now = recall('assist-' + name), all = Object.keys(ASSIST[name].choices);
  return all.includes(now) ? now : all[0];
}

function buildAssist() {
  for (const [name, a] of Object.entries(ASSIST)) {
    if (a.only && !$(a.only)) continue;
    const now = assist(name);
    const set = el('fieldset', { className: 'choice', data: { assist: name }, 'aria-describedby': 'assist-' + name }, el('legend', {}, a.name),
      ...Object.entries(a.choices).map(([value, words]) => el('label', {}, el('input', { type: 'radio', name: 'assist-' + name, value, checked: value === now }), el('span', {}, words))));
    set.addEventListener('change', (e) => {
      remember('assist-' + name, e.target.value);
      dispatchEvent(new CustomEvent('assist', { detail: name }));
    });
    $('assist').append(set);
    set.querySelector('legend').after(el('p', { className: 'quiet', id: 'assist-' + name }, a.help));  // read before the choices, and as what the group is about
  }
}

// Fewer stops for Tab. What Shift with F1 and F2 finds from a control that is on the screen is left out,
// and what it does not find stays. Looked at when Tab is pressed, since the page changes all the time.
// Without Shift these keys choose an instrument on the Looper
const SMALL_KEYS = '.info, .map-key, .guide-go';
const mapKeyOf = (c) => marks.get(c.closest('[data-map]'));
function helpsNear(c) {
  const covered = c.closest('[data-helped]');
  const own = covered?.closest('.group, .step')?.querySelector('.info[data-help="' + covered.dataset.helped + '"]');
  if (own) return [own];
  for (let box = c, n = 0; box && n < 5 && !box.matches('.screen, .columns > div, .group, body'); box = box.parentElement, n++) {
    const found = $$('.info', box).filter(usable);
    if (found.length) return found.slice(0, 3);
  }
  return [];
}
// Also those of a control that is off: nobody can use them now, and they are found from it once it is on
function leftOut() {
  const found = new Set();
  for (const c of $$('a[href], button, input, select')) {
    if (c.matches(SMALL_KEYS) || !c.checkVisibility()) continue;
    for (const e of helpsNear(c)) found.add(e);
    found.add(mapKeyOf(c));
  }
  return found;
}
function setStops() {
  const on = assist('tabs') === 'on', found = on ? leftOut() : new Set();
  for (const e of $$(SMALL_KEYS)) {
    if (e.closest('#sound-list')) continue;  // one stop for the whole list as it is
    e.tabIndex = on && (found.has(e) || e.dataset.tour) ? -1 : 0;
  }
}
addEventListener('assist', setStops);
addEventListener('keydown', (e) => {
  if (e.key === 'Tab' && assist('tabs') === 'on') setStops();
  if (!['F1', 'F2'].includes(e.key) || assist('tabs') !== 'on' || !e.shiftKey || e.ctrlKey || e.altKey || e.metaKey) return;
  const c = e.target.closest?.('a, button, input, select');
  if (!c) return;
  e.preventDefault();
  e.stopImmediatePropagation();
  if (e.repeat) return;
  const helps = c.matches('.info') ? [c] : helpsNear(c), next = helpKept ? helps.indexOf(helpOpen) + 1 : 0;
  if (e.key === 'F1' && helps.includes(helpOpen) && nextPart()) return;
  const wanted = e.key === 'F1' ? helps[next] : c.matches('.map-key') ? c : mapKeyOf(c);
  if (e.key === 'F1' && next && !wanted) hideHelp();
  else if (!usable(wanted)) say(e.key === 'F1' ? 'There is no help for this' : 'No knob can be mapped to this');
  else if (e.key === 'F1') showHelp(wanted, true, !c.matches('.info'));
  else {
    wanted.click();
    if (mapper) mapper.back = c;
  }
}, true);

const narrow = matchMedia('(max-width: 1080px)');  // the same as in app.css
const tight = matchMedia('(min-width: 721px) and (max-width: 1080px)');  // little room in the playback bar

// Server ----------------------------------------------------------------

let requests = 0;  // the board has one task for the page, so a long answer keeps the live view waiting

async function request(path, options = {}) {
  let reply;
  requests++;
  try {
    reply = await fetch(path, options);
  } catch (e) {
    throw new Error('The board does not answer');
  } finally {
    requests--;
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
    toast(e.message, true);
    return null;
  }
}
// shared: off

// What was asked of the player on this page. It is said in one message once the board has done it, and a
// tune that starts in any other way is not
let asked = null;
async function player(what, more = {}) {
  const mine = asked = { what, ...more, was: songNow(), until: Infinity };
  const done = await act('/api/player', { do: what, ...more });
  if (done) mine.until = performance.now() + 2500;
  else if (asked === mine) asked = null;  // and the toast says why
  return done;
}
const songNow = () => state && state.player.id + ' ' + state.player.song;

let noticeSaid = null;  // what it was when the page was opened is not said
function tellPlayer() {
  const p = state.player, notice = $('now-notice').textContent;
  const fresh = notice && noticeSaid !== null && notice !== noticeSaid;
  noticeSaid = notice;
  if (fresh) {  // such as "Stopped by a key", on every screen
    asked = null;
    return say(notice);
  }
  if (!asked) return;
  const plays = p.state === 'playing';
  const done = { pause: p.state === 'paused', stop: p.state === 'stopped', play: plays && p.id === asked.id, song: plays && p.song === asked.song,
    next: plays && songNow() !== asked.was, previous: plays && songNow() !== asked.was, demo: plays && p.demo, resume: plays }[asked.what];
  if (!done && (performance.now() < asked.until || p.state === 'loading')) return;
  const title = $('now-title').textContent;
  say(p.state === 'stopped' ? 'Stopped' : (plays ? 'Plays ' : 'Paused, ') + title + (asked.what === 'song' ? ', song ' + p.song + ' of ' + p.songs : ''));
  asked = null;
}
const soundAction = (what, more = {}) => {
  sendWaiting();  // a fader moved just before, or it would leave after this and change the new sound
  return act('/api/sound', { do: what, part, ...more });
};

// shared: on
let socket = null;
const UNKNOWN = ', not known while the connection is lost';  // of a lamp in the header
const me = 1 + Math.floor(Math.random() * 2147483646);  // so that the board knows whose learning ends with a connection
let retry = 500;
let reload = true;  // the board may have restarted since, and its list numbers with it

// The notice at the top is there at once. A weak link drops often and comes back by itself, so a screen
// reader hears of it after 5 s, also during a take, and that it is back only if it has heard that
let lossTimer = 0;
let lossSaid = '';  // the words, once they are said
let apart = performance.now();  // since when there is no connection, as far as is known
function showOffline(on) {
  if ($('offline').hidden === !on) return;
  $('offline').hidden = !on;
  if (state) showConnections();  // the lamps know nothing now
  clearTimeout(lossTimer);
  if (on) lossTimer = setTimeout(sayLoss, Math.max(0, apart + 5000 - performance.now()));
  else if (lossSaid) {
    // Only these words go. An error that stands beside them or has come since stays
    const now = $('alarm').textContent;
    toSay.alarm = toSay.alarm.filter((w) => w !== lossSaid);
    if (now.includes(lossSaid)) text($('alarm'), performance.now() < alarmUntil ? now.replace(lossSaid, '').trim() : '');
    lossSaid = '';
    say('Connected again');
  }
}
function sayLoss() {
  if (!$('offline').checkVisibility()) return;
  lossSaid = $('offline').textContent;
  // An error that has not stood for a second yet is said again with it, or nobody hears it
  const fresh = performance.now() < alarmUntil && $('alarm').textContent;
  toSay.alarm = [...new Set([...(fresh ? [fresh] : []), ...toSay.alarm, lossSaid])];
  const was = hush;
  hush = () => false;
  tellNow('alarm');
  hush = was;
}

// A browser keeps a page that was left for the Back key, with its connection open, and the board has six
// places. So the page gives its place up as it goes, without a word, and connects again when it is back
let leave = () => {};  // ends the newest connection, also one that is not open yet
let again = 0;         // the next try
addEventListener('pagehide', () => {
  clearTimeout(again);
  clearTimeout(lossTimer);
  leave();
});
addEventListener('pageshow', (e) => {
  if (!e.persisted) return;
  retry = 500;
  apart = performance.now();
  if (!$('offline').hidden && !lossSaid) lossTimer = setTimeout(sayLoss, 5000);
  connect(5000);  // what is on the page is old, so a board that does not answer is told as soon as at any other time
});

function connect(most = 15000) {  // most: ms that it may take until it is open
  const ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws');
  ws.binaryType = 'arraybuffer';
  // The board says something every second. A browser whose Wi-Fi was gone for a moment does not
  // notice for minutes that a connection is dead
  let heard = performance.now();
  let looked = heard;
  const watch = setInterval(() => {
    const now = performance.now();
    if (now - looked > 3000) heard = now;  // this page was asleep
    looked = now;
    if (!socket && now - heard > 5000 && location.hash !== '#setup') showOffline(true);  // it may still come
    if (now - heard > (requests ? 60000 : most)) over();
  }, 1000);
  ws.onopen = () => {
    heard = performance.now();
    most = 5000;
    ws.send(JSON.stringify({ page: me }));
  };
  // A board that has no place left for a page opens the connection and closes it at once. So it
  // counts with the first message only, or the page would ask twice a second and the notice flicker
  ws.onmessage = (e) => {
    heard = performance.now();
    if (socket !== ws) {
      socket = ws;
      if (!state) quietFor(1500);  // see there, it may have taken longer than that waits
      setTimeout(speakFromNow, 1500);
      retry = 500;
      reload = true;
      showOffline(false);
    }
    if (typeof e.data === 'string') onText(JSON.parse(e.data));
    else onBinary(new Uint8Array(e.data));
  };
  const end = leave = () => {
    clearInterval(watch);
    ws.onopen = ws.onmessage = ws.onclose = null;
    ws.close();
    if (socket) apart = performance.now();
    socket = null;
    heldKeys.clear();
  };
  const over = () => {
    end();
    // The small browser a phone opens for a new network may not have live connections, so
    // the setup gets along without
    if (location.hash !== '#setup') showOffline(true);
    request('/api/state').then((s) => {
      if (!socket && !state) quietFor(1500);
      if (!socket) onText(s);
      if (location.hash === '#setup') showOffline(false);
    }, () => { if (!socket) showOffline(true); });
    again = setTimeout(connect, retry);
    retry = Math.min(retry * 2, 4000);
  };
  ws.onclose = over;
}
// shared: off

let keysNow = '';

function onText(message) {
  if (message.type === 'state') {
    const before = state;
    const all = reload;
    state = message;
    reload = false;
    if (!plugged() || keysNow !== keysName()) lastIn.clear();  // its wheel is back at rest
    keysNow = keysName();
    showState();
    if (all || before.library.serial !== state.library.serial) loadTunes();
    if (all || lengthsAt !== state.library.lengths) loadLengths(all);
    if (all || before.sound.presets !== state.sound.presets) loadPresets();
    if (all || before.midi.serial !== state.midi.serial) loadMidi();
  } else if (message.type === 'sound') {
    // What is not told to the board yet goes on top, unless the part holds another sound by now
    for (const [at, { part: p, field, value }] of waitingFields) {
      const [old, fresh] = [sound?.parts[p], message.parts[p]];
      if (old && (old.preset !== fresh.preset || old.values.name !== fresh.values.name)) {
        waitingFields.delete(at);
      } else {
        fresh.values[field] = value;
        fresh.edited = true;
      }
    }
    sound = message;
    showSound();
  } else if (message.type === 'fields' && sound) {
    for (const [p, key, value] of message.set) {
      sound.parts[p].values[key] = value;
      if (p === part) showField(key, value);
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

// Only what is new since the last time, or everything after the board may have restarted
let lengthsAsked = false;
async function loadLengths(all) {
  if (all) lengthsAt = 0;
  if (lengthsAsked) return;  // the next state message comes soon
  lengthsAsked = true;
  const since = lengthsAt;
  try {
    const news = await request('/api/lengths?since=' + since);
    if (lengthsAt === since) {
      if (!since) lengths = new Map();
      for (const [id, ms, how] of news.tunes) lengths.set(id, [ms, how]);
      lengthsAt = news.serial;
    }
  } catch (e) { /* the same */ }
  lengthsAsked = false;
  showLengths();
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
  followMapper();
}

// shared: on
// Faders ----------------------------------------------------------------

// A range input with its label and value. While the user moves it, values coming
// back from the board are ignored, or the cap would jump under the finger.
function fader(box, { label, min, max, show, send, name, id = 'f-' + (box.dataset.slider || name) }) {
  const input = el('input', { type: 'range', id, min, max, value: min });
  const output = el('output', { htmlFor: id, 'aria-live': 'off' });  // the fader says its value itself
  let busyUntil = 0;
  let late = 0;
  const paint = () => {
    const shown = show(Number(input.value));
    text(output, shown);
    input.setAttribute('aria-valuetext', shown);
    input.style.setProperty('--p', ((input.value - min) / (max - min)) * 100 + '%');
  };
  input.addEventListener('input', () => {
    busyUntil = performance.now() + 700;
    clearTimeout(late);
    paint();
    send(Number(input.value));
  });
  // While somebody moves it nothing else does. What came in by then is shown after that.
  const turn = (value) => {
    clearTimeout(late);
    const wait = busyUntil - performance.now();
    if (wait > 0) {
      late = setTimeout(turn, wait + 1, value);
      return;
    }
    input.value = value;
    paint();
  };
  box.replaceChildren(named(el('label', { htmlFor: id }, label), box.dataset.slider || name), output, input);
  return { input, show: turn };
}

// Help -------------------------------------------------------------------

// The texts are in help.js. Pointing at an i, or reaching it with Tab, shows its text for as
// long as that lasts. A click or a tap keeps it open, so that it works without a mouse. A screen
// reader reads it out only then, or it would do so at each i on its way over the page.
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
  return all.length ? all : [button.closest('.field, fieldset, .named') || button];
}

function around(boxes) {
  const all = boxes.map((b) => b.getBoundingClientRect());
  return { left: Math.min(...all.map((r) => r.left)), right: Math.max(...all.map((r) => r.right)), top: Math.min(...all.map((r) => r.top)), bottom: Math.max(...all.map((r) => r.bottom)) };
}

// Where the keys or the playback bar begin. What floats stays above them.
function floorOf() {
  const bar = $('keys')?.hidden === false ? $('keys') : document.querySelector('.deck');
  return bar && getComputedStyle(bar).position !== 'static' ? bar.getBoundingClientRect().top : innerHeight;  // in a low window the bar scrolls along
}

// Beside the controls, else below or above them, and always on the screen
function placeHelp() {
  if (!helpOpen) return;
  const at = helpOpen.getBoundingClientRect();
  const floor = floorOf();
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
  helpOpen.classList.remove('shows');
  helpOpen = null;
  helpKept = false;
  $('help').hidden = true;
  $('help-said').textContent = '';
}

// named: its title is said too, since the focus is not on its i
function showHelp(button, keep, named = false) {
  clearTimeout(helpTimer);
  if (helpOpen !== button) {
    hideHelp();
    helpOpen = button;
    helpPart = 0;
    const [title, words, hint] = HELP[button.dataset.help];
    const [head, body, extra] = $('help').children;
    head.textContent = title;
    body.textContent = words;
    extra.textContent = hint ? 'Try: ' + hint : '';
    extra.hidden = !hint;
    $('help').classList.toggle('long', words.length > 900);
    $('help').hidden = false;
    button.classList.add('shows');
    placeHelp();
  }
  helpKept = keep;
  button.setAttribute('aria-expanded', keep);  // in passing it only shows, and a screen reader says nothing of it
  if (keep) text($('help-said'), (named ? HELP[button.dataset.help][0] + '. ' : '') + helpWords());
}
// What is said of it. A long help has its text in parts too, HELP[key][3], and is said one at a time
let helpPart = 0;
function helpWords() {
  const all = HELP[helpOpen.dataset.help][3], [, body, extra] = $('help').children;
  if (!all) return body.textContent + ' ' + extra.textContent;
  return 'Part ' + (helpPart + 1) + ' of ' + all.length + ', ' + all[helpPart] + (all[helpPart + 1] ? ' Press again for the next.' : ' ' + extra.textContent);
}
function nextPart() {
  if (!helpKept || !HELP[helpOpen.dataset.help][3]?.[helpPart + 1]) return false;
  helpPart++;
  text($('help-said'), helpWords());
  return true;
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
    if (button !== helpOpen || !helpKept) showHelp(button, true);
    else if (e.detail > 0 || !nextPart()) hideHelp();  // a mouse has seen all of it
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
// shared: off

// Settings --------------------------------------------------------------

const waitingSettings = {};
let settingsTimer = 0;

function setSetting(key, value) {
  waitingSettings[key] = value;
  if (state) state.settings[key] = value;
  for (const f of settingFaders[key] || []) f.show(value);
  if (!settingsTimer) {
    settingsTimer = setTimeout(() => {
      settingsTimer = 0;
      const body = { ...waitingSettings };
      for (const k of Object.keys(body)) delete waitingSettings[k];
      act('/api/settings', body);
    }, 60);
  }
}

const settingFaders = {};  // by setting: every slider for it

function settingFader(box, key, label, id) {
  const range = {
    curve: { min: 0, max: 19, show: (v) => v + 1 + ' of 20' },
    transpose: { min: -36, max: 36, show: (v) => signed(v) + (Math.abs(v) === 1 ? ' semitone' : ' semitones') },
    light: { min: 0, max: 100, show: (v) => (v ? v + '%' : 'Off') },
  }[key];
  (settingFaders[key] = settingFaders[key] || []).push(fader(box, { ...range, label, name: key, id, send: (v) => setSetting(key, v) }));
}

function buildSettings() {
  for (const box of $$('[data-slider]')) settingFader(box, box.dataset.slider, box.dataset.label);
  for (const set of $$('fieldset[data-setting]')) {
    set.addEventListener('change', (e) => setSetting(set.dataset.setting, Number(e.target.value)));
  }
  for (const box of $$('input[data-setting]')) {
    box.addEventListener('change', () => setSetting(box.dataset.setting, box.checked ? 1 : 0));
  }
  const volume = $('volume');
  volume.addEventListener('input', () => {
    volume.dataset.until = performance.now() + 700;
    paintVolume();
    setSetting('volume', Number(volume.value));
  });
  $('silent').addEventListener('click', () => setSetting('silent', state.settings.silent ? 0 : 1));
  $('songlength').addEventListener('change', () => {
    const seconds = typedSeconds($('songlength').value);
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

const volumeWords = (v) => Math.round(v / 2.55) + '%';
function paintVolume() {
  $('volume').style.setProperty('--p', $('volume').value / 2.55 + '%');
  $('volume').setAttribute('aria-valuetext', volumeWords($('volume').value));
}

function showSettings() {
  const s = state.settings;
  SKIN.band(s.skin);  // what the band shows on every instrument, see skin.js
  for (const key of Object.keys(settingFaders)) for (const f of settingFaders[key]) f.show(s[key]);
  showPadChip();
  for (const set of $$('fieldset[data-setting]')) {
    for (const radio of $$('input', set)) radio.checked = Number(radio.value) === s[set.dataset.setting];
  }
  for (const box of $$('input[data-setting]')) box.checked = !!s[box.dataset.setting];
  const volume = $('volume');
  if (performance.now() > Number(volume.dataset.until || 0)) {
    volume.value = s.volume;
    paintVolume();
  }
  $('silent').setAttribute('aria-pressed', !!s.silent);
  $('silent').querySelector('use').setAttribute('href', s.silent ? '#i-mute' : '#i-sound');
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
  showMarks();
  showMaps();
  followMapper();
  showWifi();
  showBand();
  showSetup();
  showModule();
  showStats();
  showTime();
  wifiNews();
  tellPlayer();
  const keys = keyboardNews();
  if (keys) say(keys);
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
  const running = p.state === 'playing' ? performance.now() - playedAt : 0;
  const now = p.state === 'stopped' ? 0 : p.ms + running;
  turnCounter(now);
  text($('deck-time'), p.state === 'loading' ? 'Loading' : !p.id || p.demo ? ''
    : p.length ? minutes(now) + ' / ' + lengthWords(p.length, p.lengthIs)
      : tight.matches ? (p.lengthIs === 'wait' ? 'working it out' : 'length unknown')  // the counter has the time
        : minutes(now) + ', ' + lengthWords(0, p.lengthIs));
  $('progress').style.width = p.length && !p.demo ? clamp((now / p.length) * 100, 0, 100) + '%' : '0';
}

function showConnections() {
  const module = state.module.connected && state.module.matches && !state.module.soundOff;
  const keyboard = state.usb.state === 'ready';
  const lost = !$('offline').hidden;
  for (const [id, on, yes, no] of [
    ['lamp-module', module, 'Module', !state.module.connected ? 'No module' : state.module.matches ? 'Module sound off' : 'Module does not match'],
    ['lamp-midi', keyboard, 'Keyboard', 'No keyboard'],
  ]) {
    const words = lost ? yes + UNKNOWN : on ? yes + ' connected' : no;
    if ($(id).textContent === words) continue;
    $(id).classList.toggle('on', on && !lost);
    $(id).replaceChildren(el('span', {}, lost || on ? yes : no, lost ? el('span', { className: 'sr' }, UNKNOWN) : on ? el('span', { className: 'word' }, ' connected') : ''));
  }
}

// Library ---------------------------------------------------------------

const CHIPS = ['', '6581', '8580', 'Either'];
const CLOCKS = ['', 'PAL', 'NTSC', 'Either'];

// Never a number that the board has not worked out or somebody has not typed
const lengthWords = (ms, how) => (ms ? (how === 'about' ? 'about ' : '') + minutes(ms) : how === 'wait' ? 'working out the length' : 'length unknown');

// A cell of the list has less room, so it says more when you point at it
function showLength(cell, id) {
  const [ms, how] = lengths.get(id) || [0, 'wait'];
  text(cell, ms ? lengthWords(ms, how) : how === 'wait' ? '...' : 'unknown');
  cell.title = { wait: 'Working out the length', about: 'The notes repeat after this time, the sound not quite', none: 'The board found no length. You can type one', typed: 'Typed in' }[how] || '';
}

function showLengths() {
  for (const row of $('tunes').tBodies[0].rows) showLength(row.querySelector('.c-length'), Number(row.dataset.id));
}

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
      el('td', { title: t.author }, t.author), el('td', { title: t.year }, t.year), el('td', { className: 'num' }, String(t.songs)), el('td', { className: 'num c-length' }),
      el('td', {}, CHIPS[t.chip] + (t.sids > 1 ? ', ' + t.sids + ' chips' : '')), el('td', {}, CLOCKS[t.clock]));
  });
  drawAgain($('tunes').tBodies[0], () => $('tunes').tBodies[0].replaceChildren(...rows), $('add'));
  showLengths();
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
    const tune = row.querySelector('.tune');  // on the key and not on the row, where nobody hears it
    if (on) tune.setAttribute('aria-current', 'true');
    else tune.removeAttribute('aria-current');
  }
}

function showPicked() {
  setHidden($('selection'), !picked.size, $('pick-all'), $('add'));
  text($('picked-count'), picked.size === 1 ? '1 tune selected' : picked.size + ' tunes selected');
  for (const what of ['rename', 'length']) $('selection').querySelector('[data-pick="' + what + '"]').hidden = picked.size !== 1;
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

async function typeLength(t) {
  let data;
  try {
    data = await request('/api/lengths?id=' + t.id);
  } catch (e) {
    return toast(e.message);
  }
  const songs = data.songs.map(([how, ms, foundHow, foundMs], i) => ({ typed: how === 'typed' ? minutes(ms) : '', found: { late: 'ran out of time', crash: 'the board crashed at it' }[foundHow] || lengthWords(foundMs, foundHow), song: i + 1 }));
  songs.unshift(...songs.splice(data.first - 1, 1));  // the one that starts first
  const given = await ask('Length of ' + (t.title || t.name), {
    message: 'Minutes and seconds, such as 4:37. Leave it empty to use what the board worked out, shown in grey. If it ran out of time or crashed at that song, saving it empty lets it try once more.',
    value: '', yes: 'Save', max: 5,
    choices: songs.map((s) => [s.song, 'Song ' + s.song + ', ' + (s.typed ? s.typed + ' typed in' : s.found)]),
    chosen: (song, input) => {
      const s = songs.find((x) => x.song === Number(song));
      input.value = s.typed;
      input.placeholder = s.found;
    },
  });
  if (!given) return;
  const seconds = typedSeconds(given.value);
  if (given.value && (seconds < 1 || seconds > 3600)) return toast('Enter a time from 0:01 to 60:00');
  act('/api/tunes/edit', { do: 'length', id: t.id, song: Number(given.choice), seconds });
}

async function pickAction(what) {
  if (what === 'clear') {
    picked.clear();
    showTunes();
  } else if (what === 'rename') {
    const t = tunes.find((x) => picked.has(x.id));
    const name = await ask('Rename the file', { value: t.name, yes: 'Rename' });
    if (name) act('/api/tunes/edit', { do: 'rename', id: t.id, name });
  } else if (what === 'length') {
    typeLength(tunes.find((x) => picked.has(x.id)));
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
  else box.append(el('button', { className: 'key', onclick: () => setHidden(box, true, $('add')) }, 'Close'));
}

function buildLibrary() {
  // Beside the list there is room for these settings, above it they start closed
  const fold = () => { $('chip').open = !narrow.matches; };
  narrow.addEventListener('change', fold);
  fold();
  $('search').addEventListener('input', () => {
    showTunes();
    sayFound(() => { const n = shownTunes().length; return (n === 1 ? '1 tune' : n ? n + ' tunes' : 'No tune') + ' found'; });
  });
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
    const ms = (t) => lengths.get(t.id)?.[0] || 1e9;  // unknown ones last
    if (key === 'length') saveOrder([...tunes].sort((a, b) => ms(a) - ms(b)));
    else if (key) saveOrder([...tunes].sort((a, b) => (a[key] || a.name).localeCompare(b[key] || b.name, undefined, { numeric: true })));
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
    drawPad();
    return;
  }
  if (filterOn !== !!f.mode) {
    filterOn = !!f.mode;
    if (state) showReady();
  }
  if (words) text($('filter-text'), f.mode ? f.kind + ' on ' + f.voices + '\n' + level : 'Filter off');
}

// Sounds ----------------------------------------------------------------

// The value of a setting is in sound.parts and nowhere else. The page may have several controls
// for one. Each of them shows it, for the part on the screen, and changes it with sendField.
const controls = new Map();  // by field key: what shows its value
const addControl = (key, show) => { controls.set(key, [...(controls.get(key) || []), show]); };
const showField = (key, value) => { for (const show of controls.get(key) || []) show(value); };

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
  showField(key, value);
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

function buildControl(field, label = field.label, id = 'f-' + field.key) {
  const box = el('div', { className: 'field', data: { map: 'field ' + field.key, helped: helpOf(field.key) } });
  if (field.control === 'toggle') {
    const input = el('input', { type: 'checkbox', id });
    input.addEventListener('change', () => sendField(field.key, input.checked ? 1 : 0));
    addControl(field.key, (v) => { input.checked = !!v; });
    const line = named(el('label', { className: 'check' }, input, el('span', {}, label)), field.key);
    Object.assign(line.dataset, box.dataset);
    return line;
  }
  if (field.control === 'select') {
    const select = el('select', { id, 'aria-label': field.group + ': ' + (field.key === 'mode' ? label : field.label) });
    field.names.forEach((name, i) => select.append(el('option', { value: field.min + i }, name)));
    select.addEventListener('change', () => sendField(field.key, Number(select.value)));
    addControl(field.key, (v) => { select.value = v; });
    box.append(named(el('label', { htmlFor: id }, label), field.key), select);
    return box;
  }
  const slider = fader(box, {
    name: field.key, id, label, min: field.min, max: field.max,
    show: (v) => showValue(field, v), send: (v) => sendField(field.key, v),
  });
  slider.input.setAttribute('aria-label', field.group + ': ' + field.label);
  addControl(field.key, slider.show);
  return box;
}

// How many voices sound for each key, as buttons
function buildEach(field) {
  const radios = field.names.map((_, i) => el('input', { type: 'radio', name: 'each', value: field.min + i }));
  const box = el('fieldset', { className: 'choice', id: 'f-' + field.key, data: { map: 'field ' + field.key }, 'aria-label': 'Voices in each note' }, el('legend', {}, named('Voices in each note', field.key)),
    ...radios.map((radio, i) => el('label', {}, radio, el('span', {}, String(i + 1)))));
  box.addEventListener('change', (e) => sendField(field.key, Number(e.target.value)));
  addControl(field.key, (v) => { for (const radio of radios) radio.checked = Number(radio.value) === v; });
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
  setHidden($('poly-chords'), !chords, ...$$('#setup-voices input:checked'), $('p-saveas'));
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
    padRoutes[i].classList.toggle('off', !!reason);
    padRoutes[i].title = reason;
    const why = group.querySelector('.why');
    why.hidden = !reason;
    text(why, reason);
    drawOscillator(canvas, v, i + 1);
  });
  showPoly(v, voices);
  drawFilter($('filter-edit'), v.filter_mode, v.cutoff / 2047, v.resonance / 15);
  $$('.step').forEach((box, i) => box.classList.toggle('off', i >= v.attack_steps));
  drawPad();
}

// The Filter tab --------------------------------------------------------

// The filter of the part on the screen as a picture with a point to drag, and the settings that
// are used most. They are the same ones as in the Filter box of the editor.
const padRoutes = [];
const EDGE = 20;  // the point keeps this far from the frame, so it can be seen and held at both ends

function buildFilterTab() {
  const field = (key) => fields.find((f) => f.key === key);
  const slider = (key) => buildControl(field(key), undefined, 'tab-' + key);
  padRoutes.push(...[1, 2, 3].map((n) => {
    const key = 'osc' + n + '_filter';
    const input = el('input', { type: 'checkbox', 'aria-label': 'Oscillator ' + n + ' through the filter' });
    input.addEventListener('change', () => sendField(key, input.checked ? 1 : 0));
    addControl(key, (v) => { input.checked = !!v; });
    return el('div', { className: 'route', data: { map: 'field ' + key } }, el('label', {}, input, el('span', {}, 'Osc ' + n)));
  }));
  $('pad-sliders').append(slider('filter_mode'), slider('cutoff'), slider('resonance'),
    el('fieldset', { className: 'choice', id: 'pad-routes' }, el('legend', {}, named('Through the filter', 'osc_filter')), ...padRoutes),
    slider('filter_amount'), slider('filter_lfo_depth'), slider('filter_lfo_rate'));
  settingFader($('pad-curve'), 'curve', '6581 filter curve', 'tab-curve');
  $('pad-6581').addEventListener('click', () => setSetting('chip', 1));
  $('pad-more').addEventListener('click', () => pointAt($('filter-edit').closest('.group')));

  const grip = $('pad-grip');
  const move = (cutoff, resonance) => {
    const v = sound.parts[part].values;
    for (const [key, to, most] of [['cutoff', cutoff, 2047], ['resonance', resonance, 15]]) {
      const value = Math.round(clamp(to, 0, most));
      if (value !== v[key]) sendField(key, value);
    }
  };
  let drag = null;  // which finger or mouse, and how far beside the point it took hold
  const follow = (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    const r = $('pad').getBoundingClientRect();
    move(((e.clientX - drag.x - r.left - EDGE) / (r.width - 2 * EDGE)) * 2047, (1 - (e.clientY - drag.y - r.top - EDGE) / (r.height - 2 * EDGE)) * 15);
  };
  $('pad-box').addEventListener('pointerdown', (e) => {
    const held = e.target === grip;
    if (drag || e.button || !sound || (!held && e.pointerType === 'touch')) return;  // a finger beside it scrolls the panel
    const r = grip.getBoundingClientRect();
    drag = { id: e.pointerId, x: held ? e.clientX - (r.left + r.right) / 2 : 0, y: held ? e.clientY - (r.top + r.bottom) / 2 : 0 };
    e.preventDefault();  // or it marks text
    grip.focus({ preventScroll: true });
    if (!held) follow(e);
  });
  addEventListener('pointermove', follow);
  for (const end of ['pointerup', 'pointercancel']) addEventListener(end, (e) => { if (e.pointerId === drag?.id) drag = null; });
  grip.addEventListener('keydown', (e) => {
    const step = e.shiftKey ? 64 : 8;
    const [x, y] = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], PageDown: [-256, 0], PageUp: [256, 0], Home: [-2047, 0], End: [2047, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key] || [];
    if (x === undefined || !sound || e.ctrlKey || e.altKey || e.metaKey) return;
    e.preventDefault();
    const v = sound.parts[part].values;
    move(v.cutoff + x, v.resonance + y);
  });
}

// The curve of the 6581 and the model are settings of the board, so they are the same for all sounds
function showPadChip() {
  const on = state.settings.chip === 1;
  $('pad-curve').hidden = !on;
  setHidden($('pad-6581'), on, $('tab-curve'));
  text($('pad-note'), on ? 'No two 6581 filtered alike. These are 20 of them, as measured. The choice goes for all sounds and tunes. You hear it, the picture does not show it.'
    : 'Your keyboard plays the 8580, which has one filter curve. The 6581 is rougher and has 20 to choose from. That choice goes for all sounds.');
}

// Finds a place for a name beside its curve, clear of the other curve, the point and the other
// name. It stays there for as long as that is clear, or it would jump about during a sweep.
const NAME = { w: 46, h: 18 };
function placeName(node, own, other, taken, w, h) {
  const clear = ([x, side]) => {
    const y = own(x) + side * (NAME.h / 2 + 8);
    if (y < NAME.h / 2 + 2 || y > h - NAME.h / 2 - 2) return -1;
    const from = (px, py) => Math.hypot(Math.max(Math.abs(px - x) - NAME.w / 2, 0), Math.max(Math.abs(py - y) - NAME.h / 2, 0));
    let least = Math.min(14, ...taken.map((t) => from(clamp(x, t.x - t.w / 2, t.x + t.w / 2), clamp(y, t.y - t.h / 2, t.y + t.h / 2))));
    for (let px = Math.max(0, x - 40); px <= Math.min(w, x + 40); px += 4) {
      least = Math.min(least, 2 * from(px, own(px)), other ? from(px, other(px)) : 99);  // close to its own line is right
    }
    return least;
  };
  let spot = node.spot;
  if (!spot || spot[0] > w - NAME.w / 2 || clear(spot) < 6) {
    let best = -2;
    for (let x = NAME.w / 2 + 3; x < w - NAME.w / 2 - 3; x += 12) {
      for (const side of [-1, 1]) {
        const room = clear([x, side]);
        if (room > best) [best, spot] = [room, [x, side]];
      }
    }
    node.spot = spot;
  }
  const at = { x: spot[0], y: clamp(own(spot[0]) + spot[1] * (NAME.h / 2 + 8), NAME.h / 2 + 2, h - NAME.h / 2 - 2), ...NAME };
  node.style.transform = 'translate(' + Math.round(at.x - NAME.w / 2) + 'px,' + Math.round(at.y - NAME.h / 2) + 'px)';
  return at;
}

function drawPad() {
  if (tab !== 'filter' || !sound) return;
  const s = surface($('pad'));
  if (!s) return;
  const v = sound.parts[part].values;
  const fresh = registers !== null && performance.now() - registersAt < MONITOR_STALE;
  const sounding = fresh && [27, 28, 29].some((i) => registers[i] > 2);
  const f = liveFilter(sounding);
  const w = $('pad').clientWidth;
  const h = $('pad').clientHeight;
  const line = (mode, cutoff, resonance) => (x) => (!mode ? 0.06
    : 0.06 + 0.91 * ((20 * Math.log10(response(mode, cutoff / 2047, resonance / 15, (x - EDGE) / (w - 2 * EDGE)) + 1e-4) + 36) / 54));
  const draw = (y, alpha) => {
    s.g.globalAlpha = alpha;
    plot(s, 0, s.w, (x) => y((x * w) / s.w));
    s.g.globalAlpha = 1;
  };
  const down = (y) => (x) => (1 - clamp(y(x), 0, 1)) * h;  // from the top, in CSS pixels
  const set = line(v.filter_mode, v.cutoff, v.resonance);
  const now = f.mode ? line(f.mode, f.cutoff, f.resonance) : null;
  draw(set, now ? 0.4 : 1);
  if (now) draw(now, 1);

  const grip = $('pad-grip');
  const at = { x: EDGE + (v.cutoff / 2047) * (w - 2 * EDGE), y: EDGE + (1 - v.resonance / 15) * (h - 2 * EDGE), w: 24, h: 24 };
  grip.style.transform = 'translate(' + at.x + 'px,' + at.y + 'px)';
  grip.setAttribute('aria-valuenow', v.cutoff);
  grip.setAttribute('aria-valuetext', 'Cutoff ' + v.cutoff + ', resonance ' + v.resonance);
  $('pad-now').hidden = !now;
  const name = placeName($('pad-set'), down(set), now && down(now), [at], w, h);
  if (now) placeName($('pad-now'), down(now), down(set), [at, name], w, h);

  text($('pad-says'), now ? 'Now: ' + f.kind.toLowerCase() + ' at ' + f.cutoff : sounding ? 'Now: nothing goes through the filter'
    : v.filter_mode ? 'As set. Hold a key to see it move.' : 'The filter is off. Choose a type.');
  $('pad-part').hidden = !multi();
  if (multi()) text($('pad-part'), 'Part ' + (part + 1) + ', ' + v.name + '. The chip has one filter for all three parts, so now follows the one you played last.');
}

const presetOf = (id) => presets.find((p) => p.id === id);

// The list of sounds. Every row is built once and then only hidden, so typing in the search
// stays quick with all slots taken.
const MINE = 'Your sounds';
const finding = { words: '', notes: 'all', kind: '' };
const soundRows = new Map();  // by number: { row, pick, demo }
let soundShown = -1;

const presetGroups = () => [...new Set(presets.map((p) => p.group))].sort((a, b) => (b === MINE) - (a === MINE));
const notesOf = (p) => (p.mode ? '1 note' : '3 notes');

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

// What the row itself has no room for, for the card
const kindOf = (p) => p.group + '. ' + (p.mode ? '1 note at a time, with ' + (p.mode + 1) + ' voices' : 'Plays chords of 3 notes');
const wordsOf = (p) => (aboutSound(p) ? aboutSound(p)[0] + ' ' + bestKeys(p) : '');
// And for a screen reader, which has said the name and how many notes. The kind only where it is another
// one than that of the row before
const saidOf = (p, kind = '') => (p.group === kind ? '' : p.group + '. ') + (p.mode ? 'With ' + (p.mode + 1) + ' voices. ' : '') + wordsOf(p);
function sayKinds(row) {
  const kind = row ? presetOf(Number(row.dataset.sound)).group : '';
  for (const [id, r] of soundRows) if (r.row !== row) text($('about-' + id), saidOf(presetOf(id), kind));
}

function foundSounds() {
  const words = finding.words.toLowerCase().split(/\s+/).filter(Boolean);
  return presets.filter((p) => (!finding.kind || p.group === finding.kind)
    && (finding.notes === 'all' || (finding.notes === 'chords') === !p.mode)
    && words.every((w) => (p.name + ' ' + p.group + ' ' + (aboutSound(p)?.[0] || '')).toLowerCase().includes(w)));
}

function buildRow(p) {
  const pick = el('button', { className: 'pick', tabIndex: -1, 'aria-describedby': 'about-' + p.id, onclick: () => chooseSound(p.id) },
    el('b', {}, p.name), el('span', { className: p.mode ? 'notes' : 'notes many' }, notesOf(p)),
    el('span', { id: 'about-' + p.id, hidden: true }, saidOf(p)));
  const demo = el('button', { className: 'key demo', tabIndex: -1, onclick: () => playDemo(p.id) }, icon('play'));
  const row = el('li', { className: 'sound', data: { map: 'sound', sound: p.id } }, pick, demo);
  const mark = addMark(row);
  mark.tabIndex = -1;
  return { row, pick, mark, demo };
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
    onclick: () => { finding.kind = g; $('kind-list').togglePopover(false); showFound(); },
  }, g || 'All kinds', g ? el('small', {}, String(presets.filter((p) => p.group === g).length)) : '')));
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
  text($('kind-now'), finding.kind || 'All kinds');
  $('kind-key').classList.toggle('lit', !!finding.kind);
  const off = !finding.kind && finding.notes === 'all' && !finding.words.trim();
  $('find-count').classList.toggle('on', !off);
  $('find-count').replaceChildren(off ? presets.length + ' sounds' : found.length + ' of ' + presets.length, off ? '' : el('span', { className: 'sr' }, ' sounds'));
  $('find-all').hidden = off;
  hideCard();
  $('find-none').hidden = found.length > 0;
  $('sound-list').scrollTop = 0;
  rove();
}

// One row at a time can be reached with Tab, the arrow keys go from there
function rove(to = null) {
  const open = [...soundRows.values()].filter((r) => !r.row.hidden);
  const now = to || open.find((r) => r.row.contains(document.activeElement)) || open.find((r) => r.pick.getAttribute('aria-current')) || open[0];
  for (const r of soundRows.values()) r.pick.tabIndex = r.mark.tabIndex = r.demo.tabIndex = r === now ? 0 : -1;
}

function listKey(e) {
  const open = [...soundRows.values()].filter((r) => !r.row.hidden);
  const at = open.findIndex((r) => r.row.contains(e.target));
  const last = open.length - 1;
  const page = open.length ? Math.max(1, Math.floor($('sound-list').clientHeight / open[0].row.offsetHeight) - 2) : 1;
  const to = { ArrowDown: at + 1, ArrowUp: at - 1, PageDown: Math.min(at + page, last), PageUp: Math.max(at - page, 0), Home: 0, End: last }[e.key];
  const across = ['pick', 'mark', 'demo'];
  const held = Math.max(0, across.findIndex((name) => open[at]?.[name] === e.target));
  if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
    e.preventDefault();
    open[at]?.[across[clamp(held + (e.key === 'ArrowLeft' ? -1 : 1), 0, 2)]].focus();
  } else if (to !== undefined) {
    e.preventDefault();
    if (to < 0) $('find').focus();
    if (!open[to]) return;
    rove(open[to]);
    open[to][across[held]].focus();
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
  const head = 24;  // the name of the kind stays on top of the list
  if (top < list.scrollTop + head || top + now.row.offsetHeight > list.scrollTop + list.clientHeight) {
    // All of it, also where the list is hardly higher than one
    list.scrollTop = Math.max(top - list.clientHeight / 3, top + now.row.offsetHeight - list.clientHeight);
  }
}

// What a sound is like, in a card beside the panel while the mouse or the keyboard is on its row.
// A finger has no such thing: it taps the sound, and the page says it under the name.
let cardRow = null;  // the row it is about, also before it comes and after Escape
let cardTimer = 0;

function hideCard() {
  clearTimeout(cardTimer);
  $('sound-card').hidden = true;
}

function leaveCard() {
  hideCard();
  cardRow = null;
}

function showCard() {
  const p = cardRow?.isConnected && !cardRow.hidden && presetOf(Number(cardRow.dataset.sound));
  if (!p || !$('mapper').hidden) return hideCard();
  const card = $('sound-card');
  const [name, kind, words] = card.children;
  text(name, p.name);
  text(kind, kindOf(p));
  text(words, wordsOf(p));
  words.hidden = !words.textContent;
  card.hidden = false;
  const row = cardRow.getBoundingClientRect();
  const list = $('sound-list').getBoundingClientRect();
  if (row.bottom <= list.top || row.top >= Math.min(list.bottom, floorOf())) return hideCard();
  // Where the panel takes the whole width: between the names and the notes, else below or above the row
  const w = card.offsetWidth;
  const h = card.offsetHeight;
  const low = Math.max(floorOf() - h - 8, 8);
  const between = cardRow.querySelector('.notes').getBoundingClientRect().left - w - 12;
  const beside = [$('browse-box').getBoundingClientRect().right + 8, between].find((x, i) => x + w <= innerWidth - 8 && (!i || x >= row.left + 180));
  card.style.left = (beside ?? clamp(between, 8, innerWidth - w - 8)) + 'px';
  card.style.top = clamp(beside !== undefined ? row.top - 4 : row.bottom + 6 <= low ? row.bottom + 6 : row.top - h - 6, 8, low) + 'px';
}

// After a moment, or at once from one row to the next
function cardFor(row, again = false) {
  if (!row) return leaveCard();
  if (row === cardRow && !again) return;
  const open = !$('sound-card').hidden;
  hideCard();
  cardRow = row;
  if (open && !again) showCard();
  else cardTimer = setTimeout(showCard, 250);
}

function buildCard() {
  const list = $('sound-list');
  list.addEventListener('pointerover', (e) => { if (e.pointerType === 'mouse') cardFor(e.target.closest('.sound')); });
  list.addEventListener('pointerleave', leaveCard);
  list.addEventListener('pointerdown', hideCard);
  list.addEventListener('focusin', (e) => { if (e.target.matches(':focus-visible')) cardFor(e.target.closest('.sound')); });
  list.addEventListener('focusin', (e) => { if (e.target.closest('.sound')) sayKinds(e.target.closest('.sound')); });
  list.addEventListener('focusout', (e) => {
    if (list.contains(e.relatedTarget)) return;
    leaveCard();
    sayKinds(null);
  });
  addEventListener('keydown', (e) => { if (e.key === 'Escape') hideCard(); }, true);
  addEventListener('scroll', (e) => {
    // The kinds stay at their key, so only what moves that closes them. The list may still be rolling
    if (e.target.contains($('kind-key'))) $('kind-list').togglePopover(false);
    // It comes back for the row that is then under the mouse, or that the arrow keys went to
    if (cardRow) cardFor(cardRow.matches(':has(:focus-visible)') ? cardRow : list.querySelector('.sound:hover'), true);
  }, { capture: true, passive: true });
  addEventListener('resize', () => { leaveCard(); $('kind-list').togglePopover(false); });
}

// The kinds open over the list. The browser closes them on Escape and on a press elsewhere.
function buildKinds() {
  const menu = $('kind-list');
  menu.addEventListener('beforetoggle', () => {
    const key = $('kind-key').getBoundingClientRect();
    const panel = $('browse-box').getBoundingClientRect();
    const width = Math.min(panel.width, 420);
    menu.style.width = width + 'px';
    menu.style.left = Math.min(key.left, panel.right - width) + 'px';
    menu.style.top = key.bottom + 5 + 'px';
    menu.style.maxHeight = Math.max(innerHeight - key.bottom - 13, 120) + 'px';
  });
  menu.addEventListener('toggle', (e) => { if (e.newState === 'open') menu.querySelector('[aria-pressed="true"]').focus(); });
  menu.addEventListener('keydown', (e) => {
    const all = [...menu.children];
    const at = all.indexOf(document.activeElement);
    const half = Math.ceil(all.length / 2);
    const to = { ArrowDown: at + 1, ArrowUp: at - 1, ArrowRight: at + half, ArrowLeft: at - half, Home: 0, End: all.length - 1 }[e.key];
    if (to === undefined) return;
    e.preventDefault();
    all[to]?.focus();
  });
}

// The panel beside the sound has tabs, and goes away as a whole. The live view and the settings
// take its room then. Held keys and a running demo go on.
const TABS = { sounds: showListed, filter: drawPad, stats: watchStats, knobs: showKnobs };  // what to do when one comes into view
let tab = 'sounds';

function showListed() {
  if (!sound) return;
  soundShown = -1;  // it could not be scrolled while it was hidden
  showPreset(loadedPreset(sound.parts[part])?.id ?? -1);
}

function showTab(name) {
  tab = name;
  for (const n of Object.keys(TABS)) {
    $('tab-' + n).hidden = n !== name;
    $('tab-key-' + n).setAttribute('aria-selected', n === name);
    $('tab-key-' + n).tabIndex = n === name ? 0 : -1;
  }
  TABS[name]();
  leaveCard();
  placeHelp();
  placeMapper();
}

function buildTabs() {
  const names = Object.keys(TABS);
  const turn = (name) => {
    showTab(name);
    remember('tab', name);
  };
  for (const name of names) $('tab-key-' + name).addEventListener('click', () => turn(name));
  $('panel-tabs').addEventListener('keydown', (e) => {
    const at = names.indexOf(tab);
    const to = { ArrowRight: at + 1, ArrowLeft: at - 1, Home: 0, End: names.length - 1 }[e.key];
    if (to === undefined) return;
    e.preventDefault();
    turn(names[(to + names.length) % names.length]);
    $('tab-key-' + tab).focus();
  });
  $('knob-profile').addEventListener('change', () => profileAction('use', { id: Number($('knob-profile').value) }));
  showTab(names.includes(recall('tab')) ? recall('tab') : 'sounds');
}

// The Stats tab ---------------------------------------------------------

const statRows = {};
let figures = null;  // the last answer of /api/stats, which is asked for only while the tab is on the screen
let figuresAt = 0;
let figuresAsked = false;
const FIGURES_STALE = 5000;

function buildStats() {
  const row = (name, label, help) => {
    const r = statRows[name] = { lamp: el('i', { className: 'lamp' }), value: el('b'), words: el('small') };
    r.box = el('li', { data: { stat: name } }, r.lamp, el('span', {}, help ? named(label, help) : label), r.value, r.words);
    return r.box;
  };
  $('stat-module').append(row('link', 'Link to the web board'), row('load', 'Audio load', 'stat_load'), row('gaps', 'Gaps in the sound'),
    row('heat', 'Chip temperature', 'stat_heat'), row('chip', 'Chip'), row('up', 'Running for'), row('start', 'Last start'));
  $('stat-board').append(row('core0', 'Load of core 0', 'stat_cores'), row('core1', 'Load of core 1', 'stat_cores'), row('key', 'Slowest key'), row('radio', 'Gaps in the radio'),
    row('boardHeat', 'Chip temperature', 'stat_heat'), row('memory', 'Free memory'), row('psram', 'Free extra memory'), row('storage', 'Storage'), row('lengths', 'Lengths to work out', 'length'),
    row('hotspot', 'On the hotspot'), row('boardChip', 'Chip'), row('boardUp', 'Running for'), row('boardStart', 'Last start'));
  setInterval(askStats, 1000);
}

const statsSeen = () => !document.hidden && $('tab-stats').checkVisibility();

function watchStats() {
  showStats();
  askStats();
  setTimeout(askStats, 400);  // the module is asked because of the first one
}

async function askStats() {
  if (figuresAsked || !statsSeen()) return;
  figuresAsked = true;
  try {
    figures = await request('/api/stats', { signal: AbortSignal.timeout(4000) });
    figuresAt = performance.now();
  } catch (e) { /* what is on the screen goes away when it is too old */ }
  figuresAsked = false;
  showStats();
}

// Says what is wrong first, or that nothing is. A row without a measured value is not shown.
function showStats() {
  if (!state || !statRows.link || !statsSeen()) return;
  const [m, sys, lib] = [state.module, state.system, state.library];
  const fresh = figures && performance.now() - figuresAt < FIGURES_STALE ? figures : null;
  const own = fresh?.module.known && m.connected ? fresh.module : null;
  const board = fresh?.board;
  const wrong = [];
  const show = (name, value, words = '', problem = '') => {
    const r = statRows[name];
    r.box.hidden = value === undefined || value === null;
    if (r.box.hidden) return;
    r.lamp.classList.toggle('bad', !!problem);
    text(r.value, value);
    text(r.words, words);
    if (problem) wrong.push(problem);
  };
  const percent = (n) => Math.round(n) + '%';
  const heat = (name, tenths, who) => {
    const known = typeof tenths === 'number';
    const hot = known && tenths >= 800;
    show(name, known ? Math.round(tenths / 10) + ' \u00b0C (' + Math.round(tenths * 0.18 + 32) + ' \u00b0F)' : undefined,
      hot ? 'Hot. Give it some air' : 'Inside the chip, so warmer than the room', hot && who + ' is hot');
  };
  const running = (s) => {
    const [hours, left] = [Math.floor(s / 3600), Math.floor(s / 60) % 60];
    return hours >= 48 ? Math.floor(hours / 24) + ' days' : hours ? hours + ' h ' + left + ' min' : left + ' min';
  };
  const start = (name, reason, who, trace) => show(name, { crash: 'After a crash', hang: 'After it got stuck', power: 'After a power dip' }[reason] || (trace && 'After a crash'),
    { power: 'The supply voltage was too low for a moment. Try another cable or supply' }[reason] || 'It started again by itself and works now' + (trace ? '. It was version ' + trace.build : ''), who + ' restarted by itself');
  const chip = (name, title, c, flash, revision) => show(name, c && title, c && c.cores + ' cores at ' + Math.round(c.hz / 1e6) + ' MHz, ' + (flash ? Math.round(flash / 1048576) + ' MB flash, ' : '')
    + 'revision ' + revision);

  const on = m.connected && m.matches && !m.soundOff;
  const broken = m.badFrames + m.timeouts + m.dropped + (own ? own.lineErrors + own.lostBytes : 0);
  if (!m.connected) show('link', 'Off', 'Check the wires between the boards and the power of the module', 'The sound module does not answer');
  else if (!m.matches) show('link', 'Wrong version', 'Install matching firmware on both boards', 'The two boards do not fit together');
  else {
    show('link', broken ? String(broken) : 'Good', !broken ? 'Nothing lost or damaged' : broken < 10 ? 'Errors since the start. A few are normal when a board restarts'
      : 'Errors since the start. Check the wires between the boards', broken >= 10 && 'The link between the boards has errors');
  }
  show('load', on ? m.cpu + '%' : m.soundOff && m.connected ? 'Off' : undefined, !on ? 'The sound did not start. Unplug the module to start it again' : (m.cpu < 50 ? 'Plenty to spare' : m.cpu < 80 ? 'Enough to spare' : 'Close to the limit, the sound may break up')
    + (own ? '. Worst moment ' + percent(own.worst / 10) : ''), !on ? 'The sound is off' : m.cpu >= 80 && 'The sound module is close to its limit');
  show('gaps', on ? String(m.underruns) : undefined, m.underruns ? 'Each one is a click or a short silence' : 'None since the module started', m.underruns && 'The sound had gaps');
  heat('heat', own?.temperature, 'The sound module');
  chip('chip', own && 'RP' + own.chip, own, m.flash, own?.revision);
  show('up', own ? running(own.uptime) : undefined, m.restarts ? 'Restarted since the web board did: ' + m.restarts : '');
  start('start', own?.restart, 'The sound module');

  (board?.load || [undefined, undefined]).forEach((n, i) => show('core' + i, n === undefined ? n : n < 0 ? '...' : n + '%',
    ['Web page and Wi-Fi', 'Keyboard, and what comes from the module'][i], n >= 95 && 'The web board is very busy'));
  show('key', m.worstUs ? (m.worstUs / 1000).toFixed(1) + ' ms' : 'None yet', 'From your keyboard to the module', m.worstUs >= 10000 && 'A key took long to get through');
  const air = fresh?.radio;
  show('radio', air && String(air.gaps), !air ? '' : (air.gaps ? 'The main board was not heard for over a second. The longest took ' + (air.longestMs / 1000).toFixed(1) + ' s' : 'None since the start')
    + (air.restarts ? '. Radio started again: ' + air.restarts : ''));
  heat('boardHeat', board?.temperature, 'The web board');
  show('memory', bytes(sys.heap), 'Never below ' + bytes(sys.heapLow), sys.heapLow < 20000 && 'The web board is short of memory');
  show('psram', board?.psramTotal ? bytes(board.psram) : undefined, board && 'Of ' + bytes(board.psramTotal) + ' PSRAM');
  const full = lib.total ? (lib.used / lib.total) * 100 : 0;
  show('storage', lib.ok ? percent(full) : 'Off', lib.ok ? bytes(lib.used) + ' of ' + bytes(lib.total) + ' used' : 'Tunes and sounds cannot be saved',
    lib.ok ? full >= 95 && 'The storage is almost full' : 'The storage does not work');
  const scan = fresh?.lengths;
  const last = scan?.last[0];
  const name = (id) => { const t = tunes.find((x) => x.id === id); return t ? t.title || t.name : 'a tune'; };
  show('lengths', scan && (scan.off ? 'Stopped' : scan.waiting ? scan.waiting + (scan.waiting === 1 ? ' tune' : ' tunes') : 'None'),
    scan?.off ? 'The board crashed twice at this. It goes on after the next normal start' : scan?.paused ? 'Waits while you play' : scan?.id ? name(scan.id) + ', song ' + scan.song + ', for ' + Math.round(scan.workMs / 1000) + ' s' : last ? 'The last song took ' + (last.workMs / 1000).toFixed(1) + ' s' : '');
  show('hotspot', board && board.hotspotDevices >= 0 ? board.hotspotDevices + (board.hotspotDevices === 1 ? ' device' : ' devices') : undefined, 'Joined to the board\u2019s own network');
  chip('boardChip', 'ESP32-S3', board, board?.flash, board && Math.floor(board.revision / 100) + '.' + (board.revision % 100));
  show('boardUp', running(board ? board.uptime : sys.uptime));
  start('boardStart', board?.restart, 'The web board', board?.trace);

  text($('stat-health'), !wrong.length ? 'All is well' : wrong[0] + (wrong.length > 1 ? ', and ' + (wrong.length - 1) + ' more' : ''));
  $('stat-health').classList.toggle('bad', !!wrong.length);
}

const listOpen = () => !$('bench').classList.contains('folded');

function openBrowser(open) {
  if (!open && $('browse-box').contains(document.activeElement)) $('browse').focus({ preventScroll: true });
  $('bench').classList.toggle('folded', !open);
  $('browse').setAttribute('aria-expanded', open);
  text($('browse-does'), open ? 'Close the panel' : 'Open the panel');
  $('browse').title = open ? 'Close the panel (B)' : '';
  $('kind-list').togglePopover(false);
  leaveCard();
  if (open) TABS[tab]();
  drawEditor();
  registersAt++;  // draws the live view once more, in its new size
  markStuck();
  placeHelp();
  placeMapper();
}

// What scrolls by under the name needs a ground behind it
function markStuck() {
  const pick = document.querySelector('.patch-pick');
  pick.classList.toggle('stuck', scrollY > 0 && pick.getBoundingClientRect().top <= 1);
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
  setHidden($('demo-stop'), id < 0, $('preset-next'));
}

function showPatch() {
  const p = sound.parts[part];
  const preset = loadedPreset(p);
  showPreset(preset ? preset.id : -1);
  text($('sound-name'), p.values.name);
  text($('patch-name'), p.values.name + '. ');  // in front of what is said, or Next does not say what it chose
  const about = preset && aboutSound(preset);
  $('sound-about').hidden = !about;
  text($('sound-about'), about ? about[0] + ' ' + bestKeys(preset) : '');
  text($('patch-state'), (preset ? preset.group + '. ' : '') + (p.edited ? 'Changed and not saved yet' : preset && !preset.saved ? 'Built-in sound' : 'Saved'));
  $('patch-problem').hidden = !p.problem;
  text($('patch-problem'), p.problem || '');
  for (const id of ['p-save', 'p-undo']) setOff($(id), !p.edited);
  for (const id of ['p-rename', 'p-delete']) setOff($(id), !preset || !preset.saved);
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
  $('find').placeholder = single ? 'Search' : 'Search for part ' + (part + 1);
  $('find').setAttribute('aria-label', single ? 'Search sounds' : 'Search sounds for part ' + (part + 1));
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
  for (const [key, value] of Object.entries(sound.parts[part].values)) showField(key, value);
  showPatch();
  drawEditor();
  colourKeys();
  showMarks();
  placeMapper();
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
  for (const id of ['find-clear', 'find-all']) $(id).addEventListener('click', () => {
    Object.assign(finding, { words: '', notes: 'all', kind: '' });
    $('find').value = '';
    $('find-notes').querySelector('input').checked = true;
    showFound();
    $('find').focus();
  });
  buildCard();
  buildKinds();
  $('sound-list').addEventListener('keydown', listKey);
  $('browse').addEventListener('click', turnBrowser);
  addEventListener('keydown', (e) => {
    if (e.code !== 'KeyB' || e.repeat || e.ctrlKey || e.altKey || e.metaKey || $('sounds-screen').hidden || typing(e.target) || $('ask').open || !lettersPlay(e.target)) return;
    turnBrowser();
  });
  // With the list away there is room for the filter beside the voices
  const filter = el('div', { className: 'lane', id: 'sound-filter-box' }, el('div', { className: 'lane-info' },
    el('p', { className: 'lane-note' }, el('span', { id: 'sound-filter-kind' })), el('p', { className: 'lane-wave', id: 'sound-filter-text' })),
  el('canvas', { id: 'sound-filter', 'aria-hidden': 'true' }));
  $('sound-lanes').append(filter);
  addEventListener('scroll', markStuck, { passive: true });
  narrow.addEventListener('change', layBrowser);
  buildStats();
  buildTabs();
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

// From anywhere on the page, or only while the piano has the focus: Letters play notes, under Assistance
const lettersPlay = (t) => assist('letters') === 'anywhere' || $('piano').contains(t);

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
    if (assist('letters') === 'piano') piano.focus({ preventScroll: true });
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
    if (i < 0 || e.repeat || e.ctrlKey || e.altKey || e.metaKey || $('keys').hidden || typing(e.target) || !lettersPlay(e.target)) return;
    press(e.code, lowest + i);
  });
  addEventListener('keyup', (e) => release(e.code));
  addEventListener('blur', releaseAll);
  addEventListener('pagehide', () => {  // before the connection goes, and nobody tells this page of the end of a note then
    releaseAll();
    for (const key of keyOf.values()) key.classList.remove('down');
  }, true);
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
  addEventListener('skin', () => { drawEditor(); registersAt++; });  // the drawings take the colours of the new skin
}

// MIDI ------------------------------------------------------------------

function showMidi() {
  const usb = state.usb;
  const name = usb.name || 'The keyboard';
  const words = {
    empty: usb.ever
      ? ['No keyboard connected', 'Plug it in again at any time.']
      : ['No keyboard connected', 'Plug a USB MIDI keyboard into the port marked USB. Nothing has ever answered on that port. If the keyboard stays dark, the port is not giving it power: most of these boards only do so once the pad marked USB-OTG on the back is bridged with solder. A keyboard with its own power supply works without that.'],
    far: [keysName() + ', at the main board', 'It plays this board by radio, with its own profile. A keyboard that you plug in here plays too, and then its profile counts.'],
    other: [name + ' is not a MIDI keyboard', 'It is connected, but it has no MIDI port. Plug in a keyboard that offers USB MIDI.'],
    ready: [name, 'Connected and ready. Its keys play what is set up under Sounds. A key press stops a playing tune.'],
    retrying: [name, 'It stopped answering. Trying to bring it back.'],
    stuck: [name, 'It stopped answering and did not come back. Unplug it and plug it in again.'],
    failed: ['The USB port did not start', 'Restart the board. If this stays, its firmware needs to be installed again.'],
  }[usb.state === 'empty' && plugged() ? 'far' : usb.state];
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

// shared: on
const isButton = (m) => m.mode !== 'knob' || targetOf(m)?.kind === 'press';

function sourceText(m) {
  if (m.source === 'key') return (m.channel === 10 ? 'Pad ' : 'Key ') + noteName(m.number);
  if (m.source === 'touch') return 'Pressing harder';
  if (m.source === 'bend') return 'Pitch bend wheel';
  if (m.number === 1) return 'Modulation wheel (1)';
  if (m.number === 64) return 'Pedal (64)';
  return (isButton(m) ? 'Button ' : 'Knob ') + m.number;
}

// Short enough for the icon beside a control
function sourceMark(m) {
  if (m.source === 'key') return noteName(m.number);
  return { touch: 'Touch', bend: 'Bend' }[m.source] || (m.number === 1 ? 'Wheel' : 'C' + m.number);
}
// shared: off

// All values that a map can reach
function rangeOf(m) {
  const f = m.target === 'field' && fieldOf(m.name);
  return f ? [f.min, f.max] : [targetOf(m).low, targetOf(m).high];
}

// shared: on
// Sliders for how far a knob goes, m is changed with them. The lower end stays below the upper
// one, as the board wants it.
function endFaders(name, m, changed) {
  const [low, high] = rangeOf(m);
  const all = [];
  const end = (label, key, from, to) => {
    const f = fader(el('div', { className: 'field' }), {
      name: name + '-' + key, label, min: from, max: to, show: (v) => mapValue(m, v),
      send: (v) => {
        m[key] = v;
        if (!m.adds && m.low >= m.high) {
          m[key === 'low' ? 'high' : 'low'] = key === 'low' ? Math.min(high, v + 1) : Math.max(low, v - 1);
          if (m.low >= m.high) m[key] = key === 'low' ? high - 1 : low + 1;
        }
        for (const other of all) if (other.f.input.value !== String(m[other.key])) other.f.show(m[other.key]);
        changed();
      },
    });
    f.show(m[key]);
    all.push({ f, key });
    return f.input.parentElement;
  };
  const nodes = m.adds ? [end('Adds up to', 'high', 1, m.target === 'bend' ? high : high - low)] : [end('From', 'low', low, high), end('To', 'high', low, high)];
  return { nodes, show: () => all.forEach(({ f, key }) => f.show(m[key])) };
}
// shared: off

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

// shared: on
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
// shared: off

// Profiles

const profileAction = (what, more = {}) => act('/api/midi', { do: what, ...more });
const activeProfile = () => midi.profiles.find((p) => p.active);

function showProfiles() {
  const here = midi.profiles.filter((p) => p.here);
  const others = midi.profiles.filter((p) => !p.here);
  const stored = !!activeProfile()?.id;  // one that plays by radio may have none
  $('profile').replaceChildren(...here.map((p) => el('option', { value: p.id }, p.name)));
  $('profile').value = activeProfile()?.id;
  $('profile-problem').hidden = !midi.problem;
  text($('profile-problem'), midi.problem || '');
  const off = (what, is) => setOff(document.querySelector('[data-profile="' + what + '"]'), is);
  off('delete', here.length < 2);
  off('copy', !others.length || !stored);
  for (const what of ['rename', 'duplicate']) off(what, !stored);
  const rows = others.map((p) => el('li', { data: { key: p.id } },
    el('span', {}, p.name, p.device && p.device !== p.name ? el('small', { className: 'quiet' }, ' ' + p.device) : ''),
    el('button', { className: 'key', 'aria-label': 'Use ' + p.name + ' here', onclick: () => profileAction('use', { id: p.id }) }, 'Use here'),
    el('button', { className: 'key', 'aria-label': 'Delete ' + p.name, onclick: () => deleteProfile(p) }, 'Delete')));
  drawAgain($('others'), () => $('others').replaceChildren(...rows), $('profile'));
  setHidden($('others-box'), !others.length, $('profile'));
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

// shared: on
const SOURCES = ['controller', 'key', 'touch', 'bend'];
const sortedMaps = () => midi.maps.map((m, i) => ({ m, i }))
  .sort((a, b) => SOURCES.indexOf(a.m.source) - SOURCES.indexOf(b.m.source) || a.m.number - b.m.number || a.i - b.i);
// shared: off

let editing = null;  // index in the list, -1 for a new one, null for none
let mapsShown = '';

function showMaps() {
  if (!midi || !fields.length || !state) return;
  const key = JSON.stringify([midi.serial, presets.length, multi(), editing, targets.length]);
  if (key !== mapsShown) {
    mapsShown = key;
    const rows = sortedMaps().map(({ m, i }) => (i === editing ? mapEditor(m) : el('li', { data: { index: i, key: sourceKey(m) + ' ' + targetText(m) } },
      el('b', {}, sourceText(m)),
      el('span', {}, targetText(m), el('small', { className: 'quiet' }, mapDetails(m)), el('small', { className: 'waits' })),
      el('button', { className: 'key', 'aria-label': 'Change ' + sourceText(m) + ', ' + targetText(m), onclick: () => editMap(i) }, 'Change'),
      el('button', { className: 'key', 'aria-label': 'Remove ' + sourceText(m) + ', ' + targetText(m), onclick: () => removeMap(i) }, 'Remove'))));
    if (editing === -1) rows.unshift(mapEditor(null));
    drawAgain($('maps'), () => $('maps').replaceChildren(...rows), $('map-add'));
    $('maps-empty').hidden = rows.length > 0;
  }
  const waiting = state.midi.serial === midi.serial ? state.midi.waiting : [];
  for (const row of $$('li[data-index]', $('maps'))) {
    text(row.querySelector('.waits'), waiting.includes(Number(row.dataset.index)) ? 'Turn it past the value set now to take over' : '');
  }
}

function editMap(i) {
  if (i === null && editing === -1) goTo($('map-add'));  // where it was opened from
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
  const fullRange = () => {
    const [low, high] = rangeOf(m);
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
    const [low, high] = rangeOf(m);
    if (m.adds ? m.low !== 0 || m.high < 1 || m.high > high - low : m.low < low || m.high > high || m.low >= m.high) fullRange();
    const names = Object.entries(TARGET_GROUPS).map(([label, list]) => [label, list.filter((n) => allowed(targets.find((x) => x.name === n) || {})).map((n) => [n, TARGET_NAMES[n]])]);
    for (const g of new Set(fields.map((f) => f.group))) {
      names.push([g, fields.filter((f) => f.group === g && f.control !== 'text').map((f) => ['field ' + f.key, f.label])]);
    }
    const rows = [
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
      ...(press ? [] : endFaders('map', m, () => {}).nodes),
      !press && m.mode !== 'toggle' && tick('Backwards', m.reversed, (v) => { m.reversed = v; }),
      t.kind === 'value' && m.mode === 'knob' && !m.adds && tick('Wait until the knob reaches the value set now', !m.jump, (v) => { m.jump = !v; }),
      el('div', { className: 'bar' },
        el('button', { className: 'key strong', onclick: save }, 'Save'),
        el('button', { className: 'key', onclick: () => editMap(null) }, 'Cancel')),
    ].filter(Boolean);
    drawAgain(box, () => box.replaceChildren(...rows));  // a choice in one of the lists leaves the focus there
  }
  async function save() {
    const map = { ...m };
    if (m.target === 'sound') map.name = presetOf(m.sound)?.name || m.name;
    if (await act('/api/midi', old ? { do: 'edit', index: editing, serial, map } : { do: 'add', map })) editMap(null);
  }
  draw();
  return box;
}

// What moves a control ----------------------------------------------------

// The target an element stands for, as the board knows it
function mapTarget(box) {
  const [target, name = ''] = box.dataset.map.split(' ');
  const m = { target, name, part: 0, sound: -1 };
  if (targets.find((t) => t.name === target)?.part) m.part = part;
  if (target === 'sound') {
    m.sound = Number(box.dataset.sound ?? (sound && loadedPreset(sound.parts[part])?.id) ?? -1);
    m.name = presetOf(m.sound)?.name || '';
  }
  return m;
}

const sameTarget = (m, t) => m.target === t.target && (m.part === t.part || !multi() || !targetOf(m)?.part)
  && (m.target === 'field' ? m.name === t.name : m.target !== 'sound' || m.sound === t.sound);
// shared: on
const sameSource = (a, b) => a.source === b.source && a.number === b.number && a.channel === b.channel;
const mapsFor = (t) => (midi && targets.length ? midi.maps.filter((m) => sameTarget(m, t)) : []);
// The one here, else the one of a main board while it plays this unit
const ownKeys = () => ['ready', 'retrying'].includes(state.usb.state);
const plugged = () => ownKeys() || !!state.band?.keyboard;
const keysName = () => (ownKeys() ? state.usb.name : (state.band?.keyboard || ''));

function knob() {
  const svg = icon('knob');
  svg.classList.add('knob');
  return svg;
}

// Every element with data-map gets its icon here, so that none is forgotten. A button cannot
// hold another one, so there the two share a frame.
const marks = new WeakMap();  // element: its icon

function addMark(box) {
  const mark = el('button', { type: 'button', className: 'map-key' }, knob(), el('span'));
  mark.addEventListener('click', () => openMapper(() => (box.isConnected ? box
    : $$('[data-map]').find((b) => b.dataset.map === box.dataset.map && b.dataset.sound === box.dataset.sound)), mark));
  if (box.matches('.key')) {
    const frame = el('span', { className: 'map-frame' }), held = box === document.activeElement;
    box.replaceWith(frame);
    frame.append(box, mark);
    if (held) goTo(box);  // it was out of the page for a moment
  } else {
    const place = box.matches('fieldset') ? box.querySelector('legend .named') : box;
    if (box.matches('li')) box.lastChild.before(mark);  // the play key of a sound stays the last
    else place.append(mark);
  }
  marks.set(box, mark);
  return mark;
}

// The icon of every control, lit and with the name of the knob where one moves it
function showMarks() {
  if (!midi || !state || !targets.length) return;
  const waiting = state.midi.serial === midi.serial ? state.midi.waiting : [];
  for (const box of $$('[data-map]')) {
    const mark = marks.get(box) || addMark(box);
    const what = mapTarget(box);
    const maps = mapsFor(what);
    const short = maps.map(sourceMark).join(' ');
    const waits = maps.some((m) => waiting.includes(midi.maps.indexOf(m)));
    const say = !maps.length ? 'Map a knob to ' + targetText(what)
      : short + ': ' + maps.map(sourceText).join(' and ') + (maps.length > 1 ? ' move ' : ' moves ') + targetText(what) + '. '
        + (waits ? 'Turn it past the value set now to take over' : 'Change');
    mark.hidden = what.target === 'sound' && !presetOf(what.sound);  // from a file, so no button can call it up
    text(mark.lastChild, short);
    mark.classList.toggle('on', maps.length > 0);
    mark.classList.toggle('waits', waits);
    if (mark.title === say) continue;
    mark.title = say;
    mark.setAttribute('aria-label', say);
  }
  knobsSoon();
}

// The dialog beside a control ---------------------------------------------

// step: 'wait' for a knob, 'late' when none came, 'none' without a keyboard, 'set' once one moves it
let mapper = null;
let inTurn = Promise.resolve();  // what is asked of the board, one after the other

const queue = (work) => (inTurn = inTurn.then(work));
const mapOf = (m) => m.from && mapsFor(m.what).find((o) => sameSource(o, m.from));

// The place in the list may be another one by the time a change is sent, so it is looked up then.
// Which map it is for is settled now: the dialog may go on to another one.
function changeMap({ what: target, from }, what, more) {
  return queue(async () => {
    const map = mapOf({ what: target, from });
    if (!map) return;
    const serial = midi.serial;
    const done = await act('/api/midi', { do: what, index: midi.maps.indexOf(map), serial, ...(more && { map: { ...map, ...more } }) });
    for (let n = 0; done && n < 75 && midi.serial === serial; n++) await new Promise((r) => setTimeout(r, 20));
  });
}

// find gives the element the dialog stands beside, which a new list may have replaced
function openMapper(find, mark, what = mapTarget(find()), from = mapsFor(what)[0]) {
  const again = mapper?.mark === mark;
  closeMapper();
  if (again) return;
  hideHelp();
  mapper = { find, mark, what, from, step: 'set', news: false, came: '', more: null, sending: null, timer: 0 };
  $('mapper').hidden = false;
  text($('mapper-title'), targetText(what));
  if (from) drawMapper();
  else listen();
  $('mapper').focus({ preventScroll: true });
}

function listen() {
  const m = mapper;
  Object.assign(m, { step: plugged() ? 'wait' : 'none', problem: '', came: '', news: false, seen: state.midi.learned, asked: Infinity });
  drawMapper();
  if (m.step === 'none') return;
  queue(async () => {
    if (m !== mapper || m.step !== 'wait') return;
    m.seen = state.midi.learned;
    const ok = await act('/api/midi', { do: 'learn', page: me, ...m.what });
    m.asked = performance.now();
    if (!ok && m === mapper) tooLate(m);
  });
}

function tooLate(m, problem = '') {
  Object.assign(m, { step: 'late', problem });
  stopWaiting();  // only this page may think so, and the next knob would be mapped with nobody watching
  drawMapper();
}

const stopWaiting = () => queue(() => act('/api/midi', { do: 'cancel', page: me }));

// Called with all news from the board
function followMapper() {
  const m = mapper;
  if (!m || !midi) return;
  const now = state.midi;
  if (m.step === 'none' && plugged()) {
    listen();
    return;
  }
  if (m.step === 'set' && !mapOf(m)) {
    closeMapper();  // somebody removed it
    return;
  }
  if (m.step === 'wait' && !plugged()) {
    m.step = 'none';
  } else if ((m.step === 'wait' || (m.step === 'late' && !m.problem)) && now.learned !== m.seen) {
    if (midi.serial !== now.serial && !now.problem) return;  // the list comes a moment later
    const map = !now.problem && midi.maps[now.index];
    if (m.step === 'late' && !(map && sameTarget(map, m.what))) return;
    if (!map || !sameTarget(map, m.what)) return tooLate(m, now.problem && now.problem + '.');
    Object.assign(m, { step: 'set', from: map, news: true, sending: null });
    showKnobs();  // the dialog may stand beside a row of that list
  } else if (m.step === 'wait' && performance.now() - m.asked > 1500 && !(now.learning && sameTarget(now.learning, m.what))) {
    return tooLate(m);  // the time limit, a lost connection or another page ended it
  }
  drawMapper();
}

function closeMapper() {
  const m = mapper;
  if (!m) return;
  mapper = null;
  sendEnds(m);
  if (m.step === 'wait') stopWaiting();
  for (const box of $$('.chosen')) box.classList.remove('chosen');
  const inside = $('mapper').contains(document.activeElement);
  $('mapper').hidden = true;
  if (!inside) return;
  const box = m.find(m);
  // back: the control that F2 was pressed on
  ((usable(m.back) && m.back) || (m.mark.isConnected ? m.mark : box && marks.get(box)) || $('tab-key-' + tab)).focus({ preventScroll: true });
}

// Moving a slider sends a change now and then, not one for each step
function sendEnds(m) {
  clearTimeout(m.timer);
  if (!m.more) return;
  const mine = m.sending = { ...m.sending, ...m.more };
  m.more = null;
  changeMap(m, 'edit', mine).then(() => {
    if (m.sending !== mine) return;
    m.sending = null;
    if (m === mapper) drawMapper();
  });
}

function drawMapper() {
  const m = mapper;
  const map = m.step === 'set' ? mapOf(m) : null;
  if (m.step === 'set' && !map) return;
  const also = map && m.news ? midi.maps.filter((o) => o !== map && o.source === map.source && o.number === map.number
    && (o.channel === map.channel || !o.channel || !map.channel)) : [];
  const others = map ? mapsFor(m.what).filter((o) => o !== map) : [];
  const drawn = JSON.stringify([m.step, m.problem, plugged(), state.band?.state === 'in', map && [map.source, map.number, map.channel, map.mode, map.adds],
    also.map(targetText), others.map(sourceText)]);
  const body = $('mapper-body');
  if (drawn !== m.drawn) {
    m.drawn = drawn;
    const held = body.contains(document.activeElement) ? document.activeElement.dataset.does || '-' : '';
    const [said, ...rows] = map ? mapFound(m, map, also, others) : mapWait(m);
    body.replaceChildren(...rows.filter(Boolean));
    text($('mapper-said'), said);
    if (held) (body.querySelector('[data-does="' + held + '"]') || $('mapper')).focus({ preventScroll: true });
  }
  if (m.step === 'wait') {
    const key = state.midi.key;
    text($('mapper-came'), key >= 0 ? 'Let go of ' + noteName(key) + ' to use it' : m.came || 'Nothing yet');
  }
  if (map) m.paint({ ...map, ...m.sending, ...m.more });  // the list may still be the one before the change
  placeMapper();
}

const does = (name, run, strong) => el('button', { className: strong ? 'key strong' : 'key', data: { does: name }, onclick: run }, name);

// What the dialog holds: the words for a screen reader, then the rows
function mapWait(m) {
  const t = targetOf(m.what);
  if (m.step === 'none') {
    const words = state.band?.state === 'in'
      ? 'The keyboard at the main board does not play this one now, and none is plugged in here. Choose this one on the page of the main board, or plug a USB MIDI keyboard in here. Then this window goes on by itself.'
      : 'No keyboard is connected. Plug a USB MIDI keyboard into the board, and this window goes on by itself.';
    return [words, el('p', {}, words), el('div', { className: 'bar' }, does('Close', closeMapper))];
  }
  if (m.step === 'late') {
    const words = m.problem || 'This has ended, and nothing was mapped.';
    return [words, el('p', {}, words), el('div', { className: 'bar' }, does('Close', closeMapper), does('Try again', listen, true))];
  }
  const ask = t?.kind === 'press' ? 'Press a button, pad or key on your keyboard now' : 'Turn a knob or press a button on your keyboard now';
  return [ask, el('p', { className: 'mapper-ask' }, knob(), ask),
    el('p', { className: 'mapper-in' }, el('small', {}, 'Coming in'), el('span', { id: 'mapper-came' })),
    t?.adds && el('p', { className: 'quiet' }, 'Or hold a key and press harder, if your keyboard can.'),
    el('div', { className: 'bar' }, does('Cancel', closeMapper))];
}

function mapFound(m, map, also, others) {
  const from = sourceText(map);
  const now = { ...map };  // moves with the sliders, ahead of the board
  const change = (more) => {
    m.more = { ...m.more, ...more };
    clearTimeout(m.timer);
    m.timer = setTimeout(sendEnds, 250, m);
  };
  const tick = (label, read, write) => {
    const input = el('input', { type: 'checkbox' });
    input.addEventListener('change', () => change(write(input.checked)));
    return { read, input, node: el('label', { className: 'check' }, input, el('span', {}, label)) };
  };
  const press = targetOf(map).kind === 'press';
  const ends = press ? null : endFaders('mapper', now, () => change({ low: now.low, high: now.high }));
  const ticks = press ? [] : [
    map.mode !== 'toggle' && tick('Backwards', (x) => x.reversed, (on) => ({ reversed: on })),
    targetOf(map).kind === 'value' && map.mode === 'knob' && !map.adds
      && tick('Do not jump: wait until the knob reaches the value set now', (x) => !x.jump, (on) => ({ jump: !on })),
  ].filter(Boolean);
  m.paint = (fresh) => {
    Object.assign(now, fresh);
    ends?.show();
    for (const t of ticks) t.input.checked = t.read(now);
  };
  const warning = also.length ? from + ' also moves ' + also.map(targetText).join(' and ') + '. Turn it, and ' + (also.length > 1 ? 'all' : 'both') + ' move.' : '';
  return [from + ' moves this. ' + warning,
    el('p', { className: 'mapper-got' }, el('span', { className: 'tie' }, sourceMark(map)),
      el('span', {}, from + ' moves this', el('small', { className: 'quiet' }, map.channel ? 'Channel ' + map.channel : 'Any channel'))),
    others.length && el('p', { className: 'mapper-more quiet' }, 'So does', ...others.map((o) => el('button', {
      className: 'tie', data: { does: sourceText(o) }, title: 'Change ' + sourceText(o), 'aria-label': 'Change ' + sourceText(o),
      onclick: () => {
        sendEnds(m);
        Object.assign(m, { from: o, news: false, sending: null });
        drawMapper();
      },
    }, sourceMark(o)))),
    warning && el('div', { className: 'mapper-also' }, el('p', {}, warning), el('div', { className: 'bar' },
      does(also.length > 1 ? 'Keep all' : 'Keep both', () => { m.news = false; drawMapper(); }),
      does('Only this one', () => changeMap(m, 'only'), true))),
    ends && el('div', { className: map.adds ? '' : 'halves' }, ...ends.nodes),
    ...ticks.map((t) => t.node),
    el('div', { className: 'bar' },
      does('Remove', () => {
        m.more = null;
        changeMap(m, 'remove');
        closeMapper();
      }),
      plugged() && does('Use another knob', () => { sendEnds(m); listen(); }),
      does('Done', closeMapper, true))];
}

// Beside the control, else below or above it, and always on the screen
function placeMapper() {
  const m = mapper;
  if (!m) return;
  const box = m.find(m);
  // It is gone, or stands for another part or sound by now
  if (!box || !box.getClientRects().length || (box.dataset.map && !sameTarget(mapTarget(box), m.what))) {
    closeMapper();
    return;
  }
  for (const old of $$('.chosen')) if (old !== box) old.classList.remove('chosen');
  box.classList.add('chosen');
  const r = box.getBoundingClientRect();
  const w = $('mapper').offsetWidth;
  const h = $('mapper').offsetHeight;
  const low = Math.max(8, floorOf() - h - 8);
  const y = clamp(r.top - 12, 8, low);
  const spot = [[r.right + 12, y], [r.left - w - 12, y], [r.left, r.bottom + 10], [r.right - w, r.bottom + 10], [r.left, r.top - h - 10], [r.right - w, r.top - h - 10]]
    .find(([left, top]) => left >= 8 && left + w <= innerWidth - 8 && top >= 8 && top <= low) || [clamp(r.left, 8, innerWidth - w - 8), low];
  $('mapper').style.left = spot[0] + 'px';
  $('mapper').style.top = spot[1] + 'px';
}

function buildMapper() {
  $('mapper-x').addEventListener('click', closeMapper);
  $('mapper').addEventListener('keydown', (e) => {  // Tab goes round in it, Escape leaves it
    if (e.key !== 'Tab') return;
    const keys = $$('button, input, select', $('mapper')).filter((k) => usable(k) && k.tabIndex >= 0), at = keys.indexOf(document.activeElement);
    const to = e.shiftKey ? (at <= 0 ? keys.at(-1) : null) : at === keys.length - 1 ? keys[0] : null;
    if (!to) return;
    e.preventDefault();
    to.focus();
  });
  addEventListener('keydown', (e) => { if (e.key === 'Escape' && !$('ask').open) closeMapper(); });
  addEventListener('scroll', placeMapper, { capture: true, passive: true });
  addEventListener('resize', placeMapper);
}
// shared: off

// Knobs, a tab of the panel -----------------------------------------------

// shared: on
const MOVED = 1200;        // how long a row stays lit, in ms
const lastIn = new Map();  // by source: where it stands, 0 to 1, or -1 to 1 for the bend wheel, and since when
let knobsShown = '';
let knobsDue = 0;

const sourceKey = (m) => [m.source, m.number, m.channel].join(' ');

function cameIn(status, a, b) {
  const [source, number, at] = {
    0x80: ['key', a, 0], 0x90: ['key', a, b ? 1 : 0], 0xa0: ['touch', 0, b / 127], 0xb0: ['controller', a, b / 127],
    0xd0: ['touch', 0, a / 127], 0xe0: ['bend', 0, ((a | (b << 7)) - 8192) / 8192],
  }[status & 0xf0] || [];
  if (!source) return;
  for (const channel of [0, (status & 15) + 1]) lastIn.set(sourceKey({ source, number, channel }), { at, when: performance.now() });
  knobsSoon();
  setTimeout(knobsSoon, MOVED + 50);
}
// shared: off

// What a map is set to at this moment, in words and from 0 to 1. The board does not say where
// the wheel or the pedal stands, so those have nothing to show before they move.
function nowOf(m) {
  if (targetOf(m)?.kind === 'press') return ['', 0];
  const [low, high] = rangeOf(m);
  if (!m.adds && targetOf(m).kind === 'value') {
    const at = multi() ? m.part : 0;
    const v = m.target === 'field' ? sound.parts[at].values[m.name] : m.target === 'part' ? sound.setup.on[at] : state.settings[m.target];
    return [mapValue(m, v), (v - low) / (high - low)];
  }
  const seen = lastIn.get(sourceKey(m));
  if (m.adds && !seen?.at) return ['at rest', 0];
  if (!seen) return ['not moved yet', 0];
  if (m.mode === 'toggle') return ['', 0];
  const at = m.mode === 'hold' ? Math.round(seen.at) : seen.at;
  if (m.adds) return [mapValue(m, Math.round(m.high * at) * (m.reversed ? -1 : 1)), Math.abs(at)];
  const v = Math.round(m.low + (m.high - m.low) * (m.reversed ? 1 - at : at));
  return [mapValue(m, v), (v - low) / (high - low)];
}

// Knobs send faster than the screen draws
const knobsSoon = () => { knobsDue = knobsDue || requestAnimationFrame(showKnobs); };

function showKnobs() {
  knobsDue = 0;
  if (tab !== 'knobs' || !$('tab-knobs').getClientRects().length || !midi || !sound || !state || !fields.length) return;
  const on = plugged();
  const key = JSON.stringify([midi.serial, ownKeys(), keysName(), presets.length, multi()]);
  if (key !== knobsShown) {
    knobsShown = key;
    $('knob-from').querySelector('.lamp').classList.toggle('bad', !on);
    text($('knob-from').querySelector('b'), on ? keysName() + (ownKeys() ? '' : ', at the main board') : 'No keyboard connected');
    $('knob-profile').replaceChildren(...midi.profiles.filter((p) => p.here).map((p) => el('option', { value: p.id }, p.name)));
    $('knob-profile').value = activeProfile()?.id;
    const held = $('knob-list').contains(document.activeElement) && document.activeElement.getAttribute('aria-label');
    $('knob-list').replaceChildren(...sortedMaps().map(knobRow));
    if (held) ($$('#knob-list button').find((b) => b.getAttribute('aria-label') === held) || $('tab-key-knobs')).focus();
    $('knob-none').hidden = midi.maps.length > 0;
  }
  for (const row of $('knob-list').children) {
    const m = midi.maps[row.dataset.index];
    const [words, level] = nowOf(m);
    const seen = lastIn.get(sourceKey(m));
    text(row.querySelector('.at'), words);
    row.querySelector('.level i').style.width = clamp(level, 0, 1) * 100 + '%';
    row.classList.toggle('press', !words);
    row.classList.toggle('moved', !!seen && performance.now() - seen.when < MOVED);
  }
}

function knobRow({ m, i }) {
  const name = targetText(m);
  const change = el('button', { className: 'mini', 'aria-label': 'Change ' + sourceText(m) + ', ' + name, title: 'Change' }, knob());
  const there = !!controlOf(m);
  const row = el('li', { data: { index: i, key: sourceKey(m) + ' ' + name } },
    el('button', { className: 'go', disabled: !there, title: there ? 'Show it on the page' : 'It has no control on the page', onclick: () => lightUp(m) },
      el('span', { className: 'tie', title: sourceText(m) }, sourceMark(m)), el('b', {}, name), el('span', { className: 'at' }),
      el('span', { className: 'level' }, el('i'))),
    change,
    el('button', { className: 'mini', 'aria-label': 'Remove ' + sourceText(m) + ', ' + name, title: 'Remove', onclick: () => removeMap(i) }, '\u00d7'));
  change.addEventListener('click', () => openMapper(
    (now) => [...$('knob-list').children].find((r) => r.dataset.key === sourceKey(now.from) + ' ' + name), change,
    { target: m.target, name: m.name, part: m.part, sound: m.sound ?? -1 }, m));
  marks.set(row, change);
  return row;
}

// The control that a map moves, outside the panel, whichever part is on the screen
const controlOf = (m) => $$('[data-map]').find((b) => !b.closest('#browse-box') && sameTarget(m, { ...mapTarget(b), part: m.part }));

async function lightUp(m) {
  if (multi() && targetOf(m).part && part !== m.part) choosePart(m.part);
  const box = controlOf(m);
  const screen = box?.closest('.screen');
  if (screen?.hidden) {
    location.hash = '#' + screen.id.replace('-screen', '');
    await new Promise((r) => addEventListener('hashchange', r, { once: true }));
  }
  if (box) pointAt(box);
}

function pointAt(box) {
  box.closest('details')?.setAttribute('open', '');
  box.scrollIntoView({ block: 'center' });
  box.classList.add('found');
  setTimeout(() => box.classList.remove('found'), 2500);
}

// shared: on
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
// shared: off

function received(source, status, a, b) {
  if (source !== 1 && (status & 0xe0) === 0x80) {
    keyOf.get(a)?.classList.toggle('down', (status & 0x10) !== 0 && b > 0);
  }
  if (source === 1) return;
  cameIn(status, a, b);
  const kind = status & 0xf0;
  if (mapper?.step === 'wait' && kind !== 0x80 && (kind !== 0x90 || b)) {
    mapper.came = kind === 0xb0 && ![1, 7, 64].includes(a) ? 'Knob ' + a + ' at ' + b : describe(status, a, b);
    drawMapper();
  }
  const list = $('monitor');
  list.prepend(el('li', {}, el('span', {}, describe(status, a, b)), el('span', {}, 'Channel ' + ((status & 15) + 1) + (source === 2 ? ', main board' : ''))));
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
  buildMapper();
}

// shared: on
// Wi-Fi, module and firmware --------------------------------------------

let networksShown = '';

// What this page has asked of the Wi-Fi, so that its end is said: a search for 'networks' or 'boards' ...
let lookAsked = null;
async function lookFor(what, path, more) {
  const mine = lookAsked = { what, seen: false };
  if (!await act(path, more) && lookAsked === mine) lookAsked = null;  // and the toast says why
}
function searched(what) {
  if (lookAsked?.what !== what) return false;
  lookAsked.seen = lookAsked.seen || state.wifi.scanning;
  if (!lookAsked.seen || state.wifi.scanning) return false;
  lookAsked = null;
  return true;
}
const sayCount = (n, one) => say((n ? n + ' ' + one + (n === 1 ? '' : 's') : 'No ' + one) + ' found');

// ... and a network to join. typed: with the form, which stays open until it has worked
let joinAsked = null;
async function askJoin(name, typed, more) {
  const mine = joinAsked = { name, typed, seen: false, told: false, until: Infinity };
  if (await act('/api/wifi', more)) mine.until = performance.now() + 5000;
  else if (joinAsked === mine) joinAsked = null;
}

let problemSaid = null;  // what it was when the page was opened is not said
function wifiNews() {
  const w = state.wifi, problem = w.problem || '', setup = location.hash === '#setup';
  const fresh = !!problem && problemSaid !== null && problem !== problemSaid;
  problemSaid = problem;
  if (searched('networks') && !problem) showNetworks().then((list) => { if (list) sayCount(list.length, 'network'); });
  if (!joinAsked) {
    if (fresh && !$('settings-screen').hidden) say(problem, true);
    return;
  }
  const { name, typed } = joinAsked, at = document.activeElement;
  // The focus goes along only if it is still with this
  const here = at === document.body || !at.checkVisibility() || !!at.closest('#join, #setup');
  joinAsked.seen = joinAsked.seen || w.joining;
  if (typed) setOff($('join-go'), w.joining);
  if (w.joining || (!joinAsked.seen && performance.now() < joinAsked.until)) {
    if (!w.joining || joinAsked.told) return;
    joinAsked.told = true;
    if (setup && here) goTo($('setup-title'));  // the setup puts the form away meanwhile
    return say('Joining ' + name + (setup ? '. This takes up to 20 seconds' : ''));
  }
  joinAsked = null;
  if (w.joined && w.network === name && !problem) {  // refused, and the board is back on the one it had
    if (typed) $('join').hidden = true;
    if (typed && here) goTo($(setup ? 'setup-title' : 'wifi-title'));
    return say(US.name + ' has joined ' + name + '. ' + (setup ? $('setup-text').textContent + ' ' + $('setup-address').textContent.replace('\n', ' or ')
      : 'This page is at http://' + w.host + '.local'));
  }
  say(problem || name + ' could not be joined', true);
  if (!typed || !here) return;
  goTo(usable($('join-pass')) ? $('join-pass') : $('join-go'));
  $('join-pass').select();
}

function showWifi() {
  const w = state.wifi;
  const parts = [];
  if (w.joined) parts.push('Connected to ' + w.network + '. This page is at http://' + w.address + ' and http://' + w.host + '.local.');
  else if (w.joining) parts.push('Joining ' + w.network + '.');
  else if (w.resting) parts.push('This instrument is in a band and on the network of its main board' + (w.network ? '. It goes back to ' + w.network + ' when you set it to Solo.' : '.'));
  if (w.hotspot) parts.push('The board\'s own network ' + w.hotspotName + ' is on, without a password, at http://192.168.4.1.');
  text($('wifi-now'), parts.join(' '));
  $('wifi-problem').hidden = !w.problem;
  text($('wifi-problem'), w.problem || '');
  setHidden($('wifi-forget'), !w.network, $('wifi-scan'));
  setOff($('wifi-scan'), w.scanning);
  text($('wifi-scan'), w.scanning ? 'Looking' : 'Look for networks');
  setHidden($('fallback'), w.resting || !(w.hotspot && w.network && !w.joined && !w.joining));
  // waits: only a main board says so
  text($('fallback-text'), 'The board cannot reach ' + w.network + '.' + (w.waits ? ' It does not try again by itself while instruments are in the band, because each try takes the radio away from them for a few seconds. To try now, press the key in' : ''));
  setHidden($('wifi-again'), !w.waits, $('wifi-scan'));
  text($('wifi-again'), 'Try ' + w.network + ' now');
}

// shared: off

// A main board plays this one by radio, next to whoever plays it here
let foundShown = '';
let bandSaid = null;  // where it was with its band. The rest of the words changes with the Wi-Fi, and that is no news

function showBand() {
  const b = state.band;
  const w = state.wifi;
  $('band-more').hidden = !state.settings.band;
  const name = b.name && b.name !== b.network ? b.name + ' (' + b.network + ')' : b.network;
  // It hears a main board only on the channel of its own radio, which the home network decides
  const near = w.joined ? 'A main board on the Wi-Fi ' + w.network + ' can find this instrument and add it to its band. One that is not on that Wi-Fi may not see it.'
    : 'A main board nearby can find this instrument and add it to its band.';
  text($('band-now'), b.removed ? 'This instrument was taken out of the band of ' + name + '. ' + near
    : !state.settings.band ? near
    : !b.network ? 'Choose the main board of your band here, or add this instrument on the page of the main board. Until then it works as in Solo.'
    : b.state === 'in' ? 'In the band of ' + name + (b.forNow ? ', until one of the two is switched off' : '')
      + (w.address ? '. On its network this page is at http://' + w.address + ' and http://' + w.host + '.local.' : '.')
    : b.state === 'waiting' ? 'Waiting to be let in by ' + name + '. Add this instrument on the page of the main board.' + (b.free ? ' Any other main board nearby can add it too.' : '')
    : 'Looking for ' + name + '. You can play here as always.' + (b.free ? ' Until it is back, another main board can add this instrument.' : ''));
  const now = JSON.stringify([!!b.removed, state.settings.band, b.network, b.state]);
  if (bandSaid !== null && now !== bandSaid && !$('settings-screen').hidden) say($('band-now').textContent);
  bandSaid = now;
  if (searched('boards')) sayCount(b.found.length, 'main board');
  const plays = [[b.plays.band, 'the main board'], [b.plays.keyboard, 'the keyboard here'], [b.plays.page, 'this page or another one'],
    [state.player.state === 'playing', 'a tune']].filter((p) => p[0]).map((p) => p[1]);
  text($('band-plays'), plays.length ? 'Playing now: ' + plays.join(', ') + '.' : 'Nobody plays right now.');
  setHidden($('band-forget'), !b.network, $('band-look'));
  setOff($('band-look'), w.scanning);
  text($('band-look'), w.scanning ? 'Looking' : 'Look for main boards');
  const key = JSON.stringify([b.found, b.id]);
  if (key === foundShown) return;
  foundShown = key;
  const rows = b.found.map((n) => el('li', { data: { key: n.id } },
    el('button', { className: 'plain', onclick: () => chooseBand(n) }, n.name),
    el('span', { className: 'quiet' }, n.id.match(/../g).join(':') + ', ' + (n.id === b.id ? 'chosen' : n.signal > -60 ? 'strong' : n.signal > -75 ? 'fair' : 'weak'))));
  drawAgain($('band-found'), () => $('band-found').replaceChildren(...rows), $('band-look'));
}

// The name is only for people: anybody can open a network with it. The board goes by the address.
async function chooseBand({ name, id }) {
  if (id === state.band.id) {
    if (await ask('Start over with ' + name + '?', { message: 'This instrument forgets its place in that band and asks to be let in again.', yes: 'Start over' })) {
      act('/api/band', { do: 'choose', name, id });
    }
    return;
  }
  if (await ask('Join the band of ' + name + '?', { message: 'This instrument moves to that network, and its own network goes off. Connect this device to ' + name
    + ' too. The main board\u2019s page has a link back to this one. If the main board goes away, the network ' + state.wifi.hotspotName + ' comes back.', yes: 'Join' })) {
    act('/api/band', { do: 'choose', name, id });
  }
}

function buildBand() {
  $('band-look').addEventListener('click', () => lookFor('boards', '/api/band', { do: 'look' }));
  $('band-forget').addEventListener('click', async () => {
    if (await ask('Leave the band?', { message: 'This instrument goes back to ' + (state.wifi.network || 'its own network') + '.', yes: 'Leave' })) act('/api/band', { do: 'forget' });
  });
}

// shared: on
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
  if (opening && !location.hash && w.hotspot && !w.resting && (!w.network || (onHotspot && (w.joining || (w.joined && !US.hotspotStays))))) {
    location.replace('#setup');
    showScreen();
  }
  const on = location.hash === '#setup';
  $('setup').hidden = !on;
  setHidden($('setup-leave'), !on);  // the focus goes on to the page
  if (!on) {
    delete document.body.dataset.setup;
    return;
  }
  const step = w.joined ? 'done' : w.joining ? 'joining' : 'choose';
  document.body.dataset.setup = step;
  const home = 'http://' + w.host + '.local';
  text($('setup-title'), { choose: 'Connect ' + US.name + ' to your Wi-Fi', joining: 'Joining ' + w.network, done: US.name + ' is on your Wi-Fi' }[step]);
  text($('setup-text'), {
    choose: (US.looks ? '' : 'Press Look for networks. ') + 'Choose your network and type its password. After that, every device on your Wi-Fi can open this page.',
    joining: 'This takes up to 20 seconds. If this page closes, connect this device to ' + w.network + ' and open ' + home + '.',
    done: w.hotspot ? 'Now connect this device to ' + w.network + ' and open one of these:' : 'Every device on ' + w.network + ' can open this page at:',
  }[step]);
  text($('setup-address'), step === 'done' ? home + '\nhttp://' + w.address : '');
  text($('setup-more'), step === 'done' ? 'Some phones only find the second one.' + (w.hotspot && !US.hotspotStays ? ' The network ' + w.hotspotName + ' goes off in a minute, and this page with it.' : '') : '');
  text($('setup-leave'), step === 'done' ? US.start : 'Go on without Wi-Fi');
}

async function showNetworks() {
  let list;
  try {
    list = (await request('/api/wifi')).networks || [];
  } catch (e) {
    return null;
  }
  if (US.looks && !list.length && !looked && location.hash === '#setup') {
    looked = true;
    act('/api/wifi', { do: 'scan' });
  }
  const key = JSON.stringify(list);
  if (key === networksShown) return list;
  networksShown = key;
  const rows = list.map((n) => el('li', { data: { key: n.name } },
    el('button', { className: 'plain', onclick: () => chooseNetwork(n) }, n.name),
    el('span', { className: 'quiet' }, (n.secure ? '' : 'Open, ') + (n.signal > -60 ? 'strong' : n.signal > -75 ? 'fair' : 'weak'))));
  drawAgain($('networks'), () => $('networks').replaceChildren(...rows), $('wifi-scan'));
  return list;
}

let joining = null;

function chooseNetwork(network) {
  joining = network;
  text($('join-name'), network.name);
  text($('join-for'), ' for ' + network.name);
  $('join-go').setAttribute('aria-label', 'Join ' + network.name);
  setOff($('join-go'), false);
  $('join').hidden = false;
  $('join-pass').value = '';
  $('join-pass').disabled = !network.secure;
  (network.secure ? $('join-pass') : $('join-go')).focus();
}
// shared: off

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
  showFirmware(state.system);
}

// shared: on
// The firmware, in the header and under Settings: its version and the build, such as 0.1.0 1229761.
// A build from a tree with changes that were not committed ends in -dirty
function showFirmware(system) {
  const said = system.version + (system.build ? ' ' + system.build : '');
  text($('version'), said);
  text($('fw-tag'), said);
}

let reloading = 0;

async function installUpdate(file) {
  if (!(await ask('Install ' + file.name + '?', { message: 'The board restarts afterwards. ' + US.keeps, yes: 'Install' }))) return;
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
  $('wifi-scan').addEventListener('click', () => lookFor('networks', '/api/wifi', { do: 'scan' }));
  $('wifi-again').addEventListener('click', () => askJoin(state.wifi.network, false, { do: 'again' }));
  $('wifi-forget').addEventListener('click', async () => {
    if (await ask('Forget ' + state.wifi.network + '?', { message: 'The board goes back to its own network. Connect to that one to reach this page.', yes: 'Forget' })) {
      act('/api/wifi', { do: 'forget' });
    }
  });
  $('join-show').addEventListener('change', () => { $('join-pass').type = $('join-show').checked ? 'text' : 'password'; });
  $('join').addEventListener('submit', (e) => {
    e.preventDefault();
    const password = $('join-pass').value;
    if (joining.secure && password.length < 8) {
      toast('A Wi-Fi password has at least 8 characters', true);
      return;
    }
    askJoin(joining.name, true, { do: 'join', name: joining.name, password });
  });
  $('update').addEventListener('click', () => $('update-file').click());
  $('update-file').addEventListener('change', () => {
    if ($('update-file').files[0]) installUpdate($('update-file').files[0]);
    $('update-file').value = '';
  });
  setInterval(() => { if (!$('settings-screen').hidden) showNetworks(); }, 2000);
  buildAssist();
}
// shared: off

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
  if (open) quietFor(1500);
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
  placeMapper();
  knobsSoon();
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
  buildBand();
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
  buildFilterTab();
  showSound();
  showMaps();
}

start();
