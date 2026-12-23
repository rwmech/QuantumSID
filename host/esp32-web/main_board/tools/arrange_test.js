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
  function type(code, more = {}) {
    const key = more.key || (/^Key/.test(code) ? code[3].toLowerCase() : code);
    (document.activeElement || document.body).dispatchEvent(new KeyboardEvent('keydown', { key, code, bubbles: true, cancelable: true, ...more }));
  }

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
  const real = window.fetch;
  window.fetch = async (url, more) => {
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
  function point(kind, node, [x, y], pointerType) {
    node.dispatchEvent(new PointerEvent(kind, { bubbles: true, cancelable: true, pointerId: 7, isPrimary: true, pointerType, clientX: x, clientY: y,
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
    await test('there is no key for a view that does not exist yet', null, () => $$('[data-do="view"]', all).length === 2 && !/Tracker/.test(one('.loop-views').textContent));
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
    await test('and an empty one', () => press_('arrNew'), () => both((s) => s.scenes.length === 2 && s.scenes[1].cells.every((c) => c === -1)));
    await test('the new one is picked', null, () => ARRANGE.cell().scene === 1 && lit(chip(1)) && visible(one('.arr-table')) && !visible(one('.arr-empty')));
    await test('it gets a name', () => enter(one('[data-do="arrName"]'), '<b id=x>Verse</b>'), () => both((s) => s.scenes[1].name === '<b id=x>Verse</b>'));
    await test('which is text on the page, never HTML', null, () => !$('x') && chip(1).textContent.includes('<b id=x>Verse</b>'));
    await test('a name that is too long is not sent, and that is said', () => enter(one('[data-do="arrName"]'), '\u00e4'.repeat(12)),
      async () => toastIs(/too long/) && (await onBoard()).scenes[1].name === '<b id=x>Verse</b>');
    await test('a cell is picked with a tap, and what it plays under the table', () => { cellOf(1, 0).click(); choice(1).click(); }, cellIs(1, 0, 1));
    await test('picking it shows its notes below, and opens nothing', null, () => trackNow() === 0 && slotOf(0) === 1 && openSlot(0) === 0 && copyNow()?.events.length === 5 && !opened());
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
    await test('and the next one behind it', () => { chip(1).click(); press_('arrAdd'); }, orderIs('0x1 1x2'));
    await test('with + Block at the end', () => { blocks()[0].click(); press_('arrEnd'); }, orderIs('0x1 1x2 0x1'));
    await test('+ makes it longer, and - shorter', () => { press_('arrMore'); press_('arrMore'); press_('arrMore'); press_('arrLess'); }, orderIs('0x1 1x2 0x3'));
    await test('never under a bar', () => blocks()[0].click(), () => one('[data-do="arrLess"]').disabled && !one('[data-do="arrMore"]').disabled);
    await test('Later and Earlier move it', () => { press_('arrForth'); press_('arrForth'); press_('arrBack'); }, orderIs('1x2 0x1 0x3'));
    await test('the block that was moved stays picked', null, () => ARRANGE.entry() === 1 && lit(blocks()[1]));
    await test('Copy puts it once more', () => press_('arrCopy'), orderIs('1x2 0x1 0x1 0x3'));
    await test('it can be another scene', () => enter(one('[data-do="arrTo"]'), '2'), orderIs('1x2 0x1 2x1 0x3'));
    await test('Delete takes it out', () => press_('arrDelete'), orderIs('1x2 0x1 0x3'));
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

  // Every guide of the two views, with a song: each step has its control, also those that are left
  // out without a song. page_test.js walks through all guides of the page without one
  async function guides() {
    const card = guide.card, wrong = [];
    const was = asked.length;
    await test('the guides of both views show every step, and send nothing', async () => {
      const tours = guide.tours.filter((t) => ['Looper', 'Arranger'].includes(t.group));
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
      if (tours.length !== 6 || wrong.length || asked.length !== was) throw new Error(tours.length + ' guides, ' + (asked.length - was) + ' requests, ' + wrong.join(', '));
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
    await test('the picked pattern stays picked on the Looper', () => goTo('looper'), () => slotOf(0) === 1 && copyNow().events.length === 6 && visible(one('[data-do="usePattern"]')));
    await test('Use this one opens it', () => one('[data-do="usePattern"]').click(), () => openSlot(0) === 1 && slotOf(0) === 1 && opened() === 1 && !visible(one('[data-do="usePattern"]')));
    await test('Play on a picked pattern plays that one', () => { one('[data-do="pattern"][data-slot="0"]').click(); one('.loop-one [data-do="main"]').click(); }, () => openSlot(0) === 0 && ['playing', 'waiting'].includes(loopAt(0).state));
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
    await test('the ruler works from the keyboard', () => { ruler().focus(); type('Home'); type('ArrowRight'); type('ArrowRight'); type('Enter'); }, () => ruler().getAttribute('aria-valuenow') === '3' && state.loops.song.entry === 1);
    one('[data-do="songStop"]').click();
    await test('Repeat', () => press_('arrRepeat'), async () => lit(one('[data-do="arrRepeat"]')) && await both((s) => s.repeat === true));
    await test('and not', () => press_('arrRepeat'), async () => !lit(one('[data-do="arrRepeat"]')) && await both((s) => s.repeat === false));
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

  const long = 128, slow = 30;  // ms
  async function longSong() {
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
      return state.loops.song.entry >= 90 && l.left >= s.left && l.right <= s.right && lit(one('[data-do="arrFollow"]'));
    });
    await test('until somebody scrolls', async () => { scroll().scrollLeft = 0; await wait(500); }, () => scroll().scrollLeft === 0 && !lit(one('[data-do="arrFollow"]')));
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
    await test('after a restart of the board the song is the one it has then', () => real('/__restart'), () => socket && socket !== was && /No scenes yet/.test(one('.arr-empty').textContent) && visible(one('.arr-empty')) && fresh() && !ARRANGE.waits(), 15000);
    // Its numbers begin elsewhere then, and what it answered before must not count
    let bars = 0;
    await test('an edit is taken before the loop has been read again', () => {
      $('toast').classList.remove('show');
      if (trackNow()) DO.choose(0);
      bars = loopAt(0).bars;
      one('.loop-one [data-do="moreBars"]').click();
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
    await test('all that is pressed is large enough for a finger', null, () => {
      if (!matchMedia('(pointer: coarse)').matches) return true;
      const small = $$('.arr button, .arr input, .arr select', all).filter((n) => visible(n) && !n.matches('.arr-block, .info, .guide-go') && (n.offsetHeight < 40 || n.offsetWidth < 40));
      if (small.length) throw new Error(small.slice(0, 6).map((n) => (n.dataset.do || n.className) + ' ' + n.offsetWidth + 'x' + n.offsetHeight).join(', '));
      return blocks()[0].offsetHeight >= 40;
    });
    await longSong();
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
