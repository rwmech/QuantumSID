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
  async function comes(check, ms = 1500) {
    for (const end = performance.now() + ms; performance.now() < end; await wait(20)) if (check()) return true;
    return false;
  }
  async function until(check) {
    if (!await comes(check)) throw new Error('waited in vain for ' + check);
  }
  async function test(name, act, check) {
    try {
      if (act) await act();
      results.push((await comes(check) ? 'ok    ' : 'FAIL  ') + name);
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

  // Messages as the made-up keyboard would send them, "status,data,data;..."
  const keys = async (messages) => {
    const answered = await server('/__midi?' + messages);
    await wait(60);
    return answered;
  };
  const rowOf = (name) => $$('#maps li').find((r) => r.firstChild.textContent === name);
  const mapped = (target) => document.querySelector('[data-map="' + target + '"]');

  // The header of a tune file with nothing in it, which is all the mock looks at
  function tune(title) {
    const data = new Uint8Array(200);
    data.set([0x50, 0x53, 0x49, 0x44, 0, 2, 0, 124, 0, 0, 16, 0, 16, 3, 0, 2, 0, 1]);
    data.set([...title].map((c) => c.charCodeAt(0)), 22);
    data[119] = 0x24;
    return new File([data], 'new & <i>odd</i>.sid');
  }

  async function run() {
    await test('page fills', null, () => rows().length === 16 && presets.length > 40 && midi?.maps.length === 10 && Object.keys(controls).length > 60 && registers);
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
    }, () => tunes.find((t) => t.id === 1).name === 'renamed');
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
    // The list of sounds may change, so no kind is named here
    const kind = presets.find((p) => p.group !== presets[0].group).group;
    await test('choose a kind of sound', () => set($('preset-group'), kind), () => presetOf(sound.parts[0].preset).group === kind
      && $('preset').length === presets.filter((p) => p.group === kind).length && $('preset').value === String(sound.parts[0].preset));
    await test('next sound goes on into the next kind', async () => {
      const last = presets.filter((p) => p.group === kind).pop();
      await pick(last.id);
      await until(() => sound.parts[0].preset === last.id);
      $('preset-next').click();
    }, () => $('preset-group').value !== kind && $('preset-group').value === presetOf(sound.parts[0].preset).group && $('preset').value === String(sound.parts[0].preset));
    await test('choose a sound', () => pick(0), () => sound.parts[0].preset === 0 && $('f-osc1_pulse_width').value === String(sound.parts[0].values.osc1_pulse_width));
    await test('oscillators 2 and 3 marked as not heard', null, () => $$('.group.off').length === 2);
    await test('next sound', () => $('preset-next').click(), () => sound.parts[0].preset === 1);
    let seen = null;
    await test('a fader reaches the board', async () => {
      set($('f-cutoff'), '1500', 'input');
      await wait(200);
      seen = await server('/api/sound');
    }, () => seen.parts[0].values.cutoff === 1500 && !$('p-save').disabled);
    await test('another kind asks about unsaved changes', async () => {
      set($('preset-group'), kind);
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
    await comes(() => state.player.state === 'playing');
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
    await test('what each knob does is listed', null, () => rowOf('Knob 74')?.textContent.includes('Brightness') && rowOf('Pad C2')?.textContent.includes('Play or pause'));
    await test('a pad plays and pauses', () => keys('99,36,90;89,36,0'), () => state.player.state === 'playing');
    await test('a knob waits until it reaches the value', async () => {
      await soundAction('load', { preset: 0, part: 0 });
      await act('/api/sound', { do: 'setup', mode: 'single' });
      socket.send(JSON.stringify({ part: 0, field: 'cutoff', value: 1000 }));
      await wait(200);
      await keys('b0,20,10;b0,20,20');
    }, () => sound.parts[0].values.cutoff === 1000 && /past the value/.test(rowOf('Knob 20').textContent));
    await test('and takes over once it has', () => keys('b0,20,100'), () => sound.parts[0].values.cutoff === 1612 && !/past the value/.test(rowOf('Knob 20').textContent));
    let sent = null;
    await test('the wheel is passed on and ends', async () => {
      sent = (await keys('b0,1,127;b0,1,0')).sent;
    }, () => JSON.stringify(sent) === '[[176,1,127],[176,1,0]]');
    const sweep = sound.parts[0].values.filter_lfo_depth;
    await test('pressing harder never changes the sound', () => keys('d0,127'), () => sound.parts[0].values.filter_lfo_depth === sweep);
    await keys('d0,0');

    await test('change a control by hand', async () => {
      rowOf('Knob 20').querySelector('button').click();
      set($('f-map-low'), '500', 'input');
      $('maps').querySelector('.editing .check input').click();
      $('maps').querySelector('.editing .strong').click();
    }, () => /2047 to 500, backwards/.test(rowOf('Knob 20')?.textContent));
    const wheelRow = () => $$('#maps li').find((r) => /^Pitch bend wheel.*Filter, resonance/.test(r.textContent));
    await test('add one by hand', async () => {
      $('map-add').click();
      const pickIn = (n, v) => set($$('.editing select', $('maps'))[n], v);
      pickIn(0, 'bend');
      pickIn(2, 'field resonance');
      $('maps').querySelector('.editing .strong').click();
    }, () => wheelRow());
    await test('remove it', () => wheelRow().lastChild.click(), () => !wheelRow());

    location.hash = '#sounds';
    await test('a mapped control shows what moves it', null, () => mapped('field cutoff').dataset.tie === 'Knob 20' && mapped('play').dataset.tie === 'C2');
    const was = sound.parts[0].values.osc1_filter;
    await test('outside learning a click works as ever', () => $('f-osc1_filter').click(), () => sound.parts[0].values.osc1_filter === 1 - was);
    await test('learning: a click picks a control and does not work it', async () => {
      document.querySelector('#sounds-screen .learn-key').click();
      mapped('field osc1_ring').click();
      await until(() => state.midi.learning);
    }, () => state.midi.learning?.name === 'osc1_ring' && !sound.parts[0].values.osc1_ring && getComputedStyle($('f-osc1_ring')).pointerEvents === 'none'
      && mapped('field osc1_ring').classList.contains('chosen'));
    await test('a button becomes a switch', () => keys('b0,30,127;b0,30,0'), () => mapped('field osc1_ring').dataset.tie === 'Button 30' && /Button 30 now moves/.test($('learn-text').textContent));
    await test('a knob, and it tells what else it moves', async () => {
      mapped('field vibrato_depth').click();
      await until(() => state.midi.learning);
      await keys('b0,20,50');
    }, () => /also moves Filter, cutoff/.test($('learn-text').textContent) && !$('learn-only').hidden && mapped('field vibrato_depth').dataset.tie === 'Knob 20');
    await test('only this one', () => $('learn-only').click(), () => !mapped('field cutoff').dataset.tie && mapped('field vibrato_depth').dataset.tie === 'Knob 20');
    await test('pressing a key harder', async () => {
      mapped('field cutoff').click();
      await until(() => state.midi.learning);
      await keys('90,60,80');
      await until(() => /let go of C4/.test($('learn-text').textContent));
      await keys('d0,20;d0,90;80,60,0;d0,0');
    }, () => mapped('field cutoff').dataset.tie === 'Touch');
    await test('a tune button, on any page', async () => {
      mapped('nexttune').click();
      await until(() => state.midi.learning);
      await keys('99,40,90;89,40,0');
    }, () => mapped('nexttune').dataset.tie === 'E2');
    await test('remove it while learning', async () => {
      await until(() => !chosen);
      mapped('nexttune').click();
      await until(() => !$('learn-remove').hidden);
      $('learn-remove').click();
    }, () => !mapped('nexttune').dataset.tie);
    await test('a full knob says so', async () => {
      const names = fields.filter((f) => f.control === 'slider').slice(0, 8);
      for (const f of names) await act('/api/midi', { do: 'add', map: { source: 'controller', number: 90, target: 'field', name: f.key } });
      mapped('volume').click();
      await until(() => state.midi.learning);
      await keys('b0,90,50');
    }, () => /already moves 8 things/.test($('learn-text').textContent));
    await test('learning off', () => $('learn-done').click(), () => $('learn-bar').hidden && !document.querySelector('.chosen'));

    location.hash = '#midi';
    await test('duplicate a profile', () => document.querySelector('[data-profile="duplicate"]').click(), () => $('profile').selectedOptions[0].textContent === 'Mini Keys 25 2');
    await test('rename it', async () => {
      document.querySelector('[data-profile="rename"]').click();
      await answer('<i>Stage</i>');
    }, () => $('profile').selectedOptions[0].textContent === '<i>Stage</i>');
    await test('reset it', async () => {
      document.querySelector('[data-profile="reset"]').click();
      await answer();
    }, () => $('maps').children.length === 7);
    await test('the other profile kept its own', () => set($('profile'), $('profile').options[0].value), () => activeProfile().name === 'Mini Keys 25' && $('maps').children.length > 12);
    const file = JSON.stringify(profileFile(activeProfile()));
    await test('another keyboard brings its own', () => fetch('/__plug?3'), () => $('midi-title').textContent === 'Pocket Pads 16' && $('maps').children.length === 7 && $('profile').length === 1);
    await test('two keyboards with the same numbers', () => fetch('/__plug?2'), () => activeProfile().name === 'Mini Keys 49' && $('maps').children.length === 7);
    await test('the first one gets its knobs back', () => fetch('/__plug?1'), () => activeProfile().name === 'Mini Keys 25' && $('maps').children.length > 12);
    await test('import a profile', () => importProfile(new File([file], 'keys.json')), () => activeProfile().name === 'Mini Keys 25 2' && $('maps').children.length > 12);
    await test('import refuses nonsense', () => importProfile(new File(['{"type":"quantumsid-keyboard","version":1,"maps":[{"source":"controller","number":999,"target":"volume"}]}'], 'bad.json')),
      () => /does not exist/.test($('toast').textContent));
    await test('delete it', async () => {
      document.querySelector('[data-profile="delete"]').click();
      await answer();
    }, () => !midi.profiles.some((p) => p.name === 'Mini Keys 25 2'));
    await test('copy to another keyboard', async () => {
      document.querySelector('[data-profile="copy"]').click();
      await until(() => $('ask').open);
      $('ask-choice').value = String(midi.profiles.find((p) => p.device === 'Stage Piano 88').id);
      $('ask-yes').click();
    }, () => midi.profiles.filter((p) => p.device === 'Stage Piano 88').length === 2);
    await test('unplugged', () => fetch('/__plug?0'), () => $('midi-title').textContent === 'No keyboard connected');
    await fetch('/__plug?1');
    await player('demo');
    await test('monitor shows messages', null, () => $('monitor').children.length > 2);

    await test('a refused sound is shown', () => fetch('/__refuse?1'), () => !$('patch-problem').hidden && /refused/.test($('patch-problem').textContent));
    await fetch('/__refuse?0');
    await test('a refused setting is said', () => act('/api/settings', { volume: 999 }), () => /does not take this value/.test($('toast').textContent));

    location.hash = '#settings';
    await test('networks, names as plain text', null, () => /<b>guest<\/b>/.test($('networks').textContent));
    await test('join refuses a short password', () => {
      $('networks').querySelector('button').click();
      $('join-pass').value = 'short';
      $('join').requestSubmit();
    }, () => /at least 8/.test($('toast').textContent));
    await test('a join that fails says why', async () => {
      $('join-pass').value = 'wrong password';
      $('join').requestSubmit();
      await until(() => state.wifi.joining);
    }, () => !$('wifi-problem').hidden && /refused the password/.test($('wifi-problem').textContent));
    await test('an update that is no firmware', async () => {
      installUpdate(new File(['nothing'], 'wrong.bin'));
      await answer();
    }, () => /not firmware/.test($('update-text').textContent));
    await test('an update tells what may still happen', async () => {
      installUpdate(new File([new Uint8Array([0xe9, 1, 2, 3])], 'firmware.bin'));
      await answer();
      await until(() => reloading);
      clearTimeout(reloading);
    }, () => /Installed.*brings the old one back/.test($('update-text').textContent));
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
