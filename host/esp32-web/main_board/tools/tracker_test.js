/*
 * tracker_test.js
 * Description: types, clicks and plays through the Tracker against mock_loops.py and lists what passed.
 *              The other views of the page are tested by loops_test.js and arrange_test.js
 * Status: complete for the rows, the order and the scenes of the Tracker
 * Required: mock_loops.py without --demo, opened as http://localhost:8082/?test=tracker#loops (never
 *           part of the firmware). The looper and the song behind it are the real ones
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
  const said = () => ($('toast').classList.contains('show') ? ' (it said: ' + $('toast').textContent + ')' : '');
  const seen = () => JSON.stringify({ at: TRACKER.at(), order: doc?.order.slice(0, 12), cell, track: trackNow(), focus: document.activeElement?.className, waits: songPending || songOld }).slice(0, 700);
  async function test(name, act_, check, ms) {
    try {
      if (act_) await act_();
      results.push(await comes(check, ms) ? 'ok    ' + name : 'FAIL  ' + name + said() + ' ' + seen());
    } catch (e) {
      results.push('FAIL  ' + name + ': ' + e.message + said() + ' ' + seen());
    }
  }

  const all = $('loops-screen');
  const one = (css) => all.querySelector(css);
  const up = (what) => one('.loop-transport [data-do="' + what + '"]');
  const press_ = (what) => one('.trk [data-do="' + what + '"]').click();
  const goTo_ = (to) => one('[data-do="view"][data-view="' + to + '"]').click();
  const visible = (node) => !!node && node.offsetWidth > 0 && node.offsetHeight > 0;
  const lit = (node) => node.getAttribute('aria-pressed') === 'true';
  const toastIs = (words) => $('toast').classList.contains('show') && words.test($('toast').textContent);
  const quietToast = () => $('toast').classList.remove('show');
  const enter = (node, value) => {
    node.value = value;
    node.dispatchEvent(new Event('change', { bubbles: true }));
  };
  function type(code, more = {}, times = 1) {
    const key = more.key || (/^Key/.test(code) ? code[3].toLowerCase() : /^Digit/.test(code) ? code[5] : code);
    const send = (kind, repeat) => (document.activeElement || document.body).dispatchEvent(new KeyboardEvent(kind, { key, code, bubbles: true, cancelable: true, repeat, ...more }));
    let taken = true;
    for (let i = 0; i < times; i++) taken = !send('keydown', i > 0) && taken;  // held down it comes again and again
    send('keyup', false);
    return taken;
  }
  const digits = (n) => { for (const d of String(n)) type('Digit' + d); };

  // The places of the Tracker
  const rows = () => one('.trk-rows');
  const list = () => one('.trk-list');
  const grid = () => one('.trk-grid');
  const line = (e) => one('.trk-entry[data-entry="' + e + '"]');
  const cellOf = (scene, track) => one('#trk-s' + scene + '-' + track);
  const at = () => TRACKER.at();
  // On a small window only one of the two is there
  const tab = (which) => { const k = one('[data-tab="' + which + '"][data-do]'); if (visible(k)) k.click(); };
  const drawn = () => TRACKER.frame();
  const stopOf = (box) => box.querySelector('[tabindex="0"]');
  const inOrder = () => { tab('order'); drawn(); stopOf(list()).focus(); };
  const inScenes = () => { tab('scenes'); drawn(); stopOf(grid()).focus(); };
  const inRows = () => TRACKER.focus();
  const has = (box) => box.contains(document.activeElement) && document.activeElement.tabIndex === 0;
  const focused = () => document.activeElement === TRACKER.stop() && has(rows());
  const CTRL_ = { ctrlKey: true };
  const toTop = () => type('Home');
  const nextOne = () => type('ArrowRight', CTRL_);
  const rowPx = () => one('.trk-now').offsetHeight || parseFloat(getComputedStyle(rows()).getPropertyValue('--row'));
  const colOf = (track) => $$('.trk-col', all)[$$('.trk-head', all).findIndex((h) => Number(h.dataset.track) === track)];
  // The cells of an instrument in a row of the song, as a screen reader finds them
  function cellsAt(track, row) {
    const line_ = rows().querySelector('[role="row"][aria-rowindex="' + (row + 1) + '"]');
    return line_ ? [...line_.querySelectorAll('[role="gridcell"]')].filter((n) => n.at?.who === nameOf(track)) : [];
  }
  const nameAt = (track, row, field = 0) => cellsAt(track, row)[field]?.getAttribute('aria-label');
  // What stands in a row of the song, or null while it is not on the page or silent
  function textAt(track, row) {
    const cells = cellsAt(track, row);
    return cells.length > 1 ? cells.map((n) => n.textContent).join(' ') : null;
  }
  const shows = (track, row, words) => (textAt(track, row) || '').trim().startsWith(words);
  // The place of a field of a row on the window, and a click there
  function placeOf_(track, row, chars = 1.5) {
    const box = colOf(track).getBoundingClientRect(), ch = one('.trk-probe').getBoundingClientRect().width / 100;
    return [box.left + (1 + chars) * ch, box.top + (row + 0.5) * rowPx()];
  }
  function point(kind, node, [x, y], pointerType = 'mouse', more = {}) {
    node.dispatchEvent(new PointerEvent(kind, { bubbles: true, cancelable: true, pointerId: 7, isPrimary: true, pointerType, clientX: x, clientY: y,
      button: kind === 'pointermove' ? -1 : 0, buttons: kind === 'pointerup' ? 0 : 1, ...more }));
  }
  const touch = matchMedia('(pointer: coarse)').matches;
  function tap(track, row, chars) {
    const to = placeOf_(track, row, chars), node = document.elementFromPoint(...to), by = touch ? 'touch' : 'mouse';
    if (!rows().contains(node)) throw new Error('the row is not in sight');
    point('pointerdown', node, to, by);
    point('pointerup', node, to, by);
    node.dispatchEvent(new PointerEvent('click', { bubbles: true, cancelable: true, pointerType: by, clientX: to[0], clientY: to[1], detail: 1 }));
  }

  // What the board has, not what the page shows
  const onBoard = async () => { await inLine; return real('/api/song').then((r) => r.json()); };
  async function both(wanted) {
    const there = await onBoard(), same = (what) => JSON.stringify(there[what]) === JSON.stringify(doc?.[what]);
    return !songPending && !songOld && same('order') && same('scenes') && same('repeat') && wanted(there);
  }
  const orderIs = (words) => () => both((s) => s.order.map((e) => e.join('x')).join(' ') === words);
  const cellIs = (scene, track, play) => () => both((s) => s.scenes[scene].cells[track] === play);
  const pattern = async (track, slot) => new DataView(await (await real('/api/loop?track=' + track + '&slot=' + slot)).arrayBuffer());
  async function events(track, slot) {
    await inLine;
    const bytes = await pattern(track, slot);
    return Array.from({ length: bytes.getUint16(4, true) }, (_, i) => readEvent(bytes, 8 + i * 8));
  }
  const notes = async (track, slot) => (await events(track, slot)).length;
  const count = async () => await notes(0, 0) + await notes(0, 1) + await notes(1, 0) + await notes(1, 2);
  // As another page would do it, on what the board has now
  async function elsewhere(body) {
    const { changed } = await real('/api/song').then((r) => r.json());
    return post('/api/loops', { changed, ...body });
  }
  async function putNotes(track, slot, bars, keys) {
    const now = async () => (await pattern(track, slot)).getUint32(0, true);
    await post('/api/loops', { do: 'length', track, slot, bars, unit: unitOf(track), changed: await now() });
    const data = new DataView(new ArrayBuffer(16 + keys.length * 17));
    data.setUint8(0, track);
    data.setUint8(1, slot);
    data.setUint16(2, keys.length, true);
    data.setUint32(4, await now(), true);
    for (let i = 0; i < 6; i++) data.setUint8(8 + i, parseInt(unitOf(track).slice(2 * i, 2 * i + 2), 16) || 0);
    keys.forEach((a, i) => {
      data.setUint8(16 + i * 17, 2);
      writeEvent(data, 16 + i * 17 + 9, { at: i * 960, length: 240, kind: 0, column: 0, a, b: 90 });
    });
    await request('/api/loop', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: data.buffer });
  }
  // What the page asks of the board
  const asked = [];
  let broken = false, songs = 0, held = null, fetches = 0, mostAtOnce = 0, slow = 0;
  const real = window.fetch;
  window.fetch = async (url, more) => {
    if (url === '/api/song' && more?.signal && !more.method) {  // by the page, not by this test
      songs++;
      if (broken) {
        await wait(5);
        throw new TypeError('Failed to fetch');
      }
    }
    if (url === '/api/loops' && more?.body) asked.push(JSON.parse(more.body));
    if (url === '/api/band' && held) await held;
    if (!String(url).startsWith('/api/loop?')) return real(url, more);
    mostAtOnce = Math.max(mostAtOnce, ++fetches);
    try {
      if (slow) await wait(slow);
      return await real(url, more);
    } finally {
      fetches--;
    }
  };
  // Undone on the board, and the page has read the notes again
  const settled = () => [0, 1].every((t) => [0, 1, 2].every((s) => !copyOf(t, s) || copyOf(t, s).changed >= 0));
  const undo = async (wanted) => {
    quietToast();
    up('undo').click();
    if (!await comes(wanted)) throw new Error('undo after "' + results[results.length - 1] + '"' + said() + ' ' + seen());
    await until(settled);
  };

  // Without an order: the open patterns beside each other
  async function loops() {
    await test('its key shows the Tracker, and the browser remembers it', () => goTo_('tracker'),
      () => lit(one('[data-view="tracker"]')) && visible(rows()) && !visible(one('.loop-list')) && !visible(one('.arr-song')) && recall('song-view') === 'tracker');
    await test('the clock, the song, undo and the step are there as in the others', null, () => ['shelf', 'run', 'tempo', 'undo', 'redo', 'metronome', 'step'].every((what) => visible(up(what))));
    await test('its heading has the name of the view, and nothing in it is read out by itself', null, () => {
      const heads = $$('h1, h2', all).filter((n) => n.checkVisibility() && (n.tagName === 'H2' || !n.hasAttribute('aria-level'))).map((n) => n.textContent.trim());
      if (heads[0] !== 'Tracker' || !['Clock', 'Song', 'Rows'].every((w) => heads.filter((h) => h === w).length === 1) || !heads.some((h) => ['Order', 'Scenes'].includes(h))) throw new Error(heads.join(' / '));
      return !one('.trk output:not([aria-live="off"]), .trk [aria-live]:not([aria-live="off"]), .trk [role="status"], .trk [role="alert"], .trk [role="log"]');
    });
    await test('the page fits the window, only the rows scroll', null, () => document.documentElement.scrollHeight <= innerHeight + 1 && document.documentElement.scrollWidth <= innerWidth);
    await putNotes(0, 0, 1, [60, 62, 64, 65]);
    await putNotes(0, 1, 2, [72, 74, 76, 77, 79]);
    await putNotes(1, 0, 1, [36, 38]);
    await putNotes(1, 2, 4, [40, 41]);
    await test('with no order the open loops are beside each other, and it says so', null,
      () => shows(0, 0, 'C-4 5A') && shows(0, 4, 'D-4 5A') && shows(1, 0, 'C-2 5A') && /No song yet/.test(one('.trk-empty').textContent) && !visible(list()) && !visible(grid()));
    await test('an arrow goes down a row, a letter puts a note there', () => { inRows(); type('ArrowDown'); type('KeyZ'); }, async () => (await events(0, 0)).some((e) => e.at === 240 && e.a === 60) && at().row === 2 && shows(0, 1, 'C-4 64'));
    await undo(async () => await notes(0, 0) === 4);
    await test('another pattern can be looked at', () => one('.trk-loops [data-slot="1"]').click(), () => slotOf(0) === 1 && shows(0, 0, 'C-5') && openSlot(0) === 0);
    one('.trk-loops [data-slot="0"]').click();
    let words = '';
    await test('with no instrument it says that, and where to get one', async () => {
      const was = state;
      state = { ...was, band: { ...was.band, units: [] } };
      TRACKER.show();
      TRACKER.frame();
      words = one('.trk-empty').textContent + one('.trk-empty a')?.getAttribute('href');
      state = was;
      TRACKER.show();
    }, () => /No instrument in the band/.test(words) && /#live/.test(words) && /No song yet/.test(one('.trk-empty').textContent));
  }

  // Three scenes: 0 plays pattern 1 and 3, 1 plays 2 and goes on, 2 is silent and plays 1
  const ORDER = '0x2 1x4 0x2 2x2';
  async function song() {
    const cells = (...first) => first.concat(Array(12 - first.length).fill(-1));
    await elsewhere({ do: 'addScene', name: 'Intro', cells: cells(0, 2) });
    await elsewhere({ do: 'addScene', name: '<b id=x>Verse</b>', cells: cells(1, -2) });
    await elsewhere({ do: 'addScene', name: 'End', cells: cells(-1, 0) });
    for (const [scene, bars] of [[0, 2], [1, 4], [0, 2], [2, 2]]) await elsewhere({ do: 'addEntry', scene, bars });
    await until(orderIs(ORDER));
    inRows();
    await test('the rows are the song: at bar 1 what the first scene plays', null, () => at().row === 0 && shows(0, 0, 'C-4 5A') && shows(1, 0, 'E-2 5A') && shows(0, 4, 'D-4 5A'));
    await test('at bar 3 the second one, and an instrument that goes on is in its third bar', () => { for (let i = 0; i < 2; i++) type('PageDown'); }, () => at().row === 32 && at().entry === 1 && shows(0, 32, 'C-5') && !shows(1, 32, 'E-2'));
    await test('where it begins again its first note is there again', () => { for (let i = 0; i < 2; i++) type('PageDown'); }, () => at().row === 64 && shows(1, 64, 'E-2') && at().slot === 1);
    await test('End goes to the last row, where the first instrument is silent', () => type('End'), () => at().row === 159 && at().slot === -1 && textAt(0, 159) === null && !!one('[data-do="trkNew"]'));
    await test('a letter there writes nothing, and that is said', () => { quietToast(); type('KeyZ'); }, async () => toastIs(/silent here/) && await count() === 13);
    await test('Ctrl and Right go to the next instrument, and its pattern is the one that is shown', () => nextOne(), () => trackNow() === 1 && at().track === 1 && slotOf(1) === 0 && copyNow()?.events.length === 2);
    await test('Ctrl and Left go back, and Tab is for the browser, which leaves the rows with it', () => {
      type('ArrowLeft', CTRL_);
      type('ArrowLeft', CTRL_);
      if (type('Tab') || type('Tab', { shiftKey: true })) throw new Error('Tab was kept');
    }, () => at().track === 0 && focused());
    await test('Home goes to the first row', () => toTop(), () => at().row === 0 && rows().scrollTop === 0);
    await test('Right goes over the edge to the next instrument, Left back', () => { for (let i = 0; i < 7; i++) type('ArrowRight'); if (at().track !== 1) throw new Error('not there'); type('ArrowLeft'); }, () => at().track === 0 && at().field === 6);
    await test('opened by its key, the cell with the cursor has the focus', async () => {
      one('[data-view="looper"]').click();
      await wait(100);
      const k = one('[data-view="tracker"]');
      k.focus();
      k.click();
    }, () => visible(rows()) && focused());
    const first = await notes(0, 0);
    for (const [what, place] of Object.entries({ 'a key of the Tracker': () => one('[data-do="trkHere"]'), 'a view': () => one('[data-view="tracker"]'), 'the page': () => null })) {
      await test('on ' + what + ' a letter writes, an arrow moves and Delete takes, and the focus stays there', async () => {
        const stay = () => { if (document.activeElement !== (place() || document.body)) throw new Error('the focus went to ' + (document.activeElement.dataset.do || document.activeElement.className)); };
        inRows();
        toTop();
        type('ArrowDown');
        document.activeElement.blur();
        place()?.focus();
        type('KeyZ');
        stay();
        await until(async () => await notes(0, 0) === first + 1);
        if (at().row !== 2) throw new Error('row ' + at().row);
        type('ArrowUp');
        type('Delete');
        await until(async () => await notes(0, 0) === first);
        stay();
      }, () => at().row === 1);
    }
    await test('in a field they are of the field', async () => {
      const before = await count(), was = at().row;
      up('tempo').focus();
      for (const code of ['KeyZ', 'Digit4', 'Delete', 'ArrowDown']) type(code);
      await wait(200);
      if (await count() !== before || at().row !== was) throw new Error('a note was written or the cursor moved');
    }, () => document.activeElement === up('tempo'));
    await test('CapsLock without a key up, as some computers send it, holds up no arrow', () => {
      inRows();
      toTop();
      document.activeElement.dispatchEvent(new KeyboardEvent('keydown', { key: 'CapsLock', code: 'CapsLock', bubbles: true, cancelable: true }));
      type('ArrowDown');
    }, () => at().row === 1);
    dispatchEvent(new KeyboardEvent('keyup', { key: 'CapsLock', code: 'CapsLock' }));
    inRows();
    toTop();
    await test('with Ctrl Home and End go to the first and the last column', () => {
      type('ArrowDown');
      type('End', CTRL_);
      const last = units().length - 1, n = document.activeElement, index = Number(n.getAttribute('aria-colindex')) + Number(n.getAttribute('aria-colspan') || 1) - 1;
      if (at().track !== last || at().row !== 1 || index !== Number(one('.trk-body').getAttribute('aria-colcount'))) throw new Error('End: ' + JSON.stringify(at()));
      type('Home', CTRL_);
    }, () => at().track === 0 && at().row === 1 && at().field === 0 && focused());
    await test('the keyboard goes to the instrument when the cursor stays there', () => { toTop(); nextOne(); }, () => state.band.chosen === 2 && at().track === 1);
    await test('looking has changed nothing', null, async () => !asked.some((b) => b.do === 'openPattern' || b.do === 'use') && openSlot(0) === 0 && !state.loops.past.redos && await count() === 13);
    await test('the patterns came one after the other', null, () => mostAtOnce === 1);
    await test('also when the board takes its time for each', () => { slow = 400; copies.clear(); showLoops(); }, () => settled() && [0, 1].every((t) => copyOf(t, 0)) && mostAtOnce === 1, 9000);
    slow = 0;
    await test('names are text on the page, never HTML', null, () => !$('x') && line(1).textContent.includes('<b id=x>Verse</b>'));
    await test('where the pattern plays too is marked in the order', () => { tap(0, 1); }, () => !!line(2).querySelector('.trk-mark') && !line(1).querySelector('.trk-mark') && $$('.trk-same', all).every((n) => n.textContent === 'Pattern 1, in 2 blocks') && /^Pattern 1, in 2 blocks/.test(line(2).querySelector('.trk-mark').title));
  }

  const marks = () => [...rows().querySelectorAll('[role="gridcell"][aria-selected="true"]')];
  const rowOf = (n) => Number(n.closest('[role="row"]').getAttribute('aria-rowindex'));  // from 1

  async function editing() {
    inRows();
    toTop();
    if (at().track) type('ArrowLeft', CTRL_);
    await until(() => trackNow() === 0);
    await test('a note that is typed is in every place of its pattern', () => { type('ArrowDown'); type('KeyX'); }, async () => (await events(0, 0)).some((e) => e.at === 240 && e.a === 62) && shows(0, 1, 'D-4 64') && at().row === 2);
    await test('also a round later', () => type('PageDown'), () => at().row === 18 && shows(0, 17, 'D-4 64'));
    type('PageUp');
    await test('velocity in hex, two digits', () => { type('ArrowUp'); type('ArrowRight'); type('Digit4'); type('KeyB'); }, async () => (await events(0, 0)).some((e) => e.at === 240 && e.b === 0x4b) && shows(0, 1, 'D-4 4B'));
    await test('Delete takes it out, and only it', () => { type('ArrowLeft'); type('Delete'); }, async () => await notes(0, 0) === 4 && at().row === 1);
    await undo(async () => await notes(0, 0) === 5);
    await test('Insert takes out what goes over the end, and does not carry it to the first row', async () => {
      toTop();
      type('ArrowDown', {}, 15);
      type('KeyX');  // the last row of the pattern
      await until(async () => (await events(0, 0)).some((e) => e.at === 3600));
      toTop();
      type('ArrowDown');
      type('Insert');
    }, async () => (await events(0, 0)).map((e) => e.at).join() === '0,480,1200,2160,3120');
    await undo(async () => (await events(0, 0)).some((e) => e.at === 3600));
    await undo(async () => await notes(0, 0) === 5 && !(await events(0, 0)).some((e) => e.at === 3600));
    await test('Insert moves the rest of the column a row down', () => { toTop(); type('Insert'); }, async () => (await events(0, 0)).map((e) => e.at).join() === '240,480,1200,2160,3120');
    await test('and Shift Delete takes the row out again', () => type('Delete', { shiftKey: true }), async () => (await events(0, 0)).map((e) => e.at).join() === '0,240,960,1920,2880');
    await test('held down it goes once', () => type('Insert', {}, 9), async () => (await events(0, 0))[0].at === 240);
    await undo(async () => (await events(0, 0))[0].at === 0);
    await test('a knob value in the last field', () => { for (let i = 0; i < 6; i++) type('ArrowRight'); one('[data-do="addValue"]').click(); inRows(); type('Digit2'); type('KeyF'); },
      async () => (await events(0, 0)).some((e) => e.kind === 1 && e.b === 0x2f) && /C74 2F/.test(textAt(0, 0)));
    await undo(async () => (await events(0, 0)).some((e) => e.kind === 1 && e.b !== 0x2f));
    while ((await events(0, 0)).some((e) => e.kind === 1)) { up('undo').click(); await inLine; await wait(300); }
    await test('Shift with the arrows selects, and Ctrl C and V copy to another place', () => {
      toTop();
      for (let i = 0; i < 6; i++) type('ArrowLeft');
      type('ArrowDown', { shiftKey: true });
      if (!/2 selected/.test(one('.loop-edit h2').textContent)) throw new Error(one('.loop-edit h2').textContent);
      type('KeyC', { ctrlKey: true });
      for (let i = 0; i < 9; i++) type('ArrowDown');
      type('KeyV', { ctrlKey: true });
    }, async () => (await events(0, 0)).map((e) => e.at).join() === '0,240,960,1920,2400,2640,2880');
    await undo(async () => await notes(0, 0) === 5);
    await test('Ctrl A is the pattern and not the song', () => type('KeyA', { ctrlKey: true }), () => /5 selected/.test(one('.loop-edit h2').textContent));
    type('Escape');
    await test('a selection ends where the pattern does, and does not go on in its next round', () => {
      toTop();
      type('ArrowDown', {}, 14);
      type('ArrowDown', { shiftKey: true }, 5);
    }, () => at().row === 15 && marks().length && marks().every((n) => [15, 16].includes(rowOf(n))), 5000);
    await test('nor on into the next block, where the pattern is cut off before its end', async () => {
      type('Escape');
      toTop();
      type('PageDown', {}, 7);
      nextOne();
      await until(() => at().track === 1 && at().slot === 2 && copyNow());
      type('ArrowDown', {}, 13);
      if (at().row !== 125) throw new Error('row ' + at().row);
      type('ArrowDown', { shiftKey: true }, 5);
      type('PageDown', { shiftKey: true });
    }, () => at().row === 127 && at().slot === 2 && marks().length && marks().every((n) => [126, 127, 128].includes(rowOf(n))), 5000);
    await test('what is selected right after going to another instrument stays when the board tells something', () => {
      type('Escape');
      shownTrack = 0;  // the board has told nothing since the cursor went over
      type('ArrowUp', { shiftKey: true });
      showLoops();
      drawn();
    }, () => at().track === 1 && marks().length > 0, 1000);
    type('ArrowLeft', CTRL_);
    await until(() => at().track === 0);
    await test('nor over its beginning', () => {
      type('Escape');
      toTop();
      type('PageDown');
      type('ArrowDown');
      type('ArrowUp', { shiftKey: true }, 5);
    }, () => at().row === 16 && marks().length && marks().every((n) => [17, 18].includes(rowOf(n))), 5000);
    await test('Escape takes the marks away, also those of before', () => type('Escape'), () => !marks().length);
    await test('and a selection that gets smaller leaves none behind', () => { toTop(); type('ArrowDown', { shiftKey: true }, 4); type('ArrowUp', { shiftKey: true }, 3); }, () => at().row === 1 && marks().length && marks().every((n) => [1, 2].includes(rowOf(n))));
    type('Escape');
    await test('the edit step says how far the cursor goes', () => { enter(one('[data-do="trkSkip"]'), '4'); toTop(); type('ArrowLeft', {}, 6); type('ArrowDown'); type('ArrowDown'); type('KeyZ'); }, async () => at().row === 6 && await notes(0, 0) === 6);
    await undo(async () => await notes(0, 0) === 5);
    enter(one('[data-do="trkSkip"]'), '1');
    toTop();
    type('ArrowDown');
    type('Delete');
    await until(async () => await notes(0, 0) === 4);
    await test('a step of the pattern in a later block is the same one', () => { inRows(); toTop(); for (let i = 0; i < 6; i++) type('PageDown'); type('ArrowDown'); type('KeyZ'); }, async () => (await events(0, 0)).some((e) => e.at === 240 && e.a === 60) && at().row === 98);
    await undo(async () => await notes(0, 0) === 4);
    await test('a click goes to the row and the field', () => { toTop(); tap(1, 4, 5); }, () => at().track === 1 && at().row === 4 && at().field === 1 && focused());
    const firstNotes = await notes(0, 1);
    await test('in the column of another instrument it shows that one at once, before the board answers', async () => {
      await until(() => copyOf(0, 0)?.events.length === 4);
      let release = null;
      held = new Promise((done) => { release = done; });
      tap(0, 2);
      const now = trackNow() === 0 && slotOf(0) === 0 && copyNow()?.events.length === 4 && one('.trk-who[aria-pressed="true"]').textContent.startsWith('01');
      type('KeyZ');
      await inLine;
      const there = (await events(0, 0)).some((e) => e.at === 480);
      release();
      held = null;
      if (!now) throw new Error('track ' + trackNow() + ' slot ' + slotOf(0));
      if (!there) throw new Error('the note went elsewhere');
    }, () => state.band.chosen === 1);
    await undo(async () => await notes(0, 0) === 4);
    await test('also where that instrument plays another pattern than the open one', async () => {
      toTop();
      type('PageDown', {}, 2);
      nextOne();
      await until(() => state.band.chosen === 2 && at().track === 1);
      await until(() => copyOf(0, 1)?.changed >= 0);
      let release = null, now = false, before = 0, there = 0;
      held = new Promise((done) => { release = done; });
      try {
        tap(0, 34);
        now = trackNow() === 0 && openSlot(0) === 0 && slotOf(0) === 1 && copyNow() === copyOf(0, 1);
        before = await notes(0, 1);
        type('KeyZ');
        await inLine;
        there = await notes(0, 1);
      } finally {  // or every later request to the band waits
        release();
        held = null;
      }
      if (!now) throw new Error('track ' + trackNow() + ' slot ' + slotOf(0));
      if (there !== before + 1) throw new Error('the note went elsewhere');
    }, () => state.band.chosen === 1);
    await undo(async () => await notes(0, 1) === firstNotes);
    await test('a silent place gets a new pattern', async () => { type('End'); one('[data-do="trkNew"]').click(); }, async () => at().slot === 2 && await cellIs(2, 0, 2)());
    await undo(cellIs(2, 0, -1));
  }

  async function order() {
    inOrder();
    await test('the arrows go through the order, and the rows with them', () => { toTop(); type('ArrowDown'); type('ArrowDown'); }, () => at().entry === 2 && at().row === 96 && line(2).getAttribute('aria-selected') === 'true' && has(list()));
    await test('a number is another scene, in one edit', () => type('Digit3'), async () => true);
    await test('which waits a moment for a second digit', null, orderIs('0x2 1x4 2x2 2x2'));
    await undo(orderIs(ORDER));
    await test('and two digits the bars', () => { type('ArrowRight'); digits(12); type('Enter'); }, async () => await orderIs('0x2 1x4 0x12 2x2')() && focused());
    await undo(orderIs(ORDER));
    inOrder();
    await test('a scene there is not is not taken, which is said', () => { quietToast(); type('ArrowLeft'); type('Digit9'); }, async () => toastIs(/no scene 9/) && await orderIs(ORDER)());
    let sent = 0, past = 0;
    const count_ = () => { sent = asked.length; past = state.loops.past.undos; };
    const once = () => asked.length === sent + 1 && state.loops.past.undos === past + 1;
    await wait(300);
    await test('+ held is one request and one step of undo', () => { count_(); type('Equal', { key: '+' }, 40); }, async () => await orderIs('0x2 1x4 0x42 2x2')() && once());
    await undo(orderIs(ORDER));
    await test('Alt and an arrow moves the block, held too', () => { count_(); type('ArrowUp', { altKey: true }, 2); }, async () => await orderIs('0x2 0x2 1x4 2x2')() && at().entry === 0 && once());
    await undo(orderIs(ORDER));
    await test('Alt and an arrow never leaves the page, wherever the focus is', () => {
      for (const what_ of [() => stopOf(list()), () => TRACKER.stop(), () => one('.trk-order [data-do="arrCopy"]'), () => one('.trk-order select'), () => one('[data-do="trkHere"]'), () => up('undo')]) {
        for (const key of ['ArrowLeft', 'ArrowRight']) {
          const node = what_();
          node.focus();
          if (!visible(node) || document.activeElement !== node) throw new Error('no focus on ' + (node.dataset.do || node.className));
          const e = new KeyboardEvent('keydown', { key, code: key, altKey: true, bubbles: true, cancelable: true });
          node.dispatchEvent(e);
          dispatchEvent(new KeyboardEvent('keyup', { key, code: key }));
          if (!e.defaultPrevented) throw new Error(key + ' on ' + (node.dataset.do || node.className) + ' goes to the browser');
        }
      }
    }, () => true);
    while (!await orderIs(ORDER)()) { up('undo').click(); await inLine; await wait(200); }
    inOrder();
    await test('Insert puts the scene in once more, in front', () => { toTop(); type('ArrowDown'); type('Insert', {}, 5); }, orderIs('0x2 1x2 1x4 0x2 2x2'));
    await undo(orderIs(ORDER));
    const before = await count();
    await test('Delete held takes one block and no note', () => { inOrder(); toTop(); type('Delete', {}, 20); }, async () => await orderIs('1x4 0x2 2x2')() && has(list()));
    await wait(500);
    await test('and the notes are all there too', null, async () => await count() === before);
    await test('pressed more often than there are blocks, it takes them all and no note', async () => { for (let i = 0; i < 8; i++) { type('Delete', {}, 3); await wait(40); } }, async () => await orderIs('')() && await count() === before && (await onBoard()).scenes.every((s, i) => s.cells.slice(0, 2).join() === ['0,2', '1,-2', '-1,0'][i]));
    for (const back of ['2x2', '0x2 2x2', '1x4 0x2 2x2', ORDER]) await undo(orderIs(back));
    await test('a letter in the list types no note', () => { inOrder(); type('KeyZ'); type('KeyX'); }, async () => await count() === before);
    await test('its keys do the same', async () => { line(1).click(); press_('arrMore'); press_('arrCopy'); press_('arrForth'); }, orderIs('0x2 1x5 0x2 1x5 2x2'));
    for (const back of ['0x2 1x5 1x5 0x2 2x2', '0x2 1x5 0x2 2x2', ORDER]) await undo(orderIs(back));
  }

  async function scenes() {
    inScenes();
    await test('a cell is picked with a tap, and the cursor goes to its instrument', () => cellOf(1, 1).click(), () => cell.scene === 1 && cell.track === 1 && cellOf(1, 1).tabIndex === 0 && !one('.trk-grid [aria-selected]') && at().track === 1 && has(grid()));
    await test('a number is the pattern', () => type('Digit3'), cellIs(1, 1, 2));
    await test('- is silent, > goes on', () => type('Minus', { key: '-' }), cellIs(1, 1, -1));
    await test('and the grid shows them', () => type('Period', { key: '>' }), async () => await cellIs(1, 1, -2)() && cellOf(1, 1).textContent === '>>' && cellOf(2, 0).textContent === '--' && cellOf(0, 1).textContent === '03');
    await test('two digits', () => digits(12), cellIs(1, 1, 11));
    await test('more patterns than there are is not taken', () => { quietToast(); type('Digit0'); type('Digit0'); }, async () => toastIs(/1 to 16/) && await cellIs(1, 1, 11)());
    await wait(300);
    const sent = asked.length, past = state.loops.past.undos;
    await test('Shift with an arrow goes through them, held as one edit', () => type('ArrowDown', { shiftKey: true }, 5), async () => await cellIs(1, 1, 6)() && asked.length === sent + 1 && state.loops.past.undos === past + 1);
    while (!await cellIs(1, 1, -2)()) { up('undo').click(); await inLine; await wait(200); }
    const back = async () => { while ((await onBoard()).scenes[1].cells.join() !== ['1', '-2', ...Array(10).fill('-1')].join()) { up('undo').click(); await inLine; await wait(250); } await until(orderIs(ORDER)); };
    await test('the arrows go from cell to cell', () => { inScenes(); type('ArrowUp'); type('ArrowLeft'); }, () => cell.scene === 0 && cell.track === 0);
    const before = await count();
    inRows();
    toTop();  // on a note
    inScenes();
    cellOf(0, 0).click();
    await test('Delete held in the grid makes silent and takes no note', () => type('Delete', {}, 9), cellIs(0, 0, -1));
    await wait(500);  // a note that went would go a little later
    await test('and the notes are all there', null, async () => await count() === before);
    await undo(cellIs(0, 0, 0));
    await test('Enter goes to the first block that plays it', () => { inScenes(); type('ArrowDown'); type('Enter'); }, () => at().entry === 1 && at().row === 32 && focused());
    await test('its keys do the same', () => { inScenes(); cellOf(0, 0).click(); press_('trkMore'); }, cellIs(0, 0, 1));
    await undo(cellIs(0, 0, 0));
    await test('a scene gets a name', () => { inScenes(); cellOf(0, 0).click(); enter(one('.trk [data-do="arrName"]'), 'Start'); }, () => both((s) => s.scenes[0].name === 'Start'));
    await back();
  }

  async function playing() {
    await test('Shift Space plays from the bar of the cursor', () => { inRows(); toTop(); type('PageDown'); type('PageDown'); type('Space', { key: ' ', shiftKey: true }); }, () => state.loops.song.playing && state.loops.song.entry === 1 && lit(one('.trk-bar [data-do="arrFollow"]')));
    const mine = TRACKER.stop();
    let left = 0;
    const leaves = () => { left++; };
    rows().addEventListener('focusout', leaves);
    await test('the row that plays is lit, in the middle', null, () => {
      const l = one('.trk-now:not([hidden])')?.getBoundingClientRect(), r = rows().getBoundingClientRect(), top = one('.trk-top').getBoundingClientRect().bottom;
      return l && Math.abs((l.top + l.bottom) / 2 - (top + r.bottom) / 2) < 3 * rowPx();
    }, 9000);
    await test('the cursor stays where it was, with its cell and the focus, and out of sight', null, () => {
      const c = TRACKER.stop().getBoundingClientRect(), r = rows().getBoundingClientRect();
      return at().row === 32 && focused() && TRACKER.stop().closest('.trk-row').getAttribute('aria-rowindex') === '33' && c.bottom < r.top;
    }, 9000);
    await test('it is the same cell all the time, or a screen reader would say it again', () => wait(1500), () => TRACKER.stop() === mine && !left);
    rows().removeEventListener('focusout', leaves);
    await test('a key of the rows ends Follow, and the rows stay', async () => { type('ArrowUp'); toTop(); await wait(400); }, () => !lit(one('.trk-bar [data-do="arrFollow"]')) && rows().scrollTop === 0 && at().row === 0);
    await test('Follow goes with it again', () => press_('arrFollow'), () => rows().scrollTop > 0);
    await test('until somebody scrolls', async () => { rows().scrollTop = 0; await wait(500); }, () => rows().scrollTop === 0 && !lit(one('.trk-bar [data-do="arrFollow"]')));
    up('halt').click();
    await until(() => !state.clock.running);

    // A name that changes with the beat would be said again and again by a screen reader that is on it
    for (const view_ of ['tracker', 'arranger', 'looper']) {
      const changed = new Set();
      let watch = null;
      await test('no name of what can have the focus changes as the song goes on: ' + view_, async () => {
        goTo_(view_);
        await wait(300);
        const names = () => new Map([...all.querySelectorAll('button, select, input, [tabindex], [role="gridcell"], [role="option"]')].filter(visible).map((n) => [n, n.getAttribute('aria-label') + '|' + n.title + '|' + (n.matches('button') && !n.getAttribute('aria-label') ? n.textContent : '') + '|' + n.getAttribute('aria-current')]));
        await post('/api/loops', { do: 'song', play: 0 });
        await clock('run');
        await until(() => state.loops.song.playing);
        await wait(700);  // Play has become Stop
        let was = names();
        const from = state.loops.song.entry;
        watch = setInterval(() => {
          const now = names();
          for (const [n, name] of now) if (was.has(n) && was.get(n) !== name) changed.add((n.dataset.do || n.className) + ': ' + was.get(n) + ' -> ' + name);
          was = now;
        }, 100);
        await until(() => state.loops.song.entry !== from, 20000);
        await wait(1200);
        clearInterval(watch);
        if (changed.size) throw new Error([...changed].slice(0, 4).join(', '));
      }, () => true);
      clearInterval(watch);
      DO.songStop(0);
      up('halt').click();
      await until(() => !state.clock.running && !state.loops.song.playing);
    }
    goTo_('tracker');
    await until(() => visible(rows()));
  }

  // What two people at once, a held key and a weak radio do. Each was a fault of the Arranger once
  async function mishaps() {
    const before = await count();
    for (const [has, to] of [['looper', 'tracker'], ['tracker', 'looper'], ['tracker', 'arranger']]) {
      const frame = el('iframe', { src: '/?frame=' + to + has + '#' + to, width: 1200, height: 800 }), wrong = [];
      const inIt = (css) => frame.contentDocument?.querySelector(css);
      await test('#' + to + ' works while the ' + has + ' is remembered', () => {
        remember('song-view', has);
        document.body.append(frame);
        frame.contentWindow.addEventListener('error', (e) => wrong.push(e.message));
      }, () => inIt('#loops-screen')?.dataset.view === to && inIt({ tracker: '.trk-row', looper: '.loop-track', arranger: '.arr-block' }[to])?.offsetWidth > 0 && !wrong.length, 9000);
      frame.remove();
    }
    remember('song-view', 'tracker');

    await test('a block that is taken out elsewhere while the cursor is in it: no key writes until a row is picked', async () => {
      inRows();
      toTop();
      for (let i = 0; i < 6; i++) type('PageDown');
      if (at().entry !== 2) throw new Error('not in it');
      await elsewhere({ do: 'deleteEntry', entry: 2 });
      await until(() => at().gone);
      quietToast();
      type('KeyZ');
      type('Delete');
      type('Insert');
      type('KeyK', { ctrlKey: true });
      await wait(200);
    }, async () => toastIs(/gone/) && await count() === before && await orderIs('0x2 1x4 2x2')());
    await test('and the keys of the block are off and do nothing', async () => {
      const names = ['arrCopy', 'arrLess', 'arrMore', 'arrDelete', 'arrBack', 'arrForth', 'trkHere'], on = names.filter((k) => !one('.trk [data-do="' + k + '"]').disabled);
      if (on.length) throw new Error('on: ' + on);
      const sent = asked.length;
      for (const k of names) DO[k](0, one('.trk [data-do="' + k + '"]'));
      await wait(200);
      if (asked.length !== sent) throw new Error('asked for ' + asked[sent].do);
    }, orderIs('0x2 1x4 2x2'));
    await test('an arrow goes on', () => { inRows(); type('ArrowDown'); }, () => !at().gone && at().entry >= 0);
    await undo(orderIs(ORDER));
    await test('one before it is taken out: the cursor stays in its block', async () => {
      inRows();
      toTop();
      for (let i = 0; i < 3; i++) type('PageDown');
      type('ArrowDown');
      await elsewhere({ do: 'deleteEntry', entry: 0 });
      await until(() => doc.order.length === 3);
    }, () => at().entry === 0 && at().row === 17 && at().slot === 1);
    await undo(orderIs(ORDER));
    await test('a number that is being typed is for the block it was typed at', async () => {
      inOrder();
      toTop();
      type('ArrowDown');
      type('ArrowRight');
      type('Digit1');
      type('Digit0');  // up to 255, so it waits for one more
      await elsewhere({ do: 'deleteEntry', entry: 0 });
      await until(() => doc.order.length === 3);
    }, orderIs('1x10 0x2 2x2'));
    await undo(orderIs('1x4 0x2 2x2'));
    await undo(orderIs(ORDER));
    // It belongs to the block or the cell where it was begun, wherever the next click goes
    await test('a scene half typed, then a click on a row of another block: the first one gets it', async () => {
      inOrder();
      toTop();
      type('ArrowLeft');
      rows().scrollTop = 30 * rowPx();
      drawn();
      type('Digit3');
      tap(0, 33);
      if (at().entry !== 1) throw new Error('the click went to block ' + at().entry);
    }, orderIs('2x2 1x4 0x2 2x2'));
    await undo(orderIs(ORDER));
    const picked = async (scene, track) => {
      inScenes();
      cellOf(scene, track).click();
      await until(() => at().track === track && state.band.chosen === track + 1);
      await wait(500);
      stopOf(grid()).focus();
    };
    const same = (first, second) => both((s) => s.scenes[1].cells.slice(0, 2).join() === first + ',' + second);
    await test('a pattern half typed, then another page chooses another instrument: it is for its own cell', async () => {
      await picked(1, 0);
      type('Digit1');
      await post('/api/band', { do: 'choose', place: 2 });
      await until(() => at().track === 1);
    }, () => same(0, -2));
    await undo(cellIs(1, 0, 1));
    await test('the same with a click on the head of the other', async () => {
      await picked(1, 0);
      type('Digit1');
      one('.trk-head[data-track="1"] .trk-who').click();
    }, async () => at().track === 1 && await same(0, -2));
    await undo(cellIs(1, 0, 1));
    await test('and when the view is left it counts at once', async () => {
      inOrder();
      toTop();
      type('Digit3');
      goTo_('looper');
      await inLine;
      const scene = (await onBoard()).order[0][0];
      goTo_('tracker');
      if (scene !== 2) throw new Error('scene ' + scene);
    }, orderIs('2x2 1x4 0x2 2x2'));
    await undo(orderIs(ORDER));
    await test('a cell says another pitch when only that is another one', async () => {
      inRows();
      toTop();
      if (at().track) type('ArrowLeft', CTRL_);
      await until(() => /\bC 4, velocity 90\b/.test(nameAt(0, 0)));
      type('ArrowRight');
      type('Digit6');
      type('Digit4');
    }, () => /^C 4, velocity 100\b/.test(nameAt(0, 0)));
    await undo(() => !/^C 4, velocity 100\b/.test(nameAt(0, 0)));  // a step for each digit
    await undo(() => /^C 4, velocity 90\b/.test(nameAt(0, 0)));
    await test('and for none when that block is gone, which is said', async () => {
      quietToast();
      inOrder();
      type('End');
      type('ArrowRight');
      type('Digit1');
      type('Digit5');
      await elsewhere({ do: 'deleteEntry', entry: 3 });
      await wait(1500);
    }, async () => toastIs(/gone/) && await orderIs('0x2 1x4 0x2')());
    await test('Delete in the list then takes nothing', async () => { type('Delete', {}, 4); await wait(200); }, async () => await orderIs('0x2 1x4 0x2')() && await count() === before);
    await undo(orderIs(ORDER));
    await test('a press on a block finds the one that was pressed when the song changes under it', async () => {
      const k = line(2), r = k.getBoundingClientRect(), to = [r.left + 5, r.top + 5];
      point('pointerdown', k, to);
      await elsewhere({ do: 'deleteEntry', entry: 0 });
      await wait(500);
      if (!k.isConnected || line(2) !== k || doc.order.length !== 4) throw new Error('it was changed under the finger');
      point('pointerup', k, to);
      k.click();
      await until(() => doc.order.length === 3);
    }, () => at().entry === 1 && doc.order[1].join() === '0,2');
    await undo(orderIs(ORDER));
    await test('a press on Mute is not lost when a lane comes meanwhile', async () => {
      const k = one('.trk-head[data-track="1"] [data-do="mute"]'), r = k.getBoundingClientRect(), to = [r.left + 5, r.top + 5];
      point('pointerdown', k, to);
      await elsewhere({ do: 'setCell', scene: 0, track: 9, play: 0 });
      await wait(500);
      const there = k.isConnected;
      point('pointerup', k, to);
      if (there) k.click();
    }, () => loopAt(1).mute === true && !!one('.trk-gone'));
    await undo(() => !loopAt(1).mute);
    await undo(cellIs(0, 9, -1));
    await test('a key that goes off under the finger keeps the focus, and gives no press to the notes', async () => {
      inRows();
      toTop();
      inOrder();
      line(1).click();
      const k = one('.trk [data-do="arrBack"]');
      k.focus();
      let fell = 0;
      const watch = () => { if (document.activeElement === document.body) fell++; };
      const every = setInterval(watch, 1);
      k.click();
      await until(() => k.getAttribute('aria-disabled') === 'true');
      watch();
      k.click();
      type('KeyZ');
      await wait(100);
      clearInterval(every);
      if (fell) throw new Error('the focus fell to the page');
    }, async () => await orderIs('1x4 0x2 0x2 2x2')() && await count() === before && document.activeElement === one('.trk [data-do="arrBack"]'));
    await undo(orderIs(ORDER));
    await test('a name is dropped, which is said, when its scene is gone', async () => {
      quietToast();
      inScenes();
      cellOf(2, 0).click();
      const name = one('.trk [data-do="arrName"]');
      name.focus();
      name.value = 'Other';
      await elsewhere({ do: 'deleteScene', scene: 2 });
      await until(() => doc.scenes.length === 2);
      enter(name, name.value);
      name.blur();
    }, async () => toastIs(/name was not set/) && !(await onBoard()).scenes.some((s) => s.name === 'Other'));
    await undo(orderIs(ORDER));
    let asks = 0;
    await test('a song that does not come is asked for again in a while and not at once', async () => {
      const { changed } = await onBoard();
      broken = true;
      songs = 0;
      await real('/api/loops', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: JSON.stringify({ do: 'repeatSong', on: true, changed }) });
      await wait(3000);
      asks = songs;
      broken = false;
      if (asks < 1 || asks > 4) throw new Error('asked ' + asks + ' times in 3 s');
    }, () => doc.repeat === true, 9000);
    await undo(() => both((s) => s.repeat === false));
    await test('F2 and another page choose an instrument, and the cursor goes there', async () => {
      inRows();
      toTop();
      type('F2');
      if (at().track !== 1) throw new Error('F2 did not');
      await until(() => state.band.chosen === 2);
      await wait(500);
      await post('/api/band', { do: 'choose', place: 1 });
    }, () => at().track === 0);
    await test('the other views have what was picked here', () => { nextOne(); goTo_('arranger'); }, () => ARRANGE.entry() === 0 && trackSoon() === 1 && slotOf(1) === 2);
    await test('and a note edited on the Looper is in the rows', async () => {
      await until(() => state.band.chosen === 2);
      goTo_('looper');
      DO.choose(0);
      await until(() => trackNow() === 0);
      pickPattern(0, 0);  // the song has turned the open one
      await until(() => copyNow()?.slot === 0);
      one('.loop-sheet').focus();
      moveTo({ row: 3, field: 0 });
      const was = await count();
      type('KeyB');
      if (await count() !== was + 1) throw new Error('the Looper wrote no note, focus ' + document.activeElement?.className);
      goTo_('tracker');
    }, () => { if (!shows(0, 3, 'G-4')) throw new Error('it is ' + textAt(0, 3)); return true; });
    await undo(async () => await notes(0, 0) === 4);

    // What a cell ends up with, and not what the styles say: a rule that weighs too much has once
    // given every note the colour of an empty cell
    const colourOf = (name, node) => { const n = el('i'); n.style.color = 'var(' + name + ')'; node.append(n); const c = getComputedStyle(n).color; n.remove(); return c; };
    const parts_ = (c) => (c.match(/[\d.]+/g) || []).map(Number);
    const light = (c) => { const [r, g, b] = parts_(c).map((v) => { v /= 255; return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; }); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
    const contrast = (a, b) => { const [x, y] = [light(a), light(b)].sort((p, q) => q - p); return (x + 0.05) / (y + 0.05); };
    const under = (n) => { for (; n; n = n.parentElement) { const c = getComputedStyle(n).backgroundColor, p = parts_(c); if (p.length === 3 || p[3] === 1) return c; } return 'rgb(0, 0, 0)'; };
    inRows();
    toTop();
    type('Home', CTRL_);
    await until(() => at().track === 0 && at().slot === 0 && copyNow() && settled());
    for (const [code, n] of [['KeyC', 5], ['KeyB', 6]]) {
      type(code, { shiftKey: true });
      await until(async () => await notes(0, 0) === n);
      await until(settled);
      toTop();
    }
    type('Home', CTRL_);
    for (let i = 0; i < 6; i++) type('ArrowRight');  // to the knob values
    one('[data-do="addValue"]').click();
    await until(async () => await notes(0, 0) === 7);
    const root = document.documentElement, dressed = root.dataset.skin;
    for (const [view_, box] of [['tracker', '.trk-part'], ['looper', '.loop-row'], ['arranger', '.loop-row']]) {
      await test('each voice has its colour in the steps, an empty cell its own, in every skin: ' + view_, async () => {
        goTo_(view_);
        if (view_ !== 'tracker') { DO.choose(0); await until(() => trackNow() === 0); pickPattern(0, 0); }
        const find = (css) => $$(box + ' > ' + css, all).filter(visible).filter((n) => n.textContent.trim() && !n.matches('[aria-selected="true"]'));
        await until(() => find('.v1').length && find('.v2').length && find('.v3').length && find('.value:not(.none)').length);
        const wrong = [];
        for (const [, skin] of SKIN.list) {
          root.dataset.skin = skin;
          dispatchEvent(new Event('skin'));
          await wait(30);
          for (const [css, name] of [['.v1', '--v1'], ['.v2', '--v2'], ['.v3', '--v3'], ['.vel.full', '--row-vel'], ['.value:not(.none)', '--value'],
            ['.note:not(.v1, .v2, .v3)', '--row-none'], ['.vel:not(.full)', '--row-none'], ['.value.none', '--row-none']]) {
            for (const n of find(css).slice(0, 12)) {
              const has_ = getComputedStyle(n).color;
              if (has_ !== colourOf(name, n.parentElement)) wrong.push(skin + ' ' + css + ' is ' + has_);
              else if (box === '.loop-row' && name !== '--row-none' && contrast(has_, under(n)) < 4.5) wrong.push(skin + ' ' + css + ' has ' + contrast(has_, under(n)).toFixed(1));
            }
          }
        }
        root.dataset.skin = dressed || 'default';
        if (!dressed) delete root.dataset.skin;
        dispatchEvent(new Event('skin'));
        if (wrong.length) throw new Error(wrong.length + ' wrong: ' + [...new Set(wrong)].slice(0, 6).join(', '));
      }, () => true);
    }
    goTo_('tracker');
    await until(() => visible(rows()));
    while (await notes(0, 0) !== 4) { up('undo').click(); await inLine; await wait(300); }
    await until(settled);
    await test('who is in the scenes stays in the cell when another page chooses an instrument', async () => {
      inScenes();
      cellOf(1, 0).click();
      await until(() => at().track === 0 && state.band.chosen === 1);
      await wait(500);
      stopOf(grid()).focus();
      const was = document.activeElement;
      await post('/api/band', { do: 'choose', place: 2 });
      await until(() => at().track === 1);
      await wait(300);
      if (document.activeElement !== was) throw new Error('the focus went to ' + document.activeElement.id);
    }, () => cell.scene === 1 && cell.track === 0 && cellOf(1, 0).tabIndex === 0);
    await post('/api/band', { do: 'choose', place: 1 });
    await until(() => at().track === 0);
  }

  // The song as a file: the sheet is the same in every view, and an edit here makes the song unsaved
  async function saved() {
    const sheet_ = () => one('.loop-shelf'), asks = () => one('.loop-ask'), copies_ = () => $$('.loop-recover .loop-copy', all);
    const inSheet = (what, name) => $$('[data-do="' + what + '"]', sheet_()).find((n) => name === undefined || n.dataset.name === name);
    const songIs = (name, unsaved) => {
      const s = state.loops.song, words = 'File, ' + (name || 'Untitled') + (unsaved ? ', not saved' : name ? ', saved' : '');
      return s.name === name && s.unsaved === unsaved && up('shelf').getAttribute('aria-label') === words;
    };
    const reply = async (words, typed) => {
      await until(() => asks());
      if (typed !== undefined) asks().querySelector('input').value = typed;
      $$('[data-do="shelfAnswer"]', asks()).find((n) => n.textContent === words).click();
    };
    const all_ = async () => JSON.stringify([await onBoard().then((s) => [s.order, s.scenes]), await events(0, 0), await events(0, 1), await events(1, 0), await events(1, 2)]);
    await test('the File key opens its sheet over the rows', () => { up('shelf').focus(); up('shelf').click(); }, () => sheet_().open && sheet_().contains(document.activeElement) && !!inSheet('shelfNew'));
    await test('and Save as keeps the song', async () => { inSheet('shelfSaveAs').click(); await reply('Save', 'Rows'); }, () => songIs('Rows', false) && !asks(), 8000);
    await until(() => inSheet('shelfOpen', 'Rows'));
    await test('no key pressed in the sheet is one for the rows, the order or the scenes', async () => {
      const was = await all_(), place_ = JSON.stringify([at(), cell]);
      inSheet('shelfOpen', 'Rows').focus();
      for (const code of ['KeyZ', 'Digit4', 'Delete', 'Insert', 'Minus', 'ArrowDown', 'ArrowRight', 'PageDown', 'End']) type(code);
      await wait(600);
      if (await all_() !== was) throw new Error('something was written');
      if (JSON.stringify([at(), cell]) !== place_) throw new Error('the cursor went on');
    }, () => songIs('Rows', false) && sheet_().contains(document.activeElement));
    await test('Escape closes it, and the File key has the focus', () => type('Escape'), () => !sheet_().open && document.activeElement === up('shelf'));
    const EDITS = [
      ['a note that is typed', () => { inRows(); toTop(); type('ArrowDown'); type('KeyZ'); }],
      ['a note that is deleted', () => { inRows(); toTop(); type('Delete'); }],
      ['Insert, which moves the rest of the column', () => { inRows(); toTop(); type('Insert'); }],
      ['a bar more for a block', () => { inOrder(); line(0).click(); press_('arrMore'); }],
      ['a block that is deleted', () => { inOrder(); line(1).click(); type('Delete'); }],
      ['another pattern in a scene', () => { inScenes(); cellOf(0, 0).click(); press_('trkMore'); }],
      ['another name of a scene', () => { inScenes(); cellOf(1, 0).click(); enter(one('.trk [data-do="arrName"]'), 'Middle'); }],
    ];
    for (const [words, edit] of EDITS) {
      const was = await all_();
      await test(words + ' makes the song unsaved', edit, async () => songIs('Rows', true) && await all_() !== was);
      await test('and Undo takes it back, which the board counts as a change too, as on the Looper', () => up('undo').click(), async () => songIs('Rows', true) && await all_() === was);
      await until(settled);
      await test('Save asks nothing', () => saveOnBoard(), () => songIs('Rows', false) && !question);
    }
    await test('Redo is a change', () => up('redo').click(), () => songIs('Rows', true) && doc.scenes[1].name === 'Middle');
    const changed = await all_();
    await test('New asks, and says that a copy is kept', async () => { up('shelf').click(); await until(() => inSheet('shelfNew')); inSheet('shelfNew').click(); },
      () => /^Rows has changes that are not saved\. Save them before a new song begins\? If not, the board keeps a copy\./.test(asks()?.textContent));
    await test("Don't save empties the rows", async () => { await reply("Don't save"); }, () => songIs('', false) && !doc.order.length && /No song yet/.test(one('.trk-empty').textContent) && at().row === 0, 8000);
    await test('and offers the copy above them', null, () => copies_().length === 1 && visible(copies_()[0]) && /^Unsaved changes of Rows, kept/.test(copies_()[0].textContent));
    openShelf(false);
    await test('none of the notes of the song before are left in the rows', null, () => !copyNow()?.events.length);
    await test('a note in the new song is in the new song', async () => { await until(() => copyNow()); inRows(); toTop(); type('KeyZ'); }, async () => {
      const there = await events(0, slotOf(0));
      if (there.length !== 1 || !songIs('', true)) throw new Error(there.length + ' notes, ' + up('shelf').getAttribute('aria-label') + ', ' + state.loops.song.unsaved + said());
      return true;
    });
    await undo(() => songIs('', false));
    await test('the copy brings the rows back as they were, not saved', () => copies_()[0].querySelector('[data-do="recoverOpen"]').click(),
      async () => songIs('Rows', true) && await all_() === changed && !copies_().length && shows(0, 0, 'C-4') && doc.scenes[1].name === 'Middle', 8000);
    await test('Undo there has nothing of the song before', null, () => state.loops.past.undos === 0);
    await test('a click on another block after that goes there', () => { inOrder(); line(1).click(); }, () => at().entry === 1 && at().row === 32);
    await test('Open saved asks, and shows the saved one', async () => { up('shelf').click(); await until(() => inSheet('shelfOpen', 'Rows')); inSheet('shelfOpen', 'Rows').click(); await reply("Don't save"); },
      () => songIs('Rows', false) && !songOld && doc.scenes[1].name !== 'Middle' && copies_().length === 1, 8000);
    openShelf(false);
    const kept = await all_(), was = socket;
    await test('a saved song is open again after a restart of the board, and the rows are its rows', async () => { inRows(); toTop(); await real('/__restart'); },
      async () => socket && socket !== was && songIs('Rows', false) && fresh() && !songOld && await all_() === kept && !!copyNow() && shows(0, 0, 'C-4'), 15000);
    await test('and an edit makes it unsaved there too', () => { inRows(); toTop(); type('ArrowDown'); type('KeyZ'); }, async () => songIs('Rows', true) && await notes(0, 0) === 5);
    await undo(async () => await all_() === kept);
    await test('the copy can be thrown away, which asks first', async () => { copies_()[0].querySelector('[data-do="recoverDrop"]').click(); await reply('Throw away'); }, () => !copies_().length && songIs('Rows', true));
    openShelf(false);
    inRows();
    toTop();
  }

  // The instrument of the cursor is taken out of the band by somebody else
  async function leaves() {
    await test('an instrument that goes while the cursor is in it: no key writes until somebody goes somewhere', async () => {
      inRows();
      toTop();
      if (!at().track) nextOne();
      await until(() => state.band.chosen === 2 && at().track === 1);
      type('ArrowDown', {}, 3);
      quietToast();
      const row = at().row;
      await post('/api/band', { do: 'remove', place: 2, id: unitAt(2).id });
      await until(() => !unitAt(2), 9000);
      await until(() => toastIs(/instrument the cursor was in is gone/));
      if (at().row !== row) throw new Error('the cursor went to row ' + at().row);
      quietToast();
      const before = await count();  // its loops went with it
      for (const code of ['KeyZ', 'Delete', 'Insert', 'Digit4']) type(code);
      type('ArrowUp', CTRL_);
      await wait(400);
      if (await count() !== before) throw new Error('a note was written or deleted');
    }, () => at().gone === 'instrument' && focused() && toastIs(/instrument the cursor was in is gone/));
    await test('a click on a row goes on', async () => {
      tap(0, 1);
      await until(() => copyNow());
      type('KeyZ');
    }, async () => !at().gone && at().track === 0 && (await events(0, 0)).some((e) => e.at === 240 && e.a === 60));
    await undo(async () => await notes(0, 0) === 4);
    await test('a number half typed for it changes nothing, which is said', async () => {
      const free = () => state.band.found.find((f) => f.free);
      while (!free()) { await real('/__free'); await wait(300); }
      await post('/api/band', { do: 'add', id: free().id });
      await until(() => unitAt(2), 15000);
      await elsewhere({ do: 'setCell', scene: 1, track: 1, play: -1 });
      await elsewhere({ do: 'setCell', scene: 0, track: 1, play: -1 });
      await elsewhere({ do: 'setCell', scene: 2, track: 1, play: -1 });
      inScenes();
      cellOf(1, 1).click();
      await until(() => state.band.chosen === 2);
      quietToast();
      type('Digit1');
      const was = JSON.stringify((await onBoard()).scenes);
      if (was !== JSON.stringify(doc.scenes)) throw new Error('it was sent');
      await post('/api/band', { do: 'remove', place: 2, id: unitAt(2).id });
      await until(() => !unitAt(2), 9000);
      await wait(1500);
      if (JSON.stringify((await onBoard()).scenes) !== was) throw new Error('it went to another cell');
    }, () => toastIs(/typing for is gone/), 2000);
    await test('who picks another instrument by its head goes on there', async () => {
      if (at().gone !== 'instrument') throw new Error('it is not gone');
      one('.trk-head[data-track="0"] .trk-who').click();
      await until(() => !at().gone && at().track === 0);
      inRows();
      toTop();
      type('ArrowDown');
      await until(() => copyNow());
      type('KeyZ');
    }, async () => (await events(0, 0)).some((e) => e.at === 240 && e.a === 60));
    await undo(async () => await notes(0, 0) === 4);
    for (let i = 0; i < 3; i++) { up('undo').click(); await inLine; await wait(300); }
    await until(cellIs(0, 1, 2));
  }

  // As much as fits: 8 instruments, all 12 places and a long song
  async function full() {
    await test('8 instruments and 4 places without one have a column each', async () => {
      for (let i = units().length; i < 8; i++) {
        const free = () => state.band.found.find((f) => f.free && !units().some((u) => u.id === f.id));
        while (!free()) { await real('/__free'); await wait(300); }
        await post('/api/band', { do: 'add', id: free().id });
        await until(() => units().length > i, 15000);
      }
      for (let t = 8; t < 12; t++) await elsewhere({ do: 'setCell', scene: 0, track: t, play: 0 });
    }, () => $$('.trk-head:not(.trk-gone)', all).length === 8 && $$('.trk-gone', all).length === 4, 20000);
    await test('a song of 128 blocks and thousands of bars is shown', async () => {
      for (let i = (await onBoard()).order.length; i < 128; i++) await elsewhere({ do: 'addEntry', scene: i % 3, bars: 200 });
      await until(() => $$('.trk-entry', all).length === 128, 20000);
      inRows();
      type('End');
    }, () => at().row === allRows() - 1 && $$('.trk-num', all).length > 5 && $$('.trk-num', all).length < 200, 20000);
    await test('its last row is in sight', null, () => { const c = TRACKER.stop().getBoundingClientRect(), r = rows().getBoundingClientRect(); return c.top > r.top && c.bottom <= r.bottom; });
    await test('and a note typed at the end is at the end', async () => { if (!TRACKER.playsHere()) nextOne(); type('KeyZ'); }, () => /C-/.test(textAt2(at().track)));
    await test('the last instrument comes in sight', () => { for (let i = 0; i < 9 && at().track < 7; i++) nextOne(); }, () => { const c = TRACKER.stop().getBoundingClientRect(), r = rows().getBoundingClientRect(); return at().track === 7 && c.left >= r.left && c.right <= r.right; });
    await test('only what is in sight is on the page', null, () => $$('.trk-part', all).length < 1500);
    const took = [];
    await test('a picture of it takes less than 30 ms', async () => {
      toTop();
      for (let i = 0; i < 20; i++) {
        rows().scrollTop = 500 + i * 400;
        const from = performance.now();
        await wait(0);
        TRACKER.frame();
        took.push(performance.now() - from);
        await wait(20);
      }
      took.sort((a, b) => a - b);
    }, () => took[10] < 30);  // the middle one: the slowest depends on what else the PC does
    remember('song-view', 'looper');
    for (const [view_, width] of [['looper', 1280], ['looper', 1100], ['looper', 1024], ['arranger', 1280], ['tracker', 1280]]) {
      const frame = el('iframe', { src: '/?frame=' + view_ + width + '#' + view_, width, height: 800 });
      document.body.append(frame);
      const wide = () => frame.contentDocument.documentElement.scrollWidth;
      await test('nothing of the ' + view_ + ' is wider than a window of ' + width, null, () => {
        if (frame.contentDocument?.querySelector('#loops-screen')?.dataset.view !== view_ || !frame.contentDocument.querySelectorAll('.loop-track').length) return false;
        if (wide() > width) throw new Error('it is ' + wide());
        return true;
      }, 9000);
      frame.remove();
    }
    remember('song-view', 'tracker');
    results.push('      the middle picture took ' + took[10].toFixed(1) + ' ms, the slowest ' + took[19].toFixed(1) + ' ms');
  }
  const allRows = () => totalBars() * barTicks() / step;
  const textAt2 = (track) => Array.from({ length: 8 }, (_, i) => textAt(track, allRows() - 8 + i)).join('\n');

  async function afterRestart() {
    const was = socket;
    await test('after a restart of the board the rows are those of the loops it has then', () => real('/__restart?empty'), () => socket && socket !== was && /No song yet/.test(one('.trk-empty').textContent) && fresh() && !songPending && !songOld, 15000);
    await test('and the first note', async () => { await until(() => copyNow()); quietToast(); inRows(); toTop(); type('KeyZ'); }, async () => await notes(at().track, slotOf(at().track)) === 1 && !$('toast').classList.contains('show'));
  }

  // What a screen reader gets: the name of the cell with the focus, and what the page says by itself
  async function byEar() {
    const heard = [], now = () => document.activeElement.getAttribute('aria-label') || document.activeElement.textContent;
    const watch = new MutationObserver((list) => { for (const m of list) if (m.target.textContent && !heard.includes(m.target.textContent)) heard.push(m.target.textContent); });
    for (const id of ['said', 'alarm']) watch.observe($(id), { childList: true });
    const plain_ = (name) => name.replace(/[^\w ]/g, '.');
    // One key, and what the cell it goes to begins with
    const goes = (key_, more, words) => test('by ear: ' + (more.ctrlKey ? 'Ctrl ' : '') + (more.shiftKey ? 'Shift ' : '') + key_ + ', then ' + words, () => type(key_, more),
      () => { if (!new RegExp(words).test(now())) throw new Error(now()); return focused(); }, 3000);
    const says = async (name, act_, words, ms = 6000) => {
      await wait(1100);  // what was said before has been told by then
      heard.length = 0;
      await test('by ear: ' + name, act_, () => { if (!heard.some((h) => words.test(h))) throw new Error(heard.join(' / ')); return true; }, ms);
    };
    const SHIFT = { shiftKey: true };
    if (state.clock.running) { up('halt').click(); await until(() => !state.clock.running); }
    await until(async () => await orderIs(ORDER)() && settled());
    inRows();
    toTop();
    type('Home', CTRL_);
    await test('by ear: the region has the name of the view', null, () => all.getAttribute('aria-label') === 'Tracker');
    await test('by ear: the rows have no headers, which would be said on top of the names', null, () => !one('.trk-rows :is([role="rowheader"], [role="columnheader"])'));
    await test('by ear: the help for the keys is there once, and Tab comes to it after the rows', () => TRACKER.stop().focus(), () => {
      const infos = $$('.info[data-help="trk_keys"]', all).filter(visible);
      const next = $$('button, select, input, [tabindex="0"]', all).find((n) => visible(n) && !n.disabled && n.tabIndex === 0 && (TRACKER.stop().compareDocumentPosition(n) & 4) && !n.matches('.guide-go'));
      return infos.length === 1 && next === infos[0] && ['Enter', 'Space', 'F1 to F8', 'F9', 'Shift and a letter', 'Shift Space', 'Escape'].every((k) => HELP.trk_keys[1].includes(k + ':'));
    });
    await goes('ArrowDown', {}, '^1\\.2, ');
    await goes('ArrowUp', {}, '^Step 1, C 4, velocity 90');
    await goes('PageDown', {}, '^Bar 2, step 1, repeat, C 4');
    await goes('ArrowDown', {}, '^1\\.2, (?!repeat)');
    await goes('ArrowRight', CTRL_, '^' + plain_(nameOf(1)) + ', ');
    await goes('ArrowLeft', CTRL_, '^' + plain_(nameOf(0)) + ', ');
    type('ArrowUp');
    await goes('PageDown', {}, '^Block 2, .+, bar 3, step 1, ');
    await test('by ear: and no instrument there, as it is the same', null, () => !now().includes(nameOf(0)));
    await goes('ArrowDown', SHIFT, '^2 steps, ' + plain_(nameOf(0)) + ', ');
    await goes('ArrowDown', SHIFT, '^3 steps, ');
    await says('Escape says that nothing is selected', () => type('Escape'), /^Nothing is selected$/);
    await says('select all says how much', () => type('KeyA', CTRL_), /^\d+ notes?( and .+)? selected, \d bars?$/);
    type('Escape');

    // Where it plays from
    toTop();
    type('PageDown');
    type('PageDown');
    await says('Shift Space says the bar', () => type('Space', { key: ' ', ...SHIFT }), /^Plays from bar 3$/);
    await test('Play song is pressed while it plays', null, () => lit(one('[data-do="songPlay"]')));
    await says('Space says in which bar it stops', () => type('Space', { key: ' ' }), /^Stopped at bar [34]$/);
    await test('then Play song is not pressed, and beside it stands what comes', null,
      () => !state.clock.running && state.loops.song.playing && !lit(one('[data-do="songPlay"]')) && /Starts with the clock/.test(one('.loop-songbar').textContent));
    await says('Space again says from where it plays', () => type('Space', { key: ' ' }), /^Plays from bar 3$/);
    up('halt').click();
    await until(() => !state.clock.running);
    await says('Play from the cursor says the bar too', () => one('[data-do="trkHere"]').click(), /^Plays from bar 3$/);
    up('halt').click();
    await until(() => !state.clock.running);

    // Keys that keep the focus, and the way back
    const mute = one('.trk-head[data-track="1"] [data-do="mute"]');
    await test('Mute in the head of a column keeps the focus, and is pressed', () => { inRows(); toTop(); mute.focus(); mute.click(); }, () => loopAt(1).mute && lit(mute) && document.activeElement === mute);
    await wait(700);
    await test('and again', () => mute.click(), () => !loopAt(1).mute && !lit(mute) && document.activeElement === mute);
    for (const which of ['trkSkip', 'lead', 'leadBars', 'mute']) {
      await test('Escape in ' + which + ' goes back to the cursor', () => {
        inRows();
        const n = $$('[data-do="' + which + '"]', all).find(visible);
        n.focus();
        if (document.activeElement !== n) throw new Error('no focus');
        type('Escape');
      }, () => focused());
    }
    await test('Escape in the name of a scene goes back too, and the name stays', () => {
      inScenes();
      const n = one('.trk [data-do="arrName"]');
      n.focus();
      n.value = 'Wrong';
      type('Escape');
    }, async () => focused() && one('.trk [data-do="arrName"]').value !== 'Wrong' && (await onBoard()).scenes.every((s) => s.name !== 'Wrong'));

    // What was silent
    await test('the lead-in has its control beside Record, and its bars', () => enter(one('.trk-bar [data-do="leadBars"]'), '2'),
      () => state.loops.leadIn === 2 && visible(one('.trk-bar [data-do="lead"]')) && /^Record after a lead-in, /.test(one('.trk-bar [data-do="lead"]').getAttribute('aria-label')));
    enter(one('.trk-bar [data-do="leadBars"]'), '1');
    await until(() => state.loops.leadIn === 1);
    await says('a scene that gets a name', () => { inScenes(); cellOf(0, 0).click(); enter(one('.trk [data-do="arrName"]'), 'Named'); }, /^Scene 1 is named Named$/);
    await says('and its undo', () => up('undo').click(), /^Undone: the name of scene 1, now /);
    inRows();
    toTop();
    await says('a longer pattern', () => $$('.loop-edit [data-do="moreBars"]', all).find(visible).click(), /^2 bars$/);
    await says('and its undo', () => up('undo').click(), /^Undone: the length of .+, now 1 bar$/);
    await until(settled);
    await test('where nothing plays, a key says why it does nothing', () => {
      inRows();
      toTop();
      type('End', CTRL_);
      if (copyNow()) throw new Error('something plays there');
      quietToast();
      type('KeyC', CTRL_);
    }, () => toastIs(/is silent here\. Give it a pattern/));
    const scene = (await onBoard()).scenes[0].cells.join();
    await says('New pattern here says which and where', () => $$('[data-do="trkNew"]', all).find(visible).click(), /^New pattern \d+, .+ in .+$/);
    await says('and its undo', () => up('undo').click(), /^Undone: .+ in .+, now silent$/);
    await until(async () => (await onBoard()).scenes[0].cells.join() === scene && settled());

    // Under Assistance the letters can be only in the steps, and Insert and Delete go with them
    const of_ = async () => JSON.stringify(await events(0, 0));
    inRows();
    toTop();
    type('Home', CTRL_);
    const was = await of_();
    remember('assist-steps', 'steps');
    await test('with the keys of the notes only in the steps, none of them writes from another control', async () => {
      for (const n of [one('[data-do="trkHere"]'), mute]) {
        n.focus();
        for (const k of ['Insert', 'KeyZ', 'Delete', 'Backspace']) { type(k); await wait(30); }
      }
      await inLine;
      await wait(200);
      if (await of_() !== was) throw new Error('something was written');
    }, () => document.activeElement === mute);
    await test('and in the rows Insert does', () => { inRows(); type('Insert'); }, async () => await of_() !== was);
    remember('assist-steps', 'anywhere');
    await undo(async () => await of_() === was);
    await test('set back it writes from there too', () => { mute.focus(); type('Insert'); }, async () => await of_() !== was);
    await undo(async () => await of_() === was);
    inRows();
    toTop();
    watch.disconnect();
  }

  async function run() {
    await until(() => state?.loops && units().length > 1 && copyNow());
    if (trackNow()) DO.choose(0);
    await until(() => trackNow() === 0);
    await loops();
    await song();
    await editing();
    await order();
    await scenes();
    await playing();
    await byEar();
    await mishaps();
    await test('all that is pressed is large enough for a finger', null, () => {
      if (!touch) return true;
      const small = [];
      for (const which of ['order', 'scenes']) {
        tab(which);
        TRACKER.frame();
        small.push(...$$('.trk button, .trk input, .trk select, .loop-edit button, .loop-edit select, .trk-entry, .trk-scene:not(.trk-tracks)', all).filter((n) => visible(n) && !n.matches('.info, .guide-go') && n.offsetHeight < 40));
      }
      if (small.length) throw new Error(small.slice(0, 6).map((n) => (n.dataset.do || n.className) + ' ' + n.offsetWidth + 'x' + n.offsetHeight).join(', '));
      return true;
    });
    await saved();
    await leaves();
    await full();
    await afterRestart();
    await test('no errors on the page', null, () => !problems.length);
  }

  run().catch((e) => results.push('FAIL  the test itself: ' + e.message)).then(() => {
    const failed = results.filter((r) => r.startsWith('FAIL')).length, passed = results.filter((r) => r.startsWith('ok')).length;
    const pre = document.createElement('pre');
    pre.id = 'test-results';
    pre.textContent = results.concat(problems).join('\n') + '\n' + passed + ' of ' + (passed + failed) + ' passed';
    document.body.prepend(pre);
    localStorage.clear();  // the next run starts as a first visit
  });
})();
