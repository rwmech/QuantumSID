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
  let patience = 1500;
  async function comes(check, ms = patience) {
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
  const pick = (id) => soundRows.get(id).pick.click();
  const shownSounds = () => $$('#sound-list .sound').filter((r) => !r.hidden).map((r) => Number(r.dataset.sound));
  const currentSound = () => Number($('sound-list').querySelector('[aria-current]')?.closest('li').dataset.sound);
  const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
  const numbers = (check) => presets.filter(check).map((p) => p.id);
  const key = (type, code) => document.body.dispatchEvent(new KeyboardEvent(type, { code, bubbles: true }));

  // Messages as the made-up keyboard would send them, "status,data,data;..."
  const keys = async (messages) => {
    const answered = await server('/__midi?' + messages);
    await wait(60);
    return answered;
  };
  const rowOf = (name) => $$('#maps li').find((r) => r.firstChild.textContent === name);
  // The one outside the panel, where the Filter tab has some of them a second time
  const mapped = (target) => $$('[data-map="' + target + '"]').find((b) => !b.closest('#tab-filter'));

  // The header of a tune file with nothing in it, which is all the mock looks at
  function tune(title) {
    const data = new Uint8Array(200);
    data.set([0x50, 0x53, 0x49, 0x44, 0, 2, 0, 124, 0, 0, 16, 0, 16, 3, 0, 2, 0, 1]);
    data.set([...title].map((c) => c.charCodeAt(0)), 22);
    data[119] = 0x24;
    return new File([data], 'new & <i>odd</i>.sid');
  }

  // For --first-start and --wifi-away. Both also have to work with --no-live
  const seen = (id) => $(id).checkVisibility();

  async function runSetup() {
    patience = 6000;  // without a live connection the page asks every 4 seconds
    await test('the first start leads to the Wi-Fi', null, () => location.hash === '#setup' && seen('setup') && /Connect QuantumSID/.test($('setup-title').textContent));
    await test('and to nothing else', null, () => !document.querySelector('nav').checkVisibility() && !document.querySelector('.deck').checkVisibility()
      && !seen('update') && !seen('wifi-forget') && !seen('fallback') && !seen('setup-address'));
    await test('networks come without a click', null, () => $('networks').children.length === 3);
    await test('no word of a lost connection', null, () => !seen('offline'));
    const join = async (password) => {
      $('networks').querySelector('button').click();
      $('join-pass').value = password;
      $('join').requestSubmit();
    };
    await test('a wrong password', () => join('wrong password'), () => document.body.dataset.setup === 'choose'
      && seen('wifi-problem') && /refused the password/.test($('wifi-problem').textContent) && seen('networks'));
    await test('while it joins, the new address is there', () => join('right password'), () => document.body.dataset.setup === 'joining'
      && /quantumsid\.local/.test($('setup-text').textContent) && !seen('networks') && !seen('join'));
    await test('and then in large, as a name and as a number', null, () => document.body.dataset.setup === 'done' && seen('setup-address')
      && $('setup-address').textContent === 'http://quantumsid.local\nhttp://192.168.1.50');
    await test('with a word about the network that goes off', null, () => /goes off in a minute/.test($('setup-more').textContent));
    await test('no guide over the setup', () => wait(3500), () => guide.offer.hidden && !guide.open());
    await test('the player is one click away', () => $('setup-leave').click(), () => seen('play-screen') && seen('toggle') && !seen('setup'));
    await test('no errors and no blocked requests', null, () => !problems.length);
  }
  async function runAway() {
    await test('a Wi-Fi that is away opens the normal page', null, () => state && seen('play-screen') && !seen('setup'));
    await test('and says so', null, () => seen('fallback') && /cannot reach Example network/.test($('fallback').textContent));
    await test('with the way to the settings', () => $('fallback').querySelector('a').click(), () => seen('networks') && seen('wifi-title') && !seen('setup'));
    await test('what somebody else does to the Wi-Fi leaves you where you are', () => {
      history.replaceState(null, '', location.pathname + location.search);
      return act('/api/wifi', { do: 'forget' });
    }, () => !state.wifi.network && !location.hash && !seen('setup'));
    await test('no errors and no blocked requests', null, () => !problems.length);
  }

  // The guided tours of web/guide.js and tours.js -------------------------
  // The first visit offers them once, before anything else changes the page
  async function runGuideOffer() {
    await test('a first visit offers the guide', () => comes(() => !guide.offer.hidden, 6000), () => !guide.offer.hidden);
    // The band's page test answers with No. Here a tour is started from its mark instead
    await test('a tour started from a mark answers the offer too', () => {
      document.querySelector('.guide-go[data-tour="top"]').click();
      guide.end();
    }, () => guide.offer.hidden && localStorage.getItem('quantumsid-guide-offered') === 'took');
    await test('so it does not come again', () => guide.maybeOffer(), () => guide.offer.hidden);
    // The pages of the synth and the bridge have guide.css and no [hidden] rule of their own. In a
    // shadow root only guide.css counts, and a narrow window makes the offer a flex box
    let alone = null;
    await test('an offer that is answered is hidden by guide.css alone, as on the pages of the synth and the bridge', async () => {
      const sheet = new CSSStyleSheet();
      sheet.replaceSync(await (await fetch('/guide.css')).text());
      const host = document.body.appendChild(document.createElement('div'));
      const root = host.attachShadow({ mode: 'open' });
      root.adoptedStyleSheets = [sheet];
      const offer = root.appendChild(document.createElement('div'));
      offer.id = 'guide-offer';
      offer.hidden = true;
      alone = getComputedStyle(offer).display;
      host.remove();
    }, () => alone === 'none');
  }

  async function runGuide() {
    const sent = [];
    const fetched = window.fetch;
    const send = WebSocket.prototype.send;
    window.fetch = (path, options = {}) => {
      if ((options.method || 'GET') !== 'GET') sent.push(String(path));
      return fetched(path, options);
    };
    WebSocket.prototype.send = function (data) {
      sent.push(typeof data === 'string' ? data.slice(0, 40) : 'binary ' + data.byteLength);
      return send.call(this, data);
    };
    const card = guide.card;
    const step = () => card.dataset.step;
    const tourOf = (id) => guide.tours.find((t) => t.id === id);
    const visible = (n) => !!n && (n.getClientRects().length ? n.checkVisibility() : [...n.children].some((c) => c.checkVisibility()));
    const walk = async (tour) => {  // with Next from the start to the end, and what it showed
      const seen = [];
      for (let i = 0; i < 80 && guide.open() === tour; i++) {
        seen.push(step());
        [...card.querySelectorAll('button')].find((b) => /^(Start|Next|Done)$/.test(b.textContent)).click();
        await wait(20);
      }
      return seen;
    };
    try {
      await test('every step of every tour points at a control on the page', () => {
        const bad = [];
        for (const t of guide.tours) {
          for (const s of t.steps) {
            let n = null;
            try { n = document.querySelector(s.target); } catch (e) { /* a selector that is none */ }
            if (!n) bad.push(t.id + '/' + s.id + ' ' + s.target);
          }
          if (!document.querySelector(t.area)) bad.push(t.id + ' ' + t.area);
        }
        if (bad.length) throw new Error(bad.join(', '));
      }, () => guide.tours.length > 10);
      await test('every area has its mark', null, () => guide.tours.every((t) => document.querySelector('.guide-go[data-tour="' + t.id + '"]')));
      await test('every tour starts from the sheet, on its screen, and shows every step that is not optional', async () => {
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
          const seen = await walk(t);
          for (const s of t.steps) if (!s.optional && !seen.includes(s.id)) bad.push(t.id + '/' + s.id + ' not shown');
          if (guide.open()) bad.push(t.id + ' did not end with Done');
        }
        if (bad.length) throw new Error(bad.join(', '));
      }, () => !guide.open() && $('guide-spot').hidden && $('guide-card').hidden);
      location.hash = '#play';
      await until(() => !$('play-screen').hidden);
      await test('the mark of an area starts its tour', () => document.querySelector('.guide-go[data-tour="tunes"]').click(),
        () => guide.open()?.id === 'tunes' && step() === 'tunes');
      await test('the arrow to the right goes on', () => card.querySelector('button.strong').dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowRight', bubbles: true })),
        () => step() === tourOf('tunes').steps[0].id);
      await test('and the light is on its control', null, () => {
        const r = document.querySelector(tourOf('tunes').steps[0].target).getBoundingClientRect();
        const spot = $('guide-spot').getBoundingClientRect();
        return spot.left <= r.left && spot.right >= r.right && spot.top <= r.top && spot.bottom >= r.bottom;
      });
      await test('the arrow to the left goes back', () => document.dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowLeft', bubbles: true })), () => step() === 'tunes');
      await test('but not while a field has it', async () => {
        $('search').focus();
        $('search').dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowRight', bubbles: true }));
      }, () => step() === 'tunes');
      await test('nor in the menu of the kinds of sound', async () => {
        $('kind-list').querySelector('button').dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowRight', bubbles: true }));
      }, () => step() === 'tunes');
      await test('the dark lets clicks through to the page', null, () => {
        const r = $('add').getBoundingClientRect();
        return document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2) === $('add');
      });
      await test('Escape closes it', () => document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })), () => !guide.open() && $('guide-card').hidden);

      // Never over a held key or a demo
      location.hash = '#sounds';
      await until(() => !$('sounds-screen').hidden && !$('keys').hidden);
      press('test', 60);
      await test('a held key stays held through a whole tour', async () => {
        guide.start(tourOf('panel'));
        await walk(guide.open());
        guide.start(tourOf('editor'));
        await walk(guide.open());
      }, () => heldKeys.get('test')?.note === 60 && keyOf.get(60).classList.contains('down'));
      await test('a tour of another screen waits while a key is held', async () => {
        $('guide-key').click();
        await until(() => guide.sheet.matches(':popover-open'));
        guide.sheet.querySelector('[data-tour="tunes"]').click();
        await wait(300);
      }, () => !guide.open() && !$('sounds-screen').hidden && heldKeys.has('test'));
      release('test');
      const demo = $$('#sound-list .sound').find((r) => !r.hidden).querySelector('.demo');
      demo.click();
      await until(() => state.sound.demo >= 0);
      const playing = state.sound.demo;
      await test('a demo plays on through a whole tour', async () => {
        guide.start(tourOf('voices'));
        await walk(guide.open());
        guide.start(tourOf('panel'));
        await walk(guide.open());
      }, () => state.sound.demo === playing);
      demo.click();
      await until(() => state.sound.demo < 0);
      await test('the tours send nothing to the board, on every screen', async () => {
        const bad = [];
        for (const t of guide.tours) {
          // A change of screen tells the board, so the tour starts on its own screen
          if (!visible(document.querySelector(t.area)) && t.go) {
            location.hash = t.go;
            await until(() => visible(document.querySelector(t.area)));
            await wait(300);
          }
          sent.length = 0;
          guide.start(t);
          await walk(t);
          if (sent.length) bad.push(t.id + ': ' + sent.join(', '));
        }
        if (bad.length) throw new Error(bad.join('; '));
      }, () => true);
      await test('a tour puts back what it opened, with what the page stores of it', async () => {
        location.hash = '#sounds';
        await until(() => !$('sounds-screen').hidden);
        const bad = [];
        for (const closed of [true, false]) {
          // Once with the panel folded and a tab of its own, once open
          if (($('browse').getAttribute('aria-expanded') === 'true') === closed) $('browse').click();
          $('tab-key-knobs').click();
          await wait(100);
          const kept = () => JSON.stringify(Object.entries(localStorage).filter(([k]) => k !== 'quantumsid-guide-offered').sort());
          const before = [kept(), $('browse').getAttribute('aria-expanded'), $('tab-key-knobs').getAttribute('aria-selected'), $('chip').open];
          for (const t of guide.tours.filter((t) => t.go === '#sounds' || t.id === 'chip')) {
            if (!visible(document.querySelector(t.area)) && t.go) {
              location.hash = t.go;
              await until(() => visible(document.querySelector(t.area)));
            }
            guide.start(t);
            await walk(t);
            location.hash = '#sounds';
            await until(() => !$('sounds-screen').hidden);
            const after = [kept(), $('browse').getAttribute('aria-expanded'), $('tab-key-knobs').getAttribute('aria-selected'), $('chip').open];
            if (!same(before, after)) bad.push(t.id + (closed ? ' (folded)' : '') + ': ' + JSON.stringify(after.slice(1)) + ' not ' + JSON.stringify(before.slice(1)));
          }
        }
        if (bad.length) throw new Error(bad.join('; '));
      }, () => true);
      await test('one frame loop for the card, however many steps and tours', async () => {
        location.hash = '#play';
        await until(() => !$('play-screen').hidden);
        const real = window.requestAnimationFrame;
        let ours = 0;
        window.requestAnimationFrame = (f) => {
          if (f.name === 'follow' || f.name === 'place') ours++;
          return real.call(window, f);
        };
        try {
          const here = guide.tours.filter((t) => visible(document.querySelector(t.area)) && t.steps.length > 2);
          for (let i = 0; i < 10; i++) {
            guide.start(here[i % here.length]);
            for (let k = 0; k < 3; k++) card.querySelector('button.strong').click();
            await wait(30);
            if (i < 9) guide.end();
          }
          let frames = 0;
          await new Promise((done) => real.call(window, function count() {
            if (++frames === 1) ours = 0;
            if (frames < 31) real.call(window, count);
            else done();
          }));
          const during = ours;
          guide.end();
          ours = 0;
          await wait(400);
          if (during > 32 || ours > 1) throw new Error(during + ' frames asked for in 30, and ' + ours + ' after the end');
        } finally {
          window.requestAnimationFrame = real;
        }
      }, () => true);
      if (matchMedia('(pointer: coarse)').matches) {
        await test('a finger can hit the marks and the keys of the guide', async () => {
          guide.start(tourOf('keys'), 0);
          await wait(50);
        }, () => {
          const small = [...$$('.guide-go:not(.sample)'), $('guide-key'), ...card.querySelectorAll('button')]
            .filter((b) => b.checkVisibility()).filter((b) => Math.min(b.offsetWidth, b.offsetHeight) < 26 || Math.max(b.offsetWidth, b.offsetHeight) < 40);
          guide.end();
          return !small.length;
        });
      }
      await test('the card stays on the screen at every step', async () => {
        const off = [];
        for (const t of guide.tours) {
          if (!visible(document.querySelector(t.area))) continue;
          guide.start(t);
          for (let i = 0; i < 80 && guide.open() === t; i++) {
            await wait(40);
            const c = card.getBoundingClientRect();
            if (c.left < 0 || c.top < 0 || c.right > innerWidth || c.bottom > innerHeight) off.push(step());
            card.querySelector('button.strong').click();
          }
        }
        if (off.length) throw new Error(off.join(', '));
      }, () => true);
    } finally {
      window.fetch = fetched;
      WebSocket.prototype.send = send;
      guide.end();
    }
  }

  // A skin changes colours and shapes, never where a control is or how large: every control of
  // every screen stands where it does in Default, to half a pixel, and with a finger none that
  // has 44 px gets less. Once more in Default after each skin, so that what moves by itself, such
  // as a clock or a list that fills, is left out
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
    await comes(() => state, 9000);
    if (state.wifi.hotspot) return state.wifi.network ? runAway() : runSetup();
    await runGuideOffer();
    await test('page fills', null, () => rows().length === 16 && presets.length > 100 && midi?.maps.length === 10 && controls.size > 60 && registers);
    await test('play a tune', () => rows()[0].querySelector('.tune').click(), () => state.player.id === 1 && $('deck-title').textContent === 'Harbour Lights');
    await test('pause', () => $('toggle').click(), () => state.player.state === 'paused');
    await test('resume', () => $('toggle').click(), () => state.player.state === 'playing');
    await test('next', () => $('next').click(), () => state.player.id === 2);
    await test('previous', () => $('prev').click(), () => state.player.id === 1);
    await test('another song of the tune', () => set($('song'), '3'), () => state.player.song === 3);
    await test('stop', () => $('stop').click(), () => state.player.state === 'stopped');
    await test('mute voice 2', () => lanes[1].mute.click(), () => state.settings.mute === 2 && lanes[1].mute.getAttribute('aria-pressed') === 'true');
    await test('another song has all its voices', () => $('next').click(), () => state.player.id === 2 && state.settings.mute === 0);
    await test('and the first one is as it was left', () => $('prev').click(), () => state.player.id === 1 && state.player.song === 1 && state.settings.mute === 0);
    await test('a voice that is off comes back with its song', () => act('/api/player', { do: 'song', song: 3 }), () => state.settings.mute === 2
      && lanes[1].mute.getAttribute('aria-pressed') === 'true');
    await test('stop again', () => $('stop').click(), () => state.player.state === 'stopped');
    await test('silent', () => $('silent').click(), () => state.settings.silent === 1 && $('silent').getAttribute('aria-pressed') === 'true'
      && $('silent').querySelector('use').getAttribute('href') === '#i-mute' && state.settings.volume > 0);
    await test('and heard again', () => $('silent').click(), () => state.settings.silent === 0 && $('silent').getAttribute('aria-pressed') === 'false');
    await test('volume', () => set($('volume'), '77', 'input'), () => state.settings.volume === 77);
    await test('chip model', () => set(document.querySelector('input[name="chip"][value="2"]'), true), () => state.settings.chip === 2);
    await test('the light on the board', () => set($('f-light'), '60', 'input'), () => state.settings.light === 60);
    await test('song length', () => set($('songlength'), '2:30'), () => state.settings.songlength === 150);
    await test('song length refuses nonsense', () => set($('songlength'), 'abc'), () => $('songlength').value === '2:30');
    await test('shuffle', () => $('shuffle').click(), () => $('shuffle').getAttribute('aria-pressed') === 'true');
    await test('repeat one', () => $('repeat').click(), () => state.settings.repeat === 2 && !$('repeat-one').hidden);

    // How long the tunes are
    const lengthOf = (id) => rows().find((r) => Number(r.dataset.id) === id)?.querySelector('.c-length').textContent;
    const deckSays = (re) => re.test($('deck-time').textContent);
    const playRow = (id) => rows().find((r) => Number(r.dataset.id) === id).querySelector('.tune').click();
    await test('a length for each tune in the list, and none made up', null, () => lengthOf(5) === 'about 3:23' && lengthOf(4) === 'unknown' && lengthOf(10) === '...' && lengthOf(9) === '2:30'
      && lengthOf(14) === '0:41' && rows().every((r) => /^((about )?\d+:\d\d|unknown|\.\.\.)$/.test(lengthOf(Number(r.dataset.id)))));
    const cut = () => $$('#tunes th, #tunes td.num').filter((c) => c.scrollWidth > c.clientWidth).map((c) => c.textContent);
    await test('every column has the room it needs', () => { if (cut().length) throw new Error(cut().join(', ')); }, () => true);
    await test('the bar has room for a rough length, for what stands in for one and for the name', async () => {
      for (const [id, says] of [[10, /work/], [4, /unknown$/], [5, /about 3:23$/]]) {
        playRow(id);
        await until(() => state.player.id === id && deckSays(says));
        const [track, time, title] = [document.querySelector('.track').clientWidth, $('deck-time').scrollWidth, $('deck-title').offsetWidth];
        if (time > track || title < 80) throw new Error([id, track, time, title].join(' '));
      }
    }, () => true);
    await test('the bar shows elapsed and length', () => playRow(14), () => state.player.id === 14 && deckSays(/^0:0\d \/ 0:41$/) && $('deck-time').checkVisibility());
    await test('a rough one says about', () => playRow(5), () => deckSays(/^0:0\d \/ about 3:23$/));
    await test('also when nothing goes on', () => set(document.querySelector('[data-setting="autonext"]'), false), () => !state.settings.autonext && deckSays(/^0:0\d \/ about 3:23$/));
    await test('an unknown one says so and shows no bar', () => playRow(4), () => deckSays(/^(0:0\d, )?length unknown$/) && $('progress').offsetWidth === 0);
    set(document.querySelector('[data-setting="autonext"]'), true);
    await test('nor with the time for unknown ones', null, () => state.settings.autonext && deckSays(/^(0:0\d, )?length unknown$/) && $('progress').offsetWidth === 0);
    await test('one that is being worked out', () => playRow(10), () => deckSays(/^(0:0\d, working out the length|working it out)$/) && $('progress').offsetWidth === 0);
    await test('its length arrives while it plays', () => server('/__lengths'), () => deckSays(/^0:0\d \/ 1:23$/) && lengthOf(10) === '1:23');
    await test('the demo has no length', () => player('demo'), () => state.player.demo && $('deck-time').textContent === '');
    const typeIt = async (song, value) => {
      document.querySelector('[data-pick="length"]').click();
      await until(() => $('ask').open);
      set($('ask-choice'), String(song));
      await answer(value);
      await until(() => !$('ask').open);
    };
    const songs = async (id) => (await server('/api/lengths?id=' + id)).songs;
    const before13 = lengthOf(13);
    await test('type the length of one song of 63', async () => {
      set(rows()[12].querySelector('input'), true);
      await typeIt(40, '4:37');
      await wait(100);
      const all = await songs(13);
      if (all.length !== 63 || all[39][0] !== 'typed' || all[39][1] !== 277000 || all[0][0] !== 'known') throw new Error(JSON.stringify(all[39]));
    }, () => lengthOf(13) === before13);
    await test('type it for the first song', () => typeIt(1, '10:05'), () => lengthOf(13) === '10:05');
    await test('what was typed is there again, and what was worked out in grey', () => document.querySelector('[data-pick="length"]').click(),
      () => $('ask').open && $('ask-input').value === '10:05' && $('ask-input').placeholder === before13 && $('ask-choice').options.length === 63);
    await test('nonsense is refused', async () => {
      $('ask').close('no');
      await wait(100);  // the page hears of it a little later
      await typeIt(1, '61:00');
    }, () => /0:01 to 60:00/.test($('toast').textContent) && lengthOf(13) === '10:05');
    await test('left empty, the worked out one is back', () => typeIt(1, ''), () => lengthOf(13) === before13);
    await test('a song that ran out of time says so, and one at which the board crashed', () => document.querySelector('[data-pick="length"]').click(),
      () => $('ask').open && $('ask-choice').options[62].textContent === 'Song 63, ran out of time' && $('ask-choice').options[61].textContent === 'Song 62, the board crashed at it');
    $('ask').close('no');
    await wait(100);
    await test('both get another try', async () => {
      await typeIt(63, '');
      await wait(100);
      await typeIt(62, '');
      await wait(100);
      if ((await songs(13)).slice(61).some((s) => s[2] !== 'wait')) throw new Error('not both');
    }, () => true);
    server('/__lengths');
    await test('only for one tune at a time', () => set(rows()[11].querySelector('input'), true), () => !document.querySelector('[data-pick="length"]').checkVisibility() && picked.size === 2);
    document.querySelector('[data-pick="clear"]').click();
    playRow(1);
    await until(() => state.player.id === 1 && state.player.state === 'playing');
    player('stop');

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
    await test('sort by length, unknown ones last', () => set($('sort'), 'length'), () => tunes[0].id === 14 && tunes.at(-1).id === 4
      && tunes.every((t, i) => !i || (lengths.get(tunes[i - 1].id)[0] || 1e9) <= (lengths.get(t.id)[0] || 1e9)));
    const nasty = '<img src=x onerror=1> \u00e9';
    await test('upload, title shown as plain text', () => upload([tune(nasty)]), () => tunes.length === 16
      && rows().some((r) => r.querySelector('.tune').textContent === nasty) && !document.querySelector('#tunes img'));
    await test('a new tune waits for its length', null, () => lengthOf(tunes.at(-1).id) === '...');
    await test('and gets it', () => server('/__lengths'), () => lengthOf(tunes.at(-1).id) === '1:23');
    await test('upload refuses another file', () => upload([new File(['hello'], 'notes.txt')]), () => /notes.txt: This is not a SID tune/.test($('uploads').textContent));

    location.hash = '#sounds';
    await test('sounds screen', null, () => !$('sounds-screen').hidden && !$('keys').hidden && keyOf.size > 10);
    // The list of sounds may change, so no kind is named here
    const kind = presets.find((p) => p.group !== presets[0].group).group;
    const shows = (open) => listOpen() === open && $('browse-box').checkVisibility() === open && $('browse').getAttribute('aria-expanded') === String(open)
      && $('browse-does').textContent === (open ? 'Close the panel' : 'Open the panel');
    await test('the panel is there where it has room', null, () => shows(innerWidth > 1080));
    if (innerWidth <= 1080) await test('and one press away where not', () => $('browse').click(), () => shows(true));
    const tag = (name) => $$('#kind-list button').find((b) => b.dataset.kind === name);
    await test('every sound is in the list, with its notes and what it is like', null, () => same(shownSounds(), numbers(() => true))
      && presets.every((p) => {
        const { pick, row } = soundRows.get(p.id);
        const words = $(pick.getAttribute('aria-describedby')).textContent;
        return pick.firstChild.textContent === p.name && row.querySelector('.notes').textContent === (p.mode ? '1 note' : '3 notes')
          && words.startsWith(p.group + '. ' + (p.mode ? 'With ' + (p.mode + 1) + ' voices. ' : '')) && (p.saved || /\. Best (from [A-G]#?\d to [A-G]#?\d|around middle C)\.$/.test(words));
      }));
    const finger = matchMedia('(pointer: coarse)').matches;
    const high = (node) => node.getBoundingClientRect().height;
    await test('one line for each sound, however long its name', null, () => {
      const { pick, demo } = soundRows.get(presets[1].id);
      const name = pick.firstChild;
      const was = name.textContent;
      name.textContent = 'A very long name '.repeat(9);
      const cut = name.scrollWidth > name.clientWidth && demo.getBoundingClientRect().right <= $('sound-list').getBoundingClientRect().right;
      const all = [...soundRows.values()].map((r) => high(r.row));
      name.textContent = was;
      return cut && all.every((h) => h === all[0] && h >= (finger ? 40 : 28) && h <= (finger ? 44 : 30));
    });
    await test('two rows above the list, and no more', null, () => $('sound-list').getBoundingClientRect().top - $('panel-tabs').getBoundingClientRect().bottom <= (finger ? 104 : 80));
    if (!finger && innerWidth > 1080 && innerHeight >= 950) {
      await test('so many are in sight at once', null, () => $$('#sound-list .sound')
        .filter((r) => r.getBoundingClientRect().bottom <= Math.min($('sound-list').getBoundingClientRect().bottom, floorOf())).length >= 15);
    }
    await test('the key that closes the panel is in the row of tabs', null, () => {
      const at = $('browse').getBoundingClientRect();
      const tabs = $$('#panel-tabs button').map((b) => b.getBoundingClientRect());
      return at.width <= 44 && tabs.every((t) => Math.abs(t.top - at.top) < 2 && t.left >= at.right - 1) && /\(B\)/.test($('browse').title)
        && $('browse').contains(document.elementFromPoint(at.left + at.width / 2, at.top + at.height / 2));
    });
    const heads = () => $$('.kind-head').filter((h) => !h.hidden).map((h) => h.textContent);
    await test('under a heading for each kind, the own sounds first', null, () => same(heads(), presetGroups()) && heads()[0] === 'Your sounds');
    await test('the kinds start with the own sounds', null, () => presets.some((p) => p.saved) && $('kind-list').children[1].dataset.kind === 'Your sounds');
    const before = JSON.stringify(sound.parts);
    await test('a filter for the kind', () => tag(kind).click(), () => same(heads(), [kind]) && same(shownSounds(), numbers((p) => p.group === kind)) && tag(kind).getAttribute('aria-pressed') === 'true');
    await test('and one for chords', () => set($('find-notes').querySelector('[value="chords"]'), true),
      () => same(shownSounds(), numbers((p) => p.group === kind && !p.mode)));
    await test('it can be seen that a filter is on', null, () => $('kind-now').textContent === kind && $('kind-key').matches('.lit') && $('find-all').checkVisibility());
    const menu = $('kind-list');
    const listTop = () => $('sound-list').getBoundingClientRect().top;
    await test('the kinds open over the list, at the one chosen', async () => {
      const top = listTop();
      if (menu.checkVisibility()) throw new Error('open already');
      $('kind-key').click();
      await until(() => document.activeElement === tag(kind));
      const r = menu.getBoundingClientRect();
      if (listTop() !== top || r.bottom <= top) throw new Error('not over the list');
      if (r.left < 0 || r.right > innerWidth || r.bottom > innerHeight) throw new Error('off the screen');
    }, () => menu.checkVisibility());
    const inMenu = (name) => document.activeElement.dispatchEvent(new KeyboardEvent('keydown', { key: name, bubbles: true, cancelable: true }));
    await test('arrow keys in there', () => ['Home', 'ArrowDown', 'ArrowDown', 'ArrowUp'].forEach(inMenu), () => document.activeElement === menu.children[1]);
    menu.togglePopover(false);
    $('kind-key').focus();
    $('kind-key').click();
    await until(() => document.activeElement === tag(kind));
    inMenu('Home');
    inMenu('ArrowDown');
    await test('a choice closes it, back on its key', () => document.activeElement.click(), () => !menu.checkVisibility()
      && document.activeElement === $('kind-key') && $('kind-now').textContent === 'Your sounds');
    await test('folding closes it too', async () => {
      $('kind-key').click();
      await until(() => menu.checkVisibility());
      openBrowser(false);
      openBrowser(true);
      await wait(50);
    }, () => !menu.checkVisibility());
    await test('one press shows all again', () => $('find-all').click(), () => shownSounds().length === presets.length && !$('find-all').checkVisibility()
      && $('kind-now').textContent === 'All kinds' && !$('kind-key').matches('.lit') && $('find-notes').querySelector('input').checked);
    await test('one note', () => {
      tag('').click();
      set($('find-notes').querySelector('[value="one"]'), true);
    }, () => same(shownSounds(), numbers((p) => p.mode)) && shownSounds().length > 20);
    await test('search, words in any order', () => {
      set($('find-notes').querySelector('[value="all"]'), true);
      set($('find'), 'synths PAD', 'input');
    }, () => same(shownSounds(), numbers((p) => /pad/i.test(p.name) && /synths/i.test(p.group))) && shownSounds().length > 1
      && $('find-count').textContent === shownSounds().length + ' of ' + presets.length + ' sounds');
    await test('looking through the list loads nothing', null, () => JSON.stringify(sound.parts) === before);
    const left = shownSounds();
    const last = left[left.length - 1];
    await test('next goes through what the search left', async () => {
      for (const id of left) {
        $('preset-next').click();
        await until(() => sound.parts[0].preset === id && currentSound() === id);
      }
    }, () => sound.parts[0].preset === last);
    await test('and round, and back', async () => {
      $('preset-next').click();
      await until(() => sound.parts[0].preset === left[0]);
      $('preset-prev').click();
    }, () => sound.parts[0].preset === last && currentSound() === last);
    const typedIn = (name) => document.activeElement.dispatchEvent(new KeyboardEvent('keydown', { key: name, bubbles: true, cancelable: true }));
    await test('arrow keys from the search into the list', () => {
      $('find').focus();
      typedIn('ArrowDown');
      typedIn('ArrowDown');
    }, () => document.activeElement === soundRows.get(left[1]).pick && $$('#sound-list [tabindex="0"]').length === 3);
    await test('right to its icon', () => typedIn('ArrowRight'), () => document.activeElement === soundRows.get(left[1]).mark);
    await test('and to the demo key and up again', () => {
      typedIn('ArrowRight');
      typedIn('ArrowUp');
    }, () => document.activeElement === soundRows.get(left[0]).demo);
    await test('nothing found says so', () => set($('find'), 'zzz', 'input'), () => !$('find-none').hidden && !shownSounds().length);
    await test('next stays where it is then', async () => {
      $('preset-next').click();
      await wait(150);
    }, () => sound.parts[0].preset === last);
    await test('show all again', () => $('find-clear').click(), () => shownSounds().length === presets.length && !$('find').value && $('find-none').hidden);
    await test('choose a sound', () => pick(0), () => sound.parts[0].preset === 0 && $('f-osc1_pulse_width').value === String(sound.parts[0].values.osc1_pulse_width)
      && currentSound() === 0 && $('sound-name').textContent === presetOf(0).name);
    await test('oscillators 2 and 3 marked as not heard', null, () => $$('.group.off').length === 2);
    await test('next sound', () => $('preset-next').click(), () => sound.parts[0].preset === 1);

    await test('search finds what a sound is like', () => set($('find'), 'suspense', 'input'), () => same(shownSounds().map((id) => presetOf(id).name), ['Tremolo Strings']));
    set($('find'), '', 'input');
    await test('what the loaded one is like', null, () => $('sound-about').textContent === SOUND_HELP[presetOf(1).name][0] + ' Best from C2 to C7.');

    // The card with what a sound is like
    const card = $('sound-card');
    const over = (id, kind = 'mouse') => soundRows.get(id).pick.dispatchEvent(new PointerEvent('pointerover', { bubbles: true, pointerType: kind }));
    const leave = () => $('sound-list').dispatchEvent(new PointerEvent('pointerleave', { pointerType: 'mouse' }));
    const about = (id) => !card.hidden && card.firstChild.textContent === presetOf(id).name && card.textContent.includes(SOUND_HELP[presetOf(id).name][0]);
    const [one, two] = numbers((p) => !p.saved);
    document.activeElement.blur();
    $('sound-list').scrollTop = 0;
    await wait(100);
    await test('the mouse on a row brings its card, after a moment', () => {
      over(one);
      if (!card.hidden) throw new Error('at once');
    }, () => about(one));
    await test('beside the panel, on the screen, and out of the way of clicks', null, () => {
      const c = card.getBoundingClientRect();
      const words = document.createRange();
      words.selectNodeContents(soundRows.get(one).pick.firstChild);
      const free = (innerWidth > 1080 ? $('browse-box') : words).getBoundingClientRect().right;
      return c.left >= free && c.right <= innerWidth && c.top >= 0 && c.bottom <= floorOf()
        && !card.contains(document.elementFromPoint(c.left + c.width / 2, c.top + c.height / 2));
    });
    await test('the next row has its own', () => over(two), () => about(two));
    await test('gone at once on leaving', () => {
      leave();
      if (!card.hidden) throw new Error('still there');
    }, () => card.hidden);
    const drawn = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));  // scrolling is told with the next picture
    const gone = async (how) => {
      over(one);
      await until(() => about(one));
      how();
      await drawn();
      await wait(400);
      const left = card.hidden;
      leave();
      if (!left) throw new Error('still there after ' + how);
    };
    await test('with Escape', () => gone(() => document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }))), () => true);
    await test('with scrolling', () => gone(() => { $('sound-list').scrollTop = 60; }), () => true);
    await test('with folding, with a filter and with another tab', async () => {
      await gone(() => { openBrowser(false); openBrowser(true); });
      $('sound-list').scrollTop = 0;  // or going back to the top would hide it
      await drawn();
      await gone(() => { set($('find'), 'a', 'input'); set($('find'), '', 'input'); });
      await gone(() => { showTab('filter'); showTab('sounds'); });
    }, () => true);
    await test('a finger gets none', async () => {
      over(one, 'touch');
      await wait(400);
    }, () => card.hidden);
    const lowest = () => shownSounds().filter((id) => soundRows.get(id).row.getBoundingClientRect().bottom <= Math.min($('sound-list').getBoundingClientRect().bottom, floorOf())).pop();
    await test('at the lower end it stays above the keys', () => over(lowest()), () => !card.hidden && card.getBoundingClientRect().bottom <= floorOf());
    leave();
    await test('the keyboard brings it too, also where the list scrolls along', async () => {
      $('find').focus();
      typedIn('ArrowDown');
      await until(() => !card.hidden && card.firstChild.textContent === presetOf(shownSounds()[0]).name);
      typedIn('End');
      await wait(400);
    }, () => !card.hidden && card.firstChild.textContent === presetOf(shownSounds().pop()).name);
    await test('until it goes elsewhere', () => $('find').focus(), () => card.hidden);
    $('sound-list').scrollTop = 0;

    // Help
    const help = $('help');
    const infos = (root) => $$('.info', root).filter((b) => b.offsetParent);
    const infoOf = (key) => {
      const b = infos($('sounds-screen')).find((i) => i.dataset.help === key);
      const at = b.getBoundingClientRect();
      if (at.top < 60 || at.bottom > innerHeight - 260) b.scrollIntoView({ block: 'center' });
      return b;
    };
    const reads = (key) => !help.hidden && help.textContent.includes(HELP[key][1]) && $('help-said').textContent.startsWith(HELP[key][1]);
    const point = (node, type, kind = 'mouse') => node.dispatchEvent(new PointerEvent(type, { bubbles: true, pointerType: kind }));
    await test('every setting has help, or is on the short list', null, () => fields.filter((f) => f.control !== 'text')
      .every((f) => HELP[helpKey(f.key)] || PLAIN[helpKey(f.key)] === '' || HELP[PLAIN[helpKey(f.key)]]) && !helpOf('osc1_new_thing') && PLAIN.new_thing === undefined);
    await test('every i has a text and a name', null, () => $$('.info').length > 30 && $$('.info').every((b) => HELP[b.dataset.help] && b.getAttribute('aria-label') === 'Help: ' + HELP[b.dataset.help][0]));
    await test('pointing at an i shows it', () => point(infoOf('cutoff'), 'pointerover'), () => !help.hidden && help.textContent.includes(HELP.cutoff[1]) && !$('help-said').textContent && infoOf('cutoff').matches('.shows[aria-expanded=false]'));
    await test('and leaving hides it', () => point(document.body, 'pointerover'), () => help.hidden && !$('help-said').textContent && !infoOf('cutoff').matches('.shows'));
    await test('a finger does not point', async () => {
      point(infoOf('cutoff'), 'pointerover', 'touch');
      await wait(300);
    }, () => help.hidden);
    await test('a tap keeps it open', async () => {
      infoOf('cutoff').click();
      point(document.body, 'pointerover');
      await wait(350);
    }, () => reads('cutoff'));
    await test('moving what it explains does not close it', () => {
      point($('f-cutoff'), 'pointerdown');
      point(keyOf.values().next().value, 'pointerdown');
    }, () => reads('cutoff'));
    dispatchEvent(new PointerEvent('pointerup', { bubbles: true }));
    releaseAll();
    await test('another one takes its place', () => infoOf('resonance').click(), () => reads('resonance') && $$('.info[aria-expanded="true"]').length === 1);
    await test('a tap elsewhere closes it', () => point($('sounds-title'), 'pointerdown'), () => help.hidden);
    await test('Escape closes it', async () => {
      infoOf('setups').click();
      await until(() => reads('setups'));
      infoOf('setups').dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }));
    }, () => help.hidden);
    await test('a second press too', async () => {
      infoOf('save').click();
      await until(() => reads('save'));
      infoOf('save').click();
    }, () => help.hidden);
    $('chip').open = true;  // folded on a small screen
    let off = [];
    await test('never off the screen, never over what it explains', async () => {
      for (const screen of ['play', 'midi', 'sounds']) {
        location.hash = '#' + screen;
        await until(() => !$(screen + '-screen').hidden);
        for (const b of infos($(screen + '-screen'))) {
          b.scrollIntoView({ block: 'center' });
          b.click();
          await wait(30);
          const h = help.getBoundingClientRect();
          const c = (b.closest('.field, .named') || b).getBoundingClientRect();
          const over = h.left < c.right && h.right > c.left && h.top < c.bottom && h.bottom > c.top;
          if (help.hidden || over || h.left < 0 || h.top < 0 || h.right > innerWidth || h.bottom > innerHeight) off.push([screen, b.dataset.help, help.hidden ? 'hidden' : over ? 'over' : 'off', ...[h.left, h.top, h.right, h.bottom, b.getBoundingClientRect().top].map(Math.round)].join(' '));
        }
      }
      hideHelp();
      scrollTo(0, 0);
      if (off.length) throw new Error(off.join(', '));
    }, () => help.hidden);

    // Ends of the words themselves, the boxes around them may be wider
    const words = (node) => {
      const range = node.ownerDocument.createRange();
      range.selectNodeContents(node);
      return range.getBoundingClientRect();
    };
    await test('no name in the editor breaks into two lines', () => {
      const broken = $$('#editor label').filter((l) => l.getClientRects().length && words(l).height > 1.6 * parseFloat(getComputedStyle(l).lineHeight));
      if (broken.length) throw new Error(broken.map((l) => l.textContent).join(', '));
    }, () => true);
    off = [];
    const crowded = (page) => {
      const bad = [];
      for (const box of page.querySelectorAll('#editor .half')) {
        const out = box.querySelector('output');
        const was = out.textContent;
        out.textContent = /attack|decay|release/.test(out.htmlFor) ? '750 ms' : box.querySelector('input').min;
        const name = box.querySelector('.named') || box.querySelector('label');
        const clear = words(out).left - Math.max(words(name).right, ...$$('.info', box).map((i) => i.getBoundingClientRect().right));
        const below = words(out).top >= words(name).bottom - 4;
        out.textContent = was;
        if (clear < 4 && !below) bad.push(out.htmlFor + ' ' + Math.round(clear));
      }
      return bad;
    };
    await test('a long value has room beside its name', () => {
      off = crowded(document);
      if (off.length) throw new Error(off.join(', '));
    }, () => true);
    await act('/api/sound', { do: 'setup', mode: 'channels' });
    await test('the three parts keep apart on the live scopes', () => until(() => sound.setup.mode === 'channels'), () => soundLanes.every((lane) => {
      const box = lane.box.getBoundingClientRect();
      const mute = lane.mute.getBoundingClientRect();
      return mute.right <= box.right + 1 && words(lane.note).right <= (mute.width ? mute.left + 4 : box.right + 1);
    }));
    await act('/api/sound', { do: 'setup', mode: 'single' });
    await until(() => sound.setup.mode === 'single');

    const each = (n) => $('f-mode').querySelectorAll('input')[n - 1];
    const says = (words) => $('poly-notes').textContent === words;
    await test('how many notes, in words', null, () => !sound.parts[0].values.mode && says('You can play 3 notes at once'));
    await test('three voices in each note', () => set(each(3), true), () => sound.parts[0].values.mode === 2 && says('You can play 1 note at a time')
      && /all 3 voices/.test($('poly-why').textContent) && !$$('.group.off').length);
    await test('back to one', () => set(each(1), true), () => says('You can play 3 notes at once'));
    await test('fewer voices, fewer notes', () => set($('setup-voices').querySelector('[value="2"]'), true), () => sound.setup.voices === 2
      && says('You can play 2 notes at once'));
    await act('/api/sound', { do: 'setup', voices: 3 });
    await test('every built-in sound is in the list once, with a name that fits', null, () => {
      const built = presets.filter((p) => !p.saved);
      return new Set(built.map((p) => p.name)).size === built.length && built.every((p, i) => p.id === i && p.name.length < 16)
        && $('kind-list').children.length === presetGroups().length + 1;
    });
    await test('how hard a key is pressed', async () => {
      set($('f-velocity_loudness'), '40', 'input');
      set($('f-velocity_brightness'), '25', 'input');
      await wait(200);
    }, () => sound.parts[0].values.velocity_loudness === 40 && sound.parts[0].values.velocity_brightness === 25
      && $('f-velocity_loudness').closest('section').getAttribute('aria-label') === 'Playing hard or soft');
    let there = null;
    await test('a fader reaches the board', async () => {
      set($('f-cutoff'), '1500', 'input');
      await wait(200);
      there = await server('/api/sound');
    }, () => there.parts[0].values.cutoff === 1500 && !$('p-save').disabled);
    await test('another sound asks about unsaved changes', async () => {
      pick(40);
      await until(() => $('ask').open);
      $('ask').querySelector('[value=no]').click();
    }, () => !$('ask').open && sound.parts[0].preset === 1 && currentSound() === 1 && sound.parts[0].edited);
    const all = (s) => JSON.stringify([s.setup, s.parts]);
    const held = all(sound);
    const demoKey = (id) => soundRows.get(id).demo;
    await test('a demo plays another sound', () => demoKey(40).click(), () => state.sound.demo === 40 && /^Stop/.test(demoKey(40).getAttribute('aria-label'))
      && /Demo: ./.test($('demo-now').textContent) && !$('demo-stop').hidden);
    await test('the voices move with it', null, () => soundLanes.some((l) => l.box.classList.contains('sounding') && /\d/.test(l.note.textContent)));

    // The panel folds away
    const typeB = (more = {}, node = document.body) => node.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyB', key: 'b', bubbles: true, cancelable: true, ...more }));
    const reach = (id) => {
      const r = $(id).getBoundingClientRect();
      return r.top >= 0 && r.bottom < 160 && $(id).contains(document.elementFromPoint((r.left + r.right) / 2, (r.top + r.bottom) / 2));
    };
    const pictures = () => [...soundLanes.map((l) => l.canvas), $('filter-edit')].map((c) => [c.clientWidth, c.clientHeight]);
    const small = pictures();
    await test('filters leave the demo alone', async () => {
      tag(kind).click();
      set($('find'), 'a', 'input');
      $('find-all').click();
      await wait(150);
    }, () => state.sound.demo === 40);
    await test('the panel folds away, and the demo goes on', async () => {
      $('browse').click();
      await wait(300);
    }, () => shows(false) && state.sound.demo === 40 && $('demo-stop').checkVisibility());
    await test('the live view and the filter take its room', null, () => pictures().every(([w, h], i) => w >= small[i][0] * (i < 3 ? 1.4 : 1) && h > small[i][1] * 1.2)
      && $('sound-filter').clientWidth === $('sound-lanes').querySelector('canvas').clientWidth && $('sound-filter-kind').textContent && $('poly-notes').checkVisibility());
    await test('and are drawn for it', null, () => [$('filter-edit'), $('sound-filter'), soundLanes[0].canvas].every((c) => c.width === Math.floor(c.clientWidth * devicePixelRatio)
      && c.height === Math.floor(c.clientHeight * devicePixelRatio)));
    await test('no strip of it is left', null, () => {
      const r = $('editor').getBoundingClientRect();
      const s = getComputedStyle($('sounds-screen'));
      return Math.abs(r.left - parseFloat(s.paddingLeft)) < 1 && Math.abs(r.right - ($('sounds-screen').clientWidth - parseFloat(s.paddingRight))) < 1
        && Math.abs($('browse').getBoundingClientRect().top - $('sounds-title').getBoundingClientRect().top) < 12;
    });
    await test('name, previous, next and the way back stay in reach', () => scrollTo(0, 9999), () => scrollY > 300 && ['browse', 'preset-prev', 'preset-next', 'sound-name'].every(reach));
    await test('the demo can be stopped', () => $('demo-stop').click(), () => state.sound.demo === -1);
    await test('B brings the panel back, at the sound that is loaded', () => typeB(), () => {
      const list = $('sound-list').getBoundingClientRect();
      const row = soundRows.get(sound.parts[0].preset).row.getBoundingClientRect();
      return shows(true) && $('browse').getBoundingClientRect().top >= 0 && list.top < innerHeight && row.top >= list.top && row.bottom <= list.bottom + 1;
    });
    scrollTo(0, 0);
    await test('not while typing, held down or with Ctrl', async () => {
      typeB({}, $('find'));
      typeB({ repeat: true });
      typeB({ ctrlKey: true });
      ask('Name', { value: '' });
      typeB();
      $('ask').close();
      location.hash = '#midi';
      await until(() => !$('midi-screen').hidden);
      typeB();
      location.hash = '#sounds';
      await until(() => !$('sounds-screen').hidden);
    }, () => shows(true));
    await test('what is held goes on', async () => {
      press('test', 60);
      $('kind-key').click();
      await until(() => menu.checkVisibility());
      tag(kind).click();
      set($('find'), 'a', 'input');
      $('find-all').click();
      $('find').focus();
      $('browse').click();
      await wait(100);
    }, () => shows(false) && heldKeys.get('test')?.note === 60 && keyOf.get(60).classList.contains('down'));
    release('test');
    await test('and whoever was in the panel lands on the key that opens it', null, () => document.activeElement === $('browse'));
    // The page once more in a frame, as after a reload, and in a window that changes
    const frame = el('iframe', { src: '/#sounds' });
    frame.style.cssText = 'position:fixed;left:0;top:0;height:900px;opacity:0;pointer-events:none;width:' + innerWidth + 'px';
    const inside = (id) => frame.contentDocument?.getElementById(id);
    const opens = (open) => !!inside('sound-list')?.children.length && inside('browse').getAttribute('aria-expanded') === String(open);
    await test('the page remembers it', () => document.body.append(frame), () => opens(false));
    await test('for wide and narrow windows apart', async () => {
      const wide = innerWidth > 1080;
      const turn = async (width, open) => {
        frame.style.width = width + 'px';
        await until(() => frame.contentWindow.matchMedia('(max-width: 1080px)').matches === width <= 1080 && opens(open));
      };
      await turn(wide ? 900 : 1200, !wide);  // never touched: open where it has room
      inside('browse').click();
      await turn(innerWidth, false);
      await turn(wide ? 900 : 1200, wide);
    }, () => true);
    await test('a long value has room at every other width too', () => {
      const bad = [];
      for (let width = 740; width <= 1940; width += 24) {
        frame.style.width = width + 'px';
        const first = crowded(frame.contentDocument)[0];
        if (first) bad.push(width + ': ' + first);
      }
      if (bad.length) throw new Error(bad.join(', '));
    }, () => true);
    await test('the tabs and the key fit on the smallest screen', async () => {
      frame.style.border = '0';
      frame.style.width = '320px';
      await wait(200);  // a new width can fold it
      frame.contentWindow.openBrowser(true);
    }, () => [...inside('panel-tabs').children].every((b) => {
      const words = frame.contentDocument.createRange();
      words.selectNodeContents(b);
      return b.offsetWidth - words.getBoundingClientRect().width >= 4;
    }) && inside('browse').offsetWidth >= 40);
    frame.remove();
    await test('also where nothing can be stored', () => {
      const stored = { getItem: Storage.prototype.getItem, setItem: Storage.prototype.setItem };
      Storage.prototype.getItem = Storage.prototype.setItem = () => { throw new DOMException('off', 'SecurityError'); };
      try {
        kept.clear();
        layBrowser();
        if (!shows(innerWidth > 1080)) throw new Error('not as at the first visit');
        turnBrowser();
        layBrowser();
        if (!shows(innerWidth <= 1080)) throw new Error('forgotten');
      } finally {
        Object.assign(Storage.prototype, stored);
      }
    }, () => true);
    if (!listOpen()) turnBrowser();
    localStorage.clear();
    demoKey(40).click();
    await until(() => state.sound.demo === 40);
    await test('another demo takes over', () => demoKey(41).click(), () => state.sound.demo === 41 && /^Demo/.test(demoKey(40).getAttribute('aria-label')));
    await test('a second press stops it', () => demoKey(41).click(), () => state.sound.demo === -1 && $('demo-stop').hidden && !$('demo-now').textContent);
    await test('the unsaved changes are all still there', async () => {
      there = await server('/api/sound');
    }, () => all(there) === held && all(sound) === held && !$('p-undo').disabled);
    await test('save as', async () => {
      $('p-saveas').click();
      await answer('My test sound');
    }, () => presetOf(sound.parts[0].preset)?.name === 'My test sound' && presetOf(currentSound())?.name === 'My test sound'
      && presetOf(currentSound()).group === 'Your sounds' && $('sound-name').textContent === 'My test sound' && $('p-undo').disabled);
    await test('undo changes', async () => {
      const was = sound.parts[0].values.cutoff;
      set($('f-cutoff'), '300', 'input');
      await until(() => sound.parts[0].edited && !$('p-undo').disabled);
      $('p-undo').click();
      await answer();
      await until(() => sound.parts[0].values.cutoff === was);
    }, () => !sound.parts[0].edited);
    await test('rename the sound', async () => {
      $('p-rename').click();
      await answer('Other name');
    }, () => presetOf(sound.parts[0].preset)?.name === 'Other name');
    await test('import a sound', () => importSound(new File([JSON.stringify({ format: 'quantumsid-instrument', version: 1, name: 'From file', values: { cutoff: 99999, resonance: 7, bad: 1 } })], 'x.json')),
      () => sound.parts[0].values.resonance === 7 && sound.parts[0].values.cutoff === 2047 && sound.parts[0].values.bad === undefined);
    await test('it goes by its own name, and no other sound is marked', null, () => $('sound-name').textContent === 'From file' && $('sound-about').hidden
      && Number.isNaN(currentSound()) && $('p-delete').disabled && $('p-rename').disabled && /^Changed/.test($('patch-state').textContent));
    await test('save does not put it over the sound before it', async () => {
      $('p-save').click();
      await until(() => $('ask').open);
      $('ask').close();
    }, () => presets.some((p) => p.name === 'Other name'));
    await test('import refuses another file', () => importSound(new File(['{"a":1}'], 'other.json')), () => /other.json is not/.test($('toast').textContent));
    await test('undo goes back to that one', async () => {
      $('p-undo').click();
      await answer();
    }, () => $('sound-name').textContent === 'Other name' && !$('p-delete').disabled);
    await test('delete the sound', async () => {
      $('p-delete').click();
      await answer();
    }, () => !presets.some((p) => p.name === 'Other name'));
    await test('it still sounds, and is not called by another name', null, () => sound.parts[0].edited && $('sound-name').textContent === 'Other name' && $('sound-about').hidden);

    await player('play', { id: 5 });
    await comes(() => state.player.state === 'playing');
    await test('computer key plays and stops the tune', () => key('keydown', 'KeyD'), () => keyOf.get(52).classList.contains('down') && state.player.state === 'stopped' && state.player.notice === 'Stopped by a key');
    await test('its sound is in the registers', null, () => registers[6] & 1 && registers[27] > 0);
    await test('and on the live scope, with its note', null, () => soundLanes[0].box.classList.contains('sounding') && soundLanes[0].note.textContent === 'E3');
    await test('key released', () => key('keyup', 'KeyD'), () => !keyOf.get(52).classList.contains('down') && registers[27] === 0);  // the made-up keyboard plays one now and then
    await test('mouse plays the piano', () => {
      const box = keyOf.get(55).getBoundingClientRect();
      keyOf.get(55).dispatchEvent(new PointerEvent('pointerdown', { bubbles: true, pointerId: 7, clientX: box.x + 5, clientY: box.bottom - 10 }));
    }, () => keyOf.get(55).classList.contains('down') && registers[27] > 0);
    await test('mouse released', () => dispatchEvent(new PointerEvent('pointerup', { pointerId: 7 })), () => heldKeys.size === 0 && registers[27] === 0);
    await test('octave higher', () => $('oct-up').click(), () => keyOf.has(60) && !keyOf.has(48));
    await test('three sounds split by key', () => set(document.querySelector('input[name="mode"][value="split"]'), true), () => $('part-tabs').children.length === 3 && !$('setup-split').hidden);
    await test('edit part 2', () => $('part-tabs').children[1].click(), () => part === 1 && $('part-tabs').children[1].getAttribute('aria-selected') === 'true');
    await test('its own sound', () => pick(21), () => sound.parts[1].preset === 21 && sound.parts[0].preset !== 21 && currentSound() === 21);
    await test('one note for each part, and why', null, () => says('Part 2: You can play 1 note at a time')
      && /share the 3 voices/.test($('poly-why').textContent) && /1 note/.test($('part-tabs').children[2].textContent) && !$('poly-chords').hidden);
    await test('the list says which part it is for', null, () => $('find').placeholder === 'Search for part 2' && $('find').getAttribute('aria-label') === 'Search sounds for part 2');
    await test('split point', () => set($('split-2'), '50'), () => sound.setup.split[0] === 50);
    await test('three sounds by channel', () => set(document.querySelector('input[name="mode"][value="channels"]'), true), () => !$('setup-channel').hidden);
    await test('channel of part 2', () => set($('part-channel'), '9'), () => sound.setup.channels[1] === 9);
    await test('a key press stops a demo', async () => {
      demoKey(3).click();
      await until(() => state.sound.demo === 3);
      key('keydown', 'KeyD');
      await until(() => state.sound.demo === -1);
      key('keyup', 'KeyD');
    }, () => registers[27] === 0);
    await test('one button back to chords', () => $('poly-chords').click(), () => sound.setup.mode === 'single' && sound.setup.voices === 3 && $('poly-chords').hidden);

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
    // The icon beside every control, and the dialog it opens
    const mark = (target) => marks.get(mapped(target));
    const badge = (target) => (mark(target).classList.contains('on') ? mark(target).textContent : '');
    const dialog = $('mapper');
    const tells = (what) => !dialog.hidden && what.test(dialog.textContent) && what.test($('mapper-said').textContent + $('mapper-body').textContent);
    const inDialog = (name) => $$('.key', dialog).find((b) => b.textContent === name);
    const typed = (node, name) => node.dispatchEvent(new KeyboardEvent('keydown', { key: name, bubbles: true, cancelable: true }));
    const asks = () => mapper?.step === 'wait' && mapper.asked < Infinity && state.midi.learning && sameTarget(state.midi.learning, mapper.what);
    const opened = async (target) => {
      mark(target).click();
      await until(asks);
    };
    // These are played on the keyboard itself and have nothing on the page
    await until(() => !$('sounds-screen').hidden);
    const PLAYED = ['vibrato', 'bend', 'sustain', 'keyvolume', 'brightness', 'resonance'];
    await test('every control that a knob can move has its icon', () => {
      const wanted = [...targets.filter((t) => t.name !== 'field' && !PLAYED.includes(t.name)).map((t) => t.name), ...fields.filter((f) => f.control !== 'text').map((f) => 'field ' + f.key)];
      const bare = wanted.filter((t) => !mapped(t) || !$$('[data-map="' + t + '"]').every((b) => {
        const m = marks.get(b);
        return m?.matches('button.map-key') && m.isConnected && (b.contains(m) || b.parentElement.contains(m)) && /^(Map a knob to .|.+ moves? .)/.test(m.getAttribute('aria-label'));
      }));
      bare.push(...$$('#editor, #poly-each').flatMap((e) => $$('input, select', e)).filter((n) => !n.closest('[data-map]')).map((n) => n.id));
      if (bare.length || wanted.length < 80) throw new Error('none at ' + bare.join(', '));
    }, () => true);
    await test('and says what it is for', null, () => mark('field filter_attack').getAttribute('aria-label') === 'Map a knob to Filter, envelope attack');
    await test('lit and with a name where a knob moves it', null, () => badge('field cutoff') === 'C20' && badge('play') === 'C2'
      && /^C20: Knob 20 moves Filter, cutoff/.test(mark('field cutoff').title));
    const was = sound.parts[0].values.osc1_filter;
    await test('the control itself works as ever', () => $('f-osc1_filter').click(), () => sound.parts[0].values.osc1_filter === 1 - was && dialog.hidden);
    await test('what is not sent yet stays when the sound comes in again', () => {
      const old = sound.parts[0].values.glide;
      sendField('glide', old + 7);
      onText({ ...JSON.parse(JSON.stringify(sound)), parts: sound.parts.map((p) => ({ ...p, values: { ...p.values, glide: old } })) });
      if (sound.parts[0].values.glide !== old + 7) throw new Error('went back');
      sendField('glide', old);
    }, () => !waitingFields.size);
    await test('and counts as a change, but not for another sound', () => {
      const copy = () => JSON.parse(JSON.stringify(sound));
      const held = copy();
      const { glide } = sound.parts[0].values;
      const come = (changes) => {
        const m = copy();
        m.parts[0] = { ...m.parts[0], edited: false, ...changes, values: { ...m.parts[0].values, glide } };
        sendField('glide', glide + 7);
        onText(m);
        const was = [sound.parts[0].edited, sound.parts[0].values.glide - glide, waitingFields.size].join(' ');
        waitingFields.clear();
        onText(JSON.parse(JSON.stringify(held)));
        return was;
      };
      const same = come({});
      const other = come({ preset: sound.parts[0].preset + 1 });
      if (same !== 'true 7 1' || other !== 'false 0 0') throw new Error(same + ', ' + other);
    }, () => true);
    await test('the icon opens the dialog and does not work the control', async () => {
      await wait(100);
      await opened('field osc1_ring');
      await wait(100);
    }, () => state.midi.learning.name === 'osc1_ring' && !sound.parts[0].values.osc1_ring
      && tells(/Turn a knob or press a button/) && mapped('field osc1_ring').classList.contains('chosen') && document.activeElement === dialog);
    await test('a key counts once it is let go', () => keys('90,60,80'), () => /Let go of C4/.test($('mapper-came').textContent));
    await test('an i still explains, and Escape closes the help first', async () => {
      infoOf('resonance').click();
      await until(() => reads('resonance'));
      typed(document.body, 'Escape');
    }, () => help.hidden && !dialog.hidden);
    await test('Escape cancels, back on the icon', async () => {
      dialog.focus();
      typed(dialog, 'Escape');
    }, () => dialog.hidden && !state.midi.learning && document.activeElement === mark('field osc1_ring') && !document.querySelector('.chosen'));
    await keys('80,60,0');
    await test('a second click on the icon too', async () => {
      await opened('field osc1_ring');
      mark('field osc1_ring').click();
    }, () => dialog.hidden && !state.midi.learning);
    await test('a button becomes a switch', async () => {
      await opened('field osc1_ring');
      await keys('b0,30,127;b0,30,0');
    }, () => badge('field osc1_ring') === 'C30' && tells(/Button 30 moves this/) && !/Backwards/.test(dialog.textContent));
    await test('Done, back on the icon', () => {
      inDialog('Done').focus();
      inDialog('Done').click();
    }, () => dialog.hidden && document.activeElement === mark('field osc1_ring'));
    const mapNow = (name) => midi.maps.find((m) => m.target === 'field' && m.name === name);
    await test('a knob, and it tells what else it moves', async () => {
      await opened('field vibrato_depth');
      await keys('b0,20,50');
    }, () => tells(/Knob 20 also moves Filter, cutoff/) && badge('field vibrato_depth') === 'C20' && badge('field cutoff') === 'C20');
    await test('keep both', () => inDialog('Keep both').click(), () => tells(/Knob 20 moves this/) && !/also moves/.test($('mapper-body').textContent) && badge('field cutoff') === 'C20');
    await test('from, to and backwards reach the board', async () => {
      const low = $('f-mapper-low');
      for (const v of ['5', '8', '10']) set(low, v, 'input');
      $$('.check input', dialog)[0].click();
      await wait(500);
    }, () => mapNow('vibrato_depth').low === 10 && mapNow('vibrato_depth').reversed && mapNow('vibrato_depth').high === 100 && !dialog.hidden);
    await test('the lower end stays below the upper one', async () => {
      set($('f-mapper-low'), '100', 'input');
      await wait(400);
    }, () => mapNow('vibrato_depth').low === 99 && mapNow('vibrato_depth').high === 100);
    await test('do not jump', () => $$('.check input', dialog)[1].click(), () => mapNow('vibrato_depth').jump);
    await test('use another knob', async () => {
      inDialog('Use another knob').click();
      await until(asks);
      await keys('b0,20,60');
    }, () => tells(/also moves Filter, cutoff/) && midi.maps.filter((m) => m.name === 'vibrato_depth').length === 1);
    await test('only this one', () => inDialog('Only this one').click(), () => !badge('field cutoff') && badge('field vibrato_depth') === 'C20' && !dialog.hidden && !/also moves/.test($('mapper-body').textContent));
    inDialog('Done')?.click();
    await test('a lit icon opens what is set, without asking for a knob', () => mark('field vibrato_depth').click(), () => tells(/Knob 20 moves this/) && !state.midi.learning && inDialog('Remove'));
    await test('another icon takes the dialog along', () => opened('field glide'), () => $('mapper-title').textContent === 'Vibrato and glide, glide time' && $$('.chosen').length === 1);
    inDialog('Cancel')?.click();
    if (!listOpen()) turnBrowser();
    await test('a sound of the list', async () => {
      soundRows.get(33).mark.click();
      await until(asks);
      await keys('99,45,90;89,45,0');
    }, () => midi.maps.some((m) => m.target === 'sound' && m.sound === 33 && m.name === presetOf(33).name) && sound.parts[0].preset !== 33 && soundRows.get(33).mark.textContent === 'A2');
    await test('what it stands beside goes away, and so does the dialog', () => turnBrowser(), () => dialog.hidden && !mapper);
    turnBrowser();
    await test('pressing a key harder', async () => {
      await opened('field cutoff');
      await keys('90,60,80;d0,20;d0,90;80,60,0;d0,0');
    }, () => badge('field cutoff') === 'Touch' && tells(/Adds up to/));
    await test('two things on one control, and a way to each', async () => {
      inDialog('Use another knob').click();
      await until(asks);
      await keys('b0,41,60');
      await until(() => badge('field cutoff') === 'Touch C41' && tells(/So does/));
      $$('button.tie', dialog)[0].click();
    }, () => tells(/Pressing harder moves this/) && $$('button.tie', dialog)[0].textContent === 'C41');
    const cutoffBy = (source) => midi.maps.find((m) => m.name === 'cutoff' && m.source === source);
    await test('what was moved just before goes to its own knob', async () => {
      const before = cutoffBy('controller').high;
      set($('f-mapper-high'), '90', 'input');
      $$('button.tie', dialog)[0].click();
      await wait(700);
      if (cutoffBy('touch').high !== 90 || cutoffBy('controller').high !== before) throw new Error(cutoffBy('touch').high + ' ' + cutoffBy('controller').high);
    }, () => tells(/Knob 41 moves this/));
    await test('one end stays when the other follows before the board has answered', async () => {
      set($('f-mapper-low'), '100', 'input');
      sendEnds(mapper);
      drawMapper();  // any news does this, and the list is still the old one
      set($('f-mapper-high'), '1500', 'input');
      await wait(700);
    }, () => cutoffBy('controller').low === 100 && cutoffBy('controller').high === 1500 && $('f-mapper-low').value === '100');
    if (matchMedia('(pointer: coarse)').matches) {
      await test('a finger can hit everything in the window', null, () => $$('button', dialog).every((b) => Math.min(b.offsetWidth, b.offsetHeight) >= 44) && $$('button.tie', dialog).length);
    }
    inDialog('Done')?.click();
    await test('a tune button', async () => {
      await opened('nexttune');
      if (!tells(/Press a button, pad or key/)) throw new Error(dialog.textContent);
      await keys('99,40,90;89,40,0');
    }, () => badge('nexttune') === 'E2' && !/From|Backwards/.test(dialog.textContent));
    await test('remove it', () => inDialog('Remove').click(), () => !badge('nexttune') && dialog.hidden);
    await test('a full knob says so', async () => {
      const names = fields.filter((f) => f.control === 'slider').slice(0, 8);
      for (const f of names) await act('/api/midi', { do: 'add', map: { source: 'controller', number: 90, target: 'field', name: f.key } });
      await opened('volume');
      await keys('b0,90,50');
    }, () => tells(/already moves 8 things/) && inDialog('Try again'));
    await test('and lets one try again', () => inDialog('Try again').click(), () => state.midi.learning?.target === 'volume' && tells(/Turn a knob/));
    await test('a lost connection ends it', async () => {
      socket.close();
      await until(() => !socket);
      await until(() => socket);
      await comes(() => mapper.step !== 'wait', 4000);
    }, () => !state.midi.learning && tells(/nothing was mapped/));
    inDialog('Close')?.click();
    const other = new WebSocket('ws://' + location.host + '/ws');
    await test('when it gives up, the board does too', async () => {
      await opened('field key_track');
      tooLate(mapper);
    }, () => !state.midi.learning && tells(/nothing was mapped/));
    await test('a knob that came after all is shown', async () => {
      inDialog('Try again').click();
      await until(asks);
      mapper.step = 'late';
      drawMapper();
      await keys('b0,43,60');
    }, () => badge('field key_track') === 'C43' && tells(/Knob 43 moves this/));
    inDialog('Remove')?.click();
    await until(() => !badge('field key_track'));
    await test('another page that closes does not', async () => {
      await until(() => other.readyState === 1);
      other.send('{"page":7}');
      await opened('field key_track');
      other.close();
      await wait(300);
    }, () => state.midi.learning && mapper.step === 'wait');
    await test('another page that maps something does, and keeps its turn', async () => {
      await wait(1600);
      await act('/api/midi', { do: 'learn', page: 8, target: 'volume' });
      await comes(() => mapper.step === 'late', 3000);
      closeMapper();
      await act('/api/midi', { do: 'cancel', page: me });
      await wait(200);
    }, () => state.midi.learning?.target === 'volume' && dialog.hidden);
    await act('/api/midi', { do: 'cancel', page: 8 });
    await test('no keyboard: it says so', async () => {
      await opened('field key_track');
      await fetch('/__plug?0');
    }, () => tells(/No keyboard is connected/) && !state.midi.learning);
    await test('and goes on by itself with one', () => fetch('/__plug?1'), () => state.midi.learning?.name === 'key_track' && tells(/Turn a knob/));
    await fetch('/__plug?0');
    await until(() => !plugged() && mapper.step === 'none');
    closeMapper();
    off = [];
    await test('the dialog is always on the screen, and never over its control', async () => {
      for (const screen of ['play', 'midi', 'sounds']) {
        location.hash = '#' + screen;
        await until(() => !$(screen + '-screen').hidden);
        for (const box of $$('[data-map]').filter((b) => b.getClientRects().length && !b.matches('.sound:not(:nth-child(-n + 5))'))) {
          box.scrollIntoView({ block: 'center' });
          if (!mapsFor(mapTarget(box)).length) marks.get(box).click();
          else openMapper(() => box, marks.get(box));
          const d = dialog.getBoundingClientRect();
          const c = box.getBoundingClientRect();
          const over = d.left < c.right && d.right > c.left && d.top < c.bottom && d.bottom > c.top;
          if (dialog.hidden || over || d.left < 0 || d.top < 0 || d.right > innerWidth || d.bottom > innerHeight) off.push([screen, box.dataset.map, over ? 'over' : 'off', ...[d.left, d.top, d.right, d.bottom, c.left, c.top].map(Math.round)].join(' '));
          closeMapper();
        }
      }
      scrollTo(0, 0);
      if (off.length) throw new Error(off.join(', '));
    }, () => dialog.hidden);
    await fetch('/__plug?1');
    await until(() => plugged());
    if (matchMedia('(pointer: coarse)').matches) {
      await test('a finger can hit every icon and every i', () => {
        const small = $$('.map-key, .info').filter((b) => b.getClientRects().length).filter((b) => {
          const r = b.getBoundingClientRect();
          const grown = parseFloat(getComputedStyle(b, '::after').inset) || 0;
          return Math.min(r.width, r.height) - 2 * grown < 44 - 0.5;
        });
        if (small.length) throw new Error(small.map((b) => b.title || b.dataset.help).join(', '));
      }, () => true);
    }

    const tabKey = (name) => $('tab-key-' + name);

    // The Filter tab
    {
      const FILTER = ['filter_mode', 'cutoff', 'resonance', 'filter_amount', 'filter_lfo_depth', 'filter_lfo_rate'];
      const twice = (key) => [$('f-' + key), $('tab-' + key)];
      const valuesNow = () => sound.parts[part].values;
      const alike = (key, v = valuesNow()[key]) => valuesNow()[key] === v && twice(key).every((n) => Number(n.value) === v)
        && (key === 'filter_mode' || twice(key).map((n) => n.closest('.field').querySelector('output').textContent).every((t, i, all) => t && t === all[0]));
      const allAlike = () => FILTER.every((key) => alike(key)) && padRoutes.every((r, i) => r.querySelector('input').checked === !!valuesNow()['osc' + (i + 1) + '_filter']
        && $('f-osc' + (i + 1) + '_filter').checked === r.querySelector('input').checked);
      const outgoing = [];
      const told = async (act) => {  // what goes to the board because of it
        outgoing.length = 0;
        await act();
        await wait(80);
        return outgoing.map(([key, v]) => key + ' ' + v).join(', ');
      };
      const plainSend = WebSocket.prototype.send;
      WebSocket.prototype.send = function send(text) {
        const m = JSON.parse(text);
        if (m.field) outgoing.push([m.field, m.value]);
        plainSend.call(this, text);
      };
      let wentOut = '';
      tabKey('filter').click();
      await test('the Filter tab shows what the editor shows', null, () => $('tab-filter').checkVisibility() && allAlike());
      await test('its icons are lit like those of the editor', null, () => FILTER.every((key) => {
        const [a, b] = twice(key).map((n) => marks.get(n.closest('[data-map]')));
        return a && b && a.title === b.title && a.textContent === b.textContent;
      }) && marks.get($('tab-cutoff').closest('[data-map]')).textContent && padRoutes.every((r) => marks.get(r)) && marks.get($('pad-curve')));
      await test('moved in the tab, the editor follows, and it is sent once', async () => {
        wentOut = await told(() => {
          set($('tab-cutoff'), '700', 'input');
          if (!alike('cutoff', 700)) throw new Error('only once the board has answered');
        });
      }, () => wentOut === 'cutoff 700' && alike('cutoff', 700));
      await test('moved in the editor, the tab follows, and it is sent once', async () => {
        wentOut = await told(() => set($('f-filter_amount'), '250', 'input'));
      }, () => wentOut === 'filter_amount 250' && alike('filter_amount', 250));
      await test('the type too', async () => {
        wentOut = await told(() => set($('tab-filter_mode'), '2'));
      }, () => wentOut === 'filter_mode 2' && alike('filter_mode', 2));
      await test('and what goes through it', async () => {
        const on = valuesNow().osc2_filter;
        wentOut = await told(() => padRoutes[1].querySelector('input').click()) + (valuesNow().osc2_filter === 1 - on ? '' : ' no');
      }, () => /^osc2_filter [01]$/.test(wentOut) && allAlike());
      const second = new WebSocket('ws://' + location.host + '/ws');
      await until(() => second.readyState === 1);
      await test('another page that moves it', async () => {
        await wait(700);
        wentOut = await told(() => plainSend.call(second, JSON.stringify({ part: 0, field: 'cutoff', value: 901 })));
      }, () => !wentOut && alike('cutoff', 901));
      second.close();
      await test('a knob', async () => {
        await act('/api/midi', { do: 'add', map: { source: 'controller', number: 52, target: 'field', name: 'resonance', jump: true } });
        wentOut = await told(() => keys('b0,52,0;b0,52,127'));
      }, () => !wentOut && alike('resonance', 15));
      await removeMap(midi.maps.findIndex((m) => m.number === 52));
      await test('another sound', async () => {
        wentOut = await told(() => soundAction('load', { preset: 21, part: 0 }));
        await until(() => sound.parts[0].preset === 21);
      }, () => !wentOut && allAlike() && valuesNow().cutoff !== 901);
      await test('and undo', async () => {
        const was = valuesNow().cutoff;
        set($('tab-cutoff'), String(was > 1000 ? 500 : 1500), 'input');
        await until(() => sound.parts[0].edited && !$('p-undo').disabled);
        $('p-undo').click();
        await answer();
        await until(() => valuesNow().cutoff === was);
      }, allAlike);
      await test('the part on the screen, right after a slider moved', async () => {
        set(document.querySelector('input[name="mode"][value="split"]'), true);
        await until(() => multi());
        mark('field cutoff').click();
        await until(() => !dialog.hidden);
        choosePart(1);
        if (!dialog.hidden) throw new Error('the window stays, for the other part');
        set($('tab-cutoff'), '333', 'input');
        choosePart(0);
        await wait(800);
      }, () => part === 0 && allAlike() && sound.parts[1].values.cutoff === 333 && valuesNow().cutoff !== 333 && /^Part 1, /.test($('pad-part').textContent));
      choosePart(2);
      await test('and another one', null, () => allAlike() && /^Part 3, /.test($('pad-part').textContent) && $('pad-part').checkVisibility());
      set(document.querySelector('input[name="mode"][value="single"]'), true);
      await until(() => !multi());

      const grip = $('pad-grip');
      const middle = (node) => {
        const r = node.getBoundingClientRect();
        return [(r.left + r.right) / 2, (r.top + r.bottom) / 2];
      };
      const point = (node, type, x, y, more) => node.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 9, clientX: x, clientY: y, ...more }));
      await test('the point keeps clear of the frame at all ends', () => {
        $('pad-box').scrollIntoView({ block: 'center' });
        for (const [cutoff, resonance] of [[0, 0], [0, 15], [2047, 0], [2047, 15]]) {
          sendField('cutoff', cutoff);
          sendField('resonance', resonance);
          const p = $('pad').getBoundingClientRect();
          const r = grip.getBoundingClientRect();
          const [x, y] = middle(grip);
          if (r.left - p.left < 6 || p.right - r.right < 6 || r.top - p.top < 6 || p.bottom - r.bottom < 6) throw new Error('at ' + cutoff + ' ' + resonance);
          for (const [dx, dy] of [[-21, 0], [21, 0], [0, -21], [0, 21]]) if (document.elementFromPoint(x + dx, y + dy) !== grip) throw new Error('not 44 pixels at ' + cutoff + ' ' + resonance);
        }
      }, () => true);
      await test('a drag takes it along from where it was held', async () => {
        sendField('cutoff', 1000);
        sendField('resonance', 5);
        await wait(60);
        wentOut = await told(async () => {
          const [x, y] = middle(grip);
          point(grip, 'pointerdown', x + 9, y + 9);
          if (valuesNow().cutoff !== 1000) throw new Error('it jumped');
          point(grip, 'pointermove', x + 49, y + 9);
          point(grip, 'pointerup', x + 49, y + 9);
          point(grip, 'pointermove', x, y);
        });
      }, () => /^cutoff 1\d+$/.test(wentOut) && Math.abs(valuesNow().cutoff - 1000 - 40 / ($('pad').clientWidth - 2 * EDGE) * 2047) < 20 && valuesNow().resonance === 5 && alike('cutoff') && document.activeElement === grip);
      await test('a click beside it brings it there', async () => {
        const r = $('pad').getBoundingClientRect();
        point($('pad'), 'pointerdown', r.left + 21, r.top + 21, { pointerType: 'mouse' });
        point($('pad'), 'pointerup', r.left + 21, r.top + 21);
      }, () => valuesNow().cutoff < 40 && valuesNow().resonance === 15 && alike('cutoff') && alike('resonance'));
      await test('a finger beside it only scrolls', () => {
        const r = $('pad').getBoundingClientRect();
        point($('pad'), 'pointerdown', r.right - 30, r.bottom - 30, { pointerType: 'touch' });
        point($('pad'), 'pointerup', r.right - 30, r.bottom - 30);
      }, () => valuesNow().cutoff < 40 && valuesNow().resonance === 15);
      await test('arrow keys move it', () => {
        sendField('cutoff', 100);
        for (const name of ['ArrowRight', 'ArrowRight', 'ArrowLeft', 'ArrowDown', 'ArrowDown', 'PageUp']) typed(grip, name);
      }, () => valuesNow().cutoff === 364 && valuesNow().resonance === 13 && grip.getAttribute('aria-valuetext') === 'Cutoff 364, resonance 13' && alike('cutoff'));
      await test('and stop at the ends, where nothing is sent', async () => {
        typed(grip, 'End');
        await wait(60);
        wentOut = await told(() => typed(grip, 'End'));
      }, () => !wentOut && valuesNow().cutoff === 2047);

      // What the chip plays, made up: voice 1 at a level, all voices through a low pass
      const chip = (level, cutoff, resonance, mode = 1) => {
        registers = new Uint8Array(30);
        registers[0] = 2;
        registers.set([cutoff & 7, cutoff >> 3, resonance << 4 | 7, mode << 4 | 15], 2 + 21);
        registers[27] = level;
        registersAt = performance.now();
        drawPad();
      };
      const apart = (a, b) => a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
      const place = (id) => $(id).getBoundingClientRect();
      await test('while nothing sounds there is no now', () => {
        chip(200, 900, 5);
        if ($('pad-now').hidden || $('pad-says').textContent !== 'Now: low pass at 900') throw new Error('no now');
        chip(0, 900, 5);
        if (!$('pad-now').hidden || !/^As set\. /.test($('pad-says').textContent)) throw new Error('still now');
        chip(200, 900, 5);
        registersAt = performance.now() - 2 * MONITOR_STALE;
        drawPad();
        if (!$('pad-now').hidden) throw new Error('a stale now');
        chip(200, 900, 5, 0);
        if (!$('pad-now').hidden || !/nothing goes through/.test($('pad-says').textContent)) throw new Error('not through the filter');
      }, () => true);
      await test('both curves have their name, readable wherever they are', () => {
        const bad = [];
        for (const [mode, cutoff, resonance] of [[1, 0, 0], [1, 30, 13], [1, 1024, 0], [4, 1500, 15], [2, 700, 8], [1, 2047, 15], [0, 900, 3]]) {
          for (const [key, v] of [['filter_mode', mode], ['cutoff', cutoff], ['resonance', resonance]]) sendField(key, v);
          for (const now of [cutoff, 0, 400, 800, 1200, 1600, 2047]) {
            chip(200, now, resonance, mode || 1);
            const [a, b, g, p] = ['pad-set', 'pad-now', 'pad-grip', 'pad'].map(place);
            if (!apart(a, b) || !apart(a, g) || !apart(b, g) || [a, b].some((r) => r.left < p.left || r.right > p.right || r.top < p.top || r.bottom > p.bottom)) bad.push([mode, cutoff, resonance, now].join(' '));
          }
        }
        if (bad.length) throw new Error(bad.join(', '));
      }, () => $('pad-set').checkVisibility());
      await test('they do not jump about in a sweep', () => {
        for (const [key, v] of [['filter_mode', 1], ['cutoff', 300], ['resonance', 6]]) sendField(key, v);
        let jumps = 0;
        let last = null;
        for (let now = 300; now <= 1700; now += 10) {
          chip(200, now, 6);
          const r = place('pad-now');
          if (last && Math.abs(r.left - last) > 2) jumps++;
          last = r.left;
        }
        if (jumps > 6) throw new Error(jumps + ' jumps');
      }, () => true);
      await test('the 6581 curve is in both places, and only with the 6581', async () => {
        await act('/api/settings', { chip: 2 });
        await until(() => state.settings.chip === 2);
        if ($('pad-curve').checkVisibility() || !$('pad-6581').checkVisibility()) throw new Error('shown for the 8580');
        $('pad-6581').click();
        await until(() => $('pad-curve').checkVisibility() && !$('pad-6581').checkVisibility());
        set($('tab-curve'), '6', 'input');
        if ($('f-curve').value !== '6') throw new Error('the other one waits for the board');
      }, () => state.settings.curve === 6 && $('f-curve').value === '6' && $('pad-curve').querySelector('output').textContent === '7 of 20');
      await test('the rest is one click away in the editor', () => $('pad-more').click(), () => $('filter-edit').closest('.group').classList.contains('found'));
      WebSocket.prototype.send = plainSend;
    }

    // The Stats tab
    {
      const stats = (trouble = {}) => server('/__stats?' + encodeURIComponent(JSON.stringify(trouble)));
      const row = (name) => $('tab-stats').querySelector('[data-stat="' + name + '"]');
      const says = (name, value, words) => row(name).checkVisibility() && value.test(row(name).querySelector('b').textContent) && (!words || words.test(row(name).querySelector('small').textContent));
      const bad = () => $$('#tab-stats .lamp.bad').filter((l) => l.checkVisibility()).map((l) => l.closest('li').dataset.stat).join(' ');
      const head = () => $('stat-health').textContent;
      await test('nobody asks for the stats while they are not seen', async () => {
        const { asked } = await stats();
        await wait(1300);
        if ((await stats()).asked !== asked) throw new Error('somebody did');
      }, () => true);
      await test('the Stats tab, with a held key', () => {
        press('test', 60);
        tabKey('stats').click();
      }, () => heldKeys.has('test') && head() === 'All is well' && !bad() && says('load', /^31%$/, /Worst moment 54%/) && says('gaps', /^0$/)
        && says('heat', /^3[12] .C \(8[89] .F\)$/, /warmer than the room/) && says('chip', /^RP2350$/, /2 cores at 150 MHz, 4 MB flash/) && says('up', /^1 h 10 min$/));
      release('test');
      await test('and the web board in it', null, () => says('core0', /^14%$/) && says('core1', /^3%$/) && says('boardHeat', /^45 .C \(112 .F\)$/) && says('memory', /^178 KB$/, /147 KB/)
        && says('psram', /^5.8 MB$/) && says('storage', /%$/, /of 11.9 MB/) && says('boardChip', /^ESP32-S3$/, /240 MHz, 16 MB flash, revision 0.2/) && says('key', /^1.2 ms$/));
      await test('a row with nothing in it is not there', null, () => !row('start').checkVisibility() && !row('boardStart').checkVisibility() && !row('hotspot').checkVisibility());
      await test('no row is wider than the panel', null, () => $$('#tab-stats li').every((li) => li.scrollWidth <= li.clientWidth) && $$('#tab-stats li b').every((b) => b.offsetHeight < 26));
      await test('it is asked about once a second', async () => {
        const { asked } = await stats();
        await wait(3000);
        const times = (await stats()).asked - asked;
        if (times < 2 || times > 4) throw new Error(times + ' times');
      }, () => true);
      await test('a tab just opened asks twice, the module is slower than the web board', async () => {
        const count = async () => (await stats()).asked;
        const before = await count();
        for (let i = 0; i < 40 && await count() === before; i++) await wait(50);  // just after a turn of the clock
        const start = await count();
        tabKey('sounds').click();
        tabKey('stats').click();
        await wait(650);
        const times = await count() - start;
        if (times < 2) throw new Error(times + ' times');
      }, () => true);
      await test('what is wrong is said first', () => stats({ module: { cpu: 86, underruns: 4 } }), () => bad() === 'load gaps' && /close to its limit, and 1 more/.test(head()) && says('gaps', /^4$/, /click/));
      await test('heat, crashes and a busy core too', () => stats({ figures: { temperature: 870, restart: 'crash' }, board: { restart: 'power', temperature: -55, load: [99, 1] } }),
        () => bad() === 'heat start core0 boardStart' && /^The sound module is hot, and 3 more$/.test(head()) && says('start', /After a crash/) && says('boardStart', /power dip/) && says('boardHeat', /^-5 .C \(22 .F\)$/));
      await test('a trace of the web board adds the version, and nothing else', () => stats({ board: { restart: 'hang', trace: { build: '0f1e2d3', elf: '0123456ab', uptime: 43860, cause: 6, flags: 1, core: 1, cores: [{ task: 'esp_timer', pc: 1107300352, calls: [1107300368] }] } } }),
        () => says('boardStart', /After it got stuck/, /works now\. It was version 0f1e2d3$/) && !/11073003|esp_timer|0123456ab/.test($('tab-stats').textContent));
      await test('no trace, no version', () => stats({ board: { restart: 'crash' } }), () => says('boardStart', /After a crash/, /works now$/));
      await test('a few lost messages are no alarm', () => stats({ module: { badFrames: 2 }, figures: { lineErrors: 3 } }), () => says('link', /^5$/, /normal/) && head() === 'All is well');
      await test('many are', () => stats({ module: { badFrames: 2 }, figures: { lineErrors: 30 } }), () => says('link', /^32$/, /wires/) && bad() === 'link');
      await test('no sensor, no temperature', () => stats({ figures: { temperature: null }, board: { temperature: null } }), () => !row('heat').checkVisibility() && !row('boardHeat').checkVisibility() && says('chip', /RP2350/));
      await test('an older module only has fewer rows', () => stats({ figures: { known: false, tooOld: true } }), () => !row('heat').checkVisibility() && !row('chip').checkVisibility() && !row('up').checkVisibility()
        && says('load', /^31%$/, /^Plenty to spare$/) && head() === 'All is well');
      await test('a module that is gone leaves no old figures', async () => {
        await stats();
        for (let i = 0; i < 60 && !row('heat').checkVisibility(); i++) await wait(50);
        if (!row('heat').checkVisibility()) throw new Error('there were none');
        await stats({ module: { connected: false } });
      }, () => says('link', /^Off$/) && /does not answer/.test(head()) && ['load', 'gaps', 'heat', 'chip', 'up'].every((n) => !row(n).checkVisibility()));
      await test('its sound off is said', () => stats({ module: { soundOff: true } }), () => says('load', /^Off$/, /Unplug/) && head() === 'The sound is off' && !row('gaps').checkVisibility());
      await test('what is being worked out', () => stats({ lengths: { waiting: 12, id: 2, song: 1, workMs: 3400 } }), () => says('lengths', /^12 tunes$/, /^Copper Moon, song 1, for 3 s$/));
      await test('and that it waits', () => stats({ lengths: { waiting: 1, id: 2, song: 1, paused: true } }), () => says('lengths', /^1 tune$/, /^Waits while you play$/));
      await test('and that it has stopped for good', () => stats({ lengths: { off: true, crashes: 2 } }), () => says('lengths', /^Stopped$/, /^The board crashed twice/));
      await test('no radio on Solo', null, () => !row('radio').checkVisibility());
      await test('and how long the last one took', () => stats(), () => says('lengths', /^None$/, /^The last song took 4.2 s$/));
      await test('all well again', () => stats(), () => head() === 'All is well' && !bad());
      await test('the tab folded away asks for nothing', async () => {
        openBrowser(false);
        await wait(200);
        const { asked } = await stats();
        await wait(1300);
        if ((await stats()).asked !== asked) throw new Error('it did');
        openBrowser(true);
      }, () => true);
    }

    // The Knobs tab
    const knobRows = () => $$('#knob-list li');
    const knobRow = (words) => knobRows().find((r) => r.querySelector('b').textContent === words);
    await test('the tabs of the panel, with a held key', async () => {
      press('test', 60);
      tabKey('knobs').click();
      await wait(100);
    }, () => $('tab-knobs').checkVisibility() && !$('tab-sounds').checkVisibility() && tabKey('knobs').getAttribute('aria-selected') === 'true' && heldKeys.has('test'));
    release('test');
    await test('every map is in there', null, () => knobRows().length === midi.maps.length && $('knob-none').hidden && $('knob-from').textContent.startsWith('Mini Keys 25')
      && $('knob-profile').selectedOptions[0].textContent === activeProfile().name);
    await test('with the value it has now', () => sendField('vibrato_depth', 40), () => knobRow('Vibrato and glide, vibrato').querySelector('.at').textContent === '40 cents');
    await test('a knob that moves lights its row', () => keys('b0,1,127'), () => knobRow('Vibrato').classList.contains('moved') && knobRow('Vibrato').querySelector('.at').textContent === '100%' && knobRows().filter((r) => r.matches('.moved')).length === 1);
    await test('and goes out again', () => keys('b0,1,0'), () => !knobRows().some((r) => r.matches('.moved')) && knobRow('Vibrato').querySelector('.at').textContent === 'at rest');
    await test('a keyboard that comes back starts at rest', async () => {
      await keys('b0,1,90');
      await until(() => knobRow('Vibrato').querySelector('.at').textContent !== 'at rest');
      await fetch('/__plug?0');
      await until(() => !plugged());
      await fetch('/__plug?1');
      await until(() => plugged());
    }, () => knobRow('Vibrato')?.querySelector('.at').textContent === 'at rest');
    await test('a row leads to its control', () => knobRow('Vibrato and glide, vibrato').querySelector('.go').click(), () => mapped('field vibrato_depth').classList.contains('found'));
    await test('what has no control on the page can be changed there', async () => {
      knobRow('Sustain').querySelector('.mini').click();
      await until(() => tells(/Pedal \(64\) moves this/));
      inDialog('Use another knob').click();
      await until(() => state.midi.learning?.target === 'sustain');
      await keys('b0,65,127;b0,65,0');
    }, () => tells(/Button 65 moves this/) && knobRow('Sustain').classList.contains('chosen') && knobRow('Sustain').querySelector('.tie').textContent === 'C65');
    inDialog('Done')?.click();
    const many = midi.maps.length;
    await test('remove one there', () => knobRow('Sustain').lastChild.click(), () => midi.maps.length === many - 1 && !knobRow('Sustain'));
    await act('/api/midi', { do: 'add', map: { source: 'controller', number: 64, target: 'sustain' } });
    await test('arrow keys between the tabs', () => {
      tabKey('knobs').focus();
      typed(tabKey('knobs'), 'ArrowRight');
    }, () => tab === Object.keys(TABS)[0] && document.activeElement === tabKey(tab) && $$('#panel-tabs [tabindex="0"]').length === 1);
    tabKey('knobs').click();
    const again = el('iframe', { src: '/#sounds' });
    again.style.cssText = 'position:fixed;left:0;top:0;height:900px;width:1200px;opacity:0;pointer-events:none';
    await test('the browser remembers the tab', async () => {
      document.body.append(again);
      await comes(() => again.contentDocument?.querySelector('#knob-list li'), 8000);
    }, () => again.contentDocument?.getElementById('tab-key-knobs')?.getAttribute('aria-selected') === 'true'
      && again.contentDocument.querySelectorAll('#knob-list li').length === midi.maps.length);
    again.remove();
    await test('an empty list says how to begin', async () => {
      document.querySelector('[data-profile="duplicate"]').click();
      await until(() => $('profile').length === 3);
      while (midi.maps.length) {
        const serial = midi.serial;
        await removeMap(0);
        await until(() => midi.serial !== serial);
      }
    }, () => !$('knob-none').hidden && /Click the mark, then turn a knob/.test($('knob-none').textContent) && !knobRows().length);
    await act('/api/midi', { do: 'delete', id: activeProfile().id });
    await until(() => midi.profiles.filter((p) => p.here).length === 2 && midi.maps.length);
    set($('knob-profile'), String(midi.profiles.find((p) => p.name === 'Mini Keys 25').id));
    await until(() => activeProfile().name === 'Mini Keys 25');
    tabKey('sounds').click();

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
    const buttons = { type: 'quantumsid-keyboard', version: 1, name: 'Elsewhere', maps: [
      { source: 'key', number: 50, target: 'sound', sound: 1000, print: 0, name: 'Their Pad' },
      { source: 'key', number: 51, target: 'sound', sound: 1044, print: 0, name: 'Harbour Keys' }] };
    await test('sound buttons of another board go by name', () => importProfile(new File([JSON.stringify(buttons)], 'theirs.json')),
      () => /Their Pad \(not on this board\)/.test(rowOf('Key D3')?.textContent) && /Harbour Keys/.test(rowOf('Key D#3')?.textContent) && !/not on/.test(rowOf('Key D#3').textContent));
    await test('export names a sound as it is called now', null, () => {
      const button = midi.maps.find((m) => m.target === 'sound' && presetOf(m.sound));
      const was = button.name;
      button.name = 'Old name';
      const sent = profileFile(activeProfile()).maps[midi.maps.indexOf(button)].name;
      button.name = was;
      return sent === presetOf(button.sound).name;
    });
    await test('back to the one before', async () => {
      document.querySelector('[data-profile="delete"]').click();
      await answer();
    }, () => !midi.profiles.some((p) => p.name === 'Elsewhere'));
    await test('a profile that cannot be saved is told', () => fetch('/__full?1'), () => !$('profile-problem').hidden && /could not be saved/.test($('profile-problem').textContent) && /could not be saved/.test($('toast').textContent));
    await test('until it can', () => fetch('/__full?0'), () => $('profile-problem').hidden);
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

    location.hash = '#setup';
    await test('the setup on the home network speaks of no other network', null, () => document.body.dataset.setup === 'done'
      && /192\.168\.1\./.test($('setup-address').textContent) && !/goes off|connect this device/.test($('setup').textContent));
    location.hash = '#settings';
    await test('networks, names as plain text', async () => { await server('/__odd?1'); await showNetworks(); },
      () => /<b>guest<\/b><img src=x/.test($('networks').textContent) && !$('networks').querySelector('b, img') && document.title !== 'hit');
    await server('/__odd?0');
    await showNetworks();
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
    await test('solo: a main board can find it', null, () => seen('band-part') && !seen('band-more') && /add it to its band/.test($('band-now').textContent)
      && state.wifi.joined && $('band-now').textContent.includes('on the Wi-Fi ' + state.wifi.network));
    const now = (words) => () => words.test($('band-now').textContent);
    await test('added on the page of the main board', () => server('/__band?added'), () => now(/^In the band of Rehearsal room.*until one of the two is switched off/)()
      && document.querySelector('input[name="band"][value="1"]').checked && seen('band-forget'));
    await test('the Stats tab counts the gaps in the radio', async () => {
      const gaps = (radio) => server('/__stats?' + encodeURIComponent(JSON.stringify({ radio })));
      const row = $('tab-stats').querySelector('[data-stat="radio"]');
      const says = (value, words) => until(() => row.checkVisibility() && row.querySelector('b').textContent === value && words.test(row.querySelector('small').textContent));
      location.hash = '#sounds';
      openBrowser(true);
      tabKey('stats').click();
      await says('0', /^None since the start$/);
      await gaps({ gaps: 2, longestMs: 3140 });
      await says('2', /The longest took 3.1 s$/);
      await gaps({ gaps: 2, longestMs: 3140, restarts: 1 });
      await says('2', /Radio started again: 1$/);
      await gaps({});
      location.hash = '#settings';
    }, () => seen('band-part'));
    await test('its main board is gone, and another one may take it', () => server('/__band?away'), now(/Looking for Rehearsal room.*play here as always\. Until it is back, another main board/));
    await test('and taken out there', () => server('/__band?removed'), () => now(/taken out of the band of Rehearsal room/)() && !seen('band-more')
      && document.querySelector('input[name="band"][value="0"]').checked);
    await act('/api/band', { do: 'forget' });
    await until(() => !state.band.network);
    await test('in a band, before a main board is chosen', () => set(document.querySelector('input[name="band"][value="1"]'), true),
      () => state.settings.band === 1 && seen('band-more') && /works as in Solo/.test($('band-now').textContent) && !seen('band-forget'));
    await test('main boards nearby', () => $('band-look').click(), () => $('band-found').children.length === 3 && !$('band-look').disabled
      && /02:00:00:00:99:AB/.test($('band-found').children[1].textContent));
    await test('choose one', async () => {
      $('band-found').querySelector('button').click();
      await answer();
    }, () => /waiting to be let in by Rehearsal room/i.test($('band-now').textContent) || state.band.state === 'in');
    await test('in its band', null, () => state.band.state === 'in' && /In the band of Rehearsal room \(QuantumBand-12AB\)/.test($('band-now').textContent)
      && /192\.168\.4\.3 and http:\/\/quantumsid-ab12\.local/.test($('band-now').textContent) && /in a band/.test($('wifi-now').textContent) && !seen('fallback'));
    await test('only the one with that address is chosen', null, () => state.band.id === '0200000012AB'
      && [...$('band-found').children].map((li) => /chosen/.test(li.textContent)).join() === 'true,false,false');
    await test('choose it again to start over', async () => {
      $('band-found').querySelector('button').click();
      await until(() => $('ask').open && /Start over/.test($('ask').textContent));
      await answer();
      await until(() => state.band.state !== 'in');
    }, () => state.band.state === 'in');
    await test('who plays', null, () => /the main board/.test($('band-plays').textContent));
    await test('what the main board plays is in the list', null, () => {
      received(2, 0x90, 61, 99);
      received(2, 0x80, 61, 0);
      return /main board/.test($('monitor').firstChild.textContent);
    });
    await test('its keyboard counts while none is plugged in here', () => server('/__plug?0'), () => plugged()
      && $('midi-title').textContent === 'Stage 61, at the main board' && keysName() === 'Stage 61');
    const asksFor = () => mapper?.step === 'wait' && mapper.asked < Infinity && state.midi.learning && sameTarget(state.midi.learning, mapper.what);
    const far = (messages) => server('/__midi?' + messages);
    const iconOf = (target) => marks.get(mapped(target));
    location.hash = '#sounds';
    await until(() => !$('sounds-screen').hidden);
    await test('a knob icon waits for the keyboard at the main board', () => iconOf('field filter_release').click(), () => asksFor()
      && /Turn a knob/.test($('mapper-body').textContent) && !/No keyboard/.test($('mapper-body').textContent));
    await test('its knob is mapped', () => far('b0,21,10;b0,21,40'), () => mapper?.step === 'set'
      && midi.maps.some((m) => m.source === 'controller' && m.number === 21 && m.name === 'filter_release'));
    await test('and a key of it', async () => {
      closeMapper();
      await until(() => !state.midi.learning);
      iconOf('field osc1_filter').click();
      await until(asksFor);
      await far('90,61,80;80,61,0');
    }, () => mapper?.step === 'set' && midi.maps.some((m) => m.source === 'key' && m.number === 61 && m.name === 'osc1_filter'));
    await test('both are in the profile of that keyboard', null, () => activeProfile().device === 'Stage 61');
    await test('the keyboard goes to another instrument while the dialog waits', async () => {
      closeMapper();
      iconOf('field glide').click();
      await until(asksFor);
      await server('/__far?0');
    }, () => mapper?.step === 'none' && /does not play this one now/.test($('mapper-body').textContent) && /page of the main board/.test($('mapper-body').textContent)
      && /does not play this one now/.test($('mapper-said').textContent));
    await test('and comes back', () => server('/__far?1'), asksFor);
    closeMapper();
    await test('without room for its profile', async () => {
      await server('/__guest?1');
      location.hash = '#midi';
      await until(() => !$('midi-screen').hidden);
    }, () => /has no profile here/.test($('profile-problem').textContent) && !$('profile-problem').hidden
      && ['rename', 'duplicate', 'copy', 'delete'].every((what) => document.querySelector('[data-profile="' + what + '"]').disabled));
    await server('/__guest?0');
    location.hash = '#settings';
    await until(() => seen('band-part'));
    await test('and the own one goes first', () => server('/__plug?1'), () => plugged() && keysName() === 'Mini Keys 25'
      && !midi.maps.some((m) => m.name === 'osc1_filter' && m.source === 'key'));
    await test('the one at the main board has its knobs again', () => server('/__plug?0'), () => activeProfile().device === 'Stage 61'
      && midi.maps.some((m) => m.source === 'controller' && m.number === 21 && m.name === 'filter_release')
      && midi.maps.some((m) => m.source === 'key' && m.number === 61 && m.name === 'osc1_filter'));
    await server('/__plug?1');
    await test('leave the band', async () => {
      $('band-forget').click();
      await answer();
    }, () => !state.band.network && state.wifi.joined && !seen('band-forget'));
    await test('and solo again', () => set(document.querySelector('input[name="band"][value="0"]'), true), () => state.settings.band === 0 && !seen('band-more'));
    await test('module facts', null, () => /1\.2 ms/.test($('module-facts').textContent));
    await runGuide();
    await test('lost connection is shown', () => socket.close(), () => !$('offline').hidden);
    await test('and comes back', null, () => $('offline').hidden && socket);
    // Started with --skin, the band's skin is there from the start: first that, then the band lets go
    // of it and the own picks are tried as without it
    const bandSkin = SKIN.list.find((s) => s[0] === state.settings.skin);
    if (bandSkin) {
      await test('the skin of the band is there from the start, and the sheet cannot change it', () => $('skin-key').click(),
        () => document.documentElement.dataset.skin === bandSkin[1] && $('skins')?.open && $$('#skins .skin-card').every((b) => b.matches(':disabled, [aria-disabled="true"]')));
      await test('the band lets go of it', () => act('/api/settings', { skin: 0 }), () => !$$('#skins .skin-card')[0].disabled);
      $('skins-close').click();
      await until(() => !$('skins').open);
    }
    await test('the Skin key opens a sheet with every skin', () => $('skin-key').click(), () => $('skins')?.open && $$('#skins .skin-card').length === SKIN.list.length
      && $('skin-key').getAttribute('aria-expanded') === 'true');
    await test('for a screen reader the skins are one group of radio buttons, with the small line as description', null, () => {
      const cards = $$('#skins [role="radiogroup"] .skin-card');
      const said = (b, how) => $(b.getAttribute(how))?.textContent;
      return cards.length === SKIN.list.length && $$('#skins [role="radiogroup"]').length === 1
        && cards.every((b, i) => b.getAttribute('role') === 'radio' && said(b, 'aria-labelledby') === SKIN.list[i][2] && said(b, 'aria-describedby') === SKIN.list[i][3]
          && b.querySelector('.skin-look').getAttribute('aria-hidden') === 'true')
        && cards.filter((b) => b.getAttribute('aria-checked') === 'true').length === 1 && cards.filter((b) => b.tabIndex === 0).length === 1
        && document.activeElement.getAttribute('aria-checked') === 'true';
    });
    await test('the skins for colour blind eyes are a group with the heading as its name, and the count goes through all', null, () => {
      const group = document.querySelector('#skins [role="radiogroup"] [role="group"]');
      const inside = [...group.querySelectorAll('.skin-card')].map((b) => b.dataset.pick).join(' ');
      return inside === 'protan deutan tritan nocolor' && $(group.getAttribute('aria-labelledby')).textContent === 'For colour blind eyes'
        && $$('#skins .skin-card').every((b, i, all) => b.getAttribute('aria-posinset') === String(i + 1) && b.getAttribute('aria-setsize') === String(all.length));
    });
    await test('the sheet says that a pick shows at once', null, () => /at once, there is no OK/.test($('skins-about').textContent) && $('skins').getAttribute('aria-describedby') === 'skins-about');
    await test('the arrow keys pick the next skin and go round', () => {
      SKIN.pick('default');
      document.querySelector('#skins [data-pick="default"]').focus();
      document.activeElement.dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowLeft', bubbles: true, cancelable: true }));
    }, () => document.documentElement.dataset.skin === 'nocolor' && document.activeElement.dataset.pick === 'nocolor' && document.activeElement.tabIndex === 0);
    await test('a pick changes the page and this browser keeps it', () => document.querySelector('#skins [data-pick="light"]').click(),
      () => document.documentElement.dataset.skin === 'light' && localStorage.getItem('qsid-skin') === 'light' && getComputedStyle(document.body).color === 'rgb(34, 28, 23)'
        && $($('skin-key').getAttribute('aria-describedby')).textContent === 'Now Light');
    await test('the skin of the band goes first, and cannot be changed here', () => act('/api/settings', { skin: 4 }),
      () => document.documentElement.dataset.skin === 'amber' && $$('#skins .skin-card').every((b) => b.matches(':disabled, [aria-disabled="true"]')) && /Amber CRT/.test($('skins-about').textContent));
    await test('the card that has the focus keeps it, and does nothing', () => {
      document.activeElement.click();
      document.activeElement.dispatchEvent(new KeyboardEvent('keydown', { key: 'End', bubbles: true, cancelable: true }));
    }, () => document.activeElement.matches('.skin-card') && localStorage.getItem('qsid-skin') === 'light');
    await test('without it the own pick is back', () => act('/api/settings', { skin: 0 }), () => document.documentElement.dataset.skin === 'light' && !$$('#skins .skin-card')[0].disabled);
    await test('the sheet closes, and the Skin key has the focus and its name', () => $('skins-close').click(), () => !$('skins').open && $('skin-key').getAttribute('aria-expanded') === 'false'
      && document.activeElement === $('skin-key') && $('skin-key').querySelector('.word').textContent === 'Skin' && getComputedStyle($('skin-key').querySelector('.word')).display !== 'none');
    await test('the header names the firmware and its build', null, () => $('fw-tag').textContent === state.system.version + ' ' + state.system.build
      && $('version').textContent === $('fw-tag').textContent && seen('fw-tag'));
    for (const screen of ['play', 'sounds', 'midi', 'settings']) {
      await test(screen + ' is not wider than the window', async () => { location.hash = '#' + screen; await wait(400); },
        () => document.documentElement.scrollWidth <= innerWidth);
    }
    location.hash = '#play';
    await test('no skin moves a control or makes it smaller', () => skinsKeepTheLayout(['play', 'sounds', 'midi', 'settings']), () => true);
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
