/*
 * page_test.js
 * Description: clicks through the page of the main board against mock_main.py and lists what passed
 * Status: complete
 * Required: mock_main.py, opened as http://localhost:8081/?test (never part of the firmware)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The same file serves every way to start the mock: with a band, --empty, --alone, --no-keyboard,
 * --first-start and --old-units. What it finds decides what it tests.
 */
'use strict';

(() => {
  const results = [];
  const problems = [];
  addEventListener('error', (e) => problems.push(e.message));
  addEventListener('unhandledrejection', (e) => problems.push(String(e.reason)));
  addEventListener('securitypolicyviolation', (e) => problems.push('CSP ' + e.violatedDirective + ' ' + e.blockedURI));

  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  async function comes(check, ms = 5000) {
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
  const set = (node, value, type = 'change') => {
    if (node.type === 'checkbox') node.checked = value;
    else node.value = value;
    node.dispatchEvent(new Event(type, { bubbles: true }));
  };
  const server = (path) => fetch(path).then((r) => r.json());
  const log = () => server('/__log');
  const keys = (messages) => fetch('/__midi?' + messages);
  const ofUnit = (place, what, more) => act('/api/band', { do: what, place, id: unitAt(place).id, ...more });
  // What the board sent to the units during act, until one of them is as wanted
  async function sends(act, wanted) {
    await log();
    await act();
    const seen = [];
    for (let n = 0; n < 50; n++) {
      seen.push(...await log());
      if (seen.some((l) => JSON.stringify(l) === JSON.stringify(wanted))) return seen;
      await wait(20);
    }
    throw new Error('sent ' + JSON.stringify(seen) + ', not ' + JSON.stringify(wanted));
  }
  async function answer() {
    await until(() => $('ask').open);
    $('ask-yes').click();
  }
  const go = (hash) => { location.hash = hash; };
  const card = (place) => document.querySelector('.unit[data-place="' + place + '"]');
  const linkOf = (place, name) => $$('.links .key', card(place)).find((k) => said(k) === name);
  const within = (place, css) => card(place).querySelector(css);
  const nameOf = (place) => within(place, '.name').value;
  const said = (node) => node.textContent.replace(/\s+/g, ' ').trim();
  const shown = (node) => !!node && node.getClientRects().length > 0;
  const mark = (map) => marks.get($$('[data-map]').find((b) => b.dataset.map === map));
  const badge = (map) => mark(map).lastChild.textContent;
  const dialog = () => $('mapper');
  const inDialog = (name) => $('mapper-body').querySelector('[data-does="' + name + '"]');
  const asks = () => mapper?.step === 'wait' && mapper.asked < Infinity && state.midi.learning && sameTarget(state.midi.learning, mapper.what);
  async function learns(map, messages) {
    mark(map).click();
    await until(asks);
    await keys(messages);
    await until(() => mapper?.step === 'set' && mapOf(mapper));
  }

  // On every screen, whatever is in the band
  async function everywhere() {
    for (const name of SCREENS) {
      go('#' + name);
      await test(name + ' opens', null, () => shown($(name + '-screen')) && SCREENS.every((s) => s === name || !shown($(s + '-screen'))));
      await test(name + ' is not wider than the window', null, () => document.documentElement.scrollWidth <= innerWidth);
      await test(name + ': every i has a text', null, () => $$('.info').filter(shown).every((b) => HELP[helpKey(b.dataset.help)]));
      await test(name + ': every key and field has a name', null, () => $$('button, input, select, a').filter(shown)
        .every((n) => said(n) || n.getAttribute('aria-label') || n.labels?.length));
      await test(name + ': no value runs into its label', null, () => $$('.field').filter(shown).every((f) => {
        const [label, value] = [f.querySelector('.named, label'), f.querySelector('output')].map((n) => {
          if (!n) return null;
          const all = document.createRange();  // with what sticks out of its box
          all.selectNodeContents(n);
          return all.getBoundingClientRect();
        });
        return !label || !value || ((value.left >= label.right || value.top >= label.bottom) && value.right <= f.getBoundingClientRect().right + 1);
      }));
      await test(name + ': every control with a map has its icon', null, () => $$('[data-map]').filter(shown).every((b) => marks.get(b)?.isConnected));
    }
    go('#live');
    await until(() => !$('live-screen').hidden);
  }

  async function clocks() {
    const counted = () => $$('#counter span').map((s) => s.textContent).join('');
    await test('it stands at bar 1, beat 1', null, () => counted() === '0011' && $('halt').disabled && !$$('#beats .now').length);
    await test('3 beats in a bar', () => set($('beats-in-bar'), '3'), () => state.clock.beats === 3 && $('beats').children.length === 3);
    await test('a tempo typed', () => set($('tempo-type'), '299,5'), () => state.clock.tempo === 29950);
    await test('a tempo that is none is refused', () => set($('tempo-type'), '900'), () => /30 to 300/.test($('toast').textContent) && state.clock.tempo === 29950);
    await test('the slider', () => set($('tempo'), '300', 'input'), () => state.clock.tempo === 30000);
    // The board is asked for its beat before and after each look at the counter, so that it does
    // not matter how long anything takes. A beat on either side is for a message that came late.
    const lit = new Set();
    let right = 0;
    let wrong = '';
    await test('it runs and counts in threes', async () => {
      // So long after the page came that counting from there would be 15 beats off
      while (performance.now() < 3000) await wait(50);
      $('run').click();
      await until(() => state.clock.running);
      const onBoard = async () => (await server('/api/state')).clock.beat;
      for (const end = performance.now() + 20000; performance.now() < end && (lit.size < 3 || right < 5); await wait(30)) {
        const from = await onBoard();
        for (let n = 0; n < 2; n++) await new Promise(requestAnimationFrame);
        const s = counted();
        const to = await onBoard();
        const beat = (Number(s.slice(0, 3)) - 1) * 3 + Number(s[3]) - 1;
        lit.add(s[3]);
        if (from >= 5 && beat >= from - 1 && beat <= to + 1) right++;
        else if (from >= 5) wrong = s + ' at beat ' + from + ' to ' + to;
      }
      if (right < 5) throw new Error(wrong);
    }, () => [...lit].sort().join('') === '123');
    await test('the beat lights its lamp', null, () => $$('#beats .now').length === 1);
    await test('no new number of beats while it runs', null, () => $('beats-in-bar').disabled && !$('halt').disabled);
    let before = 0;
    let asked = 0;
    await test('a new tempo loses no beat', async () => {
      asked = performance.now();
      before = Math.floor((asked - beatZero) / beatMs());
      $('slower').click();
      await until(() => state.clock.tempo === 29900);
    }, () => { const now = (performance.now() - beatZero) / beatMs(); return now >= before && now < before + 3 + (performance.now() - asked) / 200; });
    await test('stop goes back to the start', () => $('halt').click(), () => !state.clock.running && counted() === '0011');
    const taps = [];
    await test('three taps make the tempo', async () => {
      for (let n = 0; n < 3; n++) {
        taps.push(performance.now());
        $('tap').dispatchEvent(new PointerEvent('pointerdown', { button: 0, bubbles: true }));
        await wait(500);
      }
    }, () => Math.abs(state.clock.tempo / (12e6 / (taps[2] - taps[0])) - 1) < 0.1);
    await act('/api/clock', { do: 'tempo', tempo: 12000 });
    await test('a refused clock is said', () => act('/api/clock', { do: 'tempo', tempo: 5 }), () => /makes no sense/.test($('toast').textContent));
  }

  async function unitsWork() {
    await test('a card for each unit', null, () => $('units').children.length === 3 && nameOf(1) === 'SID' && said(within(1, '.who-box .quiet')) === 'SID 0001, in the band');
    await test('who is there', null, () => $('lamp-units').textContent === '2 of 3 instruments');
    await test('one that is away cannot be moved', null, () => card(3).classList.contains('away') && $$('.level-box input, .mute-key', card(3)).every((n) => n.disabled) && /lost, looking for it/.test(said(card(3))));
    await test('who the keyboard plays', null, () => $('plays').textContent === 'You play SID' && within(1, '.number').getAttribute('aria-pressed') === 'true' && said(within(1, '.number')) === '1You play this' && said(within(2, '.number')) === '2Play this');
    await test('each can be removed, here or away', null, () => [1, 2, 3].every((place) => shown(linkOf(place, 'Remove from the band'))));
    await test('and that key says of whom', null, () => {
      const names = [1, 2, 3].map((place) => linkOf(place, 'Remove from the band').getAttribute('aria-label'));
      return names.every((n, i) => n === 'Remove from the band, ' + state.band.units.find((u) => u.place === i + 1).name) && new Set(names).size === 3;
    });
    const old = state.band.units[0].settings === 0;

    await sends(() => within(2, '.number').click(), ['letgo', 1]);
    await test('another one is chosen, and the first lets go', null, () => state.band.chosen === 2 && $('plays').textContent === 'You play Drums' && card(2).classList.contains('chosen-unit') && !card(1).classList.contains('chosen-unit'));
    await test('a key goes to it', () => sends(() => keys('90,60,90;80,60,0'), ['midi', 2, 0x90, 60, 90]), () => /You, from here/.test(said(within(2, '.who'))));
    await test('its light comes on', () => keys('90,62,90;80,62,0'), () => within(2, '.notes').classList.contains('on'));
    await test('next goes past the one that is away', () => $('unit-next').click(), () => state.band.chosen === 1);
    await test('previous too', () => $('unit-prev').click(), () => state.band.chosen === 2);
    const digit = (node, key) => node.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true }));
    await test('the number on the computer keyboard', () => digit(document.body, '1'), () => state.band.chosen === 1 && $('said').textContent === 'You play SID');
    await test('but not while typing a tempo', async () => { digit($('tempo-type'), '2'); await wait(300); }, () => state.band.chosen === 1);
    await test('nor a name', async () => { digit(within(1, '.name'), '2'); await wait(300); }, () => state.band.chosen === 1);
    const digits = (value) => document.querySelector('#assist input[name="assist-digits"][value="' + value + '"]').click();
    await test('only in the list, if that is set', async () => { digits('list'); digit(document.body, '2'); await wait(300); }, () => state.band.chosen === 1);
    await test('and there it chooses', () => digit(within(1, '.number'), '2'), () => state.band.chosen === 2);
    await test('from anywhere again', () => { digits('anywhere'); digit(document.body, '1'); }, () => state.band.chosen === 1);

    if (old) {
      await test('a unit that tells no settings shows none', null, () => !shown(within(1, '.level-box .field')) && !shown(within(1, '.mute-key')) && !shown(within(1, '.voices')) && shown(within(1, '.tune-box')) && !shown(linkOf(1, 'Settings')));
      return;
    }
    await test('volume', () => sends(() => set($('volume-1'), '51', 'input'), ['set', 1, 1, 51]), () => /20%/.test(said(within(1, '.level-box .field'))));
    await test('mute', () => sends(() => within(1, '.mute-key').click(), ['set', 1, 2, 1]), () => within(1, '.mute-key').getAttribute('aria-pressed') === 'true');
    await test('and back', () => sends(() => within(1, '.mute-key').click(), ['set', 1, 2, 0]), () => within(1, '.mute-key').getAttribute('aria-pressed') === 'false');
    await test('a voice of the tune off', () => sends(() => $$('.voice', card(1))[0].click(), ['set', 1, 3, 0]), () => $$('.voice', card(1)).map((v) => v.getAttribute('aria-pressed')).join() === 'false,true,false');
    await test('only a SID has voices and a tune', null, () => !shown(within(2, '.tune-box')));
    await test('the tune and its time', null, () => /Harbour Lights.*\d:\d\d \/ 3:23/.test(said(within(1, '.track'))));
    await test('pause', () => sends(() => within(1, '[data-map="tune 1"]').click(), ['tune', 1, 'toggle']), () => state.band.units[0].tune.phase === 'paused' && /^Play/.test(within(1, '[data-map="tune 1"]').getAttribute('aria-label')));
    const list = () => $$('.tune-list li > button', card(1));
    const songKeys = () => $$('.tune-songs .key', card(1));
    const songLit = () => songKeys().filter((k) => k.getAttribute('aria-pressed') === 'true').map(said).join();
    const listed = () => $$('.tune-list b', card(1)).map((b) => b.textContent);
    const marked = () => $$('.tune-list [aria-current="true"]', card(1)).map(said);
    const search = (words) => set(within(1, '.unit-tunes input[type="search"]'), words, 'input');
    await test('a click on the name of the tune opens the list', () => within(1, '.tune-name').click(), () => list().length === 200 && listed()[0] === 'Night Ferry' && /The first 200 of 250/.test(said(card(1))) && shown(list()[0]));
    await test('the one that plays is marked', null, () => marked().length === 1 && marked()[0].includes('Harbour Lights'));
    await test('with lengths, and none where it is not known', null, () => /1:01/.test(said(list()[0])) && !/\d:\d\d/.test(said(list()[3])) && /3 songs/.test(said(list()[2])));
    await test('a length about, one typed, none while it is worked out', null, () => /about 3:03/.test(said(list()[4])) && /1:35/.test(said(list()[5])) && !/\d:\d\d/.test(said(list()[6])));
    await test('the author and the year', null, () => /Example Author, 1989/.test(said(list()[1])));
    await test('the one that plays has a key for each song, its own lit', null, () => songKeys().length === 3 && songLit() === '1' && list()[2].nextElementSibling === songKeys()[0].closest('.tune-songs'));
    await test('with a finger each song key is at least 44 px', null, () => !matchMedia('(pointer: coarse)').matches
      || songKeys().every((k) => Math.min(k.getBoundingClientRect().width, k.getBoundingClientRect().height) >= 44));
    await test('a song is chosen there',() => sends(() => songKeys()[2].click(), ['play', 1, 3, 3]), () => songLit() === '3' && /Song 3 of 3/.test(said(within(1, '.songs'))));
    let pressed = null;
    await test('the key of the song keeps the focus, the keys are not made again', async () => {
      pressed = songKeys()[1];
      pressed.focus();
      await sends(() => pressed.click(), ['play', 1, 3, 2]);
      await until(() => songLit() === '2');
      await wait(300);
    }, () => pressed.isConnected && document.activeElement === pressed && songLit() === '2');
    await test('what a tune is called is text', null, () => listed()[1] === '<i>Not</i> markup' && !card(1).querySelector('.tune-list i'));
    await test('the search', () => search('SOMEBODY ferry'), () => listed().join() === 'Night Ferry');
    await test('finds what is not shown', () => search('filler 249'), () => listed().join() === 'Filler 249');
    const songField = () => within(1, '.tune-songs input');
    await test('a tune with 255 songs gets a field for the number of the song, not 255 keys', async () => {
      search('filler 250');
      await until(() => listed().join() === 'Filler 250');
      list()[0].click();
    }, () => !songKeys().length && songField() && within(1, '.tune-songs').getBoundingClientRect().height < 100 && /of 255/.test(said(within(1, '.tune-songs'))));
    let typed = null;
    await test('a song typed there plays, and the field keeps the focus', async () => {
      typed = songField();
      await sends(() => {
        typed.focus();
        set(typed, '7');
      }, ['play', 1, 250, 7]);
      await wait(300);
    }, () => typed.isConnected && typed.value === '7' && document.activeElement === typed);
    let sentThen = null;
    await test('one that is not there is not sent', async () => {
      await log();
      set(typed, '256');
      await wait(200);
      sentThen = await log();
    }, () => !sentThen.some((l) => l[0] === 'play') && typed.isConnected && typed.value === '7');
    await test('and nothing', () => search('nothing like it'), () => !list().length && /No tune matches/.test(said(card(1))));
    search('');
    await test('a click plays one', () => sends(() => list()[4].click(), ['play', 1, 5, 0]), () => /Slow Tram/.test(said(within(1, '.track'))) && marked().length === 1 && marked()[0].includes('Slow Tram'));
    await test('one with a single song has no keys for songs in the list', null, () => !songKeys().length);
    await test('one with a single song has no keys for songs', null, () => !shown(within(1, '.songs')));
    await test('the next song', () => sends(async () => {
      list()[2].click();
      await until(() => shown(within(1, '.songs')));
      $$('.songs .key', card(1))[1].click();
    }, ['play', 1, 3, 2]), () => /Song 2 of 3/.test(said(within(1, '.songs'))));
    await test('not beyond the last', () => $$('.songs .key', card(1))[1].click(), () => /Song 3 of 3/.test(said(within(1, '.songs'))) && $$('.songs .key', card(1))[1].disabled);
    await test('and back', () => sends(() => $$('.songs .key', card(1))[0].click(), ['play', 1, 3, 2]), () => /Song 2 of 3/.test(said(within(1, '.songs'))));
    await test('no list without the network, and it says why', () => server('/__address?1,'), () => !list().length && /not on the network of this board yet/.test(said(card(1))));
    await test('it is there again by itself', () => server('/__address?1,192.168.4.2'), () => list().length === 200);
    await test('closed again', () => within(1, '.tune-name').click(), () => !shown(within(1, '.tune-list')));
    await server('/__nolist?1');
    await test('an instrument that does not answer', () => within(1, '.tune-name').click(), () => !list().length && /does not answer\. Play starts/.test(said(card(1))));
    const again = () => $$('.unit-tunes .key', card(1)).find((k) => /Load the list/.test(k.textContent)).click();
    await server('/__nolist?2');
    await test('a list that breaks off says so', again, () => !list().length && /came only in part\. Load it again/.test(said(card(1))));
    await server('/__nolist?3');
    await test('what is no tune is left out', again, () => list().length === 200 && listed()[0] === 'Night Ferry' && !/Asking/.test(said(card(1))));
    await test('a year that is no text is not searched as one', () => search('object'), () => !list().length && /No tune matches/.test(said(card(1))));
    await test('the tune with it is there', () => search('odd year'), () => listed().join() === 'Odd Year');
    search('');
    await server('/__nolist?0');
    await test('asked again', again, () => list().length === 200);
    await oldSid();
    within(1, '.tune-name').click();
    const before = await server('/__slow?0.3');
    await test('closed while it loads', async () => {
      within(1, '.tune-name').click();
      within(1, '.tune-name').click();
      await new Promise((then) => setTimeout(then, 1000));
    }, () => !shown(within(1, '.unit-tunes')));
    const times = await server('/__slow?0') - before;
    await test('it is not asked for once more, unseen', null, () => times === 1);
    await test('stop', () => within(1, '[data-map="tunestop 1"]').click(), () => /Choose a tune/.test(said(within(1, '.track'))));
    await ofUnit(1, 'tune', { what: 'toggle' });

    const more = linkOf(1, 'Settings');
    await test('its settings unfold, without those on the card', () => more.click(), () => $$('.setting-list > *', card(1)).length === 8 && !/Volume/.test(said(within(1, '.setting-list'))));
    await test('one of them is moved', () => sends(() => set($('set-1-16'), '2047', 'input'), ['set', 1, 16, 2047]), () => /2047/.test(said($('set-1-16').closest('.field'))));
    await test('one below zero reads as the unit means it', null, () => /Transpose0$/.test(said($('set-1-19').closest('.field'))));
    await test('one changed on the unit moves here', () => ofUnit(1, 'set', { number: 17, value: 3 }), () => $('set-1-17').value === '3');
    await test('a press', () => sends(() => $$('.setting-list button.key', card(1)).find((k) => said(k) === 'Next sound').click(), ['set', 1, 21, 1]), () => true);
    await test('and fold again', () => more.click(), () => !shown(within(1, '.unit-settings')));

    await test('its own page is only for those on the hotspot', () => $$('.links a', card(1))[0].click(), () => /Join the network QuantumBand-1A2B/.test($('toast').textContent) && !$('live-screen').hidden);
    await test('where its knobs are set up', () => { $('toast').textContent = ''; $$('.who-box a', card(1))[0].click(); }, () => /Set up its knobs on its own page/.test(said(card(1))) && /Join the network/.test($('toast').textContent) && !$('live-screen').hidden);
    await test('from the hotspot it opens them there', null, () => {
      const link = document.createElement('a');
      linkTo(link, unitAt(1), KNOB_PAGE, '192.168.4.1');
      return link.getAttribute('href') === 'http://192.168.4.2/#midi' && link.target === '_blank' && !link.onclick;
    });
    await test('a unit that goes shows as away', () => fetch('/__here?2,0'), () => card(2).classList.contains('away') && !shown(within(2, '.who-box a')) && $('lamp-units').textContent === '1 of 3 instruments');
    await test('and what is asked of it is refused', () => ofUnit(2, 'set', { number: 1, value: 1 }), () => /does not take this/.test($('toast').textContent));
    await test('it comes back', () => fetch('/__here?2,1'), () => !card(2).classList.contains('away'));
    await test('everybody is asked to be quiet', async () => { go('#knobs'); await sends(() => $('panic').click(), ['panic']); go('#live'); }, () => !$('live-screen').hidden);
  }

  // By hand, as somebody does it: the field shows what is typed, the board keeps it when it is left
  const rename = (place, name) => {
    const field = within(place, '.name');
    field.focus();
    set(field, name, 'input');
    field.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true }));
  };

  async function joining() {
    const row = () => $('near').children[0];
    const first = !units().length;
    const place = first ? 1 : 4;
    await test('what is free is shown nearby', null, () => shown(row()) && $('near').children.length === 1 && /^Synth ?Synth 00F1, firmware 0\.2\.0/.test(said(row())) && !shown($('near-none')));
    await test('one press and it is joining', () => row().querySelector('button').click(), () => unitAt(place)?.is === 'joining' && /joining.*takes a few seconds/i.test(said(card(place))) && !$('near').children.length);
    await test('then it is in the band', null, () => unitAt(place)?.here && /in the band/.test(said(card(place))) && nameOf(place) === 'Synth');
    if (first) await test('and is the one that is played', () => sends(() => keys('90,60,90;80,60,0'), ['midi', 1, 0x90, 60, 90]), () => $('plays').textContent === 'You play Synth');
    const always = () => within(place, '.always input');
    await test('always connected, until somebody says no', async () => {
      if (!always().checked) throw new Error('it was off');
      always().click();
    }, () => unitAt(place).always === false && !always().checked);
    await test('and back', () => always().click(), () => unitAt(place).always === true && always().checked);
    await test('a name of its own', () => rename(place, 'Strings'), () => unitAt(place).name === 'Strings' && nameOf(place) === 'Strings' && /Synth 00F1/.test(said(card(place))));
    await test('not longer than the board can keep', () => rename(place, '\u00e4'.repeat(30)), () => unitAt(place).name === '\u00e4'.repeat(11) && nameOf(place) === '\u00e4'.repeat(11));
    await test('what is typed stays while messages come', async () => {
      within(place, '.name').focus();
      set(within(place, '.name'), 'Half a na', 'input');
      await wait(2200);
      if (nameOf(place) !== 'Half a na') throw new Error('it is ' + nameOf(place));
      within(place, '.name').dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }));
      await wait(300);
    }, () => document.activeElement === within(place, '.number') && nameOf(place) === unitAt(place).name && unitAt(place).name === '\u00e4'.repeat(11));
    await test('a name is text, not a page', () => rename(place, '<i>x</i>'), () => unitAt(place).name === '<i>x</i>' && !$('plays').querySelector('i') && !card(place).querySelector('.who-box i:not(.notes)'));
    await test('none is the one of its kind', () => rename(place, ''), () => unitAt(place).name === 'Synth' && nameOf(place) === 'Synth');

    await test('remove asks first', () => linkOf(place, 'Remove from the band').click(), () => $('ask').open && /Remove Synth from the band/.test($('ask').textContent) && /plays on its own/.test($('ask').textContent));
    await test('then it is nearby again', answer, () => !unitAt(place) && !card(place) && row()?.dataset.id === 'A0B0C00000F1');
    await fetch('/__deaf?1');
    await test('one that does not come says so', () => row().querySelector('button').click(), () => unitAt(place)?.is === 'late' && /did not come.*Bring it closer/.test(said(card(place))) && shown(linkOf(place, 'Try again')));
    await fetch('/__deaf?0');
    await test('and can be tried again', () => linkOf(place, 'Try again').click(), () => unitAt(place).here && !shown(linkOf(place, 'Try again')));
    await test('one that another band has', () => fetch('/__is?' + place + ',elsewhere'), () => /plays in another band/.test(said(card(place))) && card(place).classList.contains('away'));
    await test('is only cleared here', () => linkOf(place, 'Remove from the band').click(), () => /only clears its place/.test($('ask').textContent));
    await answer();
    await until(() => !card(place));

    await test('scan now looks', async () => { await fetch('/__free?0'); await until(() => !$('near').children.length); $('scan').click(); }, () => /^Looking/.test($('scan-text').textContent) && $('scan').disabled);
    await test('the board looks too', async () => { if (await server('/__scans') !== 1) throw new Error('it was not asked'); }, () => true);
    await test('and says when there is nobody', null, () => $('scan-text').textContent === 'Drums 00F2 wants to join' && !$('scan').disabled);
    await test('what turns up goes into the list', () => fetch('/__free'), () => $('near').children.length === 1 && $('scan-text').textContent === '1 instrument found. Drums 00F2 wants to join' && /^SID ?SID 01/.test(said(row())));

    await test('one that asks by itself is apart', null, () => shown($('found-box')) && $('found').children.length === 1 && /^Drums ?Drums 00F2/.test(said($('found').children[0])));
    await test('it is there at once', () => $('found').querySelector('button').click(), () => units().some((u) => u.id === 'A0B0C00000F2' && u.here) && !shown($('found-box')));
    await test('a name from the radio is text, not a page', () => fetch('/__near'), () => /<b>New<\/b> one/.test($('found').textContent) && !$('found').querySelector('b b'));
    const extra = units().find((u) => u.id === 'A0B0C00000F2');
    await act('/api/band', { do: 'remove', place: extra.place, id: extra.id });
    await until(() => !units().some((u) => u.id === extra.id));
    await fetch('/__free?0');
    await until(() => !$('near').children.length);
    await test('a MIDI bridge is shown as one, with the name of its gear', () => fetch('/__gear'),
      () => $('near').children.length === 1 && /^Example Piano ?MIDI bridge 02/.test(said(row())));
    await fetch('/__free?0');
    await until(() => !$('near').children.length);
  }

  async function devicesWork() {
    const dev = (d) => $('devices').querySelector('[data-device="' + d + '"]');
    const partsOf = (d) => $$('.part', dev(d));
    const keyIn = (node, name) => $$('button', node).find((b) => said(b) === name);
    const pickIn = (node, label, n = 0) => $$('select', node).filter((s) => s.getAttribute('aria-label') === label)[n];
    // Does, then waits until what the mock has for the keyboard is as wanted
    const board = (does, check) => async () => {
      await does();
      let p = null;
      for (let n = 0; n < 50; n++, await wait(20)) if (check(p = (await server('/__plays')).plays['0'])) return;
      throw new Error('the board has ' + JSON.stringify(p));
    };
    await test('the keyboard is listed, and all its keys play the one you play', null, () => $('devices').children.length === 1 && /Example Keys 49/.test(said(dev(0))) &&
      partsOf(0).length === 1 && /All keys/.test(said(partsOf(0)[0])) && pickIn(partsOf(0)[0], 'Plays').value === 'chosen' && pickIn(partsOf(0)[0], 'Transpose').value === '0');
    await test('its keys are split at C4', board(() => keyIn(dev(0), 'Split the keys').click(), (p) => p.length === 2 && p[0].high === 59 && p[1].low === 60 && p[1].to[0].id === 'chosen'),
      () => partsOf(0).length === 2 && /C-1 to B3/.test(said(partsOf(0)[0])) && /C4 to G9/.test(said(partsOf(0)[1])));
    await test('the keys below play the drums', board(() => set(pickIn(partsOf(0)[0], 'Plays'), unitAt(2).id), (p) => p[0].to[0].id === unitAt(2).id && p[1].to[0].id === 'chosen'),
      () => pickIn(partsOf(0)[0], 'Plays').value === unitAt(2).id);
    await test('those above an octave up', board(() => set(pickIn(partsOf(0)[1], 'Transpose'), '12'), (p) => p[1].to[0].transpose === 12),
      () => pickIn(partsOf(0)[1], 'Transpose').value === '12' && said(pickIn(partsOf(0)[1], 'Transpose').selectedOptions[0]) === '+12');
    await test('the split moves', board(() => set(pickIn(partsOf(0)[1], 'Split at'), '48'), (p) => p[0].high === 47 && p[1].low === 48),
      () => /C3 to G9/.test(said(partsOf(0)[1])) && /C-1 to B2/.test(said(partsOf(0)[0])));
    await test('a second instrument on the same keys', board(() => keyIn(partsOf(0)[1], 'Add an instrument').click(), (p) => p[1].to.length === 2 && p[1].to[1].id === unitAt(1).id && p[1].to[1].transpose === 0),
      () => $$('.to', partsOf(0)[1]).length === 2);
    const option = (pick, value) => [...pick.options].find((o) => o.value === value);
    await test('one that plays there with the same transpose cannot be picked twice', board(() => set(pickIn(partsOf(0)[1], 'Transpose', 1), '12'), (p) => p[1].to[1].transpose === 12), () => {
      const second = pickIn(partsOf(0)[1], 'Plays', 1);
      return !!second && option(second, 'chosen').disabled && !option(second, unitAt(2).id).disabled;
    });
    await test('and the same transpose cannot be picked for the same one', board(() => set(pickIn(partsOf(0)[1], 'Transpose', 1), '0'), (p) => p[1].to[1].transpose === 0), () => {
      const first = pickIn(partsOf(0)[1], 'Transpose', 0);
      return !option(first, '0').disabled && !option(pickIn(partsOf(0)[1], 'Plays', 1), 'chosen').disabled;
    });
    await test('an instrument layered with itself an octave apart', board(() => set(pickIn(partsOf(0)[1], 'Plays', 1), 'chosen'),
      (p) => p[1].to.length === 2 && p[1].to[0].id === 'chosen' && p[1].to[1].id === 'chosen' && p[1].to[1].transpose === 0),
      () => option(pickIn(partsOf(0)[1], 'Transpose', 0), '0').disabled && option(pickIn(partsOf(0)[1], 'Transpose', 1), '12').disabled);
    await test('and it can be removed', board(() => $$('.to', partsOf(0)[1])[1].querySelector('button').click(), (p) => p[1].to.length === 1),
      () => $$('.to', partsOf(0)[1]).length === 1);
    await test('nonsense is refused, and nothing changes', async () => {
      const before = await server('/__plays');
      for (const parts of [[], [{ low: 10, high: 5, to: [] }], [{ low: 0, high: 60, to: [] }, { low: 60, high: 127, to: [] }],
        [{ low: 0, high: 127, to: [{ id: 'chosen', transpose: 49 }] }], [{ low: 0, high: 127, to: [{ id: 'chosen', transpose: 0 }, { id: 'chosen', transpose: 0 }] }],
        [{ low: 0, high: 127, to: [{ id: 'nobody', transpose: 0 }] }], [{ low: 0, high: 127, to: [{ id: '000000000000', transpose: 0 }] }]]) {
        const r = await fetch('/api/band', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-QuantumSID': '1' }, body: JSON.stringify({ do: 'plays', device: 0, parts }) });
        if (r.ok) throw new Error('taken: ' + JSON.stringify(parts));
      }
      const after = await server('/__plays');
      if (after.sent !== before.sent || JSON.stringify(after.plays) !== JSON.stringify(before.plays)) throw new Error('it changed');
    }, () => partsOf(0).length === 2);
    await test('the keys are joined again', board(() => keyIn(partsOf(0)[1], 'Join with the keys below').click(), (p) => p.length === 1 && p[0].low === 0 && p[0].high === 127 && p[0].to[0].id === unitAt(2).id),
      () => partsOf(0).length === 1 && /All keys/.test(said(partsOf(0)[0])));
    await test('pads on the SID are a device of their own, and play the SID', () => fetch('/__pads?1'),
      () => $('devices').children.length === 2 && /Example Pads/.test(said(dev(1))) && /Plugged into SID\. Its knobs work there/.test(said(dev(1))) && pickIn(partsOf(1)[0], 'Plays').value === unitAt(1).id);
    await test('and go when they are unplugged', () => fetch('/__pads?0'), () => $('devices').children.length === 1);
    // The switch of the instrument, setting 6: on the card of the SID, which offers it, and not on the drums
    const shares = () => within(1, '.shares input');
    if (unitAt(1).shares === null) {  // --old-units: no settings, so no switch, and the pads count as on
      await test('units that tell no settings have no switch for their keyboard', () => fetch('/__pads?1'),
        () => !$$('.unit .shares').some(shown) && $('devices').children.length === 2);
    } else {
      await test('the SID has the switch for its keyboard, the drums do not', () => fetch('/__pads?1'),
        () => shown(within(1, '.shares')) && shares().checked && !shown(within(2, '.shares')) && $('devices').children.length === 2);
      await test('off on the card, and the pads play only the SID', () => sends(() => shares().click(), ['set', 1, 6, 0]),
        () => !shares().checked && unitAt(1).shares === 0 && $('devices').children.length === 1);
      await test('on again, and the band has them', () => sends(() => shares().click(), ['set', 1, 6, 1]), () => shares().checked && $('devices').children.length === 2);
      await test('moved on the instrument, it moves here', () => ofUnit(1, 'set', { number: 6, value: 0 }), () => !shares().checked && $('devices').children.length === 1);
      await ofUnit(1, 'set', { number: 6, value: 1 });
      await test('it cannot be moved while the instrument is away', () => server('/__here?1,0'), () => shares().disabled);
      await test('and can when it is back', () => server('/__here?1,1'), () => !shares().disabled && shares().checked);
      await test('while its list is read again it stays as it was, and cannot be moved', () => server('/__reading?1,1'),
        () => unitAt(1).shares === null && shown(within(1, '.shares')) && shares().checked && shares().disabled);
      await test('and with the list in, it can again', () => server('/__reading?1,0'), () => shown(within(1, '.shares')) && shares().checked && !shares().disabled);
      await test('it is not among its other settings', null, () => $$('.setting-list > *', card(1)).every((r) => !/keyboard/i.test(said(r))));
    }
    await fetch('/__pads?0');
    await act('/api/band', { do: 'plays', device: 0, parts: [{ low: 0, high: 127, to: [{ id: 'chosen', transpose: 0 }] }] });
    await until(() => pickIn(partsOf(0)[0], 'Plays').value === 'chosen');
  }

  async function knobs() {
    go('#knobs');
    const listed = () => $$('#knob-list li').map(said);
    await test('the list says what each one does', null, () => listed().length === 3 && listed().some((l) => /SID, Filter cutoff/.test(l)) && listed().some((l) => /Play Drums/.test(l)));
    await test('and where the others go', null, () => /goes to SID,/.test($('others-go').textContent) && said($('others-set')).startsWith('Set up the knobs of SID on its own page'));
    await test('incoming messages', () => keys('b0,74,10'), () => /74/.test(said($('monitor').children[0])));
    await test('a knob in the list does not go to the chosen unit', async () => {
      const seen = await sends(() => keys('b0,20,127'), ['set', 1, 16, 2047]);
      if (seen.some((l) => l[0] === 'midi')) throw new Error('it went there too');
    }, () => $$('#knob-list li').some((l) => l.classList.contains('moved')));
    go('#live');
    await test('a pad chooses a unit', () => keys('99,37,90;89,37,0'), () => state.band.chosen === 2);
    await act('/api/band', { do: 'choose', place: 1 });

    await test('an icon asks for a knob', () => mark('setting 2 1').click(), () => asks() && /Turn a knob/.test(dialog().textContent) && said($('mapper-title')) === 'Drums, volume');
    await test('the knob is mapped', () => keys('b0,21,64'), () => badge('setting 2 1') === 'C21' && /Knob 21 moves this/.test(dialog().textContent));
    await test('and moves it, whoever is chosen', () => sends(() => keys('b0,21,127'), ['set', 2, 1, 255]), () => state.band.chosen === 1 && $('volume-2').value === '255');
    await test('backwards', async () => {
      const box = $$('#mapper-body label').find((l) => /Backwards/.test(l.textContent)).querySelector('input');
      set(box, true);
      await until(() => midi.maps.some((m) => m.unit === unitAt(2).id && m.sound === 1 && m.reversed));
      await sends(() => keys('b0,21,127'), ['set', 2, 1, 0]);
    }, () => $('volume-2').value === '0');
    await test('half way only', async () => {
      set($('f-mapper-high'), '8192', 'input');
      await until(() => midi.maps.some((m) => m.unit === unitAt(2).id && m.sound === 1 && m.high === 8192));
      await sends(() => keys('b0,21,0'), ['set', 2, 1, 128]);
    }, () => /50%/.test(said($('f-mapper-high').closest('.field, div'))));
    await test('Escape closes it', () => dialog().dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })), () => dialog().hidden && !mapper);
    await test('a button taps the tempo', () => learns('tap', '99,40,90;89,40,0'), () => /^\S/.test(badge('tap')));
    closeMapper();
    await test('the tempo starts with 60 to 180', () => learns('tempo', 'b0,22,10'), () => $('f-mapper-low').value === '60' && $('f-mapper-high').value === '180');
    closeMapper();
    await test('and the knob moves it', () => keys('b0,22,127'), () => state.clock.tempo === 18000);
    await test('next instrument on a pad', async () => { await learns('nextunit', '99,41,90;89,41,0'); closeMapper(); await keys('99,41,90;89,41,0'); }, () => state.band.chosen === 2);
    await act('/api/band', { do: 'choose', place: 1 });
    await test('a press is not asked for an end', () => mark('nextunit').click(), () => !dialog().hidden && !$('f-mapper-high'));
    await test('removed from the dialog', () => inDialog('Remove').click(), () => dialog().hidden && badge('nextunit') === '');
    go('#knobs');
    await test('removed from the list', async () => { await until(() => /Tap/.test($('knob-list').textContent)); $$('#knob-list li').find((l) => /Tap/.test(l.textContent)).querySelector('[title="Remove"]').click(); }, () => !$$('#knob-list li').some((l) => /Tap/.test(l.textContent)));
    await test('a knob for a unit that is away keeps its place', null, () => midi.maps.length === 5 && $$('#knob-list li').length === 5);
    go('#live');
    await test('leaving the dialog ends the wait for a knob', async () => { await until(() => !$('live-screen').hidden); mark('run').click(); await until(asks); closeMapper(); }, () => !state.midi.learning);
    await test('a keyboard unplugged is said', () => fetch('/__plug?0'), () => $('lamp-midi').textContent === 'No keyboard' && /Plug a USB MIDI keyboard into the main board/.test($('knob-from').textContent));
    await test('and the dialog says it too', () => mark('run').click(), () => /No keyboard is connected/.test(dialog().textContent) && !state.midi.learning);
    await test('it goes on with one', () => fetch('/__plug?1'), asks);
    closeMapper();
  }

  async function settings() {
    go('#settings');
    await test('the radio in numbers', null, () => $$('#stat-radio li').length === units().length * 3 && /1\.1 ms/.test($('stat-radio').textContent));
    await test('drops and the longest one', null, () => /drops.*0.*Always in reach/.test($('stat-radio').textContent) && /Longest 12\.3 s/.test($('stat-radio').textContent));
    await test('a radio that was started again', () => server('/__radio?3').then(askStats), () => shown($('stat-board').querySelector('[data-stat="restarts"]')));
    await test('the board in numbers', null, () => /Slowest key.*0\.7 ms/.test(said($('stat-board'))) && / of 14/.test($('stat-board').textContent));
    const upRow = () => $('stat-board').querySelector('[data-stat="up"]');
    await test('nothing about a crash if there was none', null, () => /Running for/.test(upRow().textContent) && !/After|version/.test(upRow().textContent));
    await test('a crash is one short line with the version', () => server('/__crash?0f1e2d3').then(askStats), () => /After it got stuck\. It was version 0f1e2d3$/.test(said(upRow())));
    await test('and no address of the trace is on the page', null, () => !/110[0-9]{7}|0123456ab|esp_timer/.test($('settings-screen').textContent));
    await server('/__crash?');
    await test('the light shows its setting', null, () => /25%/.test(said($('light'))));
    const light = $('light').querySelector('input');
    await test('it is turned up', () => set(light, '80', 'input'), () => state.settings.light === 80);
    await test('and off', () => set(light, '0', 'input'), () => state.settings.light === 0 && /Off/.test(said($('light'))));
    await test('a refused light is said', () => act('/api/settings', { light: 101 }), () => /does not take this value/.test($('toast').textContent));
    await test('no search for networks while a unit plays', async () => {
      await until(() => unitAt(1).tune.phase === 'playing');
      $('wifi-scan').click();
    }, () => /An instrument is playing/.test($('toast').textContent) && !state.wifi.scanning && !$('networks').children.length);
    await ofUnit(1, 'tune', { what: 'toggle' });
    await wait(5200);
    await test('a search that is called off says why', async () => {
      $('wifi-scan').click();
      await until(() => state.wifi.scanning);
      await keys('90,60,90;80,60,0');
    }, () => !state.wifi.scanning && shown($('wifi-problem')) && /because an instrument started playing/.test($('wifi-problem').textContent) && !$('networks').children.length);
    await wait(5200);
    await test('networks, searched for', async () => { $('wifi-scan').click(); await wait(2500); }, () => /Neighbour/.test($('networks').textContent) && !shown($('wifi-problem')));
    await test('joining fails with a reason', async () => {
      $$('#networks button').find((b) => /Neighbour/.test(b.textContent + b.closest('li')?.textContent)).click();
      $('join-pass').value = 'wrong password';
      $('join').requestSubmit();
      await until(() => state.wifi.joining);
    }, () => /refused the password/.test($('wifi-problem').textContent));
    await test('a home network that is away: why the board waits, and a key', () => fetch('/__away'), () => shown($('fallback'))
      && /cannot reach Example network\. It does not try again by itself while instruments are in the band, because/.test($('fallback').textContent) && shown($('wifi-again')) && said($('wifi-again')) === 'Try Example network now');
    await test('not while a unit plays', async () => { await keys('90,60,90;80,60,0'); $('toast').textContent = ''; $('wifi-again').click(); }, () => /An instrument is playing/.test($('toast').textContent) && !state.wifi.joining);
    await wait(5200);
    await test('else it tries now', () => $('wifi-again').click(), () => state.wifi.joined && !shown($('wifi-again')) && !shown($('fallback')));
    await test('firmware for a unit is refused by name', async () => {
      installUpdate(new File([new Uint8Array([0xe9, 1, 2, 3])], 'firmware.bin'));
      await answer();
    }, () => /firmware for the SID\. This/.test($('update-text').textContent));
    await test('nothing is sent that did not come from a page', async () => {
      const r = await fetch('/api/band', { method: 'POST', body: '{"do":"panic"}' });
      if (r.status !== 403) throw new Error('answered ' + r.status);
    }, () => true);
    await test('help opens and closes', async () => {
      const i = $$('#settings-screen .info').find(shown);
      i.scrollIntoView({ block: 'center' });  // joining has gone to the heading of the Wi-Fi, further down
      i.click();
      await until(() => helpOpen === i);
      i.click();
    }, () => !helpOpen);
    await test('a lost connection is said', () => socket.close(), () => shown($('offline')));
    await test('and comes back', null, () => !shown($('offline')) && socket);
    const dead = socket;
    await test('a connection that is dead without a word is noticed', async () => {
      await server('/__freeze');
      await comes(() => socket !== dead, 9000);
    }, () => socket !== dead);
    await test('and another one takes over', null, () => !shown($('offline')) && socket && socket !== dead);
  }

  // Another unit at place 1 while the settings of the first are shown
  async function swapped() {
    go('#live');
    await until(() => !$('live-screen').hidden);
    linkOf(1, 'Settings').click();
    await until(() => $$('.setting-list > *', card(1)).length === 8);
    const { id } = unitAt(1);
    await test('another unit has its own settings', async () => {
      await fetch('/__swap?1');
      await until(() => unitAt(1).id !== id);
      if (shown(within(1, '.unit-settings'))) throw new Error('unfolded by itself');
      linkOf(1, 'Settings').click();
    }, () => /Detune/.test(said(within(1, '.unit-settings'))) && $$('.setting-list > *', card(1)).length === 1);
    await test('a change meant for the first one is refused', () => act('/api/band', { do: 'set', place: 1, id, number: 16, value: 1 }), () => /Another instrument/.test($('toast').textContent) && $('set-1-16').value === '7');
    await test('a knob of the first one does not move it', async () => {
      await log();
      await keys('b0,20,0');
      if ((await log()).length) throw new Error('it did something');
    }, () => $('set-1-16').value === '7' && badge('setting 1 16') === '');
    await test('nor is one learned for the first one', () => act('/api/midi', { do: 'learn', page: me, target: 'setting', unit: id, sound: 16, name: 'Filter cutoff' }), () => /not there any more/.test($('toast').textContent) && !state.midi.learning);
    go('#knobs');
    await test('the list says that it is not in the band', null, () => $$('#knob-list li').map(said).some((l) => /Instrument 0001, not in the band, Filter cutoff/.test(l)));
    await test('by its name, if it only waits outside', () => fetch('/__known?' + id), () => $$('#knob-list li').map(said).some((l) => /Old friend, not in the band, Filter cutoff/.test(l)));
    go('#live');
    await test('one for it is not', () => sends(() => set($('set-1-16'), '30', 'input'), ['set', 1, 16, 30]), () => /30/.test(said($('set-1-16').closest('.field'))));
    await test('the first one comes back at another place, and its knob works', async () => {
      await fetch('/__back?5');
      await until(() => unitAt(5));
      await sends(() => keys('b0,20,127'), ['set', 5, 16, 2047]);
    }, () => midi.maps.some((m) => m.unit === unitAt(5).id));
  }

  // The setups on the board: the mock has Main, empty, and Gig, the example of docs/mapper.md
  async function setupsWork() {
    go('#live');
    const lines = () => $$('#setups-lines li').map(said);
    const names = () => [...$('setups-pick').options].map((o) => o.value);
    const asked = async (value, choice) => {
      await until(() => $('ask').open);
      if (value !== undefined) $('ask-input').value = value;
      if (choice !== undefined) set($('ask-choice'), choice);
      $('ask-yes').click();
    };
    await test('no id is there twice', null, () => {
      const ids = $$('[id]').map((n) => n.id);
      return new Set(ids).size === ids.length;
    });
    await test('the setups are listed with the one in use', null, () => shown($('setups-box')) && names().join() === 'Gig,Main' && $('setups-pick').value === 'Main' && /Every line of it plays/.test(said($('setups-text'))));
    await test('another one is used', () => set($('setups-pick'), 'Gig'), () => setups.active === 'Gig' && $('setups-pick').value === 'Gig');
    await test('what it cannot run yet is said with its line', null, () => lines().length === 2
      && /^Line 8: Not built yet: knobs.*kb49:1:cc74 -> sid:1-filter-cutoff#4105 20\.\.100%$/.test(lines()[0])
      && /^Line 9: Not built yet: keys of one MIDI channel.*kb49:2:keys -> sid$/.test(lines()[1])
      && $$('#setups-lines li.notbuilt').length === 2 && /do not play yet/.test(said($('setups-text'))));
    let file = '';
    await test('it can be downloaded', async () => { file = await fetch($('setups-get').href).then((r) => r.text()); },
      () => /\/api\/setup\.txt\?name=Gig$/.test($('setups-get').href) && $('setups-get').hasAttribute('download') && /^quantumband 1\ndevice kb49/.test(file));
    await test('a file with mistakes changes nothing', () => loadSetupFile(new File(['hello\n'], 'Bad one.txt')),
      () => /mistakes.*line 1: the first line has to be: quantumband 1/.test($('toast').textContent) && !names().includes('Bad-one') && setups.active === 'Gig');
    await test('a good file is stored and used, its name made fit', () => loadSetupFile(new File(['quantumband 1\n'], 'My stage (2).txt')),
      () => setups.active === 'My-stage-2' && names().includes('My-stage-2') && !$('setups-lines').children.length);
    let used = '';
    await test('a file goes to the board byte for byte, without a byte order mark', async () => {
      await loadSetupFile(new File([new Uint8Array([0xef, 0xbb, 0xbf]), 'quantumband 1\n# caf', new Uint8Array([0xe9, 0x0a])], 'Bytes.txt'));
      await until(() => setups.active === 'Bytes');  // the list follows the answer of the board
      used = setups.active;
      file = new Uint8Array(await fetch('/api/setup.txt?name=Bytes').then((r) => r.arrayBuffer()));
      await setupAction('use', 'My-stage-2');
      await act('/api/setups', { do: 'delete', name: 'Bytes' });
    }, () => used === 'Bytes' && file.length === 21 && file[0] === 0x71 && file[19] === 0xe9 && file[20] === 0x0a && setups.active === 'My-stage-2');
    await test('a file of a name that is there is only stored when asked', async () => {
      const done = loadSetupFile(new File(['quantumband 1\n# new\n'], 'Gig.txt'));
      await until(() => $('ask').open && /Replace Gig/.test(said($('ask'))));
      $('ask').close();
      await done;
      file = await fetch('/api/setup.txt?name=Gig').then((r) => r.text());
    }, () => /^quantumband 1\ndevice kb49/.test(file) && setups.active === 'My-stage-2');
    await test('one is saved as new and used', async () => { $('setups-new').click(); await asked('Copy_1'); },
      () => setups.active === 'Copy_1' && names().length === 4);
    await test('a name with path characters is refused', async () => { $('setups-new').click(); await asked('../boot'); },
      () => /A name has 1 to 24 letters/.test($('toast').textContent) && names().length === 4);
    await test('and by the board too', () => act('/api/setups', { do: 'use', name: '../boot' }),
      () => /A name has 1 to 24 letters/.test($('toast').textContent) && setups.active === 'Copy_1');
    await test('one is deleted, never the one in use', async () => {
      $('setups-drop').click();
      await until(() => $('ask').open);
      if ([...$('ask-choice').options].some((o) => o.value === 'Copy_1')) throw new Error('the one in use is offered');
      await asked(undefined, 'My-stage-2');
    }, () => names().join() === 'Copy_1,Gig,Main');
    await test('a change that could not be stored says so', () => fetch('/__setups?unstored'),
      () => /could not store it yet/.test(said($('setups-text'))));
    await test('a broken one in use says so and plays nothing', () => fetch('/__setups?broken'),
      () => /has mistakes, so nothing of it plays/.test(said($('setups-text'))) && /could not be read/.test(lines().join()));
    await test('another one can still be used', () => set($('setups-pick'), 'Main'),
      () => setups.active === 'Main' && !setups.broken && /Every line of it plays/.test(said($('setups-text'))));
    await test('the box fits the window', null, () => $('setups-box').scrollWidth <= $('setups-box').clientWidth + 1);
  }

  // The guided tours of guide.js and web_main/tours.js ---------------------------------------
  async function guideOffer() {
    await test('a first visit offers the guide', null, () => !guide.offer.hidden);
    await test('and No is remembered', () => [...guide.offer.querySelectorAll('button')].find((b) => /No/.test(b.textContent)).click(),
      () => guide.offer.hidden && localStorage.getItem('quantumsid-guide-offered') === 'no');
  }

  async function guideTours() {
    const sent = [];
    const fetched = window.fetch;
    window.fetch = (path, options = {}) => {
      if ((options.method || 'GET') !== 'GET') sent.push(String(path));
      return fetched(path, options);
    };
    const card = guide.card;
    const step = () => card.dataset.step;
    const visible = (n) => !!n && (n.getClientRects().length ? n.checkVisibility() : [...n.children].some((c) => c.checkVisibility()));
    const walk = async (tour) => {
      const seen = [];
      const off = [];
      for (let i = 0; i < 80 && guide.open() === tour; i++) {
        seen.push(step());
        await wait(30);
        const c = card.getBoundingClientRect();
        if (c.left < 0 || c.top < 0 || c.right > innerWidth || c.bottom > innerHeight) off.push(step());
        [...card.querySelectorAll('button')].find((b) => /^(Start|Next|Done)$/.test(b.textContent)).click();
      }
      return { seen, off };
    };
    try {
      await test('every area has its mark', null, () => guide.tours.every((t) => document.querySelector('.guide-go[data-tour="' + t.id + '"]')));
      sent.length = 0;
      await test('every tour starts from the sheet, shows every step that is not optional, keeps its card on the screen and sends nothing', async () => {
        const bad = [];
        for (const t of guide.tours) {
          $('guide-key').click();
          await until(() => guide.sheet.matches(':popover-open'));
          guide.sheet.querySelector('[data-tour="' + t.id + '"]').click();
          if (!await comes(() => guide.open() === t)) {
            bad.push(t.id + ' did not start');
            continue;
          }
          if (!visible(document.querySelector(t.area))) bad.push(t.id + ' has no area in sight');
          const { seen, off } = await walk(t);
          for (const s of t.steps) if (!s.optional && !seen.includes(s.id)) bad.push(t.id + '/' + s.id + ' not shown');
          for (const o of off) bad.push(t.id + '/' + o + ' off the screen');
          if (guide.open()) bad.push(t.id + ' did not end with Done');
        }
        // A change of screen is no message to the board, so nothing at all may have gone out
        for (const p of sent) bad.push('sent ' + p);
        if (bad.length) throw new Error(bad.join(', '));
      }, () => !guide.open() && $('guide-card').hidden);
      // After the walk, so that every screen has been built once
      await test('every step of every tour points at a control on the page', () => {
        const bad = [];
        // The Looper and the Arranger have lines only where the looper runs, as with mock_loops.py
        for (const t of guide.tours.filter((t) => state.loops || !['Looper', 'Arranger'].includes(t.group))) {
          for (const s of t.steps) {
            let n = null;
            try { n = document.querySelector(s.target); } catch (e) { /* a selector that is none */ }
            if (!n) bad.push(t.id + '/' + s.id + ' ' + s.target);
          }
          if (!document.querySelector(t.area)) bad.push(t.id + ' ' + t.area);
        }
        if (bad.length) throw new Error(bad.join(', '));
      }, () => guide.tours.length >= 10);
      go('#live');
      await until(() => shown($('live-screen')));
      await test('the mark of an area starts its tour', () => document.querySelector('.guide-go[data-tour="clock"]').click(), () => guide.open()?.id === 'clock');
      await test('the dark lets clicks through to the page', null, () => {
        const r = $('tap').getBoundingClientRect();
        return document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2) === $('tap');
      });
      await test('Escape closes it', () => document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })), () => !guide.open());
      heldKeys.set('guide test', 60);
      await test('a tour of another screen waits while a key is held', async () => {
        $('guide-key').click();
        await until(() => guide.sheet.matches(':popover-open'));
        guide.sheet.querySelector('[data-tour="radio"]').click();
        await wait(300);
      }, () => !guide.open() && shown($('live-screen')));
      heldKeys.delete('guide test');
      if (matchMedia('(pointer: coarse)').matches) {
        await test('a finger can hit the marks and the keys of the guide', null, () => ![...document.querySelectorAll('.guide-go'), $('guide-key')]
          .filter((b) => b.checkVisibility()).some((b) => b.offsetWidth < 40 || b.offsetHeight < 34));
      }
    } finally {
      window.fetch = fetched;
      guide.end();
      go('#live');
    }
  }

  // A skin changes colours and shapes, never where a control is or how large: every control of
  // every screen stands where it does in Default, to half a pixel, and with a finger none that
  // has 44 px gets less. Once more in Default after each skin, so that what moves by itself, such
  // as a clock or a list that fills, is left out
  // A second SID whose firmware cannot list its tunes: it says so once, and is not asked again by itself
  async function oldSid() {
    await server('/__oldsid?1');
    await until(() => card(4));
    const before = await server('/__slow?0');
    await test('an instrument that cannot list its tunes says so', () => within(4, '.tune-name').click(),
      () => /cannot list its tunes\. Play starts/.test(said(within(4, '.unit-tunes'))) && !$$('.tune-list li', card(4)).length);
    await wait(1500);
    const times = await server('/__slow?0') - before;
    await test('and it is asked only once', null, () => times === 1);
    await server('/__oldsid?0');
    await until(() => !card(4));
  }

  async function skinsKeepTheLayout(screens) {
    const controls = () => [...document.querySelectorAll('button, a[href], input, select, textarea, summary, [role="tab"], [role="slider"], [tabindex="0"]')]
      .filter((n) => n.getClientRects().length && n.checkVisibility());
    const shape = () => new Map(controls().map((n) => {
      const r = n.getBoundingClientRect();
      return [n, [r.left, r.top, r.width, r.height]];
    }));
    const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    const coarse = matchMedia('(pointer: coarse)').matches;
    const kept = localStorage.getItem('qsid-skin');
    const was = location.hash;
    const bad = [];
    const named = (n) => n.id || n.getAttribute('aria-label') || n.textContent.trim().slice(0, 20) || n.className || n.tagName;
    try {
      for (const screen of screens) {
        location.hash = '#' + screen;
        await wait(500);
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
            if (!still || still.some((v, i) => Math.abs(v - r[i]) > 0.5)) continue;  // it moves by itself
            const m = now.get(n);
            if (!m) bad.push(id + ' hides ' + named(n) + ' on ' + screen);
            else if (m.some((v, i) => Math.abs(v - r[i]) > 0.5)) bad.push(id + ' moves ' + named(n) + ' on ' + screen + ' to ' + m.map(Math.round));
            else if (coarse && Math.min(r[2], r[3]) >= 44 && Math.min(m[2], m[3]) < 44) bad.push(id + ' makes ' + named(n) + ' smaller than 44 px');
          }
        }
      }
    } finally {
      SKIN.pick(kept || 'default');
      location.hash = was;
      await wait(300);
      if (!kept) localStorage.removeItem('qsid-skin');
    }
    if (bad.length) throw new Error(bad.length + ': ' + bad.slice(0, 12).join('; '));
  }

  async function run() {
    await until(() => state && midi && targets.length);
    if (document.body.dataset.setup) {  // --first-start
      await test('the setup stands alone', null, () => shown($('setup')) && !shown($('live-screen')));
      await test('it speaks of the main board', null, () => /QuantumBand/.test($('setup').textContent) && !/QuantumSID|tune|the player/i.test(said($('setup'))));
      await test('nothing looks for networks by itself', () => wait(2500), () => !state.wifi.scanning && !$('networks').children.length && shown($('wifi-scan')) && /Press Look for networks/.test($('setup').textContent));
      await test('and no light in between', null, () => !shown($('light')));
      await test('a press does, but not while a unit plays', async () => { $('wifi-scan').click(); await wait(300); }, () => /An instrument is playing/.test($('toast').textContent));
      await test('the setup is not wider than the window', null, () => document.documentElement.scrollWidth <= innerWidth);
      await test('it can be left', () => $('setup-leave').click(), () => !document.body.dataset.setup && shown($('live-screen')));
    }
    if (!document.body.dataset.setup) await guideOffer();
    const none = !units().length;
    if (none) {
      await test('an empty band says what to do', null, () => shown($('near-box')) && shown($('near-none')) === !state.band.found.length && /Switch an instrument on/.test($('near-none').textContent) && shown($('found-box')) === !!state.band.found.length && $('unit-next').disabled);
      await test('and the lamp says so', null, () => $('lamp-units').textContent === 'No instruments' && $('plays').textContent === 'Nobody is in the band yet');
    }
    await everywhere();
    await setupsWork();
    await test('the Skin sheet has the key for every instrument', () => $('skin-key').click(), () => $('skins')?.open && shown($('skins-band-use')) && $('skins-band-free').disabled);
    await test('which sets the skin of the band', async () => { document.querySelector('#skins [data-pick="quantum"]').click(); await wait(50); $('skins-band-use').click(); },
      () => state.settings.skin === 13 && /Quantum/.test($('skins-band-now').textContent) && $('skins-band-use').disabled);
    await test('and this page shows its own pick', null, () => document.documentElement.dataset.skin === 'quantum' && !$$('#skins .skin-card')[0].disabled);
    await test('each instrument can keep its own again', () => $('skins-band-free').click(), () => state.settings.skin === 0 && /own page/.test($('skins-band-now').textContent));
    await test('the sheet closes', () => $('skins-close').click(), () => !$('skins').open);
    if (units().some((u) => u.shares !== null)) {  // so that the skins are tried on it too
      await test('the switch for the keyboard of an instrument is on the Live screen', () => go('#live'), () => shown($('units').querySelector('.shares input')));
    }
    const tunesOpen = !!card(1)?.querySelector('.tune-name') && shown(within(1, '.tune-box'));
    if (tunesOpen) {  // the list of tunes and the songs of the one that plays, so that the skins are tried on them too
      await test('the list of tunes is open on the Live screen', () => { go('#live'); within(1, '.tune-name').click(); }, () => shown(within(1, '.tune-songs .key')));
    }
    await test('no skin moves a control or makes it smaller', () => skinsKeepTheLayout(['live', 'loops', 'knobs', 'settings']), () => true);
    if (tunesOpen) await test('and closed again', () => within(1, '.tune-name').click(), () => !shown(within(1, '.unit-tunes')));
    await test('the header names the firmware and its build', null, () => $('fw-tag').textContent === state.system.version + ' ' + state.system.build
      && /^\S+ [0-9a-f]{7}$/.test($('fw-tag').textContent) && $('version').textContent === $('fw-tag').textContent);
    if (!plugged()) {
      await test('no keyboard is said', null, () => $('lamp-midi').textContent === 'No keyboard');
      await test('and an icon says it too', () => mark('run').click(), () => /No keyboard is connected/.test(dialog().textContent));
      closeMapper();
    } else if (none) {
      if (state.band.found.length) await joining();
    } else {
      await clocks();
      await unitsWork();
      await devicesWork();
      await joining();
      if (state.band.units[0].settings) {
        await knobs();
        await settings();
        await swapped();
      }
    }
    if (units().length && plugged()) await guideTours();
    await test('no errors and no blocked requests', null, () => !problems.length);
  }

  run().catch((e) => results.push('FAIL  the test itself: ' + e.message)).then(() => {
    const failed = results.filter((r) => !r.startsWith('ok')).length;
    const pre = document.createElement('pre');
    pre.id = 'test-results';
    pre.textContent = results.concat(problems).join('\n') + '\n' + (results.length - failed) + ' of ' + results.length + ' passed';
    document.body.prepend(pre);
    localStorage.clear();  // the next run starts as a first visit
    fetch('/__done');
  });
})();
