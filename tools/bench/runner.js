/*
 * runner.js
 * Description: runs the bench test sheet: shows one check at a time, measures through the boards' API,
 *              asks what only a person can tell, and sends every answer and value to collector.py
 * Status: complete
 * Required: collector.py, sheet.json (the format is in tools/bench/README.md)
 *
 * Every result also stays in this browser (localStorage) until the collector has it, and Download
 * gives the whole run as a file. Addresses of other networks, network names and the boards' MAC
 * addresses are taken out of what is recorded, so that results can be quoted in a public repo.
 *
 * ?selftest&speed=40 answers every question by itself and runs every timing that much faster.
 * It is for trying the page against the mock servers, never against the boards. ?unittest checks
 * the redaction and rules of the sheet, with the SID's mock as --sid.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const params = new URLSearchParams(location.search);
const UNITTEST = params.has('unittest');
const SELFTEST = params.has('selftest') || UNITTEST;
const SPEED = Math.max(1, Number(params.get('speed')) || 1);
const STORE = SELFTEST ? 'bench.selftest' : 'bench';
const SOURCES = { state: '/api/state', stats: '/api/stats', midi: '/api/midi', sound: '/api/sound' };
const HOTSPOT = /^192\.168\.4\.\d{1,3}$/;
const MOST_SAMPLES = 600;
const MOST_RECORD = 60000;

const $ = (id) => document.getElementById(id);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const problems = [];
addEventListener('error', (e) => problems.push(String(e.message)));
addEventListener('unhandledrejection', (e) => problems.push(String(e.reason)));

function el(tag, props, ...kids) {
  const n = document.createElement(tag);
  Object.assign(n, props || {});
  for (const k of kids) if (k != null && k !== false) n.append(k);
  return n;
}

// What is kept between reloads ------------------------------------------------------------

let sheet = null;
let config = { main: '192.168.4.1', sid: '192.168.4.2', allow: [] };
let run = load() || fresh();
let busy = null;  // the tool that runs now: { stop(), done() }
const latest = { main: { answers: null }, sid: { answers: null } };

function fresh() {
  return { id: new Date().toISOString().replace(/[-:]/g, '').slice(0, 15), check: 0, step: -1, vars: {}, records: [], unsent: [], marks: {}, addresses: {} };
}

function load() {
  try {
    return JSON.parse(localStorage.getItem(STORE));
  } catch (e) {
    return null;
  }
}

function keep() {
  try {
    localStorage.setItem(STORE, JSON.stringify(run));
  } catch (e) {
    // Full: the records the collector already has are the ones to give up
    run.records = run.records.slice(-50);
    try { localStorage.setItem(STORE, JSON.stringify(run)); } catch (e2) { problems.push('localStorage is full'); }
  }
}

// Taking out what must not be quoted -------------------------------------------------------

function alias(mac) {
  const known = run.addresses;
  if (!known[mac]) known[mac] = 'board-' + String.fromCharCode(65 + Object.keys(known).length % 26);
  return known[mac];
}

const SECRET = /^(network|networks|ssid|password|psk)$/i;
// With colons or dashes wherever it stands, also next to "_", letters or digits. Without them a run of
// 12 to 31 hex digits goes as a whole: one of 12 can stand next to other hex digits ("dev1AABBCCDDEEFF"),
// and which 12 of them it is cannot be told. A run of 32 or more, such as a commit hash, stays
const MAC = /(?:[0-9A-F]{2}[:-]){5}[0-9A-F]{2}|(?<![0-9A-F])[0-9A-F]{12,31}(?![0-9A-F])/gi;
// The four characters in names such as quantumsid-12ab.local or QuantumSID-12AB, whatever follows them
// and also after a digit or "_" (SID2-12ab, unit_-12ab). Taking too much is the safe side: Dec-2026 and
// parts of a UUID go too
const SUFFIX = /([0-9A-Za-z_])-[0-9a-f]{4}/gi;

// The key a value at this path is redacted by: a secret anywhere in it (sid.wifi:networks.0.name), else
// its last part (sid.state:wifi.host is host)
function keyOf(path) {
  const parts = String(path || '').split(':').pop().split('.').map((p) => p.replace(/\[.*$/, ''));
  return parts.find((p) => SECRET.test(p)) || parts[parts.length - 1];
}

// MAC addresses and name suffixes out of a text
const scrub = (s) => s.replace(MAC, (m) => alias(m.replace(/[:-]/g, '').toUpperCase())).replace(SUFFIX, '$1-xxxx');

// Every string, whatever its key, loses MAC addresses and name suffixes, and so does every key, as a
// list by MAC would have them there. Network names and passwords go as a whole, also lists and objects
// of them
function redact(v, key) {
  if (v == null || v === '') return v;
  if (SECRET.test(key || '')) return '(redacted)';
  if (Array.isArray(v)) return v.map((x) => redact(x, key));
  if (typeof v === 'object') {
    const o = {};
    for (const k of Object.keys(v)) {
      let name = scrub(k);
      for (let n = 2; name in o; n++) name = scrub(k) + ' (' + n + ')';  // two that are the same once redacted
      o[name] = redact(v[k], k);
    }
    return o;
  }
  if (typeof v !== 'string') return v;
  if (key === 'address' || key === 'addresses') return HOTSPOT.test(v) || /^127\./.test(v) ? v : '(other network)';
  if (key === 'mark') return 'xxxx';
  return scrub(v);
}

// The boards ---------------------------------------------------------------------------------

function address(board) { return board === 'main' ? config.main : config.sid; }

async function api(board, path, options) {
  const started = performance.now();
  try {
    const r = await fetch('/board/' + address(board) + path, Object.assign({ headers: { 'X-Bench': '1' }, cache: 'no-store' }, options || {}));
    const ms = Math.round(performance.now() - started);
    const type = r.headers.get('Content-Type') || '';
    const body = type.includes('json') ? await r.json().catch(() => null) : await r.arrayBuffer();
    const unreachable = r.status === 502 && body && body.unreachable;
    return { ok: r.ok, status: r.status, body, ms, answers: !unreachable };
  } catch (e) {
    return { ok: false, status: 0, body: null, ms: Math.round(performance.now() - started), answers: false, error: String(e) };
  }
}

async function post(board, path, body) {
  const r = await api(board, path, { method: 'POST', headers: { 'X-Bench': '1', 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  return { status: r.status, answer: r.body instanceof ArrayBuffer ? null : r.body, ms: r.ms };
}

// "sid.state:band.units[kind=sid].tune.phase" -> board, source, path
function parsePath(full) {
  const [where, path = ''] = full.split(':');
  const [board, source] = where.split('.');
  return { board, source, path };
}

function dig(value, path) {
  if (!path) return value;
  for (const part of path.split('.')) {
    if (value == null) return undefined;
    const m = /^([^[]*)\[(\w+)=([^\]]*)\]$/.exec(part);
    if (m) {
      const list = m[1] ? value[m[1]] : value;
      value = Array.isArray(list) ? list.find((x) => x && String(x[m[2]]) === m[3]) : undefined;
    } else if (part === 'length' && Array.isArray(value)) {
      value = value.length;
    } else {
      value = value[part];
    }
  }
  return value;
}

// Asks every source once, side by side. Notes who answered.
async function poll(sources) {
  const list = [...new Set(sources)];
  const answers = await Promise.all(list.map((s) => {
    const { board, source } = parsePath(s);
    return api(board, SOURCES[source] || '/api/' + source);
  }));
  const out = { values: {}, answers: {}, ms: {} };
  list.forEach((s, i) => {
    const r = answers[i];
    const board = parsePath(s).board;
    out.values[s] = r.ok ? r.body : null;
    out.ms[s] = r.ms;
    out.answers[board] = (out.answers[board] || false) || r.answers;
  });
  for (const board of Object.keys(out.answers)) {
    const state = out.values[board + '.state'];
    latest[board] = Object.assign({}, latest[board], { answers: out.answers[board], at: Date.now() });
    if (state && state.system) Object.assign(latest[board], { version: state.system.version, uptime: state.system.uptime });
  }
  learn(out.values);
  showBoards();
  return out;
}

function read(polled, full) {
  const { board, source, path } = parsePath(full);
  if (!source) return polled.answers[board];
  const v = polled.values[board + '.' + source];
  return v == null ? undefined : dig(v, path);
}

// What the page finds out by itself: where the SID is, and its names
function learn(values) {
  const main = values['main.state'];
  const sid = main && dig(main, 'band.units[kind=sid]');
  if (sid) {
    run.vars.sidName = sid.name;
    // Only a board on the main board's network is followed, never a mock server
    if (HOTSPOT.test(sid.address || '') && HOTSPOT.test(config.sid) && sid.address !== config.sid) config.sid = sid.address;
  }
  const own = values['sid.state'];
  if (own && own.wifi && own.wifi.host) run.vars.sidHost = own.wifi.host;
}

function boardsNow() {
  const one = (b) => ({ answers: latest[b].answers, version: latest[b].version || null, uptime: latest[b].uptime == null ? null : latest[b].uptime });
  return { main: one('main'), sid: one('sid') };
}

function showBoards() {
  const one = (name, b) => {
    const l = latest[b];
    const span = el('span', { className: l.answers === false ? 'off' : '' });
    const up = l.uptime == null ? '' : ', up ' + clock(l.uptime);
    span.append(name + ' ' + address(b) + ': ', el('b', {}, l.answers == null ? 'not asked yet' : l.answers ? (l.version || '?') + up : 'does not answer'));
    return span;
  };
  $('boards').replaceChildren(one('Main', 'main'), '   ', one('SID', 'sid'));
}

function clock(s) {
  s = Math.round(s);
  return (s >= 3600 ? Math.floor(s / 3600) + ' h ' : '') + Math.floor(s % 3600 / 60) + ' min ' + (s % 60) + ' s';
}

// Results ----------------------------------------------------------------------------------------

function check() { return sheet.checks[run.check]; }

function record(kind, extra) {
  const c = check();
  const r = Object.assign({ v: 1, run: run.id, sheet: sheet.name, check: c ? c.id : null, tests: c ? c.tests : null, step: run.step, kind,
    t: new Date().toISOString(), at: Date.now(), boards: boardsNow() }, extra);
  if (SELFTEST) r.selftest = true;
  let text = JSON.stringify(r);
  if (text.length > MOST_RECORD && r.samples) {
    r.samples = 'left out, the record was too large';
    text = JSON.stringify(r);
  }
  run.records.push(r);
  run.unsent.push(r);
  keep();
  flush();
  return r;
}

let flushing = false;
async function flush() {
  if (flushing) return;
  flushing = true;
  while (run.unsent.length) {
    try {
      const r = await fetch('/result', { method: 'POST', headers: { 'X-Bench': '1', 'Content-Type': 'application/json' }, body: JSON.stringify(run.unsent[0]) });
      if (!r.ok) throw new Error('collector said ' + r.status);
      const a = await r.json();
      run.saved = a.saved;
      run.unsent.shift();
      keep();
    } catch (e) {
      run.collectorDown = true;
      showSaving();
      flushing = false;
      setTimeout(flush, 5000);
      return;
    }
  }
  run.collectorDown = false;
  flushing = false;
  showSaving();
}

function showSaving() {
  const waiting = run.unsent.length;
  $('saving').replaceChildren(
    'Results: ', el('b', {}, String(run.records.length)), ' this run',
    waiting ? el('span', { className: 'off' }, ', ' + waiting + ' not with the collector yet' + (run.collectorDown ? ' (is it running?)' : '')) : ', all with the collector',
    config.out ? ' in ' + config.out : '');
  $('runid').textContent = 'Run ' + run.id;
}

function download() {
  const text = run.records.map((r) => JSON.stringify(r)).join('\n') + '\n';
  const a = el('a', { href: URL.createObjectURL(new Blob([text], { type: 'application/x-ndjson' })), download: 'bench-' + run.id + '.jsonl' });
  document.body.append(a);
  a.click();
  a.remove();
}

// Text with {names} filled in from what the page knows
function fill(text) {
  return String(text || '').replace(/\{([\w.]+)\}/g, (_, k) => (run.vars[k] == null || run.vars[k] === '' ? '(not known)' : String(run.vars[k])));
}

// Tools that measure -------------------------------------------------------------------------------

function trim(source, v) {
  if (!v || v instanceof ArrayBuffer) return v;
  if (source === 'sid.sound') {
    return { setup: v.setup && v.setup.mode, parts: (v.parts || []).map((p) => ({ preset: p.preset, edited: p.edited, name: p.values && p.values.name })) };
  }
  if (source.endsWith('.midi')) {
    return { serial: v.serial, profiles: (v.profiles || []).map((p) => ({ name: p.name, active: p.active, here: p.here })),
      maps: (v.maps || []).map((m) => ({ source: m.source, number: m.number, channel: m.channel, target: m.target, part: m.part, unit: m.unit, name: m.name, mode: m.mode, standard: m.standard })) };
  }
  return v;
}

// What a snapshot remembered, as it may be recorded: each by the key of the path it came from, since
// sidHost says nothing about what it holds
function rememberedOf(wanted, vars) {
  const out = {};
  for (const [name, path] of Object.entries(wanted || {})) out[name] = redact(vars[name], keyOf(path));
  return out;
}

function remember(polled, wanted) {
  for (const [name, path] of Object.entries(wanted || {})) run.vars[name] = read(polled, path);
}

const tools = {
  async snapshot(d, ui) {
    const polled = await poll(d.take);
    remember(polled, d.remember);
    const values = {};
    for (const s of d.take) values[s] = redact(trim(s, polled.values[s]));
    const lines = Object.keys(polled.answers).map((b) => b + (polled.answers[b] ? ' answered' : ' did not answer'));
    const remembered = rememberedOf(d.remember, run.vars);
    for (const name of Object.keys(remembered)) lines.push(name + ': ' + JSON.stringify(remembered[name]));
    ui.live(lines.join('\n'));
    return { values, remembered };
  },

  async watch(d, ui) {
    const fields = d.fields || [];
    const series = d.series || {};
    const untilPaths = conditions(d.until).map((c) => c.path || c.board);
    const sources = [...fields, ...Object.values(series), ...untilPaths].map((p) => {
      const { board, source } = parsePath(p);
      return board + '.' + (source || 'state');
    });
    const t0 = Date.now();
    const last = {};
    const changes = [];
    const samples = {};
    for (const name of Object.keys(series)) samples[name] = [];
    const out = { started: new Date(t0).toISOString() };
    if (d.snap) out.before = await tools.snapshot({ take: d.snap }, { live() {} }).then((x) => x.values);
    if (d.start && d.start.post) out.startAnswer = await post(d.start.post.board, d.start.post.path, d.start.post.body);
    const firsts = {};
    let ended = 'done';
    const every = Math.max(100, (d.every || 1000) / SPEED);
    const limit = (d.seconds || d.max || 0) * 1000 / SPEED;
    // A board that did not answer is asked only every 4th time, since each try can wait 4 s and
    // would hold up the other board's changes
    const down = {};
    for (let round = 0; ; round++) {
      const asked = Date.now();
      const polled = await poll(sources.filter((src) => !down[src.split('.')[0]] || round % 4 === 0));
      for (const src of sources) {
        const board = src.split('.')[0];
        if (!(src in polled.values)) polled.values[src] = null;
        if (!(board in polled.answers)) polled.answers[board] = false;
        down[board] = !polled.answers[board];
      }
      // The time a request was sent: a board that does not answer keeps it waiting up to 4 s
      const now = asked - t0;
      const watched = [...fields, ...[...new Set(sources.map((s) => s.split('.')[0]))]];
      for (const f of watched) {
        const v = redact(read(polled, f), keyOf(f));
        if (JSON.stringify(v) !== JSON.stringify(last[f]) && changes.length < 500) {
          changes.push([now, f, v === undefined ? null : v]);
          last[f] = v;
        }
      }
      for (const [name, path] of Object.entries(series)) {
        const v = read(polled, path);
        if (typeof v === 'number') samples[name].push([now, v]);
      }
      for (const c of conditions(d.until)) if (c.path && !(c.path in firsts)) firsts[c.path] = read(polled, c.path);
      const shown = watched.map((f) => f + ' = ' + JSON.stringify(last[f])).concat(
        Object.keys(series).map((n) => n + ' = ' + (samples[n].length ? samples[n][samples[n].length - 1][1] : '-')));
      ui.live('Running ' + Math.round(now / 1000) + ' s' + (d.seconds ? ' of ' + Math.round(d.seconds / SPEED) : '') + '\n' + shown.join('\n'));
      if (d.until && met(d.until, polled, firsts)) { ended = 'until'; break; }
      if (limit && Date.now() - t0 >= limit) { ended = d.seconds ? 'time' : 'max'; break; }
      if (ui.stopped()) { ended = ui.stopped(); break; }
      if (SELFTEST && !d.seconds && !d.until && now > 1500) break;
      await sleep(Math.max(0, every - (Date.now() - asked)));
    }
    if (d.end && d.end.post) out.endAnswer = await post(d.end.post.board, d.end.post.path, d.end.post.body);
    if (d.snap) out.after = await tools.snapshot({ take: d.snap }, { live() {} }).then((x) => x.values);
    out.ended = ended;
    out.seconds = Math.round((Date.now() - t0) / 100) / 10;
    out.changes = changes;
    out.summary = summarize(samples, d.summary || {});
    for (const [k, v] of Object.entries(out.summary)) run.vars[check().id + '.' + k] = v;
    for (const [mine, other] of Object.entries(d.ratio || {})) {
      const a = out.summary[mine];
      const b = run.vars[other];
      out.summary[mine + ' / ' + other] = typeof a === 'number' && typeof b === 'number' && b ? round(a / b, 3) : null;
    }
    for (const [k, v] of Object.entries(series)) out[k + ' from'] = v;
    out.samples = thin(samples);
    const lines = ['Ended: ' + (ended === 'until' ? 'what it waited for happened' : ended === 'time' ? 'time is up' : ended === 'max' ? 'waited the longest it waits' : ended)
      + ' after ' + out.seconds + ' s'];
    for (const [k, v] of Object.entries(out.summary)) lines.push(k + ': ' + v);
    if (changes.length) lines.push('Changes seen:', ...changes.slice(-12).map(([t, f, v]) => '  ' + (t / 1000).toFixed(1) + ' s  ' + f + ' = ' + JSON.stringify(v)));
    ui.live(lines.join('\n'));
    return out;
  },

  async expect(d, ui) {
    const items = d.items || [];
    const polled = await poll(items.map((i) => { const p = parsePath(i.path); return p.board + '.' + (p.source || 'state'); }));
    const results = items.map((i) => {
      const now = read(polled, i.path);
      const want = typeof i.equals === 'string' ? fill(i.equals) : i.equals;
      return { label: i.label, now: redact(now, keyOf(i.path)), want: redact(want, keyOf(i.path)), same: String(now) === String(want) };
    });
    ui.live(results.map((r) => (r.same ? 'as before: ' : 'NOT as before: ') + r.label + ' is ' + JSON.stringify(r.now) + (r.same ? '' : ', was ' + JSON.stringify(r.want))).join('\n'));
    return { items: results, all: results.every((r) => r.same) };
  },

  async resolve(d, ui) {
    const name = fill(d.name);
    const started = performance.now();
    let found;
    try {
      found = await (await fetch('/resolve?name=' + encodeURIComponent(name), { headers: { 'X-Bench': '1' } })).json();
    } catch (e) {
      found = { error: String(e) };
    }
    found.pageMs = Math.round(performance.now() - started);
    ui.live(name + ': ' + (found.addresses && found.addresses.length ? found.addresses.join(', ') : 'not found') + (found.error ? ' (' + found.error + ')' : '') + ', ' + found.ms + ' ms');
    return Object.assign(redact(found), { name: redact(name, 'host') });
  },

  async wait(d, ui) {
    const end = Date.now() + d.seconds * 1000 / SPEED;
    while (Date.now() < end && !ui.stopped()) {
      ui.live('Wait ' + Math.ceil((end - Date.now()) / 1000) + ' s');
      await sleep(Math.min(250, end - Date.now()));
    }
    ui.live('Waited ' + d.seconds + ' s');
    return { seconds: d.seconds };
  },

  async post(d, ui) {
    const answer = await post(d.board, d.path, d.body);
    ui.live(d.path + ' ' + JSON.stringify(d.body) + ': ' + answer.status + ' ' + JSON.stringify(answer.answer));
    return answer;
  },

  async song(d, ui) {
    const r = await api('main', '/api/song.mid?date=' + Math.floor(Date.now() / 1000));
    const out = { status: r.status, ms: r.ms };
    if (r.ok && r.body instanceof ArrayBuffer) {
      const b = new DataView(r.body);
      const tag = (at) => String.fromCharCode(b.getUint8(at), b.getUint8(at + 1), b.getUint8(at + 2), b.getUint8(at + 3));
      out.bytes = b.byteLength;
      out.header = b.byteLength >= 14 && tag(0) === 'MThd' && b.getUint32(4) === 6;
      if (out.header) {
        out.format = b.getUint16(8);
        out.tracksSaid = b.getUint16(10);
        out.division = b.getUint16(12);
        // MTrk chunks, and chunks of other names such as the band's own, which players skip
        let at = 14;
        out.tracks = 0;
        out.otherChunks = [];
        while (at + 8 <= b.byteLength) {
          if (tag(at) === 'MTrk') out.tracks++;
          else out.otherChunks.push(tag(at).replace(/[^ -~]/g, '?'));
          at += 8 + b.getUint32(at + 4);
        }
        out.endsRight = at === b.byteLength;
      }
    } else {
      out.answer = r.body instanceof ArrayBuffer ? null : r.body;
    }
    ui.live(out.header ? 'song.mid: ' + out.bytes + ' bytes, format ' + out.format + ', ' + out.tracks + ' tracks'
      + (out.otherChunks.length ? ', other chunks ' + out.otherChunks.join(' ') : '') + (out.endsRight ? '' : ', the last chunk runs past the end')
      : 'No MIDI file: ' + out.status + ' ' + JSON.stringify(out.answer));
    return out;
  },
};

function pick(o, keys) {
  const out = {};
  for (const k of keys) out[k] = o[k];
  return out;
}

function conditions(u) {
  if (!u) return [];
  return u.all ? u.all : [u];
}

function met(u, polled, firsts) {
  return conditions(u).every((c) => {
    const v = c.path ? read(polled, c.path) : polled.answers[c.board];
    if ('answers' in c) return polled.answers[c.board] === c.answers;
    if ('is' in c) return v === c.is;
    if ('not' in c) return v !== c.not;
    if ('in' in c) return c.in.includes(v);
    if (c.rises) return typeof v === 'number' && typeof firsts[c.path] === 'number' && v > firsts[c.path];
    if (c.gone) return v === undefined;
    return false;
  });
}

function round(v, digits) {
  const f = 10 ** digits;
  return Math.round(v * f) / f;
}

function summarize(samples, wanted) {
  const out = {};
  for (const [name, fns] of Object.entries(wanted)) {
    const s = samples[name] || [];
    const vals = s.map((x) => x[1]);
    for (const fn of fns) {
      let v = null;
      if (vals.length) {
        if (fn === 'avg') v = round(vals.reduce((a, b) => a + b, 0) / vals.length, 1);
        if (fn === 'max') v = Math.max(...vals);
        if (fn === 'min') v = Math.min(...vals);
        if (fn === 'first') v = vals[0];
        if (fn === 'last') v = vals[vals.length - 1];
        if (fn === 'delta') v = vals[vals.length - 1] - vals[0];
        if (fn === 'count') v = vals.length;
        if (fn === 'rate') {
          // How fast a position in ms runs against this PC's clock. Pairs where it jumped back
          // (the tune started again) or ahead (a pause ended) are left out.
          let moved = 0;
          let took = 0;
          for (let i = 1; i < s.length; i++) {
            const dv = s[i][1] - s[i - 1][1];
            const dt = s[i][0] - s[i - 1][0];
            if (dv >= 0 && dt > 0 && dv < 3 * dt) { moved += dv; took += dt; }
          }
          v = took ? round(moved / took, 4) : null;
          out[name + '.rateOverS'] = round(took / 1000, 1);
        }
      }
      out[name + '.' + fn] = v;
    }
  }
  return out;
}

function thin(samples) {
  const out = {};
  for (const [k, s] of Object.entries(samples)) {
    let list = s;
    while (list.length > MOST_SAMPLES) list = list.filter((_, i) => i % 2 === 0);
    out[k] = list;
  }
  return out;
}

// The page ------------------------------------------------------------------------------------------

function mark(c) {
  const m = run.marks[c.id];
  return m === 'done' ? 'done' : m === 'skipped' ? 'skipped' : m === 'begun' ? 'begun' : '';
}

function showPick() {
  $('pick').replaceChildren(...sheet.checks.map((c, i) => el('option', { value: i, selected: i === run.check },
    (i + 1) + '. ' + c.title + (c.optional ? ' (optional)' : '') + (mark(c) ? '  [' + mark(c) + ']' : ''))),
  el('option', { value: sheet.checks.length, selected: run.check >= sheet.checks.length }, 'The end'));
}

function go(checkIndex, step) {
  stopTool('left the step');
  run.check = checkIndex;
  run.step = step;
  keep();
  render();
}

function next() {
  const c = check();
  if (run.step + 1 < c.steps.length) return go(run.check, run.step + 1);
  run.marks[c.id] = 'done';
  record('check-done', {});
  go(run.check + 1, -1);
}

function render() {
  showPick();
  showSaving();
  const c = check();
  const box = $('check');
  if (!c) {
    const open = sheet.checks.filter((x) => !run.marks[x.id]);
    box.replaceChildren(el('h2', {}, 'That was the last check'),
      el('p', {}, open.length ? 'Not answered yet: ' + open.map((x) => x.title).join(', ') + '. Pick one above to go back.' : 'Every check has an answer.'),
      el('p', {}, run.unsent.length ? 'Some results did not reach the collector. Press Download and keep the file.' : 'All results are with the collector. You can close this page.'));
    if (SELFTEST) finishSelftest();
    return;
  }
  const head = [el('h2', {}, (run.check + 1) + '. ' + c.title),
    el('div', { className: 'meta' }, 'Tests ' + c.tests + (c.optional ? '. Optional' : '') + (c.minutes ? '. About ' + c.minutes + ' min' : '') + '.')];
  if (run.step < 0) {
    box.replaceChildren(...[...head,
      c.why ? el('p', { className: 'say' }, fill(c.why)) : null,
      c.changes ? el('div', { className: 'box warn' }, fill(c.changes)) : null,
      c.restarts ? el('div', { className: 'box restart' }, fill(c.restarts)) : null,
      el('div', { className: 'buttons' },
        el('button', { className: 'main', onclick: () => { run.marks[c.id] = 'begun'; record('check-begun', { title: c.title }); go(run.check, 0); } }, 'Begin this check'),
        el('button', { onclick: () => skipCheck(c) }, c.optional ? 'Leave this one out' : 'Skip this check'))].filter(Boolean));
    if (SELFTEST) selftestClick('.main');
    return;
  }
  const s = c.steps[run.step];
  const live = el('div', { className: 'live' });
  const toolButtons = el('div', { className: 'buttons' });
  const askBox = el('div');
  const note = el('textarea', { placeholder: 'Note, if anything is worth saying (optional)' });
  const parts = [...head, el('div', { className: 'step' }, 'Step ' + (run.step + 1) + ' of ' + c.steps.length)];
  if (s.say) parts.push(el('p', { className: 'say' }, fill(s.say)));
  if (s.do) parts.push(toolButtons, el('div', { className: 'box' }, live));
  parts.push(askBox, note, el('div', { className: 'buttons' },
    el('button', { onclick: () => { if (note.value.trim()) { record('note', { note: note.value.trim() }); note.value = ''; flash(note); } } }, 'Save note'),
    el('button', { className: 'quiet', onclick: () => { stopTool('skipped'); record('step-skipped', { say: s.say || null, question: s.ask || null, note: note.value.trim() || null }); next(); } }, 'Skip step'),
    el('button', { className: 'quiet', onclick: () => go(run.check, run.step - 1) }, 'Back'),
    el('button', { className: 'quiet', onclick: () => { stopTool('skipped'); skipCheck(c); } }, 'Skip the rest of this check')));
  box.replaceChildren(...parts);

  const answer = (value) => {
    record('answer', { question: s.ask || null, answer: value, note: note.value.trim() || null });
    next();
  };
  const showAsk = () => {
    if (!s.ask) {
      askBox.replaceChildren(el('div', { className: 'buttons' }, el('button', { className: 'main', onclick: () => { if (note.value.trim()) record('note', { note: note.value.trim() }); next(); } }, 'Next')));
      return;
    }
    const q = el('div', { className: 'ask' }, fill(s.ask));
    let row;
    if (s.answer === 'choice') {
      row = el('div', { className: 'buttons' }, ...s.options.map((o) => el('button', { onclick: () => answer(o) }, o)));
    } else if (s.answer === 'text' || s.answer === 'number') {
      const input = el('input', { type: s.answer === 'number' ? 'number' : 'text', placeholder: s.unit || '' });
      row = el('div', { className: 'buttons' }, input, s.unit ? el('span', {}, s.unit) : null,
        el('button', { className: 'main', onclick: () => answer(s.answer === 'number' ? Number(input.value) : input.value) }, 'Save'));
    } else {
      row = el('div', { className: 'buttons' }, el('button', { className: 'yes', onclick: () => answer('yes') }, 'Yes'), el('button', { className: 'no', onclick: () => answer('no') }, 'No'));
    }
    askBox.replaceChildren(q, row);
  };

  if (s.do) {
    const startLabel = s.do.label || 'Start';
    const start = el('button', { className: 'main' }, startLabel);
    const done = el('button', { hidden: true }, s.do.doneLabel || 'Done');
    const stop = el('button', { className: 'quiet', hidden: true }, 'Stop');
    toolButtons.replaceChildren(start, done, stop);
    live.textContent = s.do.run === 'watch' && !s.do.seconds && !s.do.until ? 'Press ' + startLabel + ', then Done when you are through.' : 'Press ' + startLabel + '.';
    start.onclick = () => runTool(s, live, start, done, stop, showAsk);
    if (s.ask) askBox.replaceChildren(el('div', { className: 'meta' }, 'The question comes once the measurement is over, or press Skip step.'));
    if (SELFTEST) setTimeout(() => start.click(), 50);
  } else {
    showAsk();
    if (SELFTEST) selftestAnswer(s);
  }
}

function flash(node) {
  node.placeholder = 'Saved';
  setTimeout(() => { node.placeholder = 'Note, if anything is worth saying (optional)'; }, 1500);
}

function skipCheck(c) {
  run.marks[c.id] = 'skipped';
  record('check-skipped', { title: c.title });
  go(run.check + 1, -1);
}

function stopTool(why) {
  if (busy) busy.stop(why);
}

async function runTool(s, live, start, done, stop, showAsk) {
  if (busy) return;
  let stopped = null;
  const mine = { stop: (why) => { stopped = why || 'stopped'; } };
  busy = mine;
  start.disabled = true;
  const open = s.do.run === 'watch' && !s.do.seconds;
  done.hidden = !open;
  stop.hidden = false;
  done.onclick = () => { stopped = 'done'; };
  stop.onclick = () => { stopped = 'stopped'; };
  const ui = { live: (t) => { live.textContent = t; }, stopped: () => stopped };
  const startedStep = run.step;
  const startedCheck = run.check;
  let out;
  try {
    out = await tools[s.do.run](Object.assign({}, s.do), ui);
  } catch (e) {
    out = { error: String(e && e.stack || e) };
    live.textContent = 'This went wrong: ' + e;
  }
  if (busy === mine) busy = null;
  if (run.step !== startedStep || run.check !== startedCheck) return;  // left meanwhile, the record is not wanted
  done.hidden = stop.hidden = true;
  start.disabled = false;
  start.textContent = 'Again';
  // Again over the whole, so that what a tool did not redact itself (a board's answer to a POST) is too
  record('measure', { tool: s.do.run, say: s.say || null, values: redact(out) });
  showAsk();
  if (SELFTEST) selftestAnswer(s);
}

// Self test against the mock servers -----------------------------------------------------------------

function selftestClick(selector) {
  setTimeout(() => { const b = document.querySelector('#check ' + selector); if (b) b.click(); }, 50);
}

function selftestAnswer(s) {
  setTimeout(() => {
    const buttons = [...document.querySelectorAll('#check .buttons button')];
    if (!s.ask) return buttons.find((b) => b.textContent === 'Next').click();
    if (s.answer === 'text' || s.answer === 'number') {
      const input = document.querySelector('#check input');
      input.value = s.answer === 'number' ? '1' : 'selftest';
      return buttons.find((b) => b.textContent === 'Save').click();
    }
    const first = s.answer === 'choice' ? s.options[0] : 'Yes';
    buttons.find((b) => b.textContent === first).click();
  }, 50);
}

async function finishSelftest() {
  if (finishSelftest.once) return;
  finishSelftest.once = true;
  while (run.unsent.length) await sleep(200);
  const kinds = {};
  for (const r of run.records) kinds[r.kind] = (kinds[r.kind] || 0) + 1;
  const report = { checks: sheet.checks.length, done: Object.values(run.marks).filter((m) => m === 'done').length, kinds, problems, saved: run.saved };
  await fetch('/result', { method: 'POST', headers: { 'X-Bench': '1', 'Content-Type': 'application/json' }, body: JSON.stringify({ v: 1, run: run.id, kind: 'selftest-done', selftest: true, report }) });
  $('selftest').hidden = false;
  $('selftest').textContent = 'SELFTEST ' + JSON.stringify(report);
}

// ?unittest: what must never be recorded, and rules of the sheet. Needs the SID's mock as --sid.
async function unittest() {
  const failed = [];
  const leaks = (what, value, secrets) => {
    let text;
    try { text = JSON.stringify(typeof value === 'function' ? value() : value); } catch (e) { failed.push(what + ': ' + e); return; }
    for (const s of secrets) if (text.toLowerCase().includes(s.toLowerCase())) failed.push(what + ' keeps ' + s + ': ' + text.slice(0, 300));
  };
  const same = (what, value) => {
    const got = JSON.stringify(redact(value));  // keys included
    if (got !== JSON.stringify(value)) failed.push(what + ' changed: ' + got);
  };
  leaks('remembered sidHost and sidName', () => rememberedOf({ sidHost: 'sid.state:wifi.host', sidName: 'main.state:band.units[kind=sid].name' },
    { sidHost: 'quantumsid-12ab.local', sidName: 'SID-12ab' }), ['12ab']);
  leaks('networks under any key', () => redact({ wifi: { networks: [{ name: 'Neighbour net', signal: -60 }] }, scan: { networks: ['Cafe net'] } }), ['Neighbour', 'Cafe']);
  leaks('a name suffix in any string', () => redact({ note: 'joined QuantumSID-4C7A now', other: 'quantumsid-9f0e.local' }), ['4C7A', '9f0e']);
  leaks('a MAC in any string', () => redact({ x: 'AA:BB:CC:DD:EE:FF', y: 'peer A0B0C0000001 seen', z: 'aa-bb-cc-dd-ee-0f' }), ['AA:BB', 'A0B0C0000001', 'aa-bb']);
  leaks('a MAC next to _, letters or digits', () => redact({ a: 'mac_AA:BB:CC:DD:EE:01', b: 'peerAA:BB:CC:DD:EE:02x', c: '1AA-BB-CC-DD-EE-03_', d: 'mac_A0B0C0000004_', e: 'peerA0B0C0000005seen', f: 'id=A0B0C0000006z' }),
    ['EE:01', 'EE:02', 'EE-03', '0000004', '0000005', '0000006']);
  leaks('a bare MAC next to more hex digits', () => redact({ a: 'dev1AABBCCDDEEFF', b: 'AABBCCDDEE10f', c: 'x0A0B0C0D0E0F1' }), ['BBCCDDEEFF', 'CCDDEE10', '0B0C0D0E0F']);
  leaks('a MAC or a name suffix as a key', () => redact({ AABBCCDDEE20: { rssi: -50 }, 'aa:bb:cc:dd:ee:21': 1, 'QuantumSID-4C7B': 2, 'QuantumSID-1A2C': 3 }), ['EE20', 'ee:21', '4C7B', '1A2C']);
  same('keys that are no MAC', { sid: { state: 1 }, 'main.state': { band: 2 }, version: '0.1.0 81975e3c0ffee1234567890abcdef1234567890' });
  leaks('a name suffix next to _, letters or digits', () => redact({ a: 'QuantumSID-4C7A_band', b: 'quantumsid-9f0exyz', c: 'SID2-71b3', d: 'x_QuantumSID-5d2e9' }), ['4C7A', '9f0e', '71b3', '5d2e']);
  same('a commit hash is no MAC', { v: '0.1.0 81975e3c0ffee1234567890abcdef1234567890' });
  leaks('a watched field inside networks', () => redact('Example network', keyOf('sid.wifi:networks.0.name')), ['Example']);
  same('values that are no secret', { t: '2026-12-21T10:00:00.000Z', version: '0.1.0 edb2482', tune: 'Harbour Lights', address: '192.168.4.2', n: 12 });
  const shot = await tools.snapshot({ take: ['sid.state', 'sid.wifi'], remember: { sidHost: 'sid.state:wifi.host', home: 'sid.state:wifi.network', near: 'sid.wifi:networks' } }, { live() {} });
  if (!shot.values['sid.wifi']) failed.push('the SID mock did not answer /api/wifi');
  leaks('a snapshot of the SID mock', shot, ['Example network', 'Neighbour', 'Upstairs', '4C7A', '192.168.1.50']);
  // What the collector refuses: a "do" that is no string, and a board, path or name that ends in a newline,
  // which a "$" let through. Before, the first dropped the connection and the others reached urllib
  const asked = async (what, url, options, want) => {
    let status = 0;
    try { status = (await fetch(url, Object.assign({ headers: { 'X-Bench': '1' }, cache: 'no-store' }, options || {}))).status; } catch (e) { status = String(e); }
    if (status !== want) failed.push(what + ': got ' + status + ', not ' + want);
  };
  const json = (body) => ({ method: 'POST', headers: { 'X-Bench': '1', 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  await asked('a "do" that is a list', '/board/' + config.sid + '/api/player', json({ do: ['demo'] }), 403);
  await asked('a "do" that is an object', '/board/' + config.sid + '/api/player', json({ do: { demo: 1 } }), 403);
  await asked('a board that ends in a newline', '/board/192.168.4.2%0A/api/state', null, 403);
  await asked('a path that ends in a newline', '/board/' + config.sid + '/api/state%0A', null, 403);
  await asked('a .local name that ends in a newline', '/resolve?name=quantumsid-12ab.local%0A', null, 400);
  // A check that plays the demo stops a tune that plays, so it has to say so before it starts
  const posts = (d) => [d && d.post, d && d.start && d.start.post, d && d.end && d.end.post, d && d.run === 'post' ? d : null].filter(Boolean);
  for (const c of sheet.checks) {
    const demo = c.steps.some((s) => posts(s.do).some((p) => p.body && p.body.do === 'demo'));
    if (demo && !/tune that plays now stops/i.test(c.changes || '')) failed.push('check ' + c.id + ' plays the demo but its changes do not say that a playing tune stops');
  }
  // The rules of a sheet have to find each of these, or they would pass a sheet that cannot run
  const bad = { name: 'bad', checks: [
    { id: 'a', title: 'A', tests: 't', why: 'w', restarts: 'r', steps: [{ do: { run: 'dance' } }, { do: { run: 'snapshot', take: ['mian.state'] } }] },
    { id: 'a', title: 'B', tests: 't', why: 'w', steps: [{ say: 'Is {nope} there?', ask: 'q', answer: 'choice' }, { answer: 'text' },
      { do: { run: 'watch', series: { x: 'sid.state:x' }, summary: { y: ['avg'], x: ['mean'] }, until: { path: 'sid.state:x' } } },
      { do: { run: 'post', board: 'sid', path: '/api/player', body: { do: 'reset' } } },
      { do: { run: 'snapshot', take: ['main.state'], remember: { sidName: 'main.state:band.units[kind=sid].name' } } }, null] }, null] };
  let found = '';
  try { found = sheetRules(bad).join('\n'); } catch (e) { failed.push('the rules of a sheet throw on a bad sheet: ' + e); }
  for (const want of ['no do dance', 'no such board in mian.state', 'given twice', 'comes after a', '{nope} is not remembered', 'a choice needs options',
    'an answer without a question', 'a summary of y', 'no such summary mean', 'until what', 'a post the collector refuses',
    'remembers sidName, which the page overwrites', 'is no step', 'check 3: is no check']) {
    if (!found.includes(want)) failed.push('the rules of a sheet miss: ' + want);
  }
  failed.push(...sheetRules(sheet).map((p) => 'sheet ' + sheet.name + ': ' + p));
  const report = { failed, sheet: sheet.name };
  $('selftest').hidden = false;
  $('selftest').textContent = 'UNITTEST ' + JSON.stringify(report);
  await fetch('/result', { method: 'POST', headers: { 'X-Bench': '1', 'Content-Type': 'application/json' }, body: JSON.stringify({ v: 1, kind: 'unittest-done', selftest: true, report }) });
}

// What the sheet served now must hold for the page to run every check of it: a "do" this page knows,
// answers it can ask, paths of a known board, {names} that something remembered before, and checks
// that restart a board after the others. Returns what does not hold
function sheetRules(s) {
  const out = [];
  const ANSWERS = ['yesno', 'choice', 'text', 'number'];
  const SUMMARY = ['avg', 'max', 'min', 'first', 'last', 'delta', 'count', 'rate'];
  const LEARNED = ['sidName', 'sidHost'];  // learn() fills these from every poll
  const known = new Set(LEARNED);
  const ids = new Set();
  let restarted = null;
  const board = (where, p, needsSource) => {
    const { board: b, source } = parsePath(String(p));
    if (b !== 'main' && b !== 'sid') out.push(where + ': no such board in ' + p);
    if (needsSource && !source) out.push(where + ': ' + p + ' names no source');
    if (source && !/^[a-z]+$/.test(source)) out.push(where + ': odd source in ' + p);
  };
  const names = (where, text) => {
    for (const m of String(text == null ? '' : text).matchAll(/\{([\w.]+)\}/g)) {
      if (!known.has(m[1])) out.push(where + ': {' + m[1] + '} is not remembered before it is used');
    }
  };
  if (!s || !Array.isArray(s.checks) || !s.checks.length || !s.name) return ['the sheet has no name or no checks'];
  s.checks.forEach((c, ci) => {
    const at = 'check ' + (c && c.id || ci + 1);
    if (!c || typeof c !== 'object') { out.push(at + ': is no check'); return; }
    if (!c.id || ids.has(c.id)) out.push(at + ': its id is missing or given twice');
    ids.add(c && c.id);
    if (!c.title || !c.tests || !c.why) out.push(at + ': title, tests or why is missing');
    if (c.minutes != null && !(c.minutes > 0)) out.push(at + ': minutes is no number');
    if (c.restarts && !restarted) restarted = c.id;
    else if (!c.restarts && !c.optional && restarted) out.push(at + ': does not restart a board, comes after ' + restarted + ' that does');
    for (const k of ['why', 'changes', 'restarts']) names(at, c[k]);
    if (!Array.isArray(c.steps) || !c.steps.length) { out.push(at + ': no steps'); return; }
    c.steps.forEach((st, si) => {
      const where = at + ' step ' + (si + 1);
      if (!st || typeof st !== 'object') { out.push(where + ': is no step'); return; }
      if (!st.say && !st.do && !st.ask) out.push(where + ': says, does and asks nothing');
      names(where, st.say);
      names(where, st.ask);
      if (st.answer && !ANSWERS.includes(st.answer)) out.push(where + ': no such answer ' + st.answer);
      if (st.answer && !st.ask) out.push(where + ': an answer without a question');
      if (st.answer === 'choice' && !(Array.isArray(st.options) && st.options.length > 1)) out.push(where + ': a choice needs options');
      const d = st.do;
      if (!d) return;
      if (typeof d.run !== 'string' || !Object.prototype.hasOwnProperty.call(tools, d.run)) { out.push(where + ': this page has no do ' + d.run); return; }
      if (d.run === 'snapshot' && !(Array.isArray(d.take) && d.take.length)) out.push(where + ': a snapshot takes nothing');
      for (const p of d.take || []) board(where, p, true);
      for (const p of d.snap || []) board(where, p, true);
      for (const p of d.fields || []) board(where, p, false);
      for (const p of Object.values(d.series || {})) board(where, p, true);
      for (const p of Object.values(d.remember || {})) board(where, p, true);
      for (const i of d.items || []) { board(where, i.path, true); names(where, i.equals); }
      for (const u of conditions(d.until)) {
        if (u.board) { if (!('answers' in u)) out.push(where + ': until a board, but not whether it answers'); board(where, u.board, false); }
        else if (!u.path || !['is', 'not', 'in', 'rises', 'gone'].some((k) => k in u)) out.push(where + ': until what?');
        else board(where, u.path, true);
      }
      for (const [name, fns] of Object.entries(d.summary || {})) {
        if (!(name in (d.series || {}))) out.push(where + ': a summary of ' + name + ', which is no series');
        for (const fn of fns) if (!SUMMARY.includes(fn)) out.push(where + ': no such summary ' + fn);
      }
      if (d.run === 'expect' && !(Array.isArray(d.items) && d.items.length)) out.push(where + ': expects nothing');
      if (d.run === 'wait' && !(d.seconds > 0)) out.push(where + ': waits no seconds');
      if (d.run === 'resolve') names(where, d.name);
      for (const p of [d.post, d.start && d.start.post, d.end && d.end.post, d.run === 'post' ? d : null].filter(Boolean)) {
        if (p.path !== '/api/player' || !p.body || !['demo', 'stop'].includes(p.body.do)) out.push(where + ': a post the collector refuses');
      }
      // learn() writes these anew on every poll, so a value remembered under them would not stay
      for (const name of Object.keys(d.remember || {})) {
        if (LEARNED.includes(name)) out.push(where + ': remembers ' + name + ', which the page overwrites on every poll');
        known.add(name);
      }
      if (d.run === 'watch') for (const [name, fns] of Object.entries(d.summary || {})) for (const fn of fns) known.add(c.id + '.' + name + '.' + fn);
    });
  });
  return out;
}

// Start ---------------------------------------------------------------------------------------------

async function start() {
  if (SELFTEST) run = fresh();
  try {
    config = Object.assign(config, await (await fetch('/config', { headers: { 'X-Bench': '1' } })).json());
    sheet = await (await fetch('/sheet.json', { cache: 'no-store' })).json();
  } catch (e) {
    $('check').replaceChildren(el('p', { className: 'fail' }, 'The collector does not answer. Start it with: python tools/bench/collector.py'));
    return;
  }
  if (UNITTEST) return unittest();
  if (run.sheet && run.sheet !== sheet.name) run = fresh();
  run.sheet = sheet.name;
  // The SID's address the main board reported last time stays, the collector's is only the start
  if (run.sidAddress && HOTSPOT.test(run.sidAddress) && HOTSPOT.test(config.sid)) config.sid = run.sidAddress;
  $('pick').onchange = () => go(Number($('pick').value), -1);
  $('download').onclick = download;
  $('small').onclick = () => window.open(location.href, 'bench', 'popup,width=470,height=900');
  $('restart').onclick = () => {
    if (busy || !confirm('Start a new run? The results so far stay in the file of the collector, and Download still has them until you start.')) return;
    if (run.unsent.length && !confirm(run.unsent.length + ' results have not reached the collector. Download them first? OK leaves them, Cancel keeps this run.')) return;
    run = fresh();
    keep();
    render();
  };
  if (!run.started) {
    run.started = new Date().toISOString();
    keep();
  }
  render();
  flush();
  // Who answers, every few seconds while no check measures
  for (;;) {
    if (!busy) {
      await poll(['main.state', 'sid.state']);
      run.sidAddress = config.sid;
    }
    await sleep(3000);
  }
}

start();
