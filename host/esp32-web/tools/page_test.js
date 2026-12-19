/*
 * page_test.js
 * Description: clicks through the web page against mock_server.py and lists what passed
 * Status: complete
 * Required: mock_server.py, opened as http://localhost:8080/?test (never part of the firmware)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

(() => {
  const results = [];
  const problems = [];
  addEventListener('error', (e) => problems.push(e.message));
  addEventListener('unhandledrejection', (e) => problems.push(String(e.reason)));
  addEventListener('securitypolicyviolation', (e) => problems.push('CSP ' + e.violatedDirective + ' ' + e.blockedURI));

  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  async function until(check, ms = 1500) {
    for (const end = performance.now() + ms; performance.now() < end; await wait(20)) if (check()) return true;
    return false;
  }
  async function test(name, act, check) {
    try {
      if (act) await act();
      results.push((await until(check) ? 'ok    ' : 'FAIL  ') + name);
    } catch (e) {
      results.push('FAIL  ' + name + ': ' + e.message);
    }
  }
  const rows = () => [...$('tunes').tBodies[0].rows];
  const set = (node, value, type = 'change') => {
    if (node.type === 'checkbox' || node.type === 'radio') node.checked = value;
    else node.value = value;
    node.dispatchEvent(new Event(type, { bubbles: true }));
  };
  const server = (path) => fetch(path).then((r) => r.json());
  async function answer(value) {
    await until(() => $('ask').open);
    if (value !== undefined) $('ask-input').value = value;
    $('ask-yes').click();
  }
  // Through both lists, the way a user does it
  async function pick(id) {
    const list = presets.filter((p) => p.group === presetOf(id).group);
    if ($('preset-group').value !== list[0].group) {
      set($('preset-group'), list[0].group);
      await until(() => sound.parts[part].preset === list[0].id);
    }
    if (sound.parts[part].preset !== id) set($('preset'), id);
  }
  const key = (type, code) => document.body.dispatchEvent(new KeyboardEvent(type, { code, bubbles: true }));

  // The header of a tune file with nothing in it, which is all the mock looks at
  function tune(title) {
    const data = new Uint8Array(200);
    data.set([0x50, 0x53, 0x49, 0x44, 0, 2, 0, 124, 0, 0, 16, 0, 16, 3, 0, 2, 0, 1]);
    data.set([...title].map((c) => c.charCodeAt(0)), 22);
    data[119] = 0x24;
    return new File([data], 'new & <i>odd</i>.sid');
  }

  async function run() {
    await test('page fills', null, () => rows().length === 16 && presets.length > 40 && $('l-preset').length === presets.length && Object.keys(controls).length > 60 && registers);
    await test('play a tune', () => rows()[0].querySelector('.tune').click(), () => state.player.id === 1 && $('deck-title').textContent === 'Harbour Lights');
    await test('pause', () => $('toggle').click(), () => state.player.state === 'paused');
    await test('resume', () => $('toggle').click(), () => state.player.state === 'playing');
    await test('next', () => $('next').click(), () => state.player.id === 2);
    await test('previous', () => $('prev').click(), () => state.player.id === 1);
    await test('another song of the tune', () => set($('song'), '3'), () => state.player.song === 3);
    await test('stop', () => $('stop').click(), () => state.player.state === 'stopped');
    await test('mute voice 2', () => lanes[1].mute.click(), () => state.settings.mute === 2 && lanes[1].mute.getAttribute('aria-pressed') === 'true');
    await test('volume', () => set($('volume'), '77', 'input'), () => state.settings.volume === 77);
    await test('chip model', () => set(document.querySelector('input[name="chip"][value="2"]'), true), () => state.settings.chip === 2);
    await test('song length', () => set($('songlength'), '2:30'), () => state.settings.songlength === 150);
    await test('song length refuses nonsense', () => set($('songlength'), 'abc'), () => $('songlength').value === '2:30');
    await test('shuffle', () => $('shuffle').click(), () => $('shuffle').getAttribute('aria-pressed') === 'true');
    await test('repeat one', () => $('repeat').click(), () => state.settings.repeat === 2 && !$('repeat-one').hidden);

    await test('search', () => set($('search'), 'voss lark', 'input'), () => rows().length === 3);
    await test('search without a match', () => set($('search'), 'zzz', 'input'), () => !$('no-match').hidden);
    set($('search'), '', 'input');
    await test('move a tune down', async () => {
      set(rows()[0].querySelector('input'), true);
      document.querySelector('[data-pick="down"]').click();
    }, () => tunes[1].id === 1 && rows()[1].dataset.id === '1');
    await test('rename a file', async () => {
      document.querySelector('[data-pick="rename"]').click();
      await answer('renamed.sid');
    }, () => tunes.find((t) => t.id === 1).name === 'renamed.sid');
    await test('delete a tune', async () => {
      document.querySelector('[data-pick="delete"]').click();
      await answer();
    }, () => tunes.length === 15 && $('selection').hidden);
    await test('sort by author', () => set($('sort'), 'author'), () => tunes[0].author === 'D. Faulkner');
    const nasty = '<img src=x onerror=1> \u00e9';
    await test('upload, title shown as plain text', () => upload([tune(nasty)]), () => tunes.length === 16
      && rows().some((r) => r.querySelector('.tune').textContent === nasty) && !document.querySelector('#tunes img'));
    await test('upload refuses another file', () => upload([new File(['hello'], 'notes.txt')]), () => /notes.txt: This is not a SID tune/.test($('uploads').textContent));

    location.hash = '#sounds';
    await test('sounds screen', null, () => !$('sounds-screen').hidden && !$('keys').hidden && keyOf.size > 10);
    await test('choose a kind of sound', () => set($('preset-group'), 'Bass'), () => presetOf(sound.parts[0].preset).group === 'Bass'
      && $('preset').length === presets.filter((p) => p.group === 'Bass').length && $('preset').value === String(sound.parts[0].preset));
    await test('next sound goes on into the next kind', async () => {
      const last = presets.filter((p) => p.group === 'Bass').pop();
      await pick(last.id);
      await until(() => sound.parts[0].preset === last.id);
      $('preset-next').click();
    }, () => $('preset-group').value !== 'Bass' && $('preset-group').value === presetOf(sound.parts[0].preset).group && $('preset').value === String(sound.parts[0].preset));
    await test('choose a sound', () => pick(0), () => sound.parts[0].preset === 0 && $('f-osc1_pulse_width').value === '1200');
    await test('oscillators 2 and 3 marked as not heard', null, () => $$('.group.off').length === 2);
    await test('next sound', () => $('preset-next').click(), () => sound.parts[0].preset === 1);
    let seen = null;
    await test('a fader reaches the board', async () => {
      set($('f-cutoff'), '1500', 'input');
      await wait(200);
      seen = await server('/api/sound');
    }, () => seen.parts[0].values.cutoff === 1500 && !$('p-save').disabled);
    await test('another kind asks about unsaved changes', async () => {
      set($('preset-group'), 'Lead');
      await until(() => $('ask').open);
      $('ask').querySelector('[value=no]').click();
    }, () => !$('ask').open && $('preset-group').value === presetOf(sound.parts[0].preset).group && sound.parts[0].edited);
    await test('save as', async () => {
      $('p-saveas').click();
      await answer('My test sound');
    }, () => presetOf(sound.parts[0].preset)?.name === 'My test sound' && $('preset-group').value === 'Your sounds' && $('preset').selectedOptions[0]?.textContent === 'My test sound');
    await test('rename the sound', async () => {
      $('p-rename').click();
      await answer('Other name');
    }, () => presetOf(sound.parts[0].preset)?.name === 'Other name');
    await test('import a sound', () => importSound(new File([JSON.stringify({ format: 'quantumsid-instrument', version: 1, name: 'From file', values: { cutoff: 99999, resonance: 7, bad: 1 } })], 'x.json')),
      () => sound.parts[0].values.resonance === 7 && sound.parts[0].values.cutoff === 2047 && sound.parts[0].values.bad === undefined);
    await test('import refuses another file', () => importSound(new File(['{"a":1}'], 'other.json')), () => /other.json is not/.test($('toast').textContent));
    await test('delete the sound', async () => {
      $('p-delete').click();
      await answer();
    }, () => !presets.some((p) => p.name === 'Other name'));

    await player('play', { id: 5 });
    await until(() => state.player.state === 'playing');
    await test('computer key plays and stops the tune', () => key('keydown', 'KeyD'), () => keyOf.get(52).classList.contains('down') && state.player.state === 'stopped' && state.player.notice === 'Stopped by a key');
    await test('its sound is in the registers', null, () => registers[6] & 1 && registers[27] > 0);
    await test('key released', () => key('keyup', 'KeyD'), () => !document.querySelector('.down') && registers[27] === 0);
    await test('mouse plays the piano', () => {
      const box = keyOf.get(55).getBoundingClientRect();
      keyOf.get(55).dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, pointerId: 7, clientX: box.x + 5, clientY: box.bottom - 10 }));
    }, () => keyOf.get(55).classList.contains('down') && registers[27] > 0);
    await test('mouse released', () => dispatchEvent(new PointerEvent('pointerup', { pointerId: 7 })), () => heldKeys.size === 0 && registers[27] === 0);
    await test('octave higher', () => $('oct-up').click(), () => keyOf.has(60) && !keyOf.has(48));
    await test('three sounds split by key', () => set(document.querySelector('input[name="mode"][value="split"]'), true), () => $('part-tabs').children.length === 3 && !$('setup-split').hidden);
    await test('edit part 2', () => $('part-tabs').children[1].click(), () => part === 1 && $('part-tabs').children[1].getAttribute('aria-selected') === 'true');
    await test('its own sound', () => pick(21), () => sound.parts[1].preset === 21 && sound.parts[0].preset !== 21);
    await test('split point', () => set($('split-2'), '50'), () => sound.setup.split[0] === 50);
    await test('three sounds by channel', () => set(document.querySelector('input[name="mode"][value="channels"]'), true), () => !$('setup-channel').hidden);
    await test('channel of part 2', () => set($('part-channel'), '9'), () => sound.setup.channels[1] === 9);

    location.hash = '#midi';
    await test('midi screen names the keyboard', null, () => $('midi-title').textContent === 'Mini Keys 25');
    await test('learn a knob', () => {
      set($('l-action'), 'field');
      set($('l-field'), 'glide');
      $('l-go').click();
    }, () => /glide time/.test($('controls').textContent));
    await test('remove it', () => $('controls').lastChild.querySelector('button').click(), () => !/glide time/.test($('controls').textContent));
    await player('demo');
    await test('monitor shows messages', null, () => $('monitor').children.length > 2);

    location.hash = '#settings';
    await test('networks, names as plain text', null, () => /<b>guest<\/b>/.test($('networks').textContent));
    await test('join refuses a short password', () => {
      $('networks').querySelector('button').click();
      $('join-pass').value = 'short';
      $('join').requestSubmit();
    }, () => /at least 8/.test($('toast').textContent));
    await test('module facts', null, () => /1\.2 ms/.test($('module-facts').textContent));
    await test('lost connection is shown', () => socket.close(), () => !$('offline').hidden);
    await test('and comes back', null, () => $('offline').hidden && socket);
    await test('no errors and no blocked requests', null, () => !problems.length);
  }

  run().then(() => {
    const failed = results.filter((r) => !r.startsWith('ok')).length;
    const pre = document.createElement('pre');
    pre.id = 'test-results';
    pre.textContent = results.concat(problems).join('\n') + '\n' + (results.length - failed) + ' of ' + results.length + ' passed';
    document.body.prepend(pre);
  });
})();
