/*
 * loops_test.js
 * Description: clicks and types through the Looper page against mock_loops.py and lists what passed
 * Status: complete for loops, songs kept on the board and a song as a MIDI file
 * Required: mock_loops.py without --demo, opened as http://localhost:8082/?test#loops (never part of
 *           the firmware). The looper behind it is the real one
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

(() => {
  const results = [];
  window.loopTestResults = results;  // so that a runner can see how far it got
  const problems = [];
  addEventListener('error', (e) => problems.push(e.message));
  addEventListener('unhandledrejection', (e) => problems.push(String(e.reason)));
  addEventListener('securitypolicyviolation', (e) => problems.push('CSP ' + e.violatedDirective + ' ' + e.blockedURI));

  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  // A check that cannot be made yet, such as of a part of the page that is still being drawn, is
  // tried again. Only if it never comes is what went wrong said
  async function comes(check, ms = 5000) {
    let wrong = null;
    for (const end = performance.now() + ms; performance.now() < end; await wait(20)) {
      try {
        if (await check()) return true;
        wrong = null;
      } catch (e) {
        wrong = e;
      }
    }
    if (wrong) throw wrong;
    return false;
  }
  async function until(check, ms) {
    if (!await comes(check, ms)) throw new Error('waited in vain for ' + check);
  }
  // What the page said last, with a check that failed
  const told = () => ($('toast').classList.contains('show') ? ' (it said: ' + $('toast').textContent + ')' : '');
  // about: what was seen, said with a failure
  async function test(name, act_, check, ms, about = () => '') {
    try {
      if (act_) await act_();
      results.push(await comes(check, ms) ? 'ok    ' + name : ('FAIL  ' + name + told() + ' ' + about()).trimEnd());
    } catch (e) {
      results.push(('FAIL  ' + name + ': ' + e.message + told() + ' ' + about()).trimEnd());
    }
  }
  const trackSays = (track) => () => JSON.stringify({ ...loopAt(track), clock: state.clock, now: trackNow(), clicks: CLICK.log.slice(-3) });
  const all = $('loops-screen');
  const inList = (track, what) => all.querySelector('.loop-list [data-track="' + track + '"] [data-do="' + what + '"]');
  const inOne = (what, slot) => all.querySelector('.loop-one [data-do="' + what + '"]' + (slot === undefined ? '' : '[data-slot="' + slot + '"]'));
  const up = (what) => all.querySelector('.loop-transport [data-do="' + what + '"]');
  const shows = (what) => all.querySelector('.loop-one [data-show="' + what + '"]').textContent;
  const pick = (node, value) => {
    node.value = value;
    node.dispatchEvent(new Event('change', { bubbles: true }));
  };
  // A key of the computer. Letters go by where they are, so the name is made from that
  function type(code, more = {}) {
    const key = more.key || (/^Key/.test(code) ? code[3].toLowerCase() : /^Digit/.test(code) ? code[5] : code);
    const event = new KeyboardEvent('keydown', { key, code, bubbles: true, cancelable: true, ...more });
    (document.activeElement || document.body).dispatchEvent(event);
    if (code === 'Insert' || code === 'CapsLock') dispatchEvent(new KeyboardEvent('keyup', { key, code }));  // held down they are for a screen reader
    return event.defaultPrevented;
  }
  // What the looper has, not what the page shows
  const board = (track = trackNow()) => slotHas(track, 0);
  async function slotHas(track, slot) {
    await inLine;
    const view = new DataView(await (await fetch('/api/loop?track=' + track + '&slot=' + slot)).arrayBuffer());
    return Array.from({ length: view.getUint16(4, true) }, (_, i) => readEvent(view, 8 + i * 8));
  }
  const has = async (wanted) => {
    const there = (await board()).map((e) => [e.at, e.length, e.kind, e.column, e.a, e.b].join(' '));
    return there.sort().join(', ') === [...wanted].sort().join(', ');
  };
  const sheetHas = (row, words) => [...(all.querySelector('[data-row="' + row + '"]')?.children || [])].map((c) => c.textContent).join(' ').replace(/[\s\u00b7\u2502]+/g, ' ').trim() === words;
  const played = () => fetch('/__played').then((r) => r.json());
  const key = (place, note, vel, ago = 0) => fetch('/__key?' + [place, note, vel, ago].join(','));
  const inSteps = () => SHEET.here();
  const at = (row, field) => {  // as a click on it does
    moveTo({ row, field });
    SHEET.place(true);
  };
  const toastIs = (words) => $('toast').classList.contains('show') && words.test($('toast').textContent);
  // As another page would ask: on what the board has now
  const cmd = (body) => post('/api/loops', { unit: unitOf(body.track), changed: loopAt(body.track).changed, ...body });
  // Counts what the page fetches, while act runs
  async function fetches(act_) {
    const real = window.fetch;
    let n = 0;
    window.fetch = (url, more) => { n += String(url).startsWith('/api/loop?'); return real(url, more); };
    try { await act_(); } finally { window.fetch = real; }
    return n;
  }
  // Notes straight to the board, as the page sends them, see loop_json.h
  async function putNotes(track, count) {
    for (let done = 0; done < count; done += MOST_EDITS) {
      const n = Math.min(MOST_EDITS, count - done);
      const data = new DataView(new ArrayBuffer(16 + n * 17));
      data.setUint8(0, track);
      data.setUint16(2, n, true);
      data.setUint32(4, loopAt(track).changed, true);
      for (let i = 0; i < 6; i++) data.setUint8(8 + i, parseInt(unitOf(track).slice(2 * i, 2 * i + 2), 16) || 0);
      for (let i = 0; i < n; i++) {
        data.setUint8(16 + i * 17, 2);
        writeEvent(data, 16 + i * 17 + 9, { at: ((done + i) * 13) % 3840, length: 10, kind: 0, column: 0, a: 40 + ((done + i) % 30), b: 90 });
      }
      const reply = await request('/api/loop', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: data.buffer });
      await until(() => loopAt(track).changed >= reply.changed);
    }
  }

  async function writing() {
    await test('an empty loop can not be played, and can be written', null, () => inList(0, 'main').disabled && inOne('clear').disabled && all.querySelectorAll('.loop-row').length >= 16);
    await test('a key types a note and goes one step on', () => { at(0, 0); type('KeyZ'); }, async () => cursor.row === 1 && sheetHas(0, '1 C-4 64') && await has(['0 240 0 0 60 100']));
    heard.length = 0;
    await test('the last step back is said, and its key keeps the focus as it goes off', () => { up('undo').focus(); up('undo').click(); },
      async () => await has([]) && heard.join() === 'Undone: C 4 gone, ' + nameOf(0) + ', bar 1' && nowOn() === up('undo') && up('undo').getAttribute('aria-disabled') === 'true', 5000, () => heard.join(' / ') + ', focus on ' + (nowOn().dataset.do || nowOn().tagName));
    heard.length = 0;
    await test('and so does the last step forward', () => { up('redo').focus(); up('redo').click(); },
      async () => await has(['0 240 0 0 60 100']) && heard.join() === 'Redone: C 4 back, ' + nameOf(0) + ', bar 1' && nowOn() === up('redo') && up('redo').getAttribute('aria-disabled') === 'true', 5000, () => heard.join(' / ') + ', focus on ' + (nowOn().dataset.do || nowOn().tagName));
    await until(() => copyNow()?.events.length === 1 && copyNow().changed === loopAt(0).changed);
    await test('with Shift it goes beside it and stays', () => { at(0, 0); type('KeyC', { shiftKey: true, key: 'C' }); }, async () => cursor.row === 0 && await has(['0 240 0 0 60 100', '0 240 0 1 64 100']));
    await test('typed again it is another note, not one more', () => { at(0, 2); type('KeyQ'); }, () => has(['0 240 0 0 60 100', '0 240 0 1 72 100']));
    await test('on the velocity it is a number', () => { at(0, 1); type('Digit4'); type('KeyF'); }, () => has(['0 240 0 0 60 79', '0 240 0 1 72 100']));
    await test('pitch, length and time from the keyboard', () => {
      at(0, 0);
      type('ArrowUp', { ctrlKey: true });
      type('ArrowUp', { ctrlKey: true, shiftKey: true });
      type('ArrowRight', { ctrlKey: true });
      type('ArrowRight', { altKey: true });
    }, async () => await has(['0 240 0 1 72 100', '10 480 0 0 73 79']) && shows('time') === '10 ticks late' && shows('length') === '2 steps' && shows('pitch') === 'C#5');
    await test('a note off the step is marked, and stays what it is', null, () => all.querySelectorAll('[data-row="0"] .note u').length === 1 && sheetHas(0, '1 C#5 4F C-5 64'));
    // The mark is 5 by 3 pixels, so the words for a mouse are on all of the cell. And not as a title of the cell, which a screen reader would read out as well
    await test('a mouse anywhere on it is told how much', null, () => {
      const cell = all.querySelector('.loop-sheet [data-row="0"] [data-field="0"]'), r = cell.getBoundingClientRect();
      return !cell.title && [[2, 2], [r.width - 2, 2], [2, r.height - 2], [r.width - 2, r.height - 2], [r.width / 2, r.height / 2]]
        .every(([x, y]) => { const n = document.elementFromPoint(r.left + x, r.top + y); return cell.contains(n) && n.closest('[title]')?.title === '10 ticks late'; });
    }, 3000, () => { const r = all.querySelector('.loop-sheet [data-row="0"] [data-field="0"]').getBoundingClientRect(); return r.width + ' by ' + r.height; });
    await test('and the mark is as small as it was, a little below the middle', null, () => {
      const u = all.querySelector('[data-row="0"] .note u'), s = getComputedStyle(u, '::before'), h = u.getBoundingClientRect().height;
      return s.width === '5px' && s.height === '3px' && Math.abs(parseFloat(s.top) - h * (0.5 + 10 / 240)) < 0.6 && getComputedStyle(u).backgroundColor === 'rgba(0, 0, 0, 0)';
    });
    await test('Quantise counts it', () => inOne('quantise').click(), () => has(['0 240 0 1 72 100', '0 480 0 0 73 79']));
    await test('and says when there is nothing to do', null, () => inOne('quantise').disabled && inOne('quantise').textContent === 'All on a step');
    await test('undo goes back one by one', () => { type('KeyZ', { ctrlKey: true }); type('KeyZ', { ctrlKey: true }); }, () => has(['0 480 0 0 73 79', '0 240 0 1 72 100']));
    await test('and redo forward', () => { type('KeyY', { ctrlKey: true }); type('KeyY', { ctrlKey: true }); }, () => has(['0 240 0 1 72 100', '0 480 0 0 73 79']));
    await test('undo is of the song, and says what it takes back', () => inOne('mute').click(),
      () => state.loops.past.undo?.what === 'mute' && up('undo').title === 'Undo Mute of ' + nameOf(0) && !up('undo').disabled && up('redo').disabled);
    await test('and takes back a mute', () => up('undo').click(), () => !loopAt(0).mute && up('redo').title === 'Redo Mute of ' + nameOf(0));
    await test('a page that is behind is told so', () => send(0, '/api/loops', JSON.stringify({ do: 'undo', past: state.loops.past.changes + 1 })),
      () => toastIs(/changed meanwhile/) && !loopAt(0).mute);
    await test('undo waits for the state after the last answer', async () => {
      const real = state;  // as if the board had answered and not yet told what it did, and a state
      state = { ...real, loops: { ...real.loops, past: { ...real.loops.past, changes: real.loops.past.changes + 5 } } };
      pushesAtReply = pushes;  // had come meanwhile with the past as it was
      pushesAtSend = pushes - 1;
      pastAtSend = state.loops.past.changes;
      repliedAt = performance.now();
      const back = backOrForth('undo');
      await cmd({ do: 'solo', track: 0, on: true });
      await back;
    }, () => !loopAt(0).solo);
    await test('undo never overtakes the edit it is for', () => {
      const real = window.fetch;
      window.fetch = (url, more) => (url === '/api/loop' && more ? wait(200).then(() => real(url, more)) : real(url, more));
      at(6, 0);
      type('KeyZ');
      type('KeyZ', { ctrlKey: true });
      window.fetch = real;
    }, () => has(['0 240 0 1 72 100', '0 480 0 0 73 79']));
    await test('Alt with an arrow takes a note to another step', () => { at(0, 0); type('ArrowDown', { altKey: true }); }, async () => cursor.row === 1 && await has(['0 240 0 1 72 100', '240 480 0 0 73 79']));
    await test('the cursor goes round', () => { at(0, 0); type('ArrowUp'); }, () => cursor.row === rowsOf(copyNow()) - 1);
    await test('a click on a step goes there', async () => {
      at(0, 0);
      await until(() => all.querySelector('[data-row="1"] [data-field="1"]'));
      all.querySelector('[data-row="1"] [data-field="1"]').dispatchEvent(new PointerEvent('pointerdown', { bubbles: true }));
    }, () => cursor.row === 1 && cursor.field === 1 && shows('pitch') === 'C#5' && shows('where') === 'Bar 1, step 1.2');
    await test('Delete', () => type('Delete'), async () => sheetHas(1, '.2') && await has(['0 240 0 1 72 100']));
    let fetched = -1;
    await test('what the page changes itself it does not fetch again', async () => {
      await until(() => copyNow()?.changed >= 0);  // after the undo before, it has fetched the loop
      fetched = await fetches(async () => { at(3, 0); type('KeyZ'); at(3, 0); type('Delete'); await inLine; await wait(400); });
    }, async () => fetched === 0 && await has(['0 240 0 1 72 100']));
    await test('a key held down is one step for undo', async () => {
      at(0, 2);
      type('ArrowUp', { ctrlKey: true });
      for (let i = 0; i < 9; i++) type('ArrowUp', { ctrlKey: true, repeat: true });
      await until(async () => (await board()).some((e) => e.a === 82));
      type('KeyZ', { ctrlKey: true });
    }, () => has(['0 240 0 1 72 100']));
    await test('without the board nothing changes', () => {
      const was = socket;
      socket = null;
      at(5, 0);
      type('KeyZ');
      socket = was;
    }, async () => toastIs(/not connected/) && sheetHas(5, '.2') && await has(['0 240 0 1 72 100']));
    await test('a loop that never comes holds up the others for a second and no longer', async () => {
      const real = window.fetch;
      let lost = 0;
      await until(() => copies.has(loopId(1, openSlot(1))) && !fetching.size);
      window.fetch = (url, more) => (!lost && String(url).startsWith('/api/loop?track=0&') ? (lost++, new Promise((yes, no) => more.signal.addEventListener('abort', () => no(new Error('aborted'))))) : real(url, more));
      const from = performance.now();
      try {
        stale(0);
        await until(() => lost);
        copies.delete(loopId(1, openSlot(1)));
        loadLoops();
        await until(() => copies.has(loopId(1, openSlot(1))), 7000);
      } finally {
        window.fetch = real;
      }
      const took = performance.now() - from;
      if (took > 2000) throw new Error('it took ' + Math.round(took) + ' ms');
      if (!fetching.has(loopId(0, 0))) throw new Error('the other one had come');
    }, () => copyNow()?.changed === loopAt(0).changed && !fetching.size, 9000);
    await test('an answer from before an edit does not take the note away again', async () => {
      const real = window.fetch;
      let free = null, gone = 0;
      await until(() => copyNow()?.changed === loopAt(0).changed && !fetching.size);
      at(5, 0);
      const count = copyNow().events.length, id = loopId(0, slotOf(0));
      window.fetch = async (url, more) => {
        const reply = await real(url, more);
        if (!free && String(url).startsWith('/api/loop?track=0&')) await new Promise((yes) => { free = yes; });
        return reply;
      };
      loadLoop(0);
      await until(() => free);
      type('KeyZ');
      await until(() => !unsent.get(id) && copyNow().changed === loopAt(0).changed);
      const watch = setInterval(() => { if (copyNow().events.length <= count) gone++; }, 1);
      const set = copies.set;
      copies.set = function (key, p) { if (key === id && p.events.length <= count) gone++; return set.call(this, key, p); };
      free();
      await wait(400);
      delete copies.set;
      clearInterval(watch);
      window.fetch = real;
      if (gone) throw new Error('it was gone for a moment');
      if (copyNow().events.length !== count + 1) throw new Error('there are ' + copyNow().events.length + ' notes and not ' + (count + 1));
      up('undo').click();
      await until(() => copyNow().events.length === count && copyNow().changed === loopAt(0).changed);
    }, () => true);
    await test('an answer that never comes holds up nothing', async () => {
      const real = window.fetch;
      window.fetch = (url, more) => (url === '/api/loop' && more?.method === 'POST'
        ? new Promise((yes, no) => more.signal.addEventListener('abort', () => no(new Error('aborted'))))
        : real(url, more));
      at(5, 0);
      type('KeyZ');
      await wait(100);
      window.fetch = real;
      await until(() => toastIs(/does not answer/), 7000);
      await until(() => !copyNow().events.some((e) => e.at === 1200));
      at(6, 0);
      type('KeyZ');
    }, async () => { const b = await board(); return b.length === 2 && b.some((e) => e.at === 1440 && e.a === 60) && !b.some((e) => e.at === 1200); }, 3000);
    type('KeyZ', { ctrlKey: true });
    await until(() => has(['0 240 0 1 72 100']));
  }

  async function values() {
    const field = () => valueField(copyNow());
    await test('a knob can be put in', async () => { at(4, field()); inOne('addValue').click(); }, async () => sheetHas(4, '2 C74 40') && await has(['0 240 0 1 72 100', '960 0 1 0 74 64']));
    await test('and be another one', () => pick(inOne('controller'), '71'), () => has(['0 240 0 1 72 100', '960 0 1 0 71 64']));
    await test('with another value', () => { inOne('louder').click(); type('Digit1'); type('Digit2'); }, () => has(['0 240 0 1 72 100', '960 0 1 0 71 18']));
  }

  async function blocks() {
    await test('select, copy and paste', () => {
      at(0, 0);
      for (let i = 0; i < 4; i++) type('ArrowDown', { shiftKey: true });
      for (let i = 0; i < 6; i++) type('ArrowRight', { shiftKey: true });
      type('KeyC', { ctrlKey: true });
      at(8, 0);
      type('KeyV', { ctrlKey: true });
    }, () => has(['0 240 0 1 72 100', '960 0 1 0 71 18', '1920 240 0 1 72 100', '2880 0 1 0 71 18']));
    await test('pasted again it takes the place of what is there', () => type('KeyV', { ctrlKey: true }), async () => (await board()).length === 4);
    await test('a note pasted on a knob leaves the knob', () => { at(0, 2); type('KeyC', { ctrlKey: true }); at(4, 2); type('KeyV', { ctrlKey: true }); }, async () => (await board()).filter((e) => e.at === 960).length === 2);
    type('KeyZ', { ctrlKey: true });
    await until(async () => (await board()).length === 4 && copyNow().events.length === 4);
    at(0, 0);
    for (let i = 0; i < 4; i++) type('ArrowDown', { shiftKey: true });
    for (let i = 0; i < 6; i++) type('ArrowRight', { shiftKey: true });
    type('KeyC', { ctrlKey: true });
    await test('what does not fit is said', () => { at(rowsOf(copyNow()) - 2, 0); type('KeyV', { ctrlKey: true }); }, async () => toastIs(/The loop ends there, so 1 did not fit/) && (await board()).length === 5);
    await test('all of it up an octave, in one step', () => { type('KeyA', { ctrlKey: true }); type('ArrowUp', { ctrlKey: true, shiftKey: true }); }, async () => (await board()).filter((e) => !e.kind).every((e) => e.a === 84));
    await test('taken back in one step', () => up('undo').click(), async () => (await board()).filter((e) => !e.kind).every((e) => e.a === 72));
    await test('twice as long, with the same in it again', async () => { pick(inOne('voices'), '2'); inOne('twice').click(); }, async () => loopAt(0).bars === 2 && (await board()).length === 10);
    await test('and half of it', () => inOne('half').click(), async () => loopAt(0).bars === 1 && (await board()).length === 5);
    await test('a bar to another', async () => { inOne('moreBars').click(); await until(() => rowsOf(copyNow()) === 32); at(0, 0); inOne('copyBar').click(); at(16, 0); inOne('pasteBar').click(); }, async () => (await board()).filter((e) => e.at >= 3840 && e.at < 7680).length === 5);
    await test('more than fits in one request is refused', async () => {
      const p = copyNow();
      p.events.push(...Array.from({ length: 300 }, () => ({ at: 0, length: 1, kind: 0, column: 0, a: 60, b: 1 })));  // only here
      type('KeyA', { ctrlKey: true });
      type('Delete');
    }, () => toastIs(/more than 256/));
    await test('what somebody else changed meanwhile is not overwritten, and is shown then', async () => {
      copies.clear();
      await until(async () => { await loadLoop(0); return copyNow(); });
      await cmd({ do: 'transpose', track: 0, by: 2 });
      copyNow().events = copyNow().events.map((e) => (e.kind ? e : { ...e, a: 72 }));
      at(0, 2);
      type('Delete');
    }, async () => toastIs(/changed meanwhile/) && copyNow().events[0].a === 74 && (await board()).length === copyNow().events.length);
    await test('and neither is what only this page believed', () => {
      const p = copyNow();
      const i = p.events.findIndex((e) => !e.kind);
      p.events[i] = { ...p.events[i], a: 1 };
      at(placeOf(p, p.events[i]).row, p.events[i].column * 2);
      type('Delete');
    }, async () => toastIs(/changed meanwhile/) && copyNow().events.every((e) => e.a !== 1) && (await board()).length === copyNow().events.length);
    await test('clear, and back', async () => { inOne('clear').click(); await until(async () => !(await board()).length); up('undo').click(); }, async () => (await board()).length > 5);
    await test('a finger selects with Select', () => {
      const cell = (row, field) => all.querySelector('[data-row="' + row + '"] [data-field="' + field + '"]').dispatchEvent(new PointerEvent('pointerdown', { bubbles: true }));
      inOne('pick').click();
      cell(0, 0);
      cell(3, 3);
    }, () => selection()?.to === 3 && selection().right === 3 && inOne('pick').getAttribute('aria-pressed') === 'true');
    await test('and Escape ends it', () => type('Escape'), () => !selection() && !picking);
    await test('more than 256 notes move together', async () => {
      await cmd({ do: 'clear', track: 0 });
      await putNotes(0, 300);
      await until(() => copyNow()?.events.length === 300);
      type('KeyA', { ctrlKey: true });
      type('ArrowUp', { ctrlKey: true });
    }, async () => { const b = await board(); return b.length === 300 && Math.min(...b.map((e) => e.a)) === 41 && Math.max(...b.map((e) => e.a)) === 70; });
    await test('but only all of them', () => { at(0, 0); for (let i = 0; i < 14; i++) type('ArrowDown', { shiftKey: true }); type('ArrowUp', { ctrlKey: true }); },
      async () => toastIs(/move only all together/) && Math.min(...(await board()).map((e) => e.a)) === 41);
    for (let i = 0; i < 4; i++) await backOrForth('undo');  // the transposing, the notes in two, the clearing
    await until(async () => (await board()).length > 5 && (await board()).length < 20);
  }

  async function steps() {
    await test('finer steps are more rows', () => pick(up('step'), '120'), () => all.querySelectorAll('[data-row]').length === Math.min(page.bars, 2) * 32 && sheetHas(0, '1 D-5 64'));
    await test('triplets too', () => pick(up('step'), '320'), () => perBar() === 12);
    pick(up('step'), '240');
    await test('bars beside each other where there is room', null, () => all.querySelectorAll('.loop-bar').length === 2 || innerWidth < 1100);
    await test('Quantise goes by the step that is set', () => { at(1, 0); type('KeyZ'); at(1, 0); type('ArrowRight', { altKey: true }); inOne('quantise').click(); }, async () => (await board()).some((e) => e.at === 240 && !e.kind && e.a === 60 && e.length === 240));
  }

  // What a screen reader is told: each text that comes into the two regions for that
  const heard = [];
  for (const id of ['said', 'alarm']) new MutationObserver(() => { if ($(id).textContent) heard.push($(id).textContent.trim()); }).observe($(id), { childList: true, characterData: true, subtree: true });
  const press = (node) => {  // as with the mouse or a finger. .click() is what Enter and a screen reader do
    node.focus();
    node.dispatchEvent(new MouseEvent('click', { bubbles: true, detail: 1 }));
  };
  const said = (words) => heard.some((h) => words.test(h));
  const nowOn = () => document.activeElement;
  const nameOfCell = (row, field) => all.querySelector('.loop-sheet [data-row="' + row + '"] [data-field="' + field + '"]').getAttribute('aria-label');
  const stops = () => [...all.querySelectorAll('.loop-sheet [tabindex="0"]')];

  // The steps are a grid with the real focus, and the keys of the notes belong to it
  async function reader() {
    await cmd({ do: 'clear', track: 0 });
    await until(() => copyNow() && !copyNow().events.length);
    velocity = 100;
    await test('the steps are a grid with one stop for Tab', () => at(0, 0), () => {
      const grid = all.querySelector('.loop-sheet'), rows = all.querySelectorAll('.loop-sheet [role="row"]');
      return grid.getAttribute('role') === 'grid' && /^Steps of /.test(grid.getAttribute('aria-label')) && Number(grid.getAttribute('aria-rowcount')) === rowsOf(copyNow())
        && Number(grid.getAttribute('aria-colcount')) === valueField(copyNow()) + 1 && rows[1].getAttribute('aria-rowindex') === '2'
        && stops().length === 1 && stops()[0] === nowOn() && /(^|, )empty$/.test(nowOn().getAttribute('aria-label'));
    });
    // The place is in the name of the cell. With headers too a reader would say it twice
    await test('no row and no column has a header, and every cell says where it is', null, () => !all.querySelector('.loop-sheet :is([role="rowheader"], [role="columnheader"])')
      && [...all.querySelectorAll('.loop-sheet [role="gridcell"]')].every((n) => n === nowOn() || /, bar \d+, beat \d(\.\d)?$/.test(n.getAttribute('aria-label'))) && nameOfCell(5, 1) === 'no velocity, bar 1, beat 2.2');
    const hears = (words) => [() => nowOn() === stops()[0] && words.test(nowOn().getAttribute('aria-label')), 3000, () => nowOn().getAttribute('aria-label')];
    await test('from outside a cell begins with all of its place', () => { at(4, 0); up('undo').focus(); SHEET.place(true); }, ...hears(/^Bar 1, beat 2, empty$/));
    await test('a row further it says the step, and no more', () => type('ArrowDown'), ...hears(/^2\.2, empty$/));
    await test('a column further not even that', () => type('ArrowRight'), ...hears(/^no velocity$/));
    await test('a beat further it says that one', () => { at(7, 0); type('ArrowDown'); }, ...hears(/^Beat 3, empty$/));
    await test('selected with Shift it says how much that is, and what is new of it', () => { at(4, 0); type('ArrowDown', { shiftKey: true }); }, ...hears(/^2 steps, empty$/));
    await test('and the columns', () => type('ArrowRight', { shiftKey: true }), ...hears(/^2 columns, no velocity$/));
    await test('and one step less', () => type('ArrowUp', { shiftKey: true }), ...hears(/^1 step, no velocity$/));
    heard.length = 0;
    await test('Delete says that there was nothing, and of how much', () => { type('ArrowDown', { shiftKey: true }); type('Delete'); }, () => heard.join() === 'Nothing to delete, 2 steps', 3000, () => heard.join(' / '));
    await test('Escape says that nothing is selected', () => type('Escape'), () => heard[1] === 'Nothing is selected', 3000, () => heard.join(' / '));
    at(0, 0);
    heard.length = 0;
    await test('a note that is typed is said, its cell has it as its name, and the next one has the focus', () => type('KeyZ'),
      () => said(/^C 4$/) && nameOfCell(0, 0) === 'C 4, velocity 100, bar 1, beat 1' && nameOfCell(0, 1) === 'velocity 100, hex 64, C 4, bar 1, beat 1' && nameOfCell(1, 0) === '1.2, empty' && cursor.row === 1 && nowOn() === stops()[0] && nowOn().closest('[data-row]').dataset.row === '1');
    const node = () => all.querySelector('.loop-sheet [data-row="0"] [data-field="0"]');
    let was = null;
    await test('a longer note says how long, in the same cell', () => { at(0, 0); was = node(); heard.length = 0; type('ArrowRight', { ctrlKey: true }); }, () => node() === was && heard.join() === '2 steps long' && /C 4, velocity 100$/.test(nameOfCell(0, 0)) && nameOfCell(1, 0) === 'held, bar 1, beat 1.2' && nowOn() === was, 3000, () => heard.join(' / ') + ', ' + nameOfCell(0, 0) + ', ' + nameOfCell(1, 0));
    // What the keys that copy did, and how much it was. An undo of something the page can not see says so late
    await wait(1600);
    const does = async (name, act_, words) => { await until(() => copyNow()?.changed === loopAt(0).changed); heard.length = 0; await test(name, act_, () => heard.length === 1 && words.test(heard[0]), 5000, () => heard.join(' / ')); };
    const two = () => { at(0, 0); type('ArrowDown', { shiftKey: true }); type('ArrowDown', { shiftKey: true }); };
    await does('copy says how much', () => { two(); type('KeyC', { ctrlKey: true }); }, /^1 note copied, 3 steps$/);
    await does('paste says what and where', () => { at(4, 0); type('KeyV', { ctrlKey: true }); }, /^Pasted 1 note at bar 1, beat 2$/);
    await does('undo says that it was the paste, and where', () => type('KeyZ', { ctrlKey: true }), /^Undone: paste of 1 note, .+, bar 1$/);
    await does('cut says so', () => { two(); type('KeyX', { ctrlKey: true }); }, /^1 note cut, 3 steps$/);
    await does('its undo too', () => type('KeyZ', { ctrlKey: true }), /^Undone: C 4 back, .+, bar 1$/);
    await does('Delete of what is selected says how much', () => { two(); type('Delete'); }, /^1 note deleted, 3 steps$/);
    await does('and back', () => type('KeyZ', { ctrlKey: true }), /^Undone: C 4 back, .+, bar 1$/);
    await does('a semitone for all that is selected', () => { two(); type('ArrowUp', { ctrlKey: true }); }, /^1 note a semitone higher$/);
    await does('is undone as what it was', () => type('KeyZ', { ctrlKey: true }), /^Undone: pitch of C 4, .+, bar 1$/);
    await does('Select all says how much that is', () => type('KeyA', { ctrlKey: true }), /^1 note selected, 1 bar$/);
    await does('where there is no note, a key that changes one says so', () => { type('Escape'); at(9, 0); heard.length = 0; type('ArrowUp', { ctrlKey: true }); }, /^Nothing to change here$/);
    await does('the octave says its number', () => type('Equal', { key: '=' }), /^Octave 5$/);
    type('Minus', { key: '-' });
    await does('mute says so, also when it is pressed twice', async () => { type('F11'); type('F11'); await until(() => heard.length); }, /^.+ is muted$/);
    await until(() => loopAt(0).mute);
    await does('and that it is heard again', () => type('F11'), /^.+ is heard again$/);
    for (const now of ['on', 'off']) await does('undone it says that it is ' + now, () => type('KeyZ', { ctrlKey: true }), new RegExp('^Undone: Mute of .+, now ' + now + '$'));
    at(0, 0);
    await test('what is selected says so', () => { at(0, 0); type('ArrowDown', { shiftKey: true }); type('ArrowRight', { shiftKey: true }); },
      () => all.querySelectorAll('.loop-sheet [aria-selected="true"]').length === 4 && nowOn() === stops()[0]);
    await test('Escape ends it', () => type('Escape'), () => !all.querySelector('.loop-sheet [aria-selected]'));
    await test('End goes to the last row, in the same column', () => { at(3, 1); type('End'); }, () => cursor.row === rowsOf(copyNow()) - 1 && cursor.field === 1 && nowOn() === stops()[0]);
    await test('and Home to the first', () => type('Home'), () => cursor.row === 0 && cursor.field === 1);
    await test('with Ctrl End is the last column', () => { at(3, 1); type('End', { ctrlKey: true }); }, () => cursor.row === 3 && cursor.field === valueField(copyNow()));
    await test('and Home the first', () => type('Home', { ctrlKey: true }), () => cursor.field === 0 && cursor.row === 3 && nowOn() === stops()[0]);

    // After an undo the notes are read again, and until then a letter is refused
    const read = () => until(() => copyNow()?.changed === loopAt(0).changed && !fetching.size);
    // The keys of the notes work from anywhere on the page, but not in a field
    const places = { 'a key': () => inOne('mute'), 'the page': () => null, 'another instrument': () => inList(1, 'choose'), 'a view': () => all.querySelector('[data-view="looper"]') };
    for (const [what, place] of Object.entries(places)) {
      await test('on ' + what + ' a letter writes, an arrow moves and Delete takes, and the focus stays there', async () => {
        const stay = () => { if (nowOn() !== (place() || document.body)) throw new Error('the focus went to ' + (nowOn().dataset.do || nowOn().className)); };
        await read();
        at(3, 0);
        nowOn().blur();
        place()?.focus();
        stay();
        type('KeyQ');
        await until(() => has(['0 480 0 0 60 100', '720 240 0 0 72 100']));
        type('ArrowUp');
        stay();
        if (cursor.row !== 3) throw new Error('the arrow did not move the cursor, row ' + cursor.row);
        type('Delete');
        await until(() => has(['0 480 0 0 60 100']));
        for (let i = 0; i < 2; i++) type('KeyZ', { ctrlKey: true });
        stay();
      }, async () => await has(['0 480 0 0 60 100']) && loopAt(0).state === 'stopped');
    }
    await test('in a list no key writes, takes or moves a note', async () => {
      at(0, 0);
      inOne('voices').focus();
      for (const k of ['KeyQ', 'Digit4', 'Delete', 'Backspace', 'ArrowDown', 'Insert']) type(k);
      await inLine;
      await wait(80);
    }, async () => cursor.row === 0 && await has(['0 480 0 0 60 100']));
    await test('CapsLock without a key up, as some computers send it, holds up no letter and no arrow', async () => {
      await read();
      at(3, 0);
      nowOn().dispatchEvent(new KeyboardEvent('keydown', { key: 'CapsLock', code: 'CapsLock', bubbles: true, cancelable: true }));
      type('KeyQ');
      type('ArrowDown');
      if (cursor.row !== 5) throw new Error('the cursor is in row ' + cursor.row);
    }, () => has(['0 480 0 0 60 100', '720 240 0 0 72 100']));
    dispatchEvent(new KeyboardEvent('keyup', { key: 'CapsLock', code: 'CapsLock' }));
    type('KeyZ', { ctrlKey: true });
    await until(() => has(['0 480 0 0 60 100']));
    await read();
    await test('a column that is new is said with what is in it', () => { at(0, 0); type('ArrowRight'); }, () => nowOn() === stops()[0] && /^velocity 100, hex 64, C 4\b/.test(nowOn().getAttribute('aria-label')), 5000, () => nowOn().getAttribute('aria-label'));
    await test('also an empty one, and that of the knob values', () => { type('ArrowDown'); type('ArrowDown'); type('End', { ctrlKey: true }); }, () => nowOn() === stops()[0] && /knob value/.test(nowOn().getAttribute('aria-label')), 5000, () => nowOn().getAttribute('aria-label'));
    await wait(1600);  // what the undo did is told by then
    heard.length = 0;
    at(0, 0);
    await test('Enter in the steps says that the loop plays', () => type('Enter'), () => loopAt(0).state !== 'stopped' && heard.length === 1 && new RegExp('^' + nameOf(0) + ' (plays|waits for the band)$').test(heard[0]), 5000, () => heard.join(' / '));
    await test('what the board refuses is not said to have been done', async () => {
      const real = window.fetch;
      heard.length = 0;
      window.fetch = (url, more) => (url === '/api/loops' && /"do":"(stop|cut)"/.test(more?.body) ? Promise.resolve(new Response('{"error":"Not now"}', { status: 409, headers: { 'Content-Type': 'application/json' } })) : real(url, more));
      type('Enter');
      await until(() => heard.length);
      await wait(300);
      window.fetch = real;
    }, () => loopAt(0).state !== 'stopped' && heard.length === 1 && !/stops|plays|waits/.test(heard[0]), 5000, () => heard.join(' / '));
    await wait(2500);  // a second press within a bar cuts it off, and is another request
    heard.length = 0;
    await test('and that it stops', () => type('Enter'), () => loopAt(0).state === 'stopped' && heard.join() === nameOf(0) + ' stops', 5000, () => heard.join(' / '));
    up('halt').click();
    await until(() => !state.clock.running);
    await test('undo works there too, and says what it did', () => { heard.length = 0; inOne('mute').focus(); type('KeyZ', { ctrlKey: true }); }, async () => said(/^Undone: .+, bar 1$/) && await has(['0 240 0 0 60 100']), 5000, () => heard.join(' / '));
    type('KeyY', { ctrlKey: true });
    await until(() => said(/^Redone: .+, bar 1$/));

    await test('Alt with an arrow leaves the page from nowhere', () => { at(5, 0); inOne('mute').focus(); if (!type('ArrowLeft', { altKey: true })) throw new Error('the browser gets it'); }, async () => has(['0 480 0 0 60 100']));

    // Who has the focus after a press
    // A shorter pattern that is not read yet, picked while the cursor is in the second bar
    await test('a shorter pattern that is not read yet: the focus goes on in its steps, and a letter writes there', async () => {
      if (rowsOf(copyNow()) < 32) inOne('twice').click();
      await until(() => rowsOf(copyNow()) >= 32);
      at(20, 0);
      copies.delete(loopId(0, 1));
      press(inOne('pattern', 1));
      await until(() => copyNow()?.slot === 1);
      await until(() => nowOn() === stops()[0]);
      type('KeyN');
    }, async () => (await slotHas(0, 1)).length === 1);
    type('KeyZ', { ctrlKey: true });
    await until(async () => !(await slotHas(0, 1)).length);
    press(inOne('pattern', 0));
    await until(() => copyNow()?.slot === 0);
    inOne('half').click();
    await until(() => rowsOf(copyNow()) === 16);

    await test('a choice in a list keeps the focus', () => { const list = up('step'); list.focus(); pick(list, '120'); }, () => step === 120 && nowOn() === up('step'));
    pick(up('step'), '240');
    await until(() => step === 240);
    await test('and so does a key', () => press(inOne('octaveUp')), () => nowOn() === inOne('octaveUp'));
    inOne('octaveDown').click();
    await test('a press on an instrument goes on in its steps', () => press(inList(1, 'choose')), () => trackNow() === 1 && copyNow() && SHEET.here() && nowOn() === stops()[0]);
    await test('Enter on one stays there', () => { inList(0, 'choose').focus(); inList(0, 'choose').click(); }, () => trackNow() === 0 && copyNow() && nowOn() === inList(0, 'choose'));
    await test('the steps keep the focus while other notes are read into them', async () => {
      at(0, 0);
      let fell = 0;
      const every = setInterval(() => { fell += !SHEET.here(); }, 1);
      copies.clear();
      showAllLoops();
      if (nowOn().getAttribute('aria-label') !== 'being read') throw new Error('they say ' + nowOn().getAttribute('aria-label'));
      await until(() => copyNow() && nameOfCell(0, 0) !== 'being read');
      clearInterval(every);
      if (fell) throw new Error('the focus fell to the page');
    }, () => SHEET.here());
    await test('a click of a screen reader on a cell moves the cursor there', () => all.querySelector('.loop-sheet [data-row="5"] [data-field="1"]').click(), () => cursor.row === 5 && cursor.field === 1 && nowOn() === stops()[0]);
    await test('what a screen reader uses itself is left alone', () => {
      at(0, 0);
      if (type('CapsLock') || type('KeyZ', { ctrlKey: true, altKey: true })) throw new Error('taken');
      nowOn().dispatchEvent(new KeyboardEvent('keydown', { key: 'Insert', code: 'Insert', bubbles: true }));
      const took = type('ArrowDown');
      nowOn().dispatchEvent(new KeyboardEvent('keyup', { key: 'Insert', code: 'Insert', bubbles: true }));
      if (took) throw new Error('Insert with an arrow was taken');
    }, async () => cursor.row === 0 && (await board()).length === 1);

    // A key that goes off while it has the focus
    await test('Clear goes off and keeps the focus', () => { inOne('clear').focus(); inOne('clear').click(); }, async () => !(await board()).length && nowOn() === inOne('clear') && inOne('clear').getAttribute('aria-disabled') === 'true');
    let sent = 0;
    await test('a press on it does nothing then', async () => {
      const real = window.fetch;
      window.fetch = (url, more) => { sent += more?.method === 'POST'; return real(url, more); };
      inOne('clear').click();
      await wait(100);
      window.fetch = real;
    }, () => sent === 0);
    await test('it is off for good when the focus is elsewhere', () => { inOne('mute').focus(); paintLoops(); }, () => inOne('clear').disabled && !inOne('clear').hasAttribute('aria-disabled'));
    up('undo').click();
    await until(async () => (await board()).length === 1);
    await test('and on again', null, () => !inOne('clear').disabled);
    await test('a key of the note line that goes away gives the focus to the steps', async () => { at(0, 0); await until(() => inOne('remove')); inOne('remove').focus(); inOne('remove').click(); }, async () => !(await board()).length && SHEET.here());
    await cmd({ do: 'clear', track: 0 });

    // The window goes on with the loop, the cell with the focus does not
    await cmd({ do: 'length', track: 0, bars: 8 });
    await putNotes(0, 3);
    await until(() => copyNow()?.bars === 8 && copyNow().events.length === 3);
    at(0, 0);
    const cell_ = nowOn(), name = cell_.getAttribute('aria-label');
    let changes = 0;
    const seen = new MutationObserver((list) => { changes += list.length; });
    seen.observe(cell_, { attributes: true, childList: true, characterData: true, subtree: true });
    await test('while the loop plays the window goes on, and the cell with the focus stays as it is', async () => {
      await cmd({ do: 'play', track: 0 });
      up('run').click();
      follow = true;
      await until(() => page.first > 0, 20000);
    }, () => page.first > 0 && nowOn() === cell_ && cell_.isConnected && !changes && cell_.getAttribute('aria-label') === name && !!cell_.closest('.loop-far'), 3000,
    () => 'window at ' + page.first + ', ' + changes + ' changes, focus on ' + nowOn().outerHTML.slice(0, 90));
    await test('no row says that it plays', null, () => !!all.querySelector('.loop-row.playing') && !all.querySelector('.loop-row[aria-current]') && !all.querySelector('.loop-sheet [aria-live], .loop-sheet[aria-live]'));
    seen.disconnect();
    await test('the counter is a picture with a name', null, () => { const n = all.querySelector('[data-show="counter"]'); return n.getAttribute('role') === 'img' && /^Bar \d+, beat \d$/.test(n.getAttribute('aria-label')); });
    await test('when it stops the window comes back to the focus', () => up('halt').click(), () => !state.clock.running && nowOn() === cell_ && cursor.row === 0 && page.first === 0 && !cell_.closest('.loop-far'));
    await cmd({ do: 'cut', track: 0 });
    await cmd({ do: 'length', track: 0, bars: 1 });
    await cmd({ do: 'clear', track: 0 });
    await until(() => copyNow()?.bars === 1 && !copyNow().events.length && loopAt(0).state === 'empty');
  }

  async function sounds() {
    await test('the loop waits for the band', async () => { await cmd({ do: 'clear', track: 0 }); await until(() => !copyNow()?.events.length); await cmd({ do: 'length', track: 0, bars: 1 }); at(0, 0); type('KeyZ'); await inLine; await until(() => loopAt(0).events === 1); type('Enter'); },
      () => loopAt(0).state === 'waiting' && inList(0, 'main').textContent === 'Cancel' && /Starts with the band/.test(all.textContent));
    await test('and plays with it', async () => { await played(); type(' ', { key: ' ' }); }, async () => (await played()).some((m) => m[1] === 1 && m[2] === 0x90 && m[3] === 60));
    await test('the line runs over the steps', null, () => headOf(0) > 0 && all.querySelector('.loop-row.playing') && !all.querySelector('.loop-one .loop-roll > i').hidden);
    const began = loopAt(0).origin;
    await test('a row that plays has a Stop, and Take over says what it does', null, () => !inList(0, 'stop').disabled && !inList(0, 'stop').classList.contains('loop-gone')
      && inList(1, 'stop').classList.contains('loop-gone') && inList(0, 'main').title === 'The loop goes silent, you play');
    await test('take over', () => inList(0, 'main').click(), () => loopAt(0).state === 'taken' && inList(0, 'main').textContent === 'Give back');
    await test('and it is silent', async () => { await played(); await wait(2200); }, async () => !(await played()).some((m) => (m[2] & 0xf0) === 0x90));
    await test('given back it plays on the next bar', () => type('F10'), async () => loopAt(0).state === 'playing' && loopAt(0).origin === began && (await played()).some((m) => m[2] === 0x90));
    await test('mute', () => type('F11'), () => loopAt(0).mute && inList(0, 'mute').getAttribute('aria-pressed') === 'true' && /muted/.test(inList(0, 'mute').closest('li').textContent));
    await test('a second press before the board has answered does nothing', async () => { inList(0, 'mute').click(); inList(0, 'mute').click(); await wait(400); }, () => loopAt(0).mute === false);
    inList(0, 'mute').click();
    await until(() => loopAt(0).mute);
    await test('and not', () => inList(0, 'mute').click(), () => !loopAt(0).mute);
    await test('another instrument', () => type('F2'), () => trackNow() === 1 && shows('name') === unitName(2) && inList(1, 'choose').getAttribute('aria-pressed') === 'true');
    await test('only that one', () => inList(1, 'solo').click(), () => loopAt(1).solo);
    await test('is why the first is silent', async () => { await wait(300); await played(); await wait(2200); }, async () => !(await played()).some((m) => m[1] === 1 && (m[2] & 0xf0) === 0x90));
    inList(1, 'solo').click();
  }

  async function recording() {
    pick(up('newBars'), '1');
    await until(() => state.loops.newBars === 1);
    const clicked = CLICK.log.length;
    heard.length = 0;
    await test('recording starts on the next bar', () => type('F9'), () => loopAt(1).state === 'armed' && !loopAt(1).lead && /Starts in \d/.test(inList(1, 'record').closest('li').textContent),
      5000, trackSays(1));
    await test('without a click, as the metronome is off', () => wait(1200), () => CLICK.log.length === clicked);  // two beats and more
    await test('and begins', null, () => loopAt(1).state === 'recording', 9000);
    await test('what is played is in the loop, with its time', async () => {
      await until(() => headOf(1) > 900);
      await key(2, 38, 111, 20);
      await wait(120);
      await key(2, 38, 0);
    }, async () => { const b = await board(1); return b.length === 1 && b[0].a === 38 && b[0].b === 111 && b[0].at > 850 && b[0].at < 1300 && b[0].length > 150 && copies.get(1)?.events.length === 1; });
    await test('then it plays over', null, () => loopAt(1).state === 'over', 5000);
    await test('a round later it is heard', () => played(), async () => (await played()).some((m) => m[1] === 2 && m[2] === 0x90 && m[3] === 38), 5000);
    toast('One of them');
    toast('Two of them');
    toast('Not this one', true);
    toast('Three of them');
    await wait(100);
    await test('that it records is said once, and nothing more while it does', null, () => heard.join() === 'Recording', 300, () => heard.join(' / '));
    await test('a press ends it and the loop goes on', () => inList(1, 'record').click(), () => loopAt(1).state === 'playing');
    await test('then what it has become is said, and the last of what waited', null, () => said(/Recorded 1 bar, 1 note on /) && said(/ on .*\. Three of them$/) && said(/^Not this one$/) && !said(/One of them|Two of them/), 5000, () => heard.join(' / '));
    heard.length = 0;
    await test('a take that is taken back is said by its name', () => type('KeyZ', { ctrlKey: true }), () => heard.join() === 'Undone: the take of ' + nameOf(1) + ', D 2 gone, bar 1', 5000, () => heard.join(' / '));
    await test('and one that is done again', () => type('KeyY', { ctrlKey: true }), async () => heard[1] === 'Redone: the take of ' + nameOf(1) + ', D 2 back, bar 1' && (await board(1)).length === 1, 5000, () => heard.join(' / '));
    await test('Stop waits for the bar line, twice does not', async () => { inOne('stop').click(); await wait(60); inOne('stop').click(); }, () => loopAt(1).state === 'stopped', 400);
    await test('with the first key', async () => { pick(up('start'), 'key'); await until(() => state.loops.firstKey); type('F1'); type(' ', { key: ' ' }); await until(() => !state.clock.running && trackNow() === 0); await cmd({ do: 'clear', track: 0 }); await until(() => loopAt(0).state === 'empty'); type('F9'); },
      () => loopAt(0).state === 'armed' && /Waits for your first key/.test(all.textContent));
    await test('and that is said, once', () => wait(300), () => heard.filter((h) => h === 'Waits for your first key').length === 1 && !said(/^Lead-in$/), 1000, () => heard.join(' / '));
    await test('meanwhile nothing has to wait', null, () => !hush());
    await test('which is beat 1 and starts the band', async () => { await key(1, 50, 90); await wait(100); await key(1, 50, 0); }, async () => state.clock.running && (await board(0)).some((e) => e.at === 0 && e.a === 50));
    await test('that it records then is said, once, and everything else waits', null, () => hush() && heard.slice(heard.indexOf('Waits for your first key') + 1).filter((h) => h === 'Recording').length === 1, 1000, () => heard.join(' / '));
    await cmd({ do: 'record', track: 0, on: false });
    await until(() => !isOn.record(loopAt(0)));
    await cmd({ do: 'clear', track: 0 });  // empty, so that it waits for the key and does not go over the loop
    await until(() => loopAt(0).state === 'empty');
    await wait(700);  // a press within 600 ms of the answer to the one before counts as that one
    const quiet = CLICK.log.length;
    await test('waiting for the first key with the band running, it does not click either', async () => {
      type('F9');
      await until(() => loopAt(0).state === 'armed' && loopAt(0).key);
      await wait(1200);
    }, () => state.clock.running && loopAt(0).key && CLICK.log.length === quiet, 3000, trackSays(0));
    await cmd({ do: 'record', track: 0, on: false });
    up('halt').click();
    pick(up('start'), 'bar');
    await until(() => !state.loops.firstKey && !state.clock.running && !isOn.record(loopAt(0)));
    // A lead-in of two bars, and a retry
    await cmd({ do: 'clear', track: 0 });
    await until(() => loopAt(0).state === 'empty');
    await test('the lead-in is picked beside the key', () => pick(inOne('leadBars'), '2'), () => state.loops.leadIn === 2 && inOne('leadBars').value === '2');
    // Record of this track was pressed moments ago, and the page shows it off again as it was then:
    // a press within 600 ms of that answer counts as the same press, and is let go
    await wait(700);
    heard.length = 0;
    let leadAt = 0;
    await test('Lead-in records after it, and Retry waits for the take', () => inOne('lead').click(), () => {
      const l = loopAt(0);
      leadAt = l.origin;
      return l.state === 'armed' && l.lead === 2 && !l.key && inOne('retry').disabled && inOne('lead').getAttribute('aria-pressed') === 'true'
        && /Lead-in, starts in \d/.test(inList(0, 'record').closest('li').textContent);
    }, 3000, trackSays(0));
    await test('the lead-in is said, once', () => wait(300), () => heard.join() === 'Lead-in', 1000, () => heard.join(' / '));
    await test('it clicks on the 8 beats of the lead-in', null, () => {
      const at = leadAt / TICKS, got = CLICK.log.filter((c) => c.beat >= at - 8 && c.beat < at);
      return got.length === 8 && got.every((c) => c.accent === (mod(c.beat, state.clock.beats) === 0));
    }, 9000, trackSays(0));
    await test('then records, and Retry can be pressed', null, () => loopAt(0).state === 'recording' && !inOne('retry').disabled, 9000, trackSays(0));
    await test('and that the take has begun', null, () => heard.join() === 'Lead-in,Recording', 1000, () => heard.join(' / '));
    await test('Retry throws the take away and leads in again', async () => {
      inOne('retry').focus();
      await key(1, 52, 90);
      await wait(100);
      await key(1, 52, 0);
      await until(async () => (await board(0)).length === 1);
      inOne('retry').click();
    }, async () => loopAt(0).state === 'armed' && loopAt(0).lead === 2 && loopAt(0).origin > leadAt && !(await board(0)).length, 5000, trackSays(0));
    await test('which is said as well, and Retry keeps the focus', null, () => heard.join() === 'Lead-in,Recording,Lead-in' && nowOn() === inOne('retry') && inOne('retry').getAttribute('aria-disabled') === 'true', 1000, () => heard.join(' / ') + ', focus on ' + (nowOn().dataset.do || nowOn().className));
    await test('ended before it began, nothing was recorded', () => cmd({ do: 'record', track: 0, on: false }), () => !isOn.record(loopAt(0)) && heard.join() === 'Lead-in,Recording,Lead-in,Nothing recorded on ' + nameOf(0), 5000, () => heard.join(' / '));
    up('halt').click();
    await until(() => !state.clock.running);
    let ready = 0;  // where the bar to get ready ends
    const before = CLICK.log.length;
    await test('with the band standing still, Record gives a bar to get ready', () => type('F9'), () => {
      const l = loopAt(0);
      ready = l.origin;
      return l.state === 'armed' && l.lead === 1 && state.clock.running && /Lead-in, starts in \d/.test(inList(0, 'record').closest('li').textContent);
    }, 3000, trackSays(0));
    await test('with a click on each of its beats, the first one higher', null, () => {
      const at = ready / TICKS, got = CLICK.log.slice(before).filter((c) => c.beat >= at - 4 && c.beat < at);
      return got.length === 4 && got.every((c) => c.accent === (mod(c.beat, state.clock.beats) === 0));
    }, 6000, trackSays(0));
    await cmd({ do: 'record', track: 0, on: false });
    await until(() => !isOn.record(loopAt(0)));
    await test('Shift F9 records after the lead-in too', () => type('F9', { shiftKey: true }), () => loopAt(0).state === 'armed' && loopAt(0).lead === 2);
    await test('and Ctrl F9 is Retry', async () => { await until(() => loopAt(0).state === 'recording', 9000); type('F9', { ctrlKey: true }); }, () => loopAt(0).state === 'armed');
    await cmd({ do: 'record', track: 0, on: false });
    pick(inOne('leadBars'), '1');
    up('halt').click();
    await until(() => !state.clock.running && state.loops.leadIn === 1);
    // The songs further down want notes in the first loop, as the first key left them before the
    // lead-in took its place
    await putNotes(0, 3);
    await until(() => loopAt(0).state !== 'empty');
  }

  // The metronome sounds in this browser. How far its clicks are from the beats of the board is
  // measured against the board's own clock, asked for with /__beat between two times of the page
  async function metronome() {
    const truth = async () => {
      let best = null;
      for (let i = 0; i < 15; i++) {
        const t0 = performance.now(), b = await (await fetch('/__beat')).json(), t1 = performance.now();
        if (b.running && (!best || t1 - t0 < best.rtt)) best = { rtt: t1 - t0, zero: b.zero / 1000 + (t0 + t1) / 2 - b.now / 1000, beat: 6e6 / b.tempo };
      }
      return best;
    };
    const off = async (from) => {
      const t = await truth(), all = CLICK.log.filter((c) => c.at >= from);
      const err = all.map((c) => c.at - (t.zero + c.beat * t.beat));
      return { n: all.length, rtt: t.rtt, most: Math.max(...err.map(Math.abs)), mean: err.reduce((a, b) => a + b, 0) / (err.length || 1),
        accents: all.every((c) => c.accent === (mod(c.beat, state.clock.beats) === 0)) };
    };
    const say = (m) => m.n + ' clicks, ' + m.most.toFixed(1) + ' ms at most, ' + m.mean.toFixed(1) + ' ms on average, asked within ' + m.rtt.toFixed(1) + ' ms';
    await test('the metronome is off from the start', null, () => state.loops.metronome === false && up('metronome').getAttribute('aria-pressed') === 'false');
    up('metronome').click();
    await until(() => state.loops.metronome && up('metronome').getAttribute('aria-pressed') === 'true');
    up('run').click();
    await until(() => state.clock.running);
    await wait(3000);  // beat 0 settles on the earliest of the states
    let from = performance.now();
    await wait(8000);
    const first = await off(from);
    console.log('click: ' + say(first));
    await test('on, it clicks on every beat of the band, the first of a bar higher: ' + say(first), null, () => first.n >= 15 && first.accents && first.most < 10);
    const handed = CLICK.log.length, again = CLICK.again;
    let planned = 0;  // a new plan would stop what is handed to the audio and not sounding yet
    CLICK.again = () => { planned++; again(); };
    const free = state.loops.tracks.findIndex((l, i) => l && l.state === 'empty' && loopAt(i)?.ready);  // so that it waits for the bar
    await test('a track that arms meanwhile changes nothing: no new plan, no click twice or left out', async () => {
      await cmd({ do: 'record', track: free, on: true });
      await until(() => loopAt(free).state === 'armed');
      await wait(2500);
    }, () => {
      const beats = CLICK.log.slice(handed).map((c) => c.beat);
      return free >= 0 && !planned && beats.length >= 4 && beats.every((b, i) => !i || b === beats[i - 1] + 1);
    }, 3000, () => free + ': ' + planned + ' plans, beats ' + JSON.stringify(CLICK.log.slice(handed).map((c) => c.beat)));
    await cmd({ do: 'record', track: free, on: false });
    await until(() => !isOn.record(loopAt(free)));
    await test('nor does a lead-in, as long as there are no tones for a take', async () => {
      planned = 0;
      await cmd({ do: 'record', track: free, on: true, lead: true });
      await until(() => loopAt(free).state === 'armed' && loopAt(free).lead);
      await until(() => loopAt(free).state === 'recording', 9000);
    }, () => !planned, 3000, () => planned + ' plans');
    CLICK.again = again;
    await cmd({ do: 'record', track: free, on: false });
    await until(() => !isOn.record(loopAt(free)));
    await cmd({ do: 'clear', track: free });
    await until(() => loopAt(free).state === 'empty');
    // A new plan just before a beat whose click is with the audio already: the click sounds, and once. The
    // page has no time for another look before the beat has passed
    const sources = AudioBufferSourceNode.prototype, real = { start: sources.start, stop: sources.stop }, live = [];
    sources.start = function (when) { live.push(this); return real.start.call(this, when); };
    sources.stop = function () { live.splice(live.indexOf(this), 1); return real.stop.call(this); };
    const forced = [];
    for (const end = performance.now() + 15000; forced.length < 12 && performance.now() < end; await wait(1)) {
      const next = live.at(-1), left = next ? next.when - next.context.currentTime : 0;
      if (left <= 0 || left > 0.03) continue;
      forced.push(next.beat);
      CLICK.again();
      for (const busy = performance.now() + left * 1000 + 60; performance.now() < busy;);
    }
    await wait(600);
    Object.assign(sources, real);
    await test('a new plan takes no click away and doubles none', null, () => forced.length === 12 && forced.every((b) => live.some((s) => s.beat === b)) && live.every((s, i) => !i || s.beat === live[i - 1].beat + 1), 100, () => 'at beats ' + forced.join(' ') + ', clicks at ' + live.map((s) => s.beat).join(' '));
    pick(up('tempo'), '150');
    await until(() => state.clock.tempo === 15000);
    await wait(3000);
    from = performance.now();
    await wait(6000);
    const faster = await off(from);
    console.log('click at 150: ' + say(faster));
    await test('and follows another tempo: ' + say(faster), null, () => faster.n >= 13 && faster.accents && faster.most < 10);
    up('metronome').click();
    await until(() => !state.loops.metronome);
    await wait(400);
    const clicks = CLICK.log.length;
    await test('off, it clicks no more', () => wait(1500), () => CLICK.log.length === clicks && up('metronome').getAttribute('aria-pressed') === 'false');
    up('halt').click();
    pick(up('tempo'), '120');
    await until(() => !state.clock.running && state.clock.tempo === 12000);
  }

  async function rest() {
    await test('earlier, in milliseconds', () => pick(inOne('early'), '-120'), () => loopAt(trackNow()).early === -120);
    await test('only so much', () => pick(inOne('early'), '900'), () => toastIs(/-500 to 500/) && loopAt(trackNow()).early === -120);
    await test('the tempo', () => pick(up('tempo'), '97,5'), () => state.clock.tempo === 9750 && up('tempo').value === '97.50');
    up('tempo').value = '120';
    up('tempo').dispatchEvent(new Event('change', { bubbles: true }));
    await test('keys stay out of a field', () => { up('tempo').focus(); }, () => type('KeyZ') === false && type('Delete') === false);
    $('loops-screen').querySelector('[data-box="rows"]').focus();
    await test('every i has a text, and every text an i', null, () => {
      const asked = new Set($$('.info', all).map((b) => b.dataset.help));
      return Object.keys(HELP).filter((k) => k.startsWith('loop_')).every((k) => asked.has(k)) && [...asked].every((k) => HELP[k]) && asked.size >= 6;
    });
    const nameless = () => [...$$('[data-do]', all).filter((n) => !DO[n.dataset.do] || !(n.getAttribute('aria-label') || /[a-z]{2}/i.test(n.textContent))).map((n) => n.dataset.do),
      ...$$('[data-show]', all).filter((n) => !SHOW[n.dataset.show]).map((n) => 'show ' + n.dataset.show)];
    await test('every key has a name and does something', null, () => !nameless().length);
    if (nameless().length) problems.push('without a name or a deed: ' + nameless().join(', '));
    await test('on another page the keys do nothing', async () => { location.hash = '#knobs'; await until(() => all.hidden); }, () => type('F9') === false);
    await cmd({ do: 'mute', track: 1, on: true });
    await test('and back it is all there, as it is by now', () => { location.hash = '#loops'; }, () => inList(1, 'mute').getAttribute('aria-pressed') === 'true' && all.querySelector('.loop-list canvas').width > 0 && all.querySelectorAll('.loop-row').length >= 12, 150);
    await test('not wider than the window', null, () => document.documentElement.scrollWidth <= innerWidth);
    await test('a finger finds M, S, plus and minus', null, () => !matchMedia('(pointer: coarse)').matches
      || [inList(0, 'mute'), inList(0, 'solo'), inOne('lessBars'), inOne('moreBars'), up('slower'), up('faster')].every((n) => n.offsetWidth >= 40 && n.offsetHeight >= 40));
    await test('pads and knobs can record, stop, mute and take over', null, () => ['looprecord 1', 'loopstop 1', 'loopmute 1', 'looptake 1', 'looprecord', 'loopundo', 'loopstop', 'looptake', 'loopmute']
      .every((m) => all.querySelector('[data-map="' + m + '"]')));
    await test('no errors and no blocked requests', null, () => !problems.length);
  }

  // A MIDI file of type 1. tracks: lists of [wait, ...bytes]
  function midiFile(tracks, division = 480) {
    const out = [];
    const word = (v, n) => { for (let i = n - 1; i >= 0; i--) out.push((v >> (8 * i)) & 255); };
    const chars = (s) => out.push(...[...s].map((c) => c.charCodeAt(0)));
    chars('MThd');
    word(6, 4);
    word(1, 2);
    word(tracks.length, 2);
    word(division, 2);
    for (const events of tracks) {
      const body = [];
      for (const [wait, ...bytes] of [...events, [0, 0xFF, 0x2F, 0]]) {
        const v = [wait & 127];
        for (let w = wait >> 7; w; w >>= 7) v.unshift((w & 127) | 128);
        body.push(...v, ...bytes);
      }
      chars('MTrk');
      word(body.length, 4);
      out.push(...body);
    }
    return new Uint8Array(out);
  }
  const named = (s) => [0, 0xFF, 3, s.length, ...[...s].map((c) => c.charCodeAt(0))];
  const songBar = (what) => all.querySelector('.loop-songbar [data-do="' + what + '"]');
  const offerBox = () => all.querySelector('[data-box="song"]');
  // The songs on the board are in a sheet that the File key at the top opens. For a screen reader
  // and real keys see file_sheet_test.py
  const songKey = () => up('shelf');
  const sheet = () => all.querySelector('[data-box="shelf"]');
  const inSheet = (what, name) => sheet().querySelector('[data-do="' + what + '"]' + (name === undefined ? '' : '[data-name="' + name + '"]'));
  const rows = () => [...sheet().querySelectorAll('.loop-songs .loop-name')].map((n) => n.textContent);
  const asks = () => sheet().querySelector('.loop-ask');
  const reply = (words, typed) => {
    if (typed !== undefined) asks().querySelector('input').value = typed;
    [...asks().querySelectorAll('[data-do="shelfAnswer"]')].find((k) => k.textContent === words).click();
  };
  // Whether the page asks before it closes: a browser asks when preventDefault() was called. Of an
  // Event made here returnValue is another way to cancel it, so that is not what is counted
  const closing = () => {
    const e = new Event('beforeunload', { cancelable: true });
    let asked = false;
    e.preventDefault = () => { asked = true; };
    dispatchEvent(e);
    return asked;
  };
  const songIs = (name, unsaved) => state.loops.song.name === name && state.loops.song.unsaved === unsaved && songKey().textContent === 'File' + (name || 'Untitled') + (unsaved ? ' *' : '');
  // Import, and Don't save when it asks
  let loadAsked = false;
  async function load() {
    inOffer('songLoad').click();
    loadAsked = await comes(() => asks() && /not saved/.test(asks().textContent), 400);
    if (loadAsked) reply("Don't save");
  }
  // As a person does it: the file goes into the input, which says it changed
  function choose(bytes, name = 'song.mid') {
    if (!shelfOpen) openShelf(true);
    const files = new DataTransfer();
    files.items.add(new File([bytes], name, { type: 'audio/midi' }));
    const input = inSheet('songFile');
    input.files = files.files;
    input.dispatchEvent(new Event('change', { bubbles: true }));
  }
  const inOffer = (what) => offerBox().querySelector('[data-do="' + what + '"]');

  const recover = () => all.querySelector('[data-show="recover"]');
  // As another page of the same board does it, this one is only told
  const elsewhere = (body) => fetch('/api/songs', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: JSON.stringify(body) });
  const middle = (n) => { const r = n.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; };
  const pressed = (n, detail = 1, [clientX, clientY] = middle(n)) => {  // with a mouse or a finger, unlike click()
    const e = (type) => n.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, detail, clientX, clientY }));
    if (e('mousedown')) n.focus?.();
    e('click');
  };

  // Whether a press on Record counts. It records nothing: nobody but this hears it
  function recordHears(at) {
    const n = all.querySelector('[data-do="record"]');
    let heard = 0;
    const hear = (e) => { heard++; e.stopPropagation(); };
    n.addEventListener('click', hear);
    pressed(n, 1, at);
    n.removeEventListener('click', hear);
    return heard === 1;
  }

  const copyLines = () => [...recover().querySelectorAll('.loop-copy')];
  async function dropCopies() {
    const open = shelfOpen;
    while (copyLines().length) {
      const n = copyLines().length;
      copyLines()[0].querySelector('[data-do="recoverDrop"]').click();
      await until(() => asks());
      reply('Throw away');
      await until(() => copyLines().length < n);
      openShelf(open);
    }
  }
  // Something that happens on the board just before it gets the next request about the songs
  function justBefore(what) {
    const real = window.fetch;
    window.fetch = async (url, more) => {
      if (url === '/api/songs' && more?.method === 'POST') {
        window.fetch = real;
        await what(real);
      }
      return real(url, more);
    };
  }

  // What the sheet asks before a song is dropped, with First set and Third on the board and an empty song open
  async function questions() {
    const lost = 'The songs have changed meanwhile, so the question was taken back';
    await dropCopies();
    await test('a song without a note is not saved, says why, and the name is still there', async () => { inSheet('shelfSaveAs').click(); await until(() => asks()); reply('Save', 'Nothing yet'); },
      () => toastIs(/^This song has no notes yet$/) && asks()?.querySelector('input').value === 'Nothing yet' && document.activeElement === asks().querySelector('input'), 8000);
    await test('while a question is open the rest of the sheet can not be reached', null,
      () => [...sheet().children].every((n) => n.inert === !n.matches('.loop-ask')) && sheet().children.length > 3);
    await test('and again after Cancel', () => reply('Cancel'), () => ![...sheet().children].some((n) => n.inert));
    await test('two presses on Open of a song that asks do not answer the question', async () => {
      await putNotes(0, 1);
      await until(() => songIs('', true));
      await wait(500);
      pressed(inSheet('shelfOpen', 'Third'));
      pressed(asks().querySelectorAll('.key')[1]);  // of two quick taps each can count as a first one
    }, () => asks() && songIs('', true));
    await wait(450);
    await test('nor do two on an answer press what is there next', () => { pressed(asks().querySelectorAll('.key')[2]); pressed(inSheet('shelfDelete', 'First set')); }, () => !asks() && songIs('', true));
    await wait(450);
    await test('after that a press counts', () => pressed(inSheet('shelfDelete', 'First set')), () => /^Delete First set\?/.test(asks()?.textContent));
    await wait(450);
    reply('Cancel');
    await wait(450);
    let far, near, lay;
    await test('Record counts right after a key of the sheet, but not where that key was', () => {
      lay = middle(inSheet('shelfDelete', 'First set'));
      pressed(inSheet('shelfDelete', 'First set'));
      far = recordHears();
      near = recordHears(lay);
    }, () => far && !near && !!asks());
    await wait(450);
    await test('and a moment later there too', () => { near = recordHears(lay); }, () => near);
    reply('Cancel');
    await wait(450);
    await test('two on Duplicate make one copy', () => { pressed(inSheet('shelfDuplicate', 'Third')); pressed(inSheet('shelfDuplicate', 'Third')); }, () => rows().join() === 'First set,Third,Third 2', 8000);
    await wait(300);
    await test('and no other', null, () => rows().length === 3);
    await wait(450);
    await test('a press right after the rows have moved does nothing', async () => {
      await elsewhere({ do: 'duplicate', name: 'First set' });
      await listSongs();
      pressed(inSheet('shelfDelete', 'First set'));
    }, () => !asks() && rows().length === 4);
    await elsewhere({ do: 'delete', name: 'First set 2' });
    await listSongs();

    await test('a question is taken back when its song is gone, and that is said', async () => {
      inSheet('shelfDelete', 'Third 2').click();
      await elsewhere({ do: 'delete', name: 'Third 2' });
      await listSongs();
    }, () => !asks() && toastIs(new RegExp(lost)) && rows().join() === 'First set,Third', 8000);
    await test('or when another song is open, so Don\'t save does not drop that', async () => {
      inSheet('shelfNew').click();
      await until(() => asks());
      await elsewhere({ do: 'open', name: 'Third' });
    }, () => !asks() && toastIs(new RegExp(lost)) && songIs('Third', false) && row('Third')?.matches('.loop-open'), 8000);
    await test('what was not saved is offered', null, () => !recover().hidden && recover().textContent.startsWith('Unsaved changes of Untitled, kept when another song was opened:'));
    await test('Open brings it back', () => recover().querySelector('[data-do="recoverOpen"]').click(), () => songIs('', true) && loopAt(0).state !== 'empty' && recover().hidden && toastIs(/^Opened the copy of Untitled$/), 8000);
    await test('a name is not given to another song than the one it was asked for', async () => {
      inSheet('shelfSaveAs').click();
      await until(() => asks());
      await elsewhere({ do: 'open', name: 'Third' });
    }, () => !asks() && toastIs(new RegExp(lost)) && songIs('Third', false), 8000);
    await test('renamed on another page, the open song has that name in the list', () => elsewhere({ do: 'rename', name: 'Third', to: 'Three' }), () => songIs('Three', false) && rows().join() === 'First set,Three', 8000);
    await test('and back', () => elsewhere({ do: 'rename', name: 'Three', to: 'Third' }), () => songIs('Third', false) && rows().join() === 'First set,Third', 8000);
    await test('a song that another page has deleted is said, and leaves the list', async () => {
      await elsewhere({ do: 'delete', name: 'Third' });
      inSheet('shelfDuplicate', 'Third').click();
    }, () => toastIs(/no song of that name/) && rows().join() === 'First set', 8000);

    // A change made while Save is on its way
    await test('what was changed while the song was saved is asked for again', async () => {
      inSheet('shelfNew').click();
      await until(() => asks());
      reply('Save');
      await until(() => asks()?.querySelector('input'));
      const real = window.fetch;
      window.fetch = async (url, more) => {
        const answer = await real(url, more);
        if (url === '/api/songs' && more?.method === 'POST') {
          window.fetch = real;
          await cmd({ do: 'transpose', track: 0, by: 1 });
        }
        return answer;
      };
      reply('Save', 'Third');
    }, () => songIs('Third', true) && loopAt(0).state !== 'empty' && asks()?.textContent.startsWith('Third has changes that are not saved. Save them before a new song begins?'), 8000);
    await test('Save once more, and the new song is open', () => reply('Save'), () => songIs('', false) && loopAt(0).state === 'empty' && rows().join() === 'First set,Third' && toastIs(/^Saved as Third\. A new song is open$/), 8000);
    // Errors
    await test('an error of the board is an alert', async () => {
      text($('alarm'), '');
      await putNotes(0, 1);
      await cmd({ do: 'nonsense', track: 0 }).catch(() => {});
      await send(0, '/api/loops', JSON.stringify({ do: 'nonsense' }));
    }, () => $('alarm').textContent !== '' && $('alarm').textContent.endsWith($('toast').textContent));  // those before it are said with it
    await test('and a result after it does not wipe it', () => say('Done'), () => $('said').textContent === 'Done' && $('alarm').textContent !== '');
    const hushed = (loop, running = true, line = socket) => {
      const [s, w] = [state, socket];
      state = { ...s, clock: { ...s.clock, running }, loops: { ...s.loops, tracks: s.loops.tracks.map((l) => l && { ...l, ...loop }) } };
      socket = line;
      const now = hush();
      [state, socket] = [s, w];
      return now;
    };
    await test('hush() is over with the connection, whatever the last state said', null, () => hushed({ state: 'over' }) && !hushed({ state: 'over' }, true, null) && !hush());
    await test('it is on while a take runs or is counted in, and not while one waits for the first key or for the clock', null, () => hushed({ state: 'recording' })
      && hushed({ state: 'armed', key: false, lead: 2 }) && !hushed({ state: 'armed', key: true }) && !hushed({ state: 'armed', key: false }, false) && !hushed({ state: 'playing' }));
    const was = hush;
    hush = () => true;
    const before = $('alarm').textContent;
    await test('in a take results and errors wait', () => { say('Result 1'); say('Result 2'); say('Something is wrong', true); say('And this', true); return wait(1500); },
      () => $('said').textContent === 'Done' && $('alarm').textContent === before);
    await test('after it come the last result and every error', () => { hush = was; }, () => $('said').textContent === 'Result 2' && $('alarm').textContent === 'Something is wrong. And this');
    await until(() => songIs('', true));
    inSheet('shelfNew').click();
    await until(() => asks());
    reply("Don't save");
    await until(() => songIs('', false));
  }

  // The copies that the board keeps, with First set and Third on it, an empty song open and the sheet too
  async function twoCopies() {
    const lines = copyLines, heads = () => lines().map((n) => n.querySelector('span').textContent).join('|');
    const kept = 'Unsaved changes of First set, kept when another song was opened:', goes = 'Unsaved changes of Untitled, kept when another song was opened';
    const asksThat = (key, words) => async () => { key().click(); await until(() => asks()); const now = asks().textContent; reply('Cancel'); if (!words.test(now)) throw new Error(now); };
    await dropCopies();
    await putNotes(0, 1);
    await until(() => songIs('', true));
    await elsewhere({ do: 'open', name: 'First set' });
    await until(() => songIs('First set', false));
    await cmd({ do: 'transpose', track: 0, by: 1 });
    await until(() => songIs('First set', true));
    await test('two copies are offered, the newer one first', () => elsewhere({ do: 'new' }), () => heads() === kept + '|' + goes + ':' && songIs('', false), 8000);
    await test('each with keys that say which one', null, () => [...recover().querySelectorAll('button')].map((k) => k.getAttribute('aria-label')).join()
      === 'Open the copy of First set,Throw away the copy of First set,Open the copy of Untitled,Throw away the copy of Untitled');
    const openOlder = async () => { lines()[1].querySelector('[data-do="recoverOpen"]').click(); await until(() => lines().length === 1); };
    await test('Open of the older one opens that, and the newer one waits on', openOlder, () => songIs('', true) && heads() === kept, 8000);
    await elsewhere({ do: 'new' });
    await until(() => lines().length === 2);
    await test('and it goes by which one is older, not by its name', openOlder, () => songIs('First set', true) && heads() === goes + ':', 8000);
    await elsewhere({ do: 'new' });
    await until(() => lines().length === 2 && songIs('', false));
    text($('toast'), '');
    await test('once the open song needs a copy too, the line of the older one says that it goes', () => putNotes(0, 1),
      () => heads() === kept + '|' + goes + '. The next copy of the open song takes its place, within 30 seconds:', 8000);
    await test('and that is said', null, () => toastIs(/^To keep the older copy, of Untitled, open it within 30 seconds or save the open song\. The next copy takes its place$/), 8000);  // there are 3 s between two of those
    text($('toast'), '');
    await test('once', () => cmd({ do: 'transpose', track: 0, by: 1 }), async () => { await wait(300); return $('toast').textContent === ''; });
    await test('New says which copy goes', asksThat(() => inSheet('shelfNew'), /If not, the board keeps a copy in place of the copy of Untitled that waits\./), () => !asks() && lines().length === 2);
    await test('and Open of that one, that the other goes', asksThat(() => lines()[1].querySelector('[data-do="recoverOpen"]'), /before the copy of Untitled is opened\? If not, the board keeps a copy in place of the copy of First set that waits\./), () => !asks() && lines().length === 2);
    await test('after 30 seconds the older one is gone, the newer one is not', () => fetch('/__late'), () => heads() === kept && songIs('', true), 8000);
    await test('Open of a copy opens that one, and what was open waits', async () => {
      lines()[0].querySelector('[data-do="recoverOpen"]').click();
      await until(() => asks());
      reply("Don't save");
    }, () => songIs('First set', true) && heads() === goes + ':' && toastIs(/^Opened the copy of First set$/), 8000);
    const drop = () => lines()[0].querySelector('[data-do="recoverDrop"]');
    await test('Throw away asks first, on Cancel, and says which one', () => { openShelf(false); drop().focus(); drop().click(); },
      () => asks()?.textContent.startsWith('Throw away the copy of Untitled? This can not be undone.') && document.activeElement.textContent === 'Cancel' && lines().length === 1);
    await test('Cancel keeps it', async () => { reply('Cancel'); await wait(300); }, () => lines().length === 1 && document.activeElement === drop() && !shelfOpen);
    await test('Throw away drops the one of its line, says so, and the focus is in the sheet', () => { drop().click(); reply('Throw away'); },
      () => recover().hidden && songIs('First set', true) && toastIs(/^Thrown away the copy of Untitled$/) && document.activeElement === inSheet('shelfOpen', 'First set'), 8000);

    // The board can not keep the copy that the question promised
    await test('nothing is done when the copy can not be kept, and that is said', async () => {
      inSheet('shelfNew').click();
      await until(() => /If not, the board keeps a copy\.$/.test(asks()?.querySelector('p').textContent));
      justBefore((real) => real('/__room?4000'));
      reply("Don't save");
    }, () => toastIs(/^The board is full, so no copy of the open song could be kept, and nothing was done/) && songIs('First set', true) && !asks(), 8000);
    await test('nor by Open', async () => { if ((await elsewhere({ do: 'open', name: 'Third', unsaved: 'copy', over: 0 })).ok) throw new Error('it was opened'); }, () => songIs('First set', true));
    await test('the next question says that it is lost', () => inSheet('shelfNew').click(), () => /If not, they are lost, as the board has no room for a copy\./.test(asks()?.textContent), 8000);
    await test("which Don't save does then", () => reply("Don't save"), () => songIs('', false) && toastIs(/^A new song is open$/), 8000);
    await fetch('/__room?12451840');
    await dropCopies();

    // Another page changes the open song, and this one has not heard of it yet
    await elsewhere({ do: 'open', name: 'First set' });
    await until(() => songIs('First set', false));
    justBefore((real) => real('/api/loops', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: JSON.stringify({ do: 'transpose', track: 0, unit: unitAt(1).id, by: 1, slot: loopAt(0).slot, changed: loopAt(0).changed }) }));
    await test('a change of another page just before is not dropped without a question', () => inSheet('shelfNew').click(),
      () => toastIs(/^The open song was changed just now and is not saved, so nothing was done/) && songIs('First set', true), 8000);
    await elsewhere({ do: 'new', unsaved: 'lose' });
    await until(() => songIs('', false));
  }

  // A song has loops of an instrument that is taken out of the band while it is open, or before
  async function instrumentAway() {
    const { id, name } = unitAt(2), missing = () => sheet().querySelector('.loop-missing')?.textContent || '';
    await putNotes(0, 1);
    await putNotes(1, 1);
    await until(() => songIs('', true));
    inSheet('shelfSaveAs').click();
    await until(() => asks());
    reply('Save', 'Duo');
    await until(() => songIs('Duo', false) && rows().includes('Duo'));  // the list comes after the state
    const size = () => shelfList.songs.find((s) => s.name === 'Duo').size, whole = size();
    await test('an instrument leaves: the sheet says that its loops are not here', () => post('/api/band', { do: 'remove', place: 2, id }),
      () => missing().startsWith('Loops of ' + name + ' in this song are not here.') && songIs('Duo', false), 8000);
    await test('Save asks before it drops them from the song', () => inSheet('shelfSave').click(),
      () => asks()?.textContent.startsWith('Duo has loops of ' + name + ' that are not here. Saving it drops them from it.') && document.activeElement.textContent === 'Cancel');
    await test('Cancel leaves the song as it is on the board', async () => { reply('Cancel'); await listSongs(); }, () => !asks() && size() === whole);
    await test('Save as keeps what is here under another name', async () => {
      inSheet('shelfSave').click();
      await until(() => asks());
      reply('Save as');
      await until(() => asks()?.querySelector('input')?.value === 'Duo 2');
      reply('Save');
    }, () => songIs('Duo 2', false) && !missing() && size() === whole, 8000);
    await test('Open says whose loops are not here', () => inSheet('shelfOpen', 'Duo').click(),
      () => songIs('Duo', false) && toastIs(new RegExp('^Opened Duo without the loops of ' + name + ', which are not here$')) && missing() !== '', 8000);
    await test('the question before New asks for them too', async () => {
      await cmd({ do: 'transpose', track: 0, by: 1 });
      await until(() => songIs('Duo', true));
      inSheet('shelfNew').click();
      await until(() => asks());
      reply('Save');
    }, () => /that are not here\. Saving it before a new song begins drops them/.test(asks()?.textContent), 8000);
    await test('and goes on after Save without them', () => reply('Save without them'), () => songIs('', false) && toastIs(/^Saved as Duo\. A new song is open$/) && size() < whole, 8000);
    for (const one of ['Duo', 'Duo 2']) await elsewhere({ do: 'delete', name: one });
    await post('/api/band', { do: 'add', id });
    await until(() => unitAt(2)?.here && loopAt(1).state !== 'empty', 8000);
    await post('/api/band', { do: 'rename', place: 2, id, name });
    await cmd({ do: 'clear', track: 1 });
    await until(() => songIs('', false) || loopAt(1).state === 'empty');
    if (songNow().unsaved) await elsewhere({ do: 'new', unsaved: 'lose' });
    await listSongs();
  }

  const row = (name) => [...sheet().querySelectorAll('.loop-songs tr')].find((r) => r.querySelector('.loop-name')?.textContent === name);
  async function songs() {
    const before = (await board(0)).map((e) => JSON.stringify(e)).sort().join();
    const loads = [];  // what each Load told the board
    const realFetch = window.fetch;
    window.fetch = (url, more) => {
      if (String(url).startsWith('/api/song/load')) loads.push(JSON.parse(more.body));
      return realFetch(url, more);
    };
    await test('a song without an order of scenes can not be played', null, () => songBar('songPlay').disabled && songBar('songStop').disabled
      && /No order of scenes/.test(all.querySelector('[data-show="songPlace"]').textContent));
    // Songs kept on the board
    await test('the File key at the top says the song has no name and is not saved', null, () => songIs('', true) && songKey().textContent === 'FileUntitled *' && songKey().getAttribute('aria-expanded') === 'false');
    await test('it opens a sheet with the songs on the board, none yet', () => songKey().click(),
      () => sheet().open && songKey().getAttribute('aria-expanded') === 'true' && /Songs you save on the board come up here to be opened\. Import MIDI brings one/.test(sheet().textContent) && /0 of 64 songs/.test(sheet().textContent));
    const words = () => [...sheet().querySelectorAll('button')].map((k) => k.textContent).join();
    await test('with none it has the commands of the open song, and says where songs to open come up', null,
      () => words() === 'New,Save,Save as,Import MIDI,Export MIDI,Close' && [...sheet().querySelectorAll('h2')].map((h) => h.textContent).join() === 'File, Untitled,Open a song' && !sheet().querySelector('table'));
    // What a song keeps of the instruments. The mock has no conductor, /__sounds says how many
    const keptLine = () => sheet().querySelector('.loop-kept')?.textContent || '';
    await test('the sheet says that Save keeps the sounds of the instruments', null, () => keptLine() === 'Save keeps the sounds of every instrument with the song.');
    await test('and how many a song keeps', () => fetch('/__sounds?2'), () => /^Keeps the sounds of 2 instruments\. Open and Play song set them again\.$/.test(keptLine()));
    await test('one is one instrument', () => fetch('/__sounds?1'), () => /sounds of 1 instrument\./.test(keptLine()));
    await fetch('/__sounds?0');
    await until(() => /^Save keeps/.test(keptLine()));
    await test('Save asks for a name, as the song has none', () => inSheet('shelfSave').click(), () => asks()?.querySelector('input') && /Save this song as/.test(asks().textContent));
    await test('and keeps it under that name', () => reply('Save', '  First set '),
      () => songIs('First set', false) && rows().join() === 'First set' && sheet().querySelector('.loop-open [data-name="First set"]') && toastIs(/Saved as First set/) && state.loops.song.title === 'First set', 8000);
    // What would be exported. The page may not fetch a blob: back, its rules allow no such thing
    let saved = null, blob = null;
    const click = HTMLAnchorElement.prototype.click, made = URL.createObjectURL;
    HTMLAnchorElement.prototype.click = function () { saved = { href: this.href, name: this.download }; };
    URL.createObjectURL = (b) => { blob = b; return made(b); };
    await test('all loops go out as one MIDI file with its name', () => inSheet('songSave').click(), () => saved?.name === 'First set.mid' && blob, 8000);
    HTMLAnchorElement.prototype.click = click;
    URL.createObjectURL = made;
    const ours = blob ? new Uint8Array(await blob.arrayBuffer()) : new Uint8Array();
    await test('and it is one', null, () => String.fromCharCode(...ours.slice(0, 4)) === 'MThd' && ours.length > 100);
    blob = null;
    URL.createObjectURL = (b) => { blob = b; return made(b); };
    HTMLAnchorElement.prototype.click = function () { saved = { href: this.href, name: this.download }; };
    saved = null;
    // As it was saved: with the date of the Save, which the list has, and not that of the export
    const kept = (await (await fetch('/api/songs')).json()).songs.find((one) => one.name === 'First set');
    const asSaved = new Uint8Array(await (await fetch('/api/song.mid?date=' + kept?.date)).arrayBuffer());
    await test('one kept on the board comes down as it was saved', () => inSheet('shelfExport', 'First set').click(),
      async () => saved?.name === 'First set.mid' && blob && asSaved.length > 100 && new Uint8Array(await blob.arrayBuffer()).join() === asSaved.join(), 8000);
    saved = null;
    await test('renamed, it is the open song still, and Enter says yes', async () => {
      inSheet('shelfRename', 'First set').click();
      await until(() => asks()?.querySelector('input')?.value === 'First set');
      asks().querySelector('input').value = '***';
      showShelf();  // drawn again while somebody types
      asks().querySelector('input').dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true }));
    }, () => songIs('***', false) && rows().join() === '***' && !asks(), 8000);
    await test('a name without letters still makes a name for the file', () => inSheet('songSave').click(), () => saved?.name === 'Song.mid', 8000);
    HTMLAnchorElement.prototype.click = click;
    URL.createObjectURL = made;
    await test('back to its name', async () => { inSheet('shelfRename', '***').click(); await until(() => asks()); reply('Rename', 'First set'); }, () => songIs('First set', false) && rows().join() === 'First set', 8000);
    await test('a name that is taken, also in other letters, is refused', async () => { inSheet('shelfSaveAs').click(); await until(() => asks()); reply('Save', 'FIRST SET'); },
      () => toastIs(/already/) && rows().join() === 'First set' && songIs('First set', false) && asks()?.querySelector('input').value === 'FIRST SET', 8000);
    reply('Cancel');
    await test('so is one with a dot at the end', async () => { inSheet('shelfSaveAs').click(); await until(() => asks()); reply('Save', 'Take two.'); },
      () => toastIs(/dot/) && rows().length === 1 && asks()?.querySelector('input').value === 'Take two.', 8000);
    reply('Cancel');
    await test('Save as keeps another, and opens it', async () => { inSheet('shelfSaveAs').click(); await until(() => asks()); reply('Save', '<b>Second</b>'); },
      () => songIs('<b>Second</b>', false) && rows().join() === '<b>Second</b>,First set' && /2 of 64 songs/.test(sheet().textContent), 8000);
    await test('names from the board are only text', null, () => !sheet().querySelector('b') && !songKey().querySelector('span b'));
    const keysOf = (name) => [...row(name).querySelectorAll('button')].filter((k) => !k.matches('.loop-name'));
    await test('a row begins with a lit Open, then the name, and has the four other keys at its end', null,
      () => keysOf('First set').map((k) => k.textContent).join() === 'Open,Rename,Duplicate,Export,Delete' && row('First set').querySelector('button') === keysOf('First set')[0] && keysOf('First set')[0].matches('.lit'));
    await test('that of the open song is marked, and its Open is not lit and says it opens it again', null,
      () => row('<b>Second</b>').matches('.loop-open') && keysOf('<b>Second</b>')[0].textContent === 'Open again' && !keysOf('<b>Second</b>')[0].matches('.lit') && !row('First set').matches('.loop-open'));
    if (matchMedia('(pointer: coarse)').matches) await test('all of them are large enough for a finger', null, () => keysOf('First set').every((k) => k.offsetWidth >= 40 && k.offsetHeight >= 40));
    const nasty = '<img src=x onerror=1>';
    await test('a song with the name of a picture is kept under it', async () => { inSheet('shelfSaveAs').click(); await until(() => asks()); reply('Save', nasty); },
      () => songIs(nasty, false) && rows().join() === '<b>Second</b>,' + nasty + ',First set', 8000);
    await test('and is text in the row, on the key at the top and in what is said', null,
      () => !document.querySelector('img') && row(nasty) && keysOf(nasty)[4].getAttribute('aria-label') === 'Delete ' + nasty && songKey().getAttribute('aria-label') === 'File, ' + nasty + ', saved' && toastIs(/^Saved as <img src=x onerror=1>$/));
    await test('Open in a row opens that one', () => keysOf('<b>Second</b>')[0].click(), () => songIs('<b>Second</b>', false) && toastIs(/^Opened <b>Second/), 8000);
    await test('so does its name', () => row(nasty).querySelector('.loop-name').click(), () => songIs(nasty, false), 8000);
    await test('after a change Open says it goes back to the saved one, and asks first', async () => {
      await cmd({ do: 'transpose', track: 0, by: 1 });
      await until(() => keysOf(nasty)[0].textContent === 'Open saved');
      keysOf(nasty)[0].click();
    }, () => asks() && asks().textContent.startsWith(nasty + ' has changes that are not saved. Save them before the saved ' + nasty + ' is opened? If not, the board keeps a copy.') && !sheet().querySelector('img') && songIs(nasty, true), 8000);
    await test("which Don't save does", () => reply("Don't save"), () => songIs(nasty, false) && keysOf(nasty)[0].textContent === 'Open again', 8000);
    await test('and it goes', async () => {
      keysOf('<b>Second</b>')[0].click();
      await until(() => songIs('<b>Second</b>', false));
      inSheet('shelfDelete', nasty).click();
      await until(() => asks());
      reply('Delete');
    }, () => rows().join() === '<b>Second</b>,First set', 8000);
    await test('Duplicate makes a copy with a number', () => inSheet('shelfDuplicate', '<b>Second</b>').click(),
      () => rows().join() === '<b>Second</b>,<b>Second</b> 2,First set' && toastIs(/Copied as <b>Second<\/b> 2/) && songIs('<b>Second</b>', false), 8000);
    await test('Delete asks first, and Cancel keeps it', async () => { inSheet('shelfDelete', '<b>Second</b> 2').click(); await until(() => asks()); reply('Cancel'); },
      () => !asks() && rows().length === 3);
    await test('Delete', async () => { inSheet('shelfDelete', '<b>Second</b> 2').click(); await until(() => asks() && /can not be undone/.test(asks().textContent)); reply('Delete'); },
      () => rows().length === 2 && toastIs(/Deleted/), 8000);
    await test('deleting the open song makes it new and not saved', async () => { inSheet('shelfDelete', '<b>Second</b>').click(); await until(() => asks()); reply('Delete'); },
      () => songIs('', true) && rows().join() === 'First set', 8000);
    await test('opening another asks first, as this one is not saved', () => inSheet('shelfOpen', 'First set').click(),
      () => asks() && asks().textContent.startsWith('The open song is not saved and has no name yet. Save it before First set is opened? If not, the board keeps a copy.') && [...asks().querySelectorAll('.key')].map((k) => k.textContent).join() === "Save,Don't save,Cancel");
    await test('Cancel leaves all as it was', () => reply('Cancel'), () => !asks() && songIs('', true));
    await test("Don't save opens it", async () => { inSheet('shelfOpen', 'First set').click(); await until(() => asks()); reply("Don't save"); },
      async () => songIs('First set', false) && (await board(0)).map((e) => JSON.stringify(e)).sort().join() === before, 8000);
    await test('New, with nothing to save, asks nothing', () => inSheet('shelfNew').click(), () => !asks() && songIs('', false) && units().every((u) => loopAt(u.place - 1).state === 'empty'), 8000);
    await test('a change makes it not saved', () => putNotes(0, 1), () => songIs('', true), 8000);
    await test('then New asks, and Save asks for a name first', async () => {
      inSheet('shelfNew').click();
      await until(() => asks());
      reply('Save');
      await until(() => asks()?.querySelector('input'));
      reply('Save', 'Third');
    }, () => rows().join() === 'First set,Third' && songIs('', false) && loopAt(0).state === 'empty' && toastIs(/^Saved as Third\. A new song is open$/), 8000);
    await questions();
    await twoCopies();
    await instrumentAway();
    await test('opened, a change, and Save puts it in its place without asking', async () => {
      inSheet('shelfOpen', 'Third').click();
      await until(() => songIs('Third', false));
      await cmd({ do: 'transpose', track: 0, by: 1 });
      await until(() => songIs('Third', true));
      inSheet('shelfSave').click();
    }, () => !asks() && songIs('Third', false) && rows().join() === 'First set,Third', 8000);
    await test('Escape closes the sheet', () => sheet().dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })), () => !sheet().open && songKey().getAttribute('aria-expanded') === 'false');
    // A restart of the board with changes that were not saved
    const restart = async () => {  // the connection goes with it, and comes back by itself
      const before = socket;
      await fetch('/__restart');
      await until(() => socket && socket !== before, 8000);
    };
    await test('after a restart a saved song is open again, and there is nothing to ask', restart, () => songIs('Third', false) && loopAt(0).state !== 'empty' && recover().hidden && !closing(), 8000);
    await test('closing the page asks while the song is not saved', async () => { await cmd({ do: 'transpose', track: 0, by: 1 }); await until(() => state.loops.song.unsaved); },
      () => closing(), 8000);
    const unsavedEvents = (await board(0)).map((e) => JSON.stringify(e)).join();
    await test('after a restart the changes are offered', restart,
      () => !recover().hidden && recover().textContent.startsWith('Unsaved changes of Third from before the restart:') && songIs('', true) && loopAt(0).state !== 'empty', 8000);
    await test('the loops are back too and in no saved song, so closing the page asks', null, () => closing());
    await test('and New, which says that they are kept beside the changes that wait', () => { openShelf(true); inSheet('shelfNew').click(); },
      () => /^The open song is not saved and has no name yet\. Save it before a new song begins\? If not, the board keeps a copy\./.test(asks()?.textContent), 8000);
    await test('Cancel keeps them', () => { reply('Cancel'); openShelf(false); }, () => songIs('', true) && loopAt(0).state !== 'empty');
    await test('Open puts them back, still not saved, and what was there takes their place', async () => {
      recover().querySelector('[data-do="recoverOpen"]').click();
      await until(() => /before the copy of Third is opened/.test(asks()?.textContent));
      reply("Don't save");
    }, async () => recover().textContent.startsWith('Unsaved changes of Untitled, kept when another song was opened:') && songIs('Third', true) && (await board(0)).map((e) => JSON.stringify(e)).join() === unsavedEvents, 8000);
    await test('after another restart both are there still', restart, () => recover().querySelectorAll('.loop-copy').length === 2 && songIs('', true), 8000);
    const newer = copyLines()[0]?.textContent;
    await test('two presses on Throw away throw one copy away, not the next one too', async () => {
      await wait(450);
      pressed(copyLines()[1].querySelector('[data-do="recoverDrop"]'));
      await until(() => asks());
      reply('Throw away');
      await until(() => copyLines().length === 1);
      openShelf(false);
      pressed(copyLines()[0].querySelector('[data-do="recoverDrop"]'), 1);
      await wait(300);
    }, () => copyLines().length === 1 && copyLines()[0].textContent === newer, 8000);
    await test('and when another page throws that one away meanwhile, the question is taken back', async () => {
      copyLines()[0].querySelector('[data-do="recoverDrop"]').click();
      await until(() => asks());
      await elsewhere({ do: 'forget' });
    }, () => !asks() && toastIs(/^The songs have changed meanwhile/) && recover().hidden && state.loops.song.copies.length === 0 && songIs('', true), 8000);
    await test('the board full is said', async () => {
      await fetch('/__room?4000');
      openShelf(true);
      await until(() => inSheet('shelfSaveAs'));
      await putNotes(0, 1);
      inSheet('shelfSaveAs').click();
      await until(() => asks());
      reply('Save', 'Big');
    }, () => toastIs(/board is full/) && rows().join() === 'First set,Third' && asks()?.querySelector('input').value === 'Big', 8000);
    reply('Cancel');
    await fetch('/__room?12451840');

    const other = midiFile([
      [named('<b>Lead</b>'), [0, 0x90, 60, 100], [240, 0x80, 60, 0], [0, 0x90, 64, 90], [240, 0x80, 64, 0], [1440, 0xB0, 7, 100]],
      [named('Kit'), [0, 0x99, 36, 120], [120, 0x89, 36, 0], [840, 0x99, 38, 110], [120, 0x89, 38, 0]],
    ]);
    await test('a file from elsewhere shows its parts', () => choose(other, 'other.mid'),
      () => !offerBox().hidden && offerBox().querySelectorAll('tr').length === 3 && /other\.mid/.test(offerBox().textContent), 8000);
    await test('names from the file are only text', null, () => !offerBox().querySelector('b') && offerBox().textContent.includes('<b>Lead</b>'));
    await test('each part can go to an instrument or be left out', () => {
      pick(offerBox().querySelector('[data-part="0"]'), '1');
      pick(offerBox().querySelector('[data-part="1"]'), '-1');
    }, () => offer.parts[0].to === 1 && offer.parts[1].to === -1 && [...offerBox().querySelector('[data-part="0"]').options].some((o) => o.textContent === unitName(2)));
    await test('its sounds are not taken unless asked', null, () => !offerBox().querySelector('[data-do="songPrograms"]').checked && offer.programs === false);
    await test('Import, it is in place of all loops', () => { if (inOffer('songLoad').textContent !== 'Import') throw new Error(inOffer('songLoad').textContent); return load(); },
      () => offerBox().hidden && loopAt(0).state === 'empty' && loopAt(1).state !== 'empty' && toastIs(/^Imported other\.mid/), 8000);
    await test('and the board was told so', null, () => loads.length === 1 && loads[0].programs === false && loads[0].to.join() === '1,-1' && loads[0].serial >= 0);
    await test('the notes are those of the file', null, async () => {
      const keys = (await (async () => { await inLine; const v = new DataView(await (await fetch('/api/loop?track=1&slot=' + loopAt(1).slot)).arrayBuffer()); return Array.from({ length: v.getUint16(4, true) }, (_, i) => readEvent(v, 8 + i * 8)); })())
        .filter((e) => e.kind === 0).map((e) => e.a).sort().join();
      return keys === '60,64';
    });
    if (state.clock.running) await post('/api/clock', { do: 'stop' });
    await test('with an order of scenes it can be played and stopped', async () => {
      await until(() => !songBar('songPlay').disabled);
      songBar('songPlay').click();
    }, () => state.loops.song.playing && state.clock.running && /Block 1 of/.test(all.querySelector('[data-show="songPlace"]').textContent) && !songBar('songStop').disabled, 8000);
    await test('stop', () => songBar('songStop').click(), () => !state.loops.song.playing && songBar('songStop').disabled, 8000);
    await test('its sounds too, when asked', async () => {
      choose(other, 'other.mid');
      await until(() => offer && !offerBox().hidden);
      offerBox().querySelector('[data-do="songPrograms"]').click();
      await until(() => offer.programs === true);
      await load();
    }, () => offerBox().hidden && loads.length === 2 && loads[1].programs === true && loads[1].unsaved === 'copy' && loadAsked, 8000);
    await test('the question about a file is taken back when another one comes', async () => {
      choose(other, 'a.mid');
      await until(() => offer && !offerBox().hidden);
      inOffer('songLoad').click();
      await until(() => /before a\.mid is imported/.test(asks()?.textContent));
      choose(other, 'b.mid');
    }, () => !asks() && toastIs(/taken back/) && offer?.file === 'b.mid' && loads.length === 2, 8000);
    inOffer('songCancel').click();
    await test('a file that somebody else sent meanwhile is said, and nothing is loaded', async () => {
      choose(other, 'other.mid');
      await until(() => offer && !offerBox().hidden);
      await realFetch('/api/song', { method: 'POST', headers: { 'X-QuantumSID': '1', 'Content-Type': 'audio/midi' }, body: other });
      await load();
    }, () => toastIs(/another file since/) && !offerBox().hidden && loads.length === 3, 8000);
    inOffer('songCancel').click();

    await test('our own file goes back as it was', () => choose(ours), () => !offerBox().hidden && /Saved by a band/.test(offerBox().textContent) && !offerBox().querySelector('table'), 8000);
    let got = '';
    await test('loaded', load, async () => {
      got = (await board(0)).map((e) => JSON.stringify(e)).sort().join();
      return offerBox().hidden && loopAt(0).state !== 'empty' && got === before;
    }, 8000, () => JSON.stringify({ hidden: offerBox().hidden, state: loopAt(0).state, toast: $('toast').textContent, got: got.slice(0, 400), before: before.slice(0, 400) }));
    await test('with the name in the file, as a new song that is not saved', null, () => state.loops.song.title === 'First set' && songIs('', true));
    // One of ours with a note changed by another program, and one cut short
    const first = (await board(0)).find((e) => e.kind === 0);
    const changed = ours.slice();
    let at = -1;
    for (let i = 14; first && i + 2 < changed.length && at < 0; i++) if ((changed[i] & 0xF0) === 0x90 && changed[i + 1] === first.a && changed[i + 2] === first.b) at = i;
    if (at >= 0) changed[at + 2] = first.b > 1 ? first.b - 1 : 2;
    await test('one of ours changed elsewhere says so, and its parts are chosen here', () => choose(changed, 'changed.mid'),
      () => at >= 0 && offer && !offer.ours && !offerBox().hidden && /changed elsewhere/.test(offerBox().textContent) && offerBox().querySelector('table'), 8000);
    const own = String.fromCharCode(...ours).indexOf('QBnd');
    await test('one that is cut short says so', () => choose(ours.slice(0, own - 6), 'cut.mid'),
      () => own > 20 && offer && !offerBox().hidden && /could not be read/.test(offerBox().textContent), 8000);
    inOffer('songCancel').click();

    await test('what is not a MIDI file is refused by the board', () => choose(new TextEncoder().encode('hello, not music')), () => offerBox().hidden && $('toast').classList.contains('show')
      && !/Imported/.test($('toast').textContent), 8000);
    let asked = 0;
    const real = window.fetch;
    window.fetch = (url, more) => { asked += String(url).startsWith('/api/song'); return real(url, more); };
    await test('one too large is not even sent', () => choose(new Uint8Array(512 * 1024 + 1)), () => toastIs(/larger than 512 KB/) && asked === 0);
    window.fetch = real;
    // The board answers before it reads and closes the connection, so the browser may not even see the answer
    await test('nor is one by another way', async () => {
      asked = await fetch('/api/song', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: new Uint8Array(512 * 1024 + 1) }).then((r) => r.status, () => 'cut');
    }, () => asked === 413 || asked === 'cut');
    await test('Cancel forgets the file', async () => { choose(other); await until(() => !offerBox().hidden); inOffer('songCancel').click(); }, () => offerBox().hidden && offer === null);
    window.fetch = realFetch;
    await test('still no errors', null, () => !problems.length);
  }

  // The steps and the roll above them are one window over a long loop, which goes with it
  // A loop of `bars` that plays, with a loop of 3 bars on the second instrument beside it if `other`
  // A skin changes colours and shapes, never where a control of the Looper is or how large, with
  // the song sheet closed and open, as skinsKeepTheLayout() of page_test.js does for the Band page.
  // Once more in Default after each skin, so that what moves by itself is left out
  async function skins() {
    const controls = () => [...all.querySelectorAll('button, a[href], input, select, textarea, summary, [role="tab"], [tabindex="0"]')]
      .filter((n) => n.getClientRects().length && n.checkVisibility());
    const shape = () => new Map(controls().map((n) => {
      const r = n.getBoundingClientRect();
      return [n, [r.left, r.top, r.width, r.height]];
    }));
    const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    const coarse = matchMedia('(pointer: coarse)').matches;
    const kept = localStorage.getItem('qsid-skin');
    const named = (n) => n.dataset.do || n.id || n.getAttribute('aria-label') || n.textContent.trim().slice(0, 20) || n.tagName;
    const bad = [];
    const look = (where) => {
      return (async () => {
        for (const [, id] of SKIN.list) {
          if (id === 'default') continue;
          SKIN.pick('default');
          await frame();
          const base = shape();
          SKIN.pick(id);
          await frame();
          const now = shape();
          SKIN.pick('default');
          await frame();
          const again = shape();
          for (const [n, r] of base) {
            const still = again.get(n);
            if (!still || still.some((v, i) => Math.abs(v - r[i]) > 0.5)) continue;
            const m = now.get(n);
            if (!m) bad.push(id + ' hides ' + named(n) + ' ' + where);
            else if (m.some((v, i) => Math.abs(v - r[i]) > 0.5)) bad.push(id + ' moves ' + named(n) + ' ' + where);
            else if (coarse && Math.min(r[2], r[3]) >= 44 && Math.min(m[2], m[3]) < 44) bad.push(id + ' makes ' + named(n) + ' smaller than 44 px');
          }
        }
      })();
    };
    await test('no skin moves a control of the Looper, its undo keys included, or makes it smaller', async () => {
      try {
        if (songKey().getAttribute('aria-expanded') === 'true') songKey().click();  // songs() may leave it open
        await until(() => songKey().getAttribute('aria-expanded') !== 'true');
        await look('with the sheet closed');
        if (songKey().getAttribute('aria-expanded') !== 'true') songKey().click();
        await until(() => songKey().getAttribute('aria-expanded') === 'true' && all.querySelector('.loop-shelf[open] button'));
        await look('in the song sheet');
      } finally {
        if (songKey().getAttribute('aria-expanded') === 'true') songKey().click();
        SKIN.pick(kept || 'default');
        if (!kept) localStorage.removeItem('qsid-skin');
      }
      if (bad.length) throw new Error(bad.length + ': ' + bad.slice(0, 12).join('; '));
    }, () => songKey().getAttribute('aria-expanded') !== 'true', 60000);
  }

  async function following(bars, other) {
    if (state.clock.running) {
      up('halt').click();
      await until(() => !state.clock.running);
    }
    if (trackNow()) {
      type('F1');
      await until(() => trackNow() === 0);
    }
    for (const [track, length] of other ? [[0, bars], [1, 3]] : [[0, bars]]) {
      await cmd({ do: 'clear', track });
      await until(() => loopAt(track).state === 'empty');
      await cmd({ do: 'length', track, bars: length });
      await until(() => loopAt(track).bars === length);
      await putNotes(track, 1);
      await until(() => loopAt(track).events === 1);
    }
    await until(() => copyNow()?.bars === bars);
    pick(up('tempo'), '240');
    await until(() => state.clock.tempo === 24000);
    const shown = () => [...all.querySelectorAll('.loop-one .loop-bar:not(.loop-far) > p')].map((n) => Number(n.textContent.replace('Bar ', '')));
    const band = () => all.querySelector('.loop-one .loop-window');
    const k = Math.min(page.bars, bars);
    const of = ' (' + bars + ' bars, ' + k + ' shown' + (other ? ', two loops play' : '') + ')';
    const from = (first) => Array.from({ length: k }, (_, i) => first + i + 1).join();
    await test('a long loop shows a window of its bars, marked on the roll' + of, () => at(0, 0), () => shown().join() === from(0) && band().hidden === (k >= bars) && band().dataset.from === '1' && band().dataset.to === String(k));
    // Stopped, the window goes with the cursor. That does not turn Follow off
    const down = Math.min(4, bars - 1);
    await test('stopped, the cursor takes the window along and Follow stays on' + of, () => { for (let i = 0; i < down; i++) type('PageDown'); },
      () => follow && cursor.row === down * perBar() && shown().includes(down + 1));
    for (const [track] of other ? [[1], [0]] : [[0]]) {
      await cmd({ do: 'play', track });
      await until(() => loopAt(track).state === 'waiting');
    }
    document.activeElement.blur();  // the window comes back to a cursor that has the focus, see reader()
    up('run').click();
    // At bar 5 of 8 with 4 shown: 3 to 6. Never back while it plays, and at the end bar 1 again
    const bar = () => { const h = headOf(0); return h < 0 ? -1 : Math.floor(h / barTicks()); };
    const firstAt = (b) => Math.min(Math.max(b - Math.max(0, k - 2), 0), bars - k);
    const wrong = [];
    const order = [...Array(bars).keys(), 0, 1];
    let slower = false, otherPlayed = false;
    for (const [i, b] of order.entries()) {
      if (!await comes(() => bar() === b, 4000)) {
        wrong.push('bar ' + (b + 1) + ' never came');
        break;
      }
      const agree = await comes(() => {
        const s = shown(), lit = all.querySelector('.loop-one .loop-row.playing')?.closest('.loop-bar')?.firstChild.textContent;
        return s.join() === from(firstAt(b)) && lit === 'Bar ' + (b + 1) && band().dataset.from === String(s[0]) && band().dataset.to === String(s[s.length - 1])
          && Math.abs(parseFloat(band().style.left) - ((s[0] - 1) / bars) * 100) < 0.01 && Math.abs(parseFloat(band().style.width) - (k / bars) * 100) < 0.01;
      }, 300);
      if (!agree) wrong.push('at bar ' + (b + 1) + ' shown ' + shown().join(' ') + ', marked ' + band().dataset.from + ' to ' + band().dataset.to);
      if (k < bars && !(inOne('previousBars').disabled && inOne('nextBars').disabled)) wrong.push('at bar ' + (b + 1) + ' the window can be moved by hand');
      otherPlayed = otherPlayed || headOf(1) >= 0;
      if (i === 1) {  // Escape while it plays leaves Follow on, also with the cursor out of the window
        type('Escape');
        if (!follow) wrong.push('Escape at bar ' + (b + 1) + ' turned Follow off');
        if (!document.activeElement.closest('.loop-sheet')) wrong.push('Escape at bar ' + (b + 1) + ' did not go to the steps');
        // It has the focus now, and the window must stay all the same when the band stops: the focus was nowhere
      }
      if (i === Math.floor(bars / 2)) {  // a slower tempo in the middle of a bar
        pick(up('tempo'), '180');
        slower = true;
      }
    }
    if (other && !otherPlayed) wrong.push('the other loop never played');
    if (slower && state.clock.tempo !== 18000) wrong.push('the tempo did not change');
    results.push((wrong.length ? 'FAIL  ' : 'ok    ') + 'the steps and the roll go with the loop bar by bar, and start again at bar 1' + of + (wrong.length ? ': ' + wrong.join('; ') : ''));
    up('halt').click();
    await until(() => !state.clock.running);
    // Where it stopped the window stays, also when the page draws it again
    await wait(100);
    const there = shown().join();
    await test('stopped, the cursor is in the window and nothing jumps when it is drawn again' + of, async () => { size = ''; await wait(200); },
      () => shown().join() === there && inWindow(barNow()));
    if (k < bars) {
      const stoppedAt = shown()[0] - 1, later = Math.min(stoppedAt + k, bars - k), earlier = Math.max(0, later - k);
      await test('stopped, the window moves by hand' + of, () => inOne('nextBars').click(), () => later > stoppedAt && shown().join() === from(later) && band().dataset.from === String(later + 1), 5000,
        () => 'it stopped at ' + stoppedAt + ', ' + shown().join() + ' are shown, the cursor is in bar ' + (barNow() + 1) + ', the key is ' + (inOne('nextBars').disabled ? 'off' : 'on'));
      await test('and back' + of, () => inOne('previousBars').click(), () => shown().join() === from(earlier) && band().dataset.from === String(earlier + 1));
    }
    if (other) {
      await cmd({ do: 'clear', track: 1 });
      await until(() => loopAt(1).state === 'empty');
    }
    pick(up('tempo'), '120');
    await until(() => state.clock.tempo === 12000);
    await test('still no errors, after the window' + of, null, () => !problems.length);
  }

  // Bars picked on the pictures, dragged and edited in their panel
  async function barsDragged() {
    const B = barTicks();
    const note = (at, a) => [at, 240, 0, 0, a, 100].join(' ');
    // The loop of a track as given, straight to the board, and then on the page too
    async function loopIs(track, bars, events) {
      await cmd({ do: 'clear', track });
      await until(() => !loopAt(track).events);
      if (loopAt(track).bars !== bars) await cmd({ do: 'length', track, bars });
      await until(() => loopAt(track).bars === bars);
      if (events.length) {
        const data = new DataView(new ArrayBuffer(16 + events.length * 17));
        data.setUint8(0, track);
        data.setUint16(2, events.length, true);
        data.setUint32(4, loopAt(track).changed, true);
        for (let i = 0; i < 6; i++) data.setUint8(8 + i, parseInt(unitOf(track).slice(2 * i, 2 * i + 2), 16) || 0);
        events.forEach((e, i) => {
          const [at_, length, kind, column, a, b] = e.split(' ').map(Number);
          data.setUint8(16 + i * 17, 2);
          writeEvent(data, 16 + i * 17 + 9, { at: at_, length, kind, column, a, b });
        });
        const reply = await request('/api/loop', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: data.buffer });
        await until(() => loopAt(track).changed >= reply.changed);
      }
      await until(() => copies.get(track)?.changed === loopAt(track).changed && copies.get(track).bars === bars && keyOf(track, bars - 1, track !== trackNow()));
    }
    const hasOn = async (track, wanted) => {
      const there = (await board(track)).map((e) => [e.at, e.length, e.kind, e.column, e.a, e.b].join(' '));
      return there.sort().join(', ') === [...wanted].sort().join(', ');
    };
    const keyOf = (track, bar, mini = false) => all.querySelector((mini ? '.loop-list [data-track="' + track + '"] [data-draw="mini"]' : '.loop-one [data-draw="roll"]') + ' .loop-barkey[data-bar="' + bar + '"]');
    const centre = (k) => {
      const r = k.getBoundingClientRect();
      if (r.bottom < 0 || r.top > innerHeight || r.right < 0 || r.left > innerWidth) throw new Error('a bar is out of sight');
      return { clientX: r.left + r.width / 2, clientY: r.top + r.height / 2 };
    };
    const pointer = (type, k, more = {}) => k.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 7, pointerType: 'mouse', button: 0,
      buttons: type === 'pointerup' ? 0 : 1, isPrimary: true, ...centre(k), ...more }));
    const clickBar = (k, more = {}) => { pointer('pointerdown', k, more); pointer('pointerup', k, more); };
    async function drag(from, to, more = {}) {
      pointer('pointerdown', from, more);
      pointer('pointermove', from, { ...more, clientX: centre(from).clientX + DRAG_PX + 4 });
      pointer('pointermove', to, more);
      pointer('pointerup', to, more);
      await inLine;
    }
    const panel = () => all.querySelector('.loop-barpanel');
    const inPanel = (what, data = '') => panel().querySelector('[data-do="' + what + '"]' + data);
    const steps = () => state.loops.past.changes;
    const seen = (track) => () => JSON.stringify({ picked: bars, events: copies.get(track)?.events.map((e) => e.at + ' ' + e.a), said: $('toast').textContent,
      under: (() => { const k = keyOf(track, 3); if (!k) return 'no key'; const c = centre(k), n = document.elementFromPoint(c.clientX, c.clientY); return n === k ? 'the key' : n && [n.tagName, n.id, n.className].join(' '); })() });
    const said = (what) => panel().querySelector('[data-show="' + what + '"]').textContent;
    scrollTo(0, 0);
    const offer = $('guide-offer');
    await test('the offer of the guide on a first visit covers no bar', null, () => {
      if (!offer || offer.hidden) return true;
      const o = offer.getBoundingClientRect();
      return $$('.loop-barkey', all).every((k) => {
        const r = k.getBoundingClientRect();
        return r.right <= o.left || r.left >= o.right || r.bottom <= o.top || r.top >= o.bottom;
      });
    });
    if (offer) offer.style.visibility = 'hidden';  // which keeps its room in the page where it stands in it
    if (state.clock.running) DO.halt();
    await until(() => !state.clock.running);
    const A = note(0, 60), N2 = note(B, 62), N3 = note(2 * B, 64);
    await loopIs(0, 4, [A, N2, N3]);
    await loopIs(1, 2, []);
    await test('a key for each bar over the pictures, the big one and the small ones', null, () => all.querySelectorAll('.loop-one .loop-barkey').length === 4
      && all.querySelectorAll('.loop-list [data-track="1"] .loop-barkey').length === 2 && keyOf(0, 0).getAttribute('aria-label') === 'Bar 1 of ' + nameOf(0));
    moveTo({ row: 1, field: 2 });
    await test('a click on a bar picks it and opens its panel beside it, and the cursor goes to its first step', () => clickBar(keyOf(0, 1)), () => !panel().hidden && bars?.from === 1 && bars.count === 1
      && cursor.row === perBar() && cursor.field === 2
      && keyOf(0, 1).getAttribute('aria-pressed') === 'true' && keyOf(0, 0).getAttribute('aria-pressed') === 'false' && said('barsWhat') === 'Bar 2 of ' + nameOf(0));
    await test('the panel is in the window', null, () => {
      const r = panel().getBoundingClientRect();
      return r.left >= 0 && r.right <= innerWidth && r.top >= 0 && r.width > 100;
    });
    const inWindow_ = () => {
      const r = panel().getBoundingClientRect();
      return !panel().hidden && r.left >= 0 && r.right <= innerWidth && r.top >= 0 && r.bottom <= innerHeight;
    };
    await test('beside the last bar too, and still in the window', async () => { clickBar(keyOf(0, 3)); await wait(50); }, () => bars?.from === 3 && inWindow_());
    clickBar(keyOf(0, 1));
    await test('Shift and a click picks the bars between', () => clickBar(keyOf(0, 3), { shiftKey: true }), () => bars?.from === 1 && bars.count === 3 && cursor.row === perBar() && said('barsWhat') === 'Bars 2 to 4 of ' + nameOf(0));
    await test('a finger held on a bar and a tap on another pick the bars between', async () => {
      pointer('pointerdown', keyOf(0, 2), { pointerType: 'touch' });
      await wait(LONG_MS + 150);
      pointer('pointerup', keyOf(0, 2), { pointerType: 'touch' });
      await wait(50);
      clickBar(keyOf(0, 0), { pointerType: 'touch' });
    }, () => bars?.from === 0 && bars.count === 3 && !panel().hidden);
    await test('Escape puts the panel away', () => type('Escape'), () => panel().hidden && !bars && keyOf(0, 0).getAttribute('aria-pressed') === 'false');
    heard.length = 0;
    await test('Enter on a bar key picks it too, as the keys of the computer click it, and says where the cursor is', () => keyOf(0, 2).click(), () => !panel().hidden && bars?.from === 2 && bars.count === 1
      && cursor.row === 2 * perBar() && heard.join() === 'The cursor is at bar 3, beat 1', 3000, () => heard.join(' / '));
    await test('a letter goes into that bar then', () => { all.querySelector('.loop-one .loop-barkey[data-bar="2"]').focus(); moveTo({ row: cursor.row, field: 0 }); type('KeyX'); }, () => hasOn(0, [A, N2, note(2 * B, 62)]), 5000, seen(0));
    type('KeyZ', { ctrlKey: true });
    await until(() => hasOn(0, [A, N2, N3]));
    keyOf(0, 2).click();
    heard.length = 0;
    await test('a bar of another loop than that of the steps leaves the cursor where it is, and says so', () => keyOf(1, 1, true).click(), () => bars?.track === 1 && trackNow() === 0 && cursor.row === 2 * perBar()
      && heard.join() === 'The steps stay at ' + nameOf(0) + ', pattern 1', 3000, () => heard.join(' / '));
    keyOf(0, 2).click();
    await test('a press whose end never came does not hold up the next one', () => {
      pointer('pointerdown', keyOf(0, 0), { pointerId: 8 });
      clickBar(keyOf(0, 3));
    }, () => bars?.from === 3 && bars.count === 1 && !panel().hidden);
    type('Escape');
    await test('a finger that swipes over the small pictures scrolls, and moves no bars', async () => {
      pointer('pointerdown', keyOf(0, 0, true), { pointerType: 'touch' });
      pointer('pointermove', keyOf(1, 0, true), { pointerType: 'touch' });
      pointer('pointerup', keyOf(1, 0, true), { pointerType: 'touch' });
      await inLine;
      await wait(300);
    }, async () => !grab && !all.querySelector('.loop-ghost') && await hasOn(0, [A, N2, N3]) && await hasOn(1, [])
      && getComputedStyle(keyOf(0, 0, true)).touchAction === 'pan-y' && getComputedStyle(keyOf(0, 0)).touchAction === 'none', 5000, seen(1));
    await test('a pen that swipes over the small pictures scrolls too, as the browser takes it for a finger there', async () => {
      pointer('pointerdown', keyOf(0, 0, true), { pointerType: 'pen' });
      pointer('pointermove', keyOf(1, 0, true), { pointerType: 'pen' });
      pointer('pointerup', keyOf(1, 0, true), { pointerType: 'pen' });
      await inLine;
      await wait(300);
    }, async () => !grab && !all.querySelector('.loop-ghost') && await hasOn(0, [A, N2, N3]) && await hasOn(1, []));
    // Whether the page holds a touch still: only one that began on the small pictures, and only while a press there is long
    const held = (n) => {
      const e = new Event('touchmove', { bubbles: true, cancelable: true });
      n.dispatchEvent(e);
      return e.defaultPrevented;
    };
    const longPress = async () => {
      pointer('pointerdown', keyOf(0, 1, true), { pointerType: 'touch' });
      await wait(LONG_MS + 150);
    };
    await test('a long press on a small picture holds the list still, and no touch elsewhere', longPress,
      () => grab?.long && held(keyOf(0, 1, true)) && !held(document.querySelector('header.top')));
    await test('another pointer that goes down ends a press whose end never came, which holds nothing still any more', () => {
      document.body.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, cancelable: true, pointerId: 9, pointerType: 'touch' }));
    }, () => !grab && !held(keyOf(0, 1, true)));
    type('Escape');
    await test('so does the window that loses the focus', async () => { await longPress(); dispatchEvent(new Event('blur')); }, () => !grab && !held(keyOf(0, 1, true)));
    type('Escape');
    await test('and the page that is put away', async () => { await longPress(); document.dispatchEvent(new Event('visibilitychange')); }, () => !grab && !held(keyOf(0, 1, true)));
    type('Escape');
    let undosWere = state.loops.past.changes;
    await test('after a long press the finger drags from there', async () => {
      pointer('pointerdown', keyOf(0, 1, true), { pointerType: 'touch' });
      await wait(LONG_MS + 150);
      pointer('pointermove', keyOf(1, 0, true), { pointerType: 'touch' });
      pointer('pointerup', keyOf(1, 0, true), { pointerType: 'touch' });
      await inLine;
    }, async () => await hasOn(0, [A, N3]) && await hasOn(1, [note(0, 62)]));
    await until(() => state.loops.past.changes > undosWere);
    up('undo').click();
    await until(async () => await hasOn(0, [A, N2, N3]) && await hasOn(1, []));
    const errorsWere = problems.length;
    await test('Escape in the middle of a drag ends it, and the rest of it moves nothing', async () => {
      pointer('pointerdown', keyOf(0, 0));
      pointer('pointermove', keyOf(0, 2));
      type('Escape');
      pointer('pointermove', keyOf(0, 3));
      pointer('pointerup', keyOf(0, 3));
      await inLine;
      await wait(300);
    }, async () => problems.length === errorsWere && !grab && !bars && !all.querySelector('.loop-ghost, .loop-drop') && await hasOn(0, [A, N2, N3]), 5000,
    () => problems.slice(errorsWere).join('; '));
    await test('while it is dragged, it shows where it goes, and a drag that is broken off moves nothing', async () => {
      pointer('pointerdown', keyOf(0, 0));
      pointer('pointermove', keyOf(0, 2));
      await until(() => keyOf(0, 2).classList.contains('loop-drop') && /Move bar 1 to bar 3/.test(all.querySelector('.loop-ghost')?.textContent));
      pointer('pointercancel', keyOf(0, 2));
      await inLine;
    }, async () => !all.querySelector('.loop-ghost') && !all.querySelector('.loop-drop') && await hasOn(0, [A, N2, N3]));
    let before = steps();
    await test('dragged, a bar moves and takes the place of what was there', () => drag(keyOf(0, 0), keyOf(0, 2)), () => hasOn(0, [N2, note(2 * B, 60)])
      && bars?.from === 2 && keyOf(0, 2).getAttribute('aria-pressed') === 'true');
    await test('in one step for undo, which takes it all back', async () => { await until(() => steps() === before + 1); up('undo').click(); }, () => hasOn(0, [A, N2, N3]));
    before = steps();
    let asked = 0;
    await test('dropped where it is, nothing happens and nothing is sent', async () => {
      const real = window.fetch;
      window.fetch = (url, more) => { asked += String(url).startsWith('/api/loops'); return real(url, more); };
      try { await drag(keyOf(0, 1), keyOf(0, 1)); } finally { window.fetch = real; }
    }, async () => { await wait(300); return !asked && steps() === before && await hasOn(0, [A, N2, N3]); });
    await test('with Alt it is copied', () => drag(keyOf(0, 1), keyOf(0, 3), { altKey: true }), () => hasOn(0, [A, N2, N3, note(3 * B, 62)]), 5000, seen(0));
    await test('and with Ctrl', () => drag(keyOf(0, 0), keyOf(0, 3), { ctrlKey: true }), () => hasOn(0, [A, N2, N3, note(3 * B, 60)]));
    await test('or with Copy in the panel, which the browser keeps', async () => {
      clickBar(keyOf(0, 2));
      inPanel('barCopy').click();
      await until(() => inPanel('barCopy').getAttribute('aria-pressed') === 'true');
      await drag(keyOf(0, 2), keyOf(0, 0));
    }, async () => await hasOn(0, [note(0, 64), N2, N3, note(3 * B, 60)]) && String(recall('loop-bar-copy')) === '1');
    await test('Copy off moves again', async () => {
      clickBar(keyOf(0, 0));
      inPanel('barCopy').click();
      await until(() => inPanel('barCopy').getAttribute('aria-pressed') === 'false');
      await drag(keyOf(0, 3), keyOf(0, 1));
    }, () => hasOn(0, [note(0, 64), note(B, 60), N3]));
    await loopIs(0, 4, [A, N2, N3]);
    before = steps();
    await test('onto the loop of another instrument the notes go there as they are', () => drag(keyOf(0, 1), keyOf(1, 0, true)),
      async () => await hasOn(0, [A, N3]) && await hasOn(1, [note(0, 62)]) && bars?.track === 1 && bars.from === 0);
    await test('a loop too short for them gets longer', async () => { clickBar(keyOf(0, 0)); clickBar(keyOf(0, 2), { shiftKey: true }); await drag(keyOf(0, 0), keyOf(1, 1, true)); },
      async () => loopAt(1).bars === 4 && await hasOn(1, [note(0, 62), note(B, 60), note(3 * B, 64)]) && await hasOn(0, []));
    await test('and one undo takes back the move in both loops', async () => { await until(() => steps() === before + 2); up('undo').click(); },
      async () => await hasOn(0, [A, N3]) && await hasOn(1, [note(0, 62)]) && loopAt(1).bars === 2);
    await test('Undo says what it takes back', null, () => state.loops.past.undo?.what === 'move' && /move of bars/.test(up('undo').title));
    await loopIs(0, 2, [note(100, 60)]);
    await loopIs(1, 2, []);
    await test('right after a drop into another loop, an edit there names the number it has now', async () => {
      const was = loopAt(1).changed;
      await drag(keyOf(0, 0), keyOf(1, 1, true));
      // As if the state that says the new number had not come yet, which on the board it may not have
      state = { ...state, loops: { ...state.loops, tracks: state.loops.tracks.map((l, i) => (i === 1 ? { ...l, changed: was } : l)) } };
      inPanel('barGrid', '[data-grid="240"]').click();
      inPanel('barStrength', '[data-strength="100"]').click();
      inPanel('barQuantise').click();
      await inLine;
    }, async () => bars?.track === 1 && await hasOn(1, [note(B, 60)]) && !toastIs(/changed meanwhile/), 5000, seen(1));
    await loopIs(0, 2, [note(100, 60)]);
    await loopIs(1, 2, []);
    let took = 0;
    await test('a drop into another loop whose number does not come says so, and holds up what comes after it no longer than NUMBER_MS', async () => {
      const real = window.fetch;
      window.fetch = (url, more) => (String(url).startsWith('/api/loop?track=1') ? new Promise((_, no) => more?.signal?.addEventListener('abort', () => no(more.signal.reason))) : real(url, more));
      const t0 = performance.now();
      try {
        await drag(keyOf(0, 0), keyOf(1, 1, true));
        took = performance.now() - t0;
      } finally {
        window.fetch = real;
      }
    }, () => toastIs(/did not say in time how the loop of/) && took > 0 && took < NUMBER_MS + 1000, 5000, () => 'took ' + Math.round(took) + ' ms, said ' + $('toast').textContent);
    await loopIs(0, 4, [A, N3]);
    await loopIs(1, 2, [note(0, 62)]);
    await test('a drag that begins on a loop that is gone meanwhile moves nothing, also not the bars picked in another', async () => {
      clickBar(keyOf(1, 0, true));
      await until(() => bars?.track === 1 && bars.from === 0);
      before = steps();
      const kept = copies.get(0);
      pointer('pointerdown', keyOf(0, 1));
      copies.delete(0);  // as if its loop had gone between the press and the move
      pointer('pointermove', keyOf(0, 1), { clientX: centre(keyOf(0, 1)).clientX + DRAG_PX + 4 });
      const ghost = !!all.querySelector('.loop-ghost');
      pointer('pointermove', keyOf(0, 3));
      pointer('pointerup', keyOf(0, 3));
      copies.set(0, kept);
      await inLine;
      await wait(300);
      if (ghost) throw new Error('it was dragged');
    }, async () => !grab && !all.querySelector('.loop-ghost') && bars?.track === 1 && steps() === before && await hasOn(0, [A, N3]) && await hasOn(1, [note(0, 62)]));
    type('Escape');
    await test('while an instrument records, its bars stay where they are', async () => {
      await cmd({ do: 'record', track: 1, on: true });
      await until(() => ['armed', 'recording'].includes(loopAt(1).state));
      before = steps();
      await drag(keyOf(0, 0), keyOf(1, 1, true));
    }, async () => toastIs(/Stop recording first/) && await hasOn(0, [A, N3]) && await hasOn(1, [note(0, 62)]) && steps() === before, 5000,
    () => JSON.stringify({ said: $('toast').textContent, state: loopAt(1).state, steps: steps(), before, picked: bars }));
    await cmd({ do: 'record', track: 1, on: false });
    await until(() => !['armed', 'recording', 'over'].includes(loopAt(1).state));
    if (state.clock.running) DO.halt();
    await until(() => !state.clock.running);
    await loopIs(0, 2, [note(50, 60), note(B + 100, 62), note(B + 700, 64)]);
    await test('Quantise in the panel moves the starts of the bars picked to the grid', async () => {
      clickBar(keyOf(0, 1));
      inPanel('barGrid', '[data-grid="480"]').click();
      inPanel('barStrength', '[data-strength="100"]').click();
      await until(() => inPanel('barGrid', '[data-grid="480"]').getAttribute('aria-pressed') === 'true');
      inPanel('barQuantise').click();
    }, () => hasOn(0, [note(50, 60), note(B, 62), note(B + 480, 64)]));
    await test('half way with 50%', async () => {
      clickBar(keyOf(0, 0));
      inPanel('barGrid', '[data-grid="240"]').click();
      inPanel('barStrength', '[data-strength="50"]').click();
      await until(() => inPanel('barStrength', '[data-strength="50"]').getAttribute('aria-pressed') === 'true');
      inPanel('barQuantise').click();
    }, () => hasOn(0, [note(25, 60), note(B, 62), note(B + 480, 64)]));
    await test('the grid is kept', null, () => String(recall('loop-bar-grid')) === '240' && String(recall('loop-bar-strength')) === '50');
    await test('triplets have their names', null, () => inPanel('barGrid', '[data-grid="320"]').getAttribute('aria-label') === '1/8 triplets' && inPanel('barGrid', '[data-grid="160"]'));
    await loopIs(0, 2, [A, N2]);
    await test('Quantise with nothing to move says so', async () => {
      clickBar(keyOf(0, 0));
      inPanel('barGrid', '[data-grid="240"]').click();
      inPanel('barStrength', '[data-strength="100"]').click();
      await until(() => inPanel('barStrength', '[data-strength="100"]').getAttribute('aria-pressed') === 'true');
      inPanel('barQuantise').click();
      await inLine;
    }, async () => toastIs(/Nothing to move/) && await hasOn(0, [A, N2]));
    type('Escape');
    await test('Longer repeats the bars picked into the bars after them', async () => {
      clickBar(keyOf(0, 0));
      clickBar(keyOf(0, 1), { shiftKey: true });
      inPanel('barLonger').click();
      await inLine;
    }, async () => loopAt(0).bars === 3 && await hasOn(0, [A, N2, note(2 * B, 60)]) && said('barCount') === '3 bars');
    await test('and goes on with them', async () => { await until(() => keyOf(0, 2)); inPanel('barLonger').click(); await inLine; },
      async () => loopAt(0).bars === 4 && await hasOn(0, [A, N2, note(2 * B, 60), note(3 * B, 62)]));
    await test('Shorter takes the last bar off', async () => { await until(() => keyOf(0, 3)); inPanel('barShorter').click(); await inLine; },
      async () => loopAt(0).bars === 3 && await hasOn(0, [A, N2, note(2 * B, 60)]) && said('barCount') === '3 bars');
    await test('down to one bar, no less', async () => { inPanel('barShorter').click(); await inLine; inPanel('barShorter').click(); await inLine; },
      async () => loopAt(0).bars === 1 && await hasOn(0, [A]) && inPanel('barShorter').disabled && said('barCount') === '1 bar');
    pick(up('tempo'), '120');
    await until(() => state.clock.tempo === 12000);
    await loopIs(0, 2, [note(100, 60), N2]);
    before = steps();
    await test('Later moves what starts in the bars picked, and says how much that is', async () => {
      clickBar(keyOf(0, 0));
      inPanel('barBy', '[data-by="10"]').click();
      inPanel('barLater').click();
      inPanel('barLater').click();
      await inLine;
    }, async () => await hasOn(0, [note(120, 60), N2]) && said('barMs') === '5.2 ms at 120 bpm');
    await test('presses within a second are one step for undo', async () => { await until(() => steps() === before + 1); await wait(200); up('undo').click(); },
      () => hasOn(0, [note(100, 60), N2]));
    await test('Earlier by a tick, round the start of the loop', async () => {
      clickBar(keyOf(0, 0));
      inPanel('barBy', '[data-by="30"]').click();
      for (let i = 0; i < 4; i++) inPanel('barEarlier').click();
      await inLine;
    }, () => hasOn(0, [note(2 * B - 20, 60), N2]));
    await test('the key that was pressed keeps the focus, so that the keys of the computer go on there', async () => {
      inPanel('barEarlier').focus();
      inPanel('barEarlier').click();
      await inLine;
      await wait(400);  // a state and a drawing after it
    }, () => !panel().hidden && document.activeElement === inPanel('barEarlier'), 5000, () => 'focus on ' + document.activeElement?.outerHTML?.slice(0, 120));
    await test('the panel closes with its key', () => inPanel('barClose').click(), () => panel().hidden && !bars);
    await test('a finger finds the bars of the big picture', null, () => !matchMedia('(pointer: coarse)').matches || keyOf(0, 0).offsetHeight >= 34);
    await test('still no errors, after the bars', null, () => !problems.length);
    if (offer) offer.style.visibility = '';
  }

  // Another page opens another song, while this one has edits on their way and something picked. Nothing
  // of that may come to the song that is open then
  async function otherSong() {
    await wait(2500);  // errors of the part before are said one after the other
    await elsewhere({ do: 'new', unsaved: 'lose' });
    await until(() => !songNow().unsaved && copyNow() && !copyNow().events.length && !loopAt(0).events);
    await until(() => performance.now() > strange, 15000);  // much has happened, and it is told one after the other
    pick(up('step'), '240');
    for (const [name, code] of [['From here', 'KeyZ'], ['To there', 'KeyQ']]) {
      const events = code === 'KeyZ' ? 1 : 2;
      at(events * 4 - 4, 0);
      type(code);
      await inLine;
      await until(() => loopAt(0).events === events);
      await elsewhere({ do: 'saveAs', name });
      await until(() => songNow().name === name && !songNow().unsaved);
    }
    const there = ['0 240 0 0 60 100', '960 240 0 0 72 100'];
    const go = async (name) => {
      const was = songNow().opened;
      const r = await elsewhere({ do: 'open', name, unsaved: 'lose' });
      if (!r.ok) throw new Error(JSON.stringify(await r.json()));
      await until(() => songNow().opened !== was && songNow().name === name);
    };
    // act_ is done here, and waits for its turn until the other page has opened the other song
    const late = (name, act_, more = () => true) => test(name, async () => {
      await go('From here');
      await until(() => copyNow()?.events.length === 1 && copyNow().changed === loopAt(0).changed && (view === 'looper' || (doc && !songOld)) && performance.now() > strange, 8000);
      let free;
      inLine = inLine.then(() => new Promise((done) => { free = done; }));
      await wait(0);
      heard.length = 0;
      act_();
      await go('To there');
      free();
      await inLine;
      await wait(150);
    }, async () => await has(there) && !songNow().unsaved && said(/^Another song was opened meanwhile, To there, so the last change was not made/) && toastIs(/Another song was opened meanwhile/) && more(), 4000, () => heard.join(' / ') + JSON.stringify(copyNow()?.events));
    await late('notes that wait while another page opens another song do not go into that one, and it is said', () => { at(8, 0); for (const k of ['KeyC', 'KeyV', 'KeyB', 'KeyN']) type(k); });
    await test('its own notes are on the page then, and none of the others', null, () => copyNow()?.events.length === 2 && sheetHas(4, '2 C-5 64') && !sheetHas(8, '3 E-4 64'));
    await late('nor does Clear', () => inOne('clear').click());
    await late('nor bars that were moved', () => { barsCommand('move', { track: 0, slot: 0, from: 0, count: 1 }, { to: 0, copy: true }); });
    await late('nor an undo', () => { backOrForth('undo'); });
    all.querySelector('[data-do="view"][data-view="arranger"]').click();  // the page has the scenes only there
    await late('nor a scene', () => { editSong('addScene', { name: 'Late' }); }, () => doc && !doc.scenes.length);
    all.querySelector('[data-do="view"][data-view="looper"]').click();
    await until(() => view === 'looper');
    // The page can always be a moment behind, so the board looks itself
    await test('the board refuses what names another song', async () => {
      const opened = songNow().opened - 1, data = new DataView(new ArrayBuffer(16 + 17));
      data.setUint16(2, 1, true);
      data.setUint32(4, loopAt(0).changed, true);
      for (let i = 0; i < 6; i++) data.setUint8(8 + i, parseInt(unitOf(0).slice(2 * i, 2 * i + 2), 16) || 0);
      data.setUint8(15, opened % 255 + 1);
      data.setUint8(16, 2);
      writeEvent(data, 25, { at: 1920, length: 240, kind: 0, column: 0, a: 50, b: 90 });
      const ask = (path, body) => fetch(path, { method: 'POST', headers: { 'X-QuantumSID': '1' }, body });
      for (const [path, body] of [['/api/loop', data.buffer], ['/api/loops', JSON.stringify({ do: 'clear', track: 0, unit: unitOf(0), slot: 0, changed: loopAt(0).changed, opened })]]) {
        const r = await ask(path, body), { error } = await r.json();
        if (r.ok || !/^Another song was opened/.test(error)) throw new Error(path + ' ' + r.status + ' ' + error);
      }
    }, () => has(there));
    await test('what was selected in the song before is not selected in the next, so Delete takes nothing there', async () => {
      await go('From here');
      await until(() => copyNow()?.events.length === 1);
      at(0, 0);
      type('KeyA', { ctrlKey: true });
      if (!anchor) throw new Error('nothing is selected');
      await go('To there');
      await until(() => copyNow()?.events.length === 2 && copyNow().changed === loopAt(0).changed);
      if (anchor || all.querySelector('.loop-sheet [aria-selected]')) throw new Error('it is still selected');
      at(2, 0);
      type('Delete');
    }, () => has(there));
    await test('nor are bars that were picked', async () => {
      await go('From here');
      await until(() => copyNow()?.events.length === 1 && all.querySelector('.loop-one .loop-barkey'));
      all.querySelector('.loop-one .loop-barkey').click();
      if (!bars) throw new Error('no bar is picked');
      await go('To there');
    }, () => !bars && all.querySelector('[data-box="barpanel"]').hidden);
    await test('the notes of the song before are gone from the page before those of the next have come', async () => {
      await go('From here');
      await until(() => copyNow()?.events.length === 1);
      const real = window.fetch;
      let free;
      const hold = new Promise((done) => { free = done; });
      window.fetch = async (url, more) => { if (String(url).startsWith('/api/loop?')) await hold; return real(url, more); };
      try {
        await go('To there');
        await wait(100);
        if (copyNow()) throw new Error('the notes of the song before are still there');
      } finally { free(); window.fetch = real; }
    }, () => copyNow()?.events.length === 2);
    for (const name of ['From here', 'To there']) await elsewhere({ do: 'delete', name });
    await elsewhere({ do: 'new', unsaved: 'lose' });
    await until(() => !songNow().name && copyNow() && !copyNow().events.length);
  }

  async function run() {
    await until(() => state?.loops && copyNow() && units().length > 1 && all.querySelector('.loop-row'));
    if (trackNow()) {
      type('F1');
      await until(() => trackNow() === 0);
    }
    let tries = 0;
    await test('a check that cannot be made yet is tried again', null, () => {
      if (++tries < 4) throw new Error('not yet');
      return true;
    });
    await test('a line for each instrument, and the free places', null, () => $$('.loop-list [data-track]', all).length === units().length && $$('.loop-list li', all).length === 8);
    await test('the loops of all of them are there', null, () => units().every((u) => copies.has(u.place - 1)));
    if (new URLSearchParams(location.search).get('only') === 'bars') return barsDragged();  // for a planted bug, quicker
    await writing();
    await values();
    await blocks();
    await steps();
    await reader();
    await sounds();
    await recording();
    await metronome();
    await rest();
    await barsDragged();
    await songs();
    await otherSong();
    await skins();
    await following(8, true);
    await following(5, false);
  }

  run().catch((e) => results.push('FAIL  the test itself: ' + e.message)).then(() => {
    const failed = results.filter((r) => !r.startsWith('ok')).length;
    const pre = document.createElement('pre');
    pre.id = 'test-results';
    pre.textContent = results.concat(problems).join('\n') + '\n' + (results.length - failed) + ' of ' + results.length + ' passed';
    document.body.prepend(pre);
    localStorage.clear();  // the next run starts as a first visit
  });
})();
