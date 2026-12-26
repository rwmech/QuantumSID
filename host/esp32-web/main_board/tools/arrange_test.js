/*
 * arrange_test.js
 * Description: clicks, drags and types through the Arranger against mock_loops.py and lists what
 *              passed. The Looper view of the same page is tested by loops_test.js
 * Status: complete for the switch between the views, scenes and the order of a song
 * Required: mock_loops.py without --demo, opened as http://localhost:8082/?test=arranger#loops (never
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
  const seen = () => JSON.stringify({ order: ARRANGE.song()?.order.slice(0, 12), entry: ARRANGE.entry(), cell: ARRANGE.cell(), waits: ARRANGE.waits(), song: state.loops.song }).slice(0, 700);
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
  const press_ = (what) => one('.arr [data-do="' + what + '"]').click();
  const goTo = (to) => one('[data-do="view"][data-view="' + to + '"]').click();
  const visible = (node) => !!node && node.offsetWidth > 0 && node.offsetHeight > 0;
  const blocks = () => $$('.arr-block', all);
  const chip = (scene) => one('.arr-chip[data-scene="' + scene + '"]');
  const cellOf = (scene, track) => one('.arr-cell[data-scene="' + scene + '"][data-col="' + track + '"]');
  const choice = (play) => one('.arr-choices [data-play="' + play + '"]');
  const zooms = () => $$('.arr [data-do="arrZoom"]', all);
  const ruler = () => one('.arr-ruler');
  const scroll = () => one('.arr-scroll');
  const lit = (node) => node.getAttribute('aria-pressed') === 'true';
  const toastIs = (words) => $('toast').classList.contains('show') && words.test($('toast').textContent);
  const enter = (node, value) => {
    node.value = value;
    node.dispatchEvent(new Event('change', { bubbles: true }));
  };
  function type(code, more = {}, times = 1) {
    const key = more.key || (/^Key/.test(code) ? code[3].toLowerCase() : code);
    const send = (kind, repeat) => (document.activeElement || document.body).dispatchEvent(new KeyboardEvent(kind, { key, code, bubbles: true, cancelable: true, repeat, ...more }));
    for (let i = 0; i < times; i++) send('keydown', i > 0);  // held down it comes again and again
    send('keyup', false);
  }

  // What a screen reader is told of it, and what has become of it
  const says = (words, then) => async () => words.test($('said').textContent) && await then();

  // What the board has, not what the page shows
  const onBoard = async () => { await inLine; return fetch('/api/song').then((r) => r.json()); };
  // The board has it, and the page has what the board has
  async function both(wanted) {
    const there = await onBoard(), here = ARRANGE.song();
    const same = (what) => JSON.stringify(there[what]) === JSON.stringify(here[what]);
    return !ARRANGE.waits() && same('order') && same('scenes') && same('repeat') && wanted(there);
  }
  const orderIs = (words) => () => both((s) => s.order.map((e) => e.join('x')).join(' ') === words);
  const cellIs = (scene, track, play) => () => both((s) => s.scenes[scene].cells[track] === play);
  const pattern = async (track, slot) => new DataView(await (await fetch('/api/loop?track=' + track + '&slot=' + slot)).arrayBuffer());
  const notes = async (track, slot) => { await inLine; return (await pattern(track, slot)).getUint16(4, true); };
  // As another page would do it, on what the board has now
  async function elsewhere(body) {
    const { changed } = await fetch('/api/song').then((r) => r.json());
    return post('/api/loops', { changed, ...body });
  }
  // Notes straight to a pattern of the board, one a beat, see loop_json.h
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
      writeEvent(data, 16 + i * 17 + 9, { at: i * 960, length: 480, kind: 0, column: 0, a, b: 90 });
    });
    await request('/api/loop', { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: data.buffer });
  }
  // What the page asks of the loops, so that what must not be asked can be looked for
  const asked = [];
  const opened = () => asked.filter((b) => b.do === 'openPattern').length;
  let held = null;   // while it is a promise, a pattern that the page fetches does not come
  let first = null;  // done once, before the next edit of the page goes out
  let broken = false, songs = 0, late = 0;  // the song does not come, how often it was asked for, and how much later it comes
  const real = window.fetch;
  window.fetch = async (url, more) => {
    if (url === '/api/song' && more?.signal && !more.method) {  // by the page, not by this test
      songs++;
      if (broken) {
        await wait(5);
        throw new TypeError('Failed to fetch');
      }
      const reply = await real(url, more);
      if (late) await wait(late);
      return reply;
    }
    if (held && String(url).startsWith('/api/loop?')) await held;
    if (url === '/api/loops' && more?.body) {
      asked.push(JSON.parse(more.body));
      const now = first;
      first = null;
      if (now) await now();
    }
    return real(url, more);
  };

  // With a mouse or a finger. steps: where it goes, [x, y] each
  const middle = (node) => { const r = node.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; };
  function point(kind, node, [x, y], pointerType, pointerId = 7) {
    node.dispatchEvent(new PointerEvent(kind, { bubbles: true, cancelable: true, pointerId, isPrimary: pointerId === 7, pointerType, clientX: x, clientY: y,
      button: kind === 'pointermove' ? -1 : 0, buttons: kind === 'pointerup' ? 0 : 1 }));
  }
  async function drag(node, steps, { by = 'mouse', hold = 0, end = true } = {}) {
    const from = middle(node);
    point('pointerdown', node, from, by);
    if (hold) await wait(hold);
    for (const step of steps) {
      point('pointermove', node, [(from[0] + step[0]) / 2, (from[1] + step[1]) / 2], by);
      point('pointermove', node, step, by);
      await wait(20);
    }
    if (!end) return;
    point('pointerup', node, steps[steps.length - 1], by);
    node.click();  // as a browser does it after a press, and which must pick nothing after a drag
    await wait(80);
  }
  const barPx = () => blocks()[0].offsetWidth / ARRANGE.song().order[0][1];
  const barX = (bar) => scroll().getBoundingClientRect().left - scroll().scrollLeft + bar * barPx();
  const inOrder = (bar) => [barX(bar), middle(blocks()[0])[1]];
  const edgeOf = (e) => blocks()[e].querySelector('.arr-edge');
  const dragEdge = (e, bars, how) => { const [x, y] = middle(edgeOf(e)); return drag(edgeOf(e), [[x + bars * barPx(), y]], how); };

  async function views() {
    await test('the page starts with the Looper', null, () => lit(one('[data-view="looper"]')) && visible(one('.loop-list')) && !visible(one('.arr-song')));
    await test('its key shows the Arranger, and the browser remembers it', () => goTo('arranger'),
      () => lit(one('[data-view="arranger"]')) && !visible(one('.loop-list')) && visible(one('.arr-song')) && recall('song-view') === 'arranger');
    await test('the clock, the song, undo and the notes are there in both', null, () => ['shelf', 'run', 'tempo', 'undo', 'redo', 'metronome', 'step'].every((what) => visible(up(what))) && visible(one('.loop-sheet')));
    await test('the three views have a key each', null, () => $$('[data-do="view"]', all).map((k) => k.textContent).join() === 'Looper,Arranger,Tracker');
    await test('with no scenes it says what to do, and makes none of loops that are empty', null,
      () => /No scenes yet/.test(one('.arr-empty').textContent) && one('.arr-empty [data-do="arrFromLoops"]').disabled && !visible(one('.arr-time')) && !visible(one('.arr-table')));
    let words = '';
    await test('with no instrument it says that, and where to get one', () => {
      const was = state;
      state = { ...was, band: { ...was.band, units: [] } };
      ARRANGE.show();
      words = one('.arr-empty').textContent + one('.arr-empty a')?.getAttribute('href');
      state = was;
      ARRANGE.show();
    }, () => /No instrument in the band/.test(words) && /#live/.test(words) && /No scenes yet/.test(one('.arr-empty').textContent));
    await putNotes(0, 0, 1, [60, 62, 64, 65]);
    await putNotes(0, 1, 2, [72, 74, 76, 77, 79]);
    await putNotes(1, 0, 1, [36, 38]);
    await putNotes(1, 2, 4, [40, 41]);
    await until(() => loopAt(0).events === 4 && loopAt(1).events === 2 && patternAt(1, 2));
  }

  async function scenes() {
    await test('a scene is made of the loops there are now', () => press_('arrFromLoops'), () => both((s) => s.scenes.length === 1 && s.scenes[0].cells.join() === '0,0' + ',-1'.repeat(10)));
    await test('and an empty one', () => press_('arrNew'), says(/^Scene 2 added$/, () => both((s) => s.scenes.length === 2 && s.scenes[1].cells.every((c) => c === -1))));
    await test('the new one is picked', null, () => ARRANGE.cell().scene === 1 && lit(chip(1)) && visible(one('.arr-table')) && !visible(one('.arr-empty')));
    await test('it gets a name', () => enter(one('.arr [data-do="arrName"]'), '<b id=x>Verse</b>'), () => both((s) => s.scenes[1].name === '<b id=x>Verse</b>'));
    await test('which is text on the page, never HTML', null, () => !$('x') && chip(1).textContent.includes('<b id=x>Verse</b>'));
    await test('a name that is too long is not sent, and that is said', () => enter(one('.arr [data-do="arrName"]'), '\u00e4'.repeat(12)),
      async () => toastIs(/too long/) && (await onBoard()).scenes[1].name === '<b id=x>Verse</b>');
    await test('a cell is picked with a tap, and what it plays under the table', () => { cellOf(1, 0).click(); choice(1).click(); }, cellIs(1, 0, 1));
    await test('picking it shows its notes below, and opens nothing', null, () => trackNow() === 0 && slotOf(0) === 1 && openSlot(0) === 0 && copyNow()?.events.length === 5 && !opened());
    await test('the head of the picked instrument stands out from the others', null, () => {
      const value = getComputedStyle(cellOf(1, 0)).getPropertyValue('--value').trim(), mine = one('.arr-table .arr-mine');
      const colour = (head) => getComputedStyle(head).color;
      const others = $$('.arr-table th[scope="col"]:not(.arr-mine)', all);
      if (others.some((h) => colour(h) === colour(mine))) throw new Error('all are ' + colour(mine) + ', it should be ' + value);
      return others.length > 1;
    });
    await test('goes on', () => { cellOf(1, 1).click(); choice(-2).click(); }, cellIs(1, 1, -2));
    await test('silent', () => choice(-1).click(), cellIs(1, 1, -1));
    await test('a pattern without notes is marked, and can be put in to be written', () => choice(5).click(),
      async () => await cellIs(1, 1, 5)() && choice(5).classList.contains('arr-none') && !choice(0).classList.contains('arr-none'));
    choice(-2).click();
    await test('a copy of a scene', () => { chip(0).click(); press_('arrCopyScene'); }, () => both((s) => s.scenes.length === 3 && s.scenes[2].cells.join() === s.scenes[0].cells.join() && ARRANGE.cell().scene === 2));
    await test('the arrow keys go through the table', () => { cellOf(0, 0).focus(); type('ArrowRight'); type('ArrowDown'); }, () => document.activeElement === cellOf(1, 1));
  }

  async function orderByKeys() {
    await test('a scene goes into the order, as long as its longest pattern', () => { chip(0).click(); press_('arrAdd'); }, orderIs('0x1'));
    await test('and the next one behind it', () => { chip(1).click(); press_('arrAdd'); }, says(/^Block 2 added, /, orderIs('0x1 1x2')));
    await test('with + Block at the end', () => { blocks()[0].click(); press_('arrEnd'); }, orderIs('0x1 1x2 0x1'));
    await test('+ makes it longer, and - shorter', () => { press_('arrMore'); press_('arrMore'); press_('arrMore'); press_('arrLess'); }, orderIs('0x1 1x2 0x3'));
    await test('never under a bar', () => blocks()[0].click(), () => one('.arr [data-do="arrLess"]').disabled && !one('.arr [data-do="arrMore"]').disabled);
    await test('Later and Earlier move it', () => { press_('arrForth'); press_('arrForth'); press_('arrBack'); }, says(/^Block 2 of 3$/, orderIs('1x2 0x1 0x3')));
    await test('the block that was moved stays picked', null, () => ARRANGE.entry() === 1 && lit(blocks()[1]));
    await test('Copy puts it once more', () => press_('arrCopy'), orderIs('1x2 0x1 0x1 0x3'));
    await test('it can be another scene', () => enter(one('.arr [data-do="arrTo"]'), '2'), orderIs('1x2 0x1 2x1 0x3'));
    await test('Delete takes it out', () => press_('arrDelete'), says(/^Block 3 taken out$/, orderIs('1x2 0x1 0x3')));
    await test('the arrows go from block to block', () => { blocks()[0].focus(); blocks()[0].click(); type('ArrowRight'); type('ArrowRight'); }, () => ARRANGE.entry() === 2 && document.activeElement === blocks()[2]);
    if (trackNow()) DO.choose(0);
    await until(() => trackNow() === 0);
    await test('a block that is picked shows what the instrument plays there', () => blocks()[1].click(), () => slotOf(0) === 0 && ARRANGE.cell().scene === 0 && copyNow().events.length === 4);
    await test('and another one what it plays in that', () => blocks()[0].click(), () => slotOf(0) === 1 && ARRANGE.cell().scene === 1 && copyNow().events.length === 5 && !opened());
    blocks()[2].focus();
    blocks()[2].click();
    await test('with Alt they move the block, which keeps the focus', () => type('ArrowLeft', { altKey: true }), async () => await orderIs('1x2 0x3 0x1')() && document.activeElement === blocks()[1]);
    await test('+ and - on the keyboard', () => { type('Equal', { key: '+' }); type('Equal', { key: '+' }); type('Minus', { key: '-' }); }, orderIs('1x2 0x4 0x1'));
    const count = async () => await notes(0, 0) + await notes(0, 1), was = await count();
    await test('Delete on a block takes the block and no notes', () => { one('.loop-sheet').focus(); moveTo({ row: 0, field: 0 }); blocks()[1].focus(); type('Delete'); }, async () => await orderIs('1x2 0x1')() && await count() === was);
    await test('a letter on a block types no note', () => { blocks()[0].focus(); type('KeyZ'); }, async () => await count() === was);
    await test('undo says what it takes back', null, () => up('undo').title === 'Undo Delete of a block');
    await test('it works on a block too, and the page shows the song as it is then', () => type('KeyZ', { ctrlKey: true }), orderIs('1x2 0x4 0x1'));
    await test('and redo', () => up('redo').click(), orderIs('1x2 0x1'));
    await test('many edits at once go one after the other', () => { blocks()[1].click(); for (let i = 0; i < 12; i++) press_('arrMore'); press_('arrBack'); press_('arrCopy'); }, orderIs('0x13 0x13 1x2'));
    press_('arrDelete');
    blocks()[0].click();
    for (let i = 0; i < 9; i++) press_('arrLess');
    await until(orderIs('0x4 1x2'));
  }

  // Every guide of the three views, with a song: each step has its control, also those that are left
  // out without a song. page_test.js walks through all guides of the page without one
  async function guides() {
    const card = guide.card, wrong = [];
    const was = asked.length;
    await test('the guides of the three views show every step, and send nothing', async () => {
      const tours = guide.tours.filter((t) => ['Looper', 'Arranger', 'Tracker'].includes(t.group));
      for (const t of tours) {
        $('guide-key').click();
        await until(() => guide.sheet.matches(':popover-open'));
        guide.sheet.querySelector('[data-tour="' + t.id + '"]').click();
        await until(() => guide.open() === t);
        const steps = [];
        for (let i = 0; i < 40 && guide.open() === t; i++) {
          steps.push(card.dataset.step);
          await wait(30);
          const c = card.getBoundingClientRect(), s = t.steps.find((x) => x.id === card.dataset.step);
          if (c.left < 0 || c.top < 0 || c.right > innerWidth || c.bottom > innerHeight) wrong.push(card.dataset.step + ' off the screen');
          // The keys of a computer are not listed on a tablet
          if (s && s.id !== 'loop-keys' && !visible(document.querySelector(s.target))) wrong.push(s.id + ' has no control');
          [...card.querySelectorAll('button')].find((b) => /^(Start|Next|Done)$/.test(b.textContent)).click();
        }
        for (const s of t.steps) if (!steps.includes(s.id)) wrong.push(s.id + ' not shown');
      }
      if (tours.length !== 9 || wrong.length || asked.length !== was) throw new Error(tours.length + ' guides, ' + (asked.length - was) + ' requests, ' + wrong.join(', '));
    }, () => !guide.open());
    await test('an address goes to a view', () => { location.hash = '#looper'; }, () => visible(one('.loop-list')) && location.hash === '#loops');
    await test('and to the other', () => { location.hash = '#arranger'; }, () => visible(one('.arr-song')) && location.hash === '#loops');
  }

  async function byDragging() {
    scroll().scrollLeft = 0;
    one('.arr-song').scrollIntoView({ block: 'start' });
    await test('a scene is dragged onto the order with a mouse', () => drag(chip(2), [inOrder(0.2)]), orderIs('2x1 0x4 1x2'));
    await test('between two blocks', () => drag(chip(1), [inOrder(4.8)]), orderIs('2x1 0x4 1x2 1x2'));
    await test('let go somewhere else it does nothing', () => { const [x, y] = middle(chip(1)); return drag(chip(1), [inOrder(2), [x, y + 90]]); }, orderIs('2x1 0x4 1x2 1x2'));
    await test('a block is dragged along it', () => drag(blocks()[1], [inOrder(8.9)]), async () => await orderIs('2x1 1x2 1x2 0x4')() && ARRANGE.entry() === 3);
    let marked = false;
    await test('while it is dragged a line shows where it goes, and Escape ends it', async () => {
      const block = blocks()[3], to = inOrder(0.1);
      block.focus();
      await drag(block, [to], { end: false });
      marked = visible(one('.arr-mark')) && !!one('.loop-ghost') && parseFloat(one('.arr-mark').style.left) === 0;
      type('Escape');
      point('pointerup', block, to, 'mouse');
      await wait(100);
    }, async () => marked && !one('.loop-ghost') && !visible(one('.arr-mark')) && await orderIs('2x1 1x2 1x2 0x4')());
    await test('its right edge makes it longer, in whole bars', () => dragEdge(0, 2.3), orderIs('2x3 1x2 1x2 0x4'));
    await test('and shorter, down to a bar', () => dragEdge(3, -20), orderIs('2x3 1x2 1x2 0x1'));
    await test('that is one step for undo', () => up('undo').click(), orderIs('2x3 1x2 1x2 0x4'));
    const count = () => asked.length;
    let was = 0;
    await test('a finger that swipes over a block drags nothing', async () => { was = count(); await drag(blocks()[0], [inOrder(6)], { by: 'touch' }); await wait(500); }, async () => count() === was && await orderIs('2x3 1x2 1x2 0x4')());
    await test('held for a moment it drags', () => drag(blocks()[0], [inOrder(10.9)], { by: 'touch', hold: 450 }), orderIs('1x2 1x2 0x4 2x3'));
    await test('and so does one on a scene', () => drag(chip(0), [inOrder(0.1)], { by: 'touch', hold: 450 }), orderIs('0x1 1x2 1x2 0x4 2x3'));
    await test('the edge follows a finger at once', () => dragEdge(0, 1, { by: 'touch' }), orderIs('0x2 1x2 1x2 0x4 2x3'));
  }

  async function lanes() {
    const clickLane = (bar, row) => {
      const lane = $$('.arr-lane', all)[row].getBoundingClientRect();
      one('.arr-song canvas').dispatchEvent(new MouseEvent('click', { bubbles: true, clientX: barX(bar), clientY: lane.top + lane.height / 2 }));
    };
    let undos = 0, sent = 0;
    await test('a click on a lane shows that pattern below', () => { undos = state.loops.past.changes; clickLane(2.5, 0); }, () => ARRANGE.entry() === 1 && slotOf(0) === 1 && copyNow().events.length === 5 && trackNow() === 0);
    await test('and is no step of undo, no change of the song and opens nothing', async () => { sent = asked.length; blocks()[3].click(); cellOf(0, 0).click(); cellOf(1, 0).click(); clickLane(2.5, 0); await wait(300); },
      () => asked.length === sent && openSlot(0) === 0 && state.loops.past.changes === undos && slotOf(0) === 1);
    await test('where it goes on, the pattern it goes on with', () => clickLane(2.5, 1), () => trackNow() === 1 && slotOf(1) === 0);
    clickLane(2.5, 0);
    await test('a note typed there goes into that pattern, not into the open one', async () => {
      await until(() => trackNow() === 0 && copyNow()?.events.length === 5);
      one('.loop-sheet').focus();
      moveTo({ row: 2, field: 0 });
      type('KeyZ');
    }, async () => await notes(0, 1) === 6 && await notes(0, 0) === 4);
    await test('the picked pattern stays picked on the Looper', () => goTo('looper'), () => slotOf(0) === 1 && copyNow().events.length === 6 && visible(one('.loop-one [data-do="usePattern"]')));
    await test('Use this one opens it', () => one('.loop-one [data-do="usePattern"]').click(), () => openSlot(0) === 1 && slotOf(0) === 1 && opened() === 1 && !visible(one('.loop-one [data-do="usePattern"]')));
    await test('Play on a picked pattern plays that one', () => { one('.loop-one [data-do="pattern"][data-slot="0"]').click(); one('.loop-one [data-do="main"]').click(); }, () => openSlot(0) === 0 && ['playing', 'waiting'].includes(loopAt(0).state));
    one('.loop-one [data-do="stop"]').click();
    goTo('arranger');
  }

  async function playing() {
    scroll().scrollLeft = 0;
    await test('a click on the ruler plays from that bar', () => { const r = ruler().getBoundingClientRect(); ruler().dispatchEvent(new MouseEvent('click', { bubbles: true, clientX: barX(5.5), clientY: r.top + 10 })); },
      () => state.clock.running && state.loops.song.playing && state.loops.song.entry === 2 && asked.some((b) => b.do === 'song' && b.play === 2 && b.bar === 1));
    await test('the bar of the song is said, which is not the one of the clock', null, () => /^Block \d of 5, bar ([67]|8|9|1\d) of 13$/.test(one('[data-show="songPlace"]').textContent));
    await test('a line shows where it is, and the block that plays is marked', null, () => visible(one('.arr-line')) && blocks()[state.loops.song.entry].classList.contains('arr-plays'));
    await test('what is picked stays, while the song turns the patterns', () => pickPattern(0, 1), () => state.loops.song.entry >= 3 && slotOf(0) === 1 && openSlot(0) === 0, 12000);
    await test('the view can be changed, and it plays on', () => goTo('looper'), () => visible(one('.loop-list')) && state.loops.song.playing && state.clock.running);
    goTo('arranger');
    await test('Stop song ends it', () => one('[data-do="songStop"]').click(), () => !state.loops.song.playing && !visible(one('.arr-line')));
    await test('Play from here', () => { blocks()[3].click(); press_('arrHere'); }, () => state.loops.song.playing && state.loops.song.entry === 3);
    await test('the ruler works from the keyboard', () => { ruler().focus(); type('Home'); type('ArrowRight'); type('ArrowRight'); type('Enter'); }, () => ruler().getAttribute('aria-valuenow') === '3' && /^bar 3 of \d+, \S/.test(ruler().getAttribute('aria-valuetext')) && state.loops.song.entry === 1);
    await test('the table of the scenes has a name, and each row and column its head', null, () => {
      const t = one('.arr-table');
      return !!t.getAttribute('aria-label') && t.rows.length > 1 && [...t.rows].every((r, i) => (i ? r.cells[0].matches('th[scope="row"]') : [...r.cells].every((c) => c.matches('th[scope="col"]'))));
    });
    one('[data-do="songStop"]').click();
    await test('Repeat', () => press_('arrRepeat'), async () => lit(one('.arr [data-do="arrRepeat"]')) && await both((s) => s.repeat === true));
    await test('and not', () => press_('arrRepeat'), async () => !lit(one('.arr [data-do="arrRepeat"]')) && await both((s) => s.repeat === false));
    up('halt').click();
  }

  async function others() {
    await test('what somebody else changes is shown', () => elsewhere({ do: 'nameScene', scene: 0, name: 'Elsewhere' }), () => chip(0).textContent.includes('Elsewhere'));
    await test('an edit of a song that somebody else changed meanwhile is refused and said, and the song is read again', () => {
      first = () => elsewhere({ do: 'setEntry', entry: 0, bars: 9 });
      blocks()[4].click();
      press_('arrDelete');
    }, async () => toastIs(/changed/) && await orderIs('0x9 1x2 1x2 0x4 2x3')());
    await test('an edit that the board does not take is taken off the page again', async () => {
      first = () => { throw new Error('no answer'); };
      blocks()[0].click();
      press_('arrDelete');
      await until(() => blocks().length === 4);
    }, orderIs('0x9 1x2 1x2 0x4 2x3'));
    await test('the next one works', () => { blocks()[0].click(); for (let i = 0; i < 7; i++) press_('arrLess'); }, orderIs('0x2 1x2 1x2 0x4 2x3'));
    await test('without the board nothing changes', () => { const was = socket; blocks()[0].click(); socket = null; press_('arrDelete'); socket = was; }, async () => toastIs(/not connected/) && await orderIs('0x2 1x2 1x2 0x4 2x3')());
    await test('a scene that is deleted takes its blocks along', () => { chip(1).click(); press_('arrDeleteScene'); }, orderIs('0x2 0x4 1x3'));
    await test('and one undo brings all of it back', () => up('undo').click(), orderIs('0x2 1x2 1x2 0x4 2x3'));
    await test('an instrument that is not there keeps its lane, and says so', () => real('/__here?2,0'), () => $$('.arr-lane', all)[1].textContent.includes('Away'));
    await real('/__here?2,1');
    await test('a place without an instrument has a lane while a scene uses it', () => elsewhere({ do: 'setCell', scene: 0, track: 9, play: 3 }), () => /10\s*No instrument at this place/.test(one('.arr-gone')?.textContent) && cellOf(0, 9)?.textContent === '4');
    await test('what it plays can be taken out', () => { cellOf(0, 9).click(); choice(-1).click(); }, () => both((s) => s.scenes[0].cells[9] === -1 && !one('.arr-gone')));
  }

  // What two people at once, a held key and a weak radio do. Each was a fault once
  async function mishaps() {
    const order = '0x2 1x2 1x2 0x4 2x3';
    const count = async () => await notes(0, 0) + await notes(0, 1) + await notes(1, 0) + await notes(1, 2);
    const board = (path, body) => real(path, { method: 'POST', headers: { 'X-QuantumSID': '1' }, body: JSON.stringify(body) });
    const undo = async (wanted) => { up('undo').click(); await until(wanted); };
    await until(orderIs(order));

    // An address for one view while the browser remembers the other, on a page that has no state yet
    for (const [has, at] of [['looper', 'arranger'], ['arranger', 'looper']]) {
      const frame = el('iframe', { src: '/?frame=' + at + '#' + at, width: 1200, height: 800 });
      const inIt = (css) => frame.contentDocument?.querySelector(css);
      await test('#' + at + ' works while the ' + has + ' is remembered', () => { remember('song-view', has); document.body.append(frame); },
        () => inIt('#loops-screen')?.dataset.view === at && !!inIt('.loop-one h1')?.textContent && inIt(at === 'arranger' ? '.arr-block' : '.loop-track')?.offsetWidth > 0, 8000);
      frame.remove();
    }
    remember('song-view', 'arranger');

    // Keys that go on when there is nothing left
    let before = 0;
    const cursorOnNotes = async () => {
      if (trackNow()) DO.choose(0);
      await until(() => trackNow() === 0);
      pickPattern(0, 0);
      await until(() => copyNow()?.events.length);
      one('.loop-sheet').focus();
      moveTo({ row: 0, field: 0 });
      before = await count();
    };
    await cursorOnNotes();
    await test('Delete held on a block takes one block', () => { blocks()[2].focus(); type('Delete', {}, 20); }, async () => await orderIs('0x2 1x2 0x4 2x3')() && document.activeElement === blocks()[2]);
    await test('pressed more often than there are blocks, it takes them all and no note', async () => { for (let i = 0; i < 9; i++) { type('Delete', {}, 3); await wait(30); } },
      async () => await orderIs('')() && await count() === before && document.activeElement === one('.arr-order'));
    for (const back of ['0x2', '0x2 1x2', '0x2 1x2 2x3', '0x2 1x2 0x4 2x3', order]) await undo(orderIs(back));
    await test('when another page removes the block that has the focus, the next Delete does nothing', async () => {
      await cursorOnNotes();
      blocks()[4].focus();
      await elsewhere({ do: 'deleteEntry', entry: 4 });
      await until(() => blocks().length === 4);
      type('Delete', {}, 5);
      await wait(200);
    }, async () => await orderIs('0x2 1x2 1x2 0x4')() && await count() === before && document.activeElement === one('.arr-order'));
    await test('an arrow goes back to the blocks', () => type('ArrowRight'), () => document.activeElement?.matches('.arr-block'));
    await test('and when it removes one before it, the focus and what is picked stay with their block', async () => {
      blocks()[3].click();
      blocks()[3].focus();
      await elsewhere({ do: 'deleteEntry', entry: 0 });
    }, () => blocks().length === 3 && ARRANGE.entry() === 2 && document.activeElement === blocks()[2]);
    await undo(orderIs('0x2 1x2 1x2 0x4'));
    await undo(orderIs(order));
    await test('a key that goes off under the finger keeps the focus, and gives none of its presses to the notes', async () => {
      await cursorOnNotes();
      blocks()[1].click();
      const k = one('.arr [data-do="arrBack"]');
      k.focus();
      k.click();  // it is the first now, so there is no Earlier
      await until(() => k.getAttribute('aria-disabled') === 'true');
      k.click();
      type('Delete');
      await wait(100);
      if (await count() !== before) throw new Error('a note is gone');
      if (document.activeElement !== k) throw new Error('the focus is gone');
      k.blur();
      type('KeyZ');
      await wait(100);
    }, async () => await orderIs('1x2 0x2 1x2 0x4 2x3')() && await count() === before);
    await undo(orderIs(order));

    // The pattern of the lane that is clicked, not of the instrument there was
    await test('where an instrument goes on, a click on its lane shows that pattern of that instrument', async () => {
      await elsewhere({ do: 'setCell', scene: 0, track: 1, play: 2 });
      await elsewhere({ do: 'setCell', scene: 1, track: 1, play: -2 });
      await until(() => cellOf(1, 1)?.textContent === '\u2192' && cellOf(0, 1).textContent === '3');
      if (trackNow()) DO.choose(0);
      await until(() => trackNow() === 0);
      picks.clear();
      scroll().scrollLeft = 0;
      const lane = $$('.arr-lane', all)[1].getBoundingClientRect();
      one('.arr-song canvas').dispatchEvent(new MouseEvent('click', { bubbles: true, clientX: barX(2.5), clientY: lane.top + lane.height / 2 }));
    }, () => trackNow() === 1 && slotOf(1) === 2 && !picks.has(0) && copyNow()?.events.length === 2);
    await test('and a click on a block right behind it is for the new one too', () => {
      DO.choose(0);
      picks.clear();
      blocks()[1].click();
    }, () => trackNow() === 0 && slotOf(0) === 1 && !picks.has(1) && ARRANGE.cell().track === 0);

    // A drag while somebody else changes the order
    await test('a drag moves nothing when the order was changed elsewhere meanwhile', async () => {
      $('toast').classList.remove('show');
      const block = blocks()[3], to = inOrder(0.1);
      await drag(block, [to], { end: false });
      await elsewhere({ do: 'deleteEntry', entry: 0 });
      await wait(500);
      point('pointermove', block, to, 'mouse');
      point('pointerup', block, to, 'mouse');
      await wait(300);
    }, async () => await orderIs('1x2 1x2 0x4 2x3')() && toastIs(/changed/));
    await undo(orderIs(order));
    // Something else is let go while it is dragged, then another page takes out the first block
    // A finger that comes down in the Arranger itself ends the drag, this one does not
    const space = () => type('Space', { key: ' ' });
    const finger = () => { const k = one('.loop-one h1'); point('pointerdown', k, middle(k), 'touch', 8); point('pointerup', k, middle(k), 'touch', 8); };
    const edgeOf = (k) => k.querySelector('.arr-edge');
    for (const [what, let_go, by] of [['Space', space, 'mouse'], ['a second finger', finger, 'touch']]) {
      for (const [kind, from, to] of [['a block', () => blocks()[3], () => inOrder(0.1)], ['a scene', () => chip(2), () => inOrder(0.1)],
        ['a length', () => edgeOf(blocks()[1]), () => { const at = middle(edgeOf(blocks()[1])); return [at[0] + 90, at[1]]; }]]) {
        await test(what + ' let go while ' + kind + ' is dragged does not make the drop hit another block', async () => {
          $('toast').classList.remove('show');
          scroll().scrollLeft = 0;
          blocks()[2].focus();
          const node = from(), goal = to();
          point('pointerdown', node, middle(node), by);
          if (by === 'touch') await wait(450);
          point('pointermove', node, goal, by);
          point('pointermove', node, goal, by);
          let_go();
          await wait(400);
          await elsewhere({ do: 'deleteEntry', entry: 0 });
          await wait(500);
          point('pointermove', node, goal, by);
          point('pointerup', node, goal, by);
          await wait(400);
        }, async () => await orderIs('1x2 1x2 0x4 2x3')() && toastIs(/changed/));
        await undo(orderIs(order));
      }
    }
    await test('a block that is taken out here while another one is dragged ends that too', async () => {
      $('toast').classList.remove('show');
      blocks()[0].click();
      const block = blocks()[3], goal = inOrder(0.1);
      await drag(block, [goal], { end: false });
      press_('arrDelete');
      await wait(300);
      point('pointermove', block, goal, 'mouse');
      point('pointerup', block, goal, 'mouse');
      await wait(300);
    }, async () => await orderIs('1x2 1x2 0x4 2x3')() && toastIs(/changed/));
    await undo(orderIs(order));

    // The block that is picked goes away
    let quiet = 0;
    await test('when another page takes out the picked block, its keys are off as soon as the song is here', async () => {
      blocks()[3].click();
      await wait(300);
      if (one('.arr [data-do="arrCopy"]').disabled) throw new Error('they were off before');
      await elsewhere({ do: 'deleteEntry', entry: 3 });
      for (const end = performance.now() + 4000; ARRANGE.song().order.length === 5 && performance.now() < end;) await wait(1);
      const on = ['arrCopy', 'arrLess', 'arrMore', 'arrDelete', 'arrHere', 'arrBack', 'arrForth', 'arrTo'].filter((k) => !one('.arr [data-do="' + k + '"], .arr [data-show="' + k + '"]').disabled);
      if (ARRANGE.entry() !== -1 || on.length) throw new Error('block ' + ARRANGE.entry() + ' is picked, on: ' + on);
    }, () => /Pick a block/.test(one('.arr [data-show="arrWhat"]').textContent));
    await test('and what they do does nothing', async () => {
      quiet = asked.length;
      for (const k of ['arrCopy', 'arrLess', 'arrMore', 'arrDelete', 'arrHere', 'arrBack', 'arrForth']) DO[k](0, one('.arr [data-do="' + k + '"]'));
      await wait(200);
    }, async () => asked.length === quiet && await orderIs('0x2 1x2 1x2 2x3')());
    await undo(orderIs(order));
    await test('Alt and an arrow with the focus on the order itself do not leave the page', () => {
      for (const key of ['ArrowLeft', 'ArrowRight']) {
        one('.arr-order').focus();
        const e = new KeyboardEvent('keydown', { key, code: key, altKey: true, bubbles: true, cancelable: true });
        one('.arr-order').dispatchEvent(e);
        if (!e.defaultPrevented) throw new Error(key + ' goes to the browser');
      }
    }, orderIs(order));
    await test('one that the system takes away moves nothing either', async () => {
      const block = blocks()[0], to = inOrder(6);
      point('pointerdown', block, middle(block), 'touch');
      await wait(450);
      point('pointermove', block, to, 'touch');
      if (!one('.loop-ghost')) throw new Error('it did not begin');
      point('pointercancel', block, to, 'touch');
      await wait(100);
    }, async () => !one('.loop-ghost') && !visible(one('.arr-mark')) && await orderIs(order)());
    await test('and the next tap works', () => {
      const k = blocks()[2];
      point('pointerdown', k, middle(k), 'touch');
      point('pointerup', k, middle(k), 'touch');
      k.click();
    }, () => ARRANGE.entry() === 2);

    // A song that does not come, or late
    let asks = 0;
    await test('a song that does not come is asked for again in a while and not at once', async () => {
      const { changed } = await onBoard();
      broken = true;
      songs = 0;
      await board('/api/loops', { do: 'repeatSong', on: true, changed });
      await wait(3000);
      asks = songs;
      broken = false;
      if (asks < 1 || asks > 4) throw new Error('asked ' + asks + ' times in 3 s');
    }, () => ARRANGE.song().repeat === true, 9000);
    await undo(() => both((s) => s.repeat === false));
    await test('one that comes late does not take back what was done meanwhile', async () => {
      late = 900;
      songs = 0;
      const { changed } = await real('/api/song').then((r) => r.json());
      await board('/api/loops', { do: 'nameScene', scene: 2, name: 'Late', changed });
      await until(() => songs === 1);  // it is on its way
      up('undo').click();
      let shown = false;  // it is read once more then, so it would be there for a moment only
      for (const end = performance.now() + 2200; performance.now() < end; await wait(20)) shown ||= ARRANGE.song().scenes[2].name === 'Late';
      late = 0;
      if (shown) throw new Error('the song from before the undo was shown');
    }, () => both((s) => s.scenes[2].name !== 'Late'), 9000);

    // Names
    const name = one('.arr [data-do="arrName"]');
    const typeName = (value) => { name.focus(); name.value = value; };
    const names = (words) => () => both((s) => s.scenes.map((x) => x.name).join() === words);
    await test('a name stays with its scene when one before it is deleted elsewhere', async () => {
      await elsewhere({ do: 'nameScene', scene: 0, name: 'One' });
      await elsewhere({ do: 'nameScene', scene: 1, name: 'Two' });
      await elsewhere({ do: 'nameScene', scene: 2, name: 'Three' });
      await until(names('One,Two,Three'));
      chip(2).click();
      typeName('Bridge');
      await elsewhere({ do: 'deleteScene', scene: 0 });
      await until(() => $$('.arr-chip', all).length === 2);
      enter(name, name.value);
      name.blur();
    }, names('Two,Bridge'));
    await undo(names('Two,Three'));
    await undo(names('One,Two,Three'));
    await test('and is dropped, which is said, when that scene is gone', async () => {
      $('toast').classList.remove('show');
      chip(1).click();
      typeName('Bridge');
      await elsewhere({ do: 'deleteScene', scene: 1 });
      await until(() => $$('.arr-chip', all).length === 2);
      enter(name, name.value);
      name.blur();
    }, async () => toastIs(/name was not set/) && await names('One,Three')());
    await undo(orderIs(order));
    await test('23 bytes with letters of other languages are a name', () => { chip(1).click(); enter(name, '\u00e4'.repeat(11) + 'x'); }, () => both((s) => s.scenes[1].name === '\u00e4'.repeat(11) + 'x'));
    await test('and half of a character at the end is left out', () => { $('toast').classList.remove('show'); enter(name, 'Party \ud83c\udf89\ud83c'); },
      async () => await both((s) => s.scenes[1].name === 'Party \ud83c\udf89') && !$('toast').classList.contains('show'));

    // What goes down on a key comes up on the same one, or the browser makes no click of it
    await test('the first click after typing a name is not lost', async () => {
      chip(0).click();
      typeName('Typed');
      const k = chip(2);
      point('pointerdown', k, middle(k), 'mouse');
      enter(name, 'Typed');  // as the focus goes
      await inLine;
      await wait(400);
      const there = k.isConnected && chip(2) === k;
      point('pointerup', k, middle(k), 'mouse');
      if (there) k.click();
    }, async () => ARRANGE.cell().scene === 2 && lit(chip(2)) && chip(0).textContent.includes('Typed') && await names('Typed,Party \ud83c\udf89,Three')());

    // A key that is held
    let sent = 0, past = 0;
    await test('+ held on a block is one request and one step of undo', async () => {
      blocks()[1].click();
      blocks()[1].focus();
      await wait(300);
      sent = asked.length;
      past = state.loops.past.undos;
      type('Equal', { key: '+' }, 90);
    }, async () => await orderIs('0x2 1x92 1x2 0x4 2x3')() && asked.length === sent + 1 && state.loops.past.undos === past + 1);
    await test('which one undo takes back', () => up('undo').click(), orderIs(order));
    await test('and so is Alt with an arrow', () => { blocks()[0].click(); blocks()[0].focus(); sent = asked.length; type('ArrowRight', { altKey: true }, 4); },
      async () => await orderIs('1x2 1x2 0x4 2x3 0x2')() && asked.length === sent + 1 && document.activeElement === blocks()[4] && ARRANGE.entry() === 4);
    await undo(orderIs(order));
    await test('Enter held on a key presses it once', () => {
      const k = one('.arr [data-do="arrMore"]'), again = { key: 'Enter', code: 'Enter', bubbles: true, cancelable: true, repeat: true };
      blocks()[4].click();
      k.focus();
      k.click();
      for (let i = 0; i < 9; i++) if (k.dispatchEvent(new KeyboardEvent('keydown', again))) k.click();  // as the browser does it
    }, orderIs('0x2 1x2 1x2 0x4 2x4'));
    await undo(orderIs(order));

    // Another song while edits wait. The board that starts again is in afterRestart()
    await test('edits that wait when another song comes are not made in that one', async () => {
      first = async () => { await board('/api/songs', { do: 'saveAs', name: 'Waiting', date: 1 }); await board('/api/songs', { do: 'new' }); };
      blocks()[0].click();
      for (let i = 0; i < 6; i++) press_('arrMore');
      press_('arrCopy');
      await inLine;
    }, async () => (await onBoard()).order.length === 0 && /No scenes yet/.test(one('.arr-empty').textContent) && visible(one('.arr-empty')) && !ARRANGE.waits());
    await test('and the song is as it was when it is opened again', () => board('/api/songs', { do: 'open', name: 'Waiting' }), orderIs(order));

    // The page is written against the mock, so it answers as the board does
    await test('an answer has no number of a pattern where nothing of one was asked', async () => {
      const a = await post('/api/loops', { do: 'options', metronome: false, track: 0, slot: 1 }), b = await post('/api/loops', { do: 'song', stop: true, track: 0, slot: 1 });
      if (a.changed || b.changed) throw new Error(JSON.stringify([a, b]));
    }, () => true);
    if (matchMedia('(pointer: fine)').matches) {
      await test('the middle of a key is the key and not the icon in its corner', async () => {
        const wrong = [];
        for (const to of ['looper', 'arranger']) {
          goTo(to);
          await wait(200);
          for (const k of $$('.map-frame > .key', all)) {
            if (!visible(k) || k.disabled) continue;
            k.scrollIntoView({ block: 'center' });
            const [x, y] = middle(k);
            for (const [dx, dy] of [[0, 0], [3, -3]]) if (!k.contains(document.elementFromPoint(x + dx, y + dy))) wrong.push(to + ' ' + k.dataset.do);
          }
        }
        if (wrong.length) throw new Error(wrong.join(', '));
      }, () => true);
      goTo('arranger');
    }
  }

  // As much as fits: a band of 8, as band::kMaxUnits, all 12 places of a song and 32 scenes
  async function full() {
    await test('8 instruments and 4 places without one have a lane each', async () => {
      for (let i = units().length; i < 8; i++) {
        const free = () => state.band.found.find((f) => f.free && !units().some((u) => u.id === f.id));
        while (!free()) { await real('/__free'); await wait(300); }  // by chance it may be one that is here
        await post('/api/band', { do: 'add', id: free().id });
        await until(() => units().length > i, 15000);
      }
      for (let t = 8; t < 12; t++) await elsewhere({ do: 'setCell', scene: 0, track: t, play: 0 });
    }, () => $$('.arr-lane:not(.arr-gone)', all).length === 8 && $$('.arr-gone', all).length === 4 && !!cellOf(0, 11), 20000);
    await test('32 scenes, and no more, which is said', async () => {
      for (let i = (await onBoard()).scenes.length; i < 32; i++) await elsewhere({ do: 'addScene', name: 'Part of the song ' + i });
      await until(() => $$('.arr-chip', all).length === 32);
      press_('arrNew');
    }, async () => toastIs(/32 scenes at most/) && (await onBoard()).scenes.length === 32);
    await test('the page is not wider than the window', null, () => document.documentElement.scrollWidth <= innerWidth);
    await test('the last cell can be reached and changed', () => {
      cellOf(31, 11).scrollIntoView({ block: 'center', inline: 'center' });
      const k = document.elementFromPoint(...middle(cellOf(31, 11)));
      if (k !== cellOf(31, 11)) throw new Error('something is over it: ' + k?.className);
      k.click();
      choice(-2).click();
    }, cellIs(31, 11, -2));
  }

  const long = 128, slow = 30;  // ms
  async function longSong() {
    await until(() => performance.now() > strange, 15000);  // others opened a song, see notYet()
    await test('a song of ' + long + ' blocks is shown', async () => {
      for (let i = (await onBoard()).order.length; i < long; i++) await elsewhere({ do: 'addEntry', scene: i % 3, bars: 1 + (i % 8) });
    }, async () => (await onBoard()).order.length === long && blocks().length === long, 20000);
    await test('and no more than that, which is said', () => press_('arrEnd'), async () => toastIs(/128 blocks at most/) && (await onBoard()).order.length === long);
    await test('they scroll sideways, the page does not', null, () => scroll().scrollWidth > scroll().clientWidth * 2 && document.documentElement.scrollWidth <= innerWidth);
    let small = 0;
    await test('three steps of zoom, the browser remembers it', () => {
      for (let i = 0; i < 3; i++) zooms()[0].click();
      small = blocks()[1].offsetWidth;
      for (let i = 0; i < 3; i++) zooms()[1].click();
    }, () => small === 2 * 10 && blocks()[1].offsetWidth === 2 * 64 && zooms()[1].disabled && String(recall('song-zoom')) === '3');
    await test('the song scrolls with the line', () => { scroll().scrollLeft = 0; blocks()[90].click(); press_('arrHere'); }, () => {
      const l = one('.arr-line').getBoundingClientRect(), s = scroll().getBoundingClientRect();
      return state.loops.song.entry >= 90 && l.left >= s.left && l.right <= s.right && lit(one('.arr [data-do="arrFollow"]'));
    });
    await test('until somebody scrolls', async () => { scroll().scrollLeft = 0; await wait(500); }, () => scroll().scrollLeft === 0 && !lit(one('.arr [data-do="arrFollow"]')));
    await test('and again with Follow', () => press_('arrFollow'), () => scroll().scrollLeft > 0);
    let slowest = 0;
    await test('a picture of it takes less than ' + slow + ' ms', async () => {
      for (let i = 0; i < 20; i++) {
        scroll().scrollLeft = 500 + i * 100;
        const from = performance.now();
        ARRANGE.frame();
        slowest = Math.max(slowest, performance.now() - from);
        await wait(20);
      }
    }, () => slowest > 0 && slowest < slow);
    results.push('      the slowest picture took ' + slowest.toFixed(1) + ' ms');
    up('halt').click();
    zooms()[0].click();
  }

  async function afterRestart() {
    const was = socket;
    answered.set(loopId(0, slotOf(0)), 0xfffffff0);  // the numbers of before are higher, whatever they begin with now
    let release = null;
    held = new Promise((done) => { release = done; });
    await test('after a restart of the board the song is the one it has then', () => real('/__restart?empty'), () => socket && socket !== was && /No scenes yet/.test(one('.arr-empty').textContent) && visible(one('.arr-empty')) && fresh() && !ARRANGE.waits(), 15000);
    // Its numbers begin elsewhere then, and what it answered before must not count
    let bars = 0;
    await test('an edit is taken before the loop has been read again', () => {
      $('toast').classList.remove('show');
      if (trackNow()) DO.choose(0);
      bars = loopAt(0).bars;
      DO.moreBars(0);  // the key itself is not there until the notes are, if another pattern is open now
    }, () => !copyNow() && loopAt(0).bars === bars + 1 && !$('toast').classList.contains('show'));
    release();
    held = null;
    await until(() => copyNow());
    await test('and the first notes and scenes', async () => {
      $('toast').classList.remove('show');
      if (trackNow()) DO.choose(0);
      one('.loop-sheet').focus();
      moveTo({ row: 0, field: 0 });
      type('KeyZ');
      one('.arr-empty [data-do="arrNew"]').click();
    }, async () => await notes(0, slotOf(0)) === 1 && await both((s) => s.scenes.length === 1) && !$('toast').classList.contains('show'));
    const then = socket;
    await test('edits that wait while the board starts again are not made in the song it has then', async () => {
      first = () => real('/__restart');
      for (let i = 0; i < 3; i++) press_('arrNew');
      await inLine;
    }, async () => socket && socket !== then && await both((s) => s.scenes.length === 0) && !ARRANGE.waits(), 15000);
  }

  async function run() {
    await until(() => state?.loops && units().length > 1 && copyNow());
    if (trackNow()) DO.choose(0);
    await until(() => trackNow() === 0);
    await views();
    await scenes();
    await orderByKeys();
    await guides();
    await byDragging();
    await lanes();
    await playing();
    await others();
    await mishaps();
    await test('all that is pressed is large enough for a finger', null, () => {
      if (!matchMedia('(pointer: coarse)').matches) return true;
      const small = $$('.arr button, .arr input, .arr select', all).filter((n) => visible(n) && !n.matches('.arr-block, .info, .guide-go') && (n.offsetHeight < 40 || n.offsetWidth < 40));
      if (small.length) throw new Error(small.slice(0, 6).map((n) => (n.dataset.do || n.className) + ' ' + n.offsetWidth + 'x' + n.offsetHeight).join(', '));
      return blocks()[0].offsetHeight >= 40;
    });
    await longSong();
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
