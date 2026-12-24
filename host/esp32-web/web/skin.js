/*
 * skin.js
 * Description: picks the skin of the page: the Skin key in the header, the sheet with a picture of each,
 *              what this browser picked, and the skin that the band sets for every instrument
 * Status: complete on the page. The band's message to the instruments is not built, see docs/band-protocol.md
 * Required: skins.css, setOff() of app.js once the sheet is open, and in index.html a <button id="skin-key">
 *           in the header. Loaded in <head>, so that the page never shows another skin first
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const SKIN = (() => {
  // number, id, name, what it looks like. The number is stored by the boards, in the setting "skin"
  // and in the message of the band: it never changes, and a new skin takes the next one. 0 is none
  const LIST = [
    [1, 'default', 'Default', 'Charcoal, lit orange keys, black scopes'],
    [2, 'light', 'Light', 'Paper and ink, light scopes'],
    [3, 'dark', 'Dark', 'Neutral greys, keys lit blue'],
    [4, 'amber', 'Amber CRT', 'One glowing phosphor'],
    [5, 'synthwave', 'Synthwave', 'Purple night, hot pink, a sunset'],
    [6, 'contrast', 'High contrast', 'White and yellow on black, thick focus ring'],
    [7, 'c64', 'C64 blue', 'The blue screen and its frame'],
    [8, 'dune', 'Dune', 'Sand, spice orange'],
    [9, 'engage', 'Engage', 'A starship console, rounded bars'],
    [10, 'tendo', 'Tendo', 'Grey console plastic, red keys'],
    [11, 'bleton', 'Bleton', 'Flat studio greys, square corners'],
    [12, 'fruitfun', 'Fruit Fun', 'Slate, orange keys, green lights'],
    [13, 'quantum', 'Quantum', 'Thin blue lines in the dark'],
    // For colour blind eyes, one for each kind, each picked as that kind sees it
    [14, 'protan', 'Red-green, red weak', 'Protanopia and protanomaly, red looks dark'],
    [15, 'deutan', 'Red-green, green weak', 'Deuteranopia and deuteranomaly, the most common kind'],
    [16, 'tritan', 'Blue-yellow, blue weak', 'Tritanopia and tritanomaly, blue looks like green'],
    [17, 'nocolor', 'No colour at all', 'Achromatopsia, dim for eyes that light dazzles'],
  ];
  const EYES = 14;  // from this number on: for colour blind eyes, under a heading of their own in the sheet
  const STORE = 'qsid-skin';
  const root = document.documentElement;
  const byId = new Map(LIST.map((s) => [s[1], s]));
  const byNumber = new Map(LIST.map((s) => [s[0], s]));

  let own = 'default';   // what this browser picked
  let band = 0;          // what the band set for every instrument, 0 for none
  let mainBoard = false; // this page is the main board's: it sets the band's
  let sendBand = null;   // how the main board's page tells its board
  let sheet = null;      // the dialog with the skins, made at the first open
  let now = null;        // what a screen reader says after the name of the Skin key, also when the sheet closes
  try {
    own = byId.has(localStorage.getItem(STORE)) ? localStorage.getItem(STORE) : 'default';
  } catch (e) { /* storage may be off, then it is only for this visit */ }

  // On an instrument the band's skin goes first. On the main board the browser's own does
  const shown = () => (!mainBoard && byNumber.has(band) ? byNumber.get(band)[1] : own);

  // The colour of the browser's own bar, where it has one, follows the header
  function paintBar() {
    const meta = document.querySelector('meta[name="theme-color"]');
    const top = getComputedStyle(root).getPropertyValue('--top').trim();
    if (meta && top) meta.content = top;
  }

  function apply() {
    const id = shown();
    if (root.dataset.skin === id) return;
    root.dataset.skin = id;
    if (document.body) paintBar();
    dispatchEvent(new Event('skin'));  // drawings on canvases take their colours again
    mark();
  }
  apply();

  // One of a group of radio buttons: a screen reader says the name, then the small line
  function card([, id, name, about]) {
    const b = document.createElement('button');
    b.type = 'button';
    b.setAttribute('role', 'radio');
    b.setAttribute('aria-labelledby', 'skin-name-' + id);
    b.setAttribute('aria-describedby', 'skin-about-' + id);
    b.className = 'skin-card';
    b.dataset.pick = id;
    const look = document.createElement('span');
    look.className = 'skin-look';
    look.dataset.skin = id;
    look.setAttribute('aria-hidden', 'true');
    for (const part of ['h', 'p', 'k', 'l', 't', 'q', 's']) look.appendChild(document.createElement('i')).className = part;
    const words = document.createElement('span');
    for (const [tag, part, said] of [['b', 'name', name], ['small', 'about', about]]) {
      const line = words.appendChild(document.createElement(tag));
      line.id = 'skin-' + part + '-' + id;
      line.textContent = said;
    }
    b.append(look, words);
    b.addEventListener('click', () => pick(id));
    return b;
  }

  function build() {
    sheet = document.createElement('dialog');
    sheet.id = 'skins';
    sheet.setAttribute('aria-labelledby', 'skins-title');
    sheet.setAttribute('aria-describedby', 'skins-about');
    sheet.innerHTML = '<div><div class="bar"><h2 id="skins-title">Skin</h2><button class="key" type="button" id="skins-close">Close</button></div>'
      + '<p class="quiet" id="skins-about"></p><div class="skin-all" role="radiogroup" aria-labelledby="skins-title"><div class="skin-grid"></div>'
      + '<h3 id="skins-eyes">For colour blind eyes</h3><p class="quiet">Not sure which one? Red-green, green weak is the most common kind.</p>'
      + '<div class="skin-grid"></div></div>'
      + '<div class="skin-band" hidden><h3>Every instrument</h3><p id="skins-band-now"></p>'
      + '<div class="bar"><button class="key" type="button" id="skins-band-use"></button>'
      + '<button class="key" type="button" id="skins-band-free">Let each instrument keep its own</button></div></div></div>';
    const [looks, eyes] = sheet.querySelectorAll('.skin-grid');
    for (const skin of LIST) (skin[0] < EYES ? looks : eyes).append(card(skin));
    // The arrow keys pass the heading by, so a screen reader says it on the way into this group
    eyes.setAttribute('role', 'group');
    eyes.setAttribute('aria-labelledby', 'skins-eyes');
    sheet.querySelectorAll('.skin-card').forEach((b, i, all) => {  // still one row to count through
      b.setAttribute('aria-posinset', i + 1);
      b.setAttribute('aria-setsize', all.length);
    });
    sheet.querySelector('.skin-all').addEventListener('keydown', step);
    // The pages listen on the window. What is pressed in here is not for them: the Looper took Escape and wrote notes
    sheet.addEventListener('keydown', (e) => e.stopPropagation());
    sheet.querySelector('#skins-close').addEventListener('click', () => sheet.close());
    sheet.addEventListener('close', () => {
      const key = document.getElementById('skin-key');
      if (key) { key.setAttribute('aria-expanded', 'false'); key.focus(); }
    });
    sheet.addEventListener('click', (e) => { if (e.target === sheet) sheet.close(); });  // a tap beside it
    sheet.querySelector('#skins-band-use').addEventListener('click', () => sendBand && sendBand(byId.get(own)[0]));
    sheet.querySelector('#skins-band-free').addEventListener('click', () => sendBand && sendBand(0));
    document.body.appendChild(sheet);
    mark();
  }

  // The arrow keys go through the skins and pick, as in every group of radio buttons
  function step(e) {
    const cards = [...sheet.querySelectorAll('.skin-card:not(:disabled, [aria-disabled="true"])')];
    const at = cards.indexOf(e.target.closest('.skin-card'));
    const to = { ArrowRight: at + 1, ArrowDown: at + 1, ArrowLeft: at - 1, ArrowUp: at - 1, Home: 0, End: cards.length - 1 }[e.key];
    if (at < 0 || to === undefined || e.altKey || e.ctrlKey || e.metaKey) return;
    e.preventDefault();
    const next = cards[(to + cards.length) % cards.length];
    pick(next.dataset.pick);
    next.focus();
  }

  function tell() {
    if (now) now.textContent = 'Now ' + byId.get(shown())[2];
  }

  function mark() {
    tell();
    if (!sheet) return;
    const id = shown();
    const held = !mainBoard && byNumber.has(band);
    for (const b of sheet.querySelectorAll('.skin-card')) {
      b.setAttribute('aria-checked', String(b.dataset.pick === id));
      b.tabIndex = b.dataset.pick === id ? 0 : -1;  // one stop for the Tab key, the arrows do the rest
      setOff(b, held);
    }
    sheet.querySelector('#skins-about').textContent = held
      ? 'Your band shows ' + byNumber.get(band)[2] + ' on every instrument. It is changed on the page of the main board.'
      : mainBoard ? 'Your pick shows at once, there is no OK. This browser keeps it. The key below shows it on every instrument too.'
        : 'Your pick shows at once, there is no OK. This browser keeps it.';
    const part = sheet.querySelector('.skin-band');
    part.hidden = !mainBoard;
    if (mainBoard) {
      // A number this page does not know came from a later firmware. An instrument that does not
      // know it either does as with none, see Skin in docs/band-protocol.md
      sheet.querySelector('#skins-band-now').textContent = byNumber.has(band)
        ? 'Every instrument shows ' + byNumber.get(band)[2] + '.'
        : band ? 'The band has skin number ' + band + ', which this page does not know. An instrument that does not know it either shows what its own page picked.'
          : 'Each instrument shows what its own page picked.';
      const use = sheet.querySelector('#skins-band-use');
      use.textContent = 'Use ' + byId.get(own)[2] + ' on every instrument';
      setOff(use, band === byId.get(own)[0]);  // the key that was pressed keeps the focus
      setOff(sheet.querySelector('#skins-band-free'), !band);
    }
  }

  function pick(id) {
    if (!byId.has(id)) return;
    own = id;
    try { localStorage.setItem(STORE, id); } catch (e) { /* only for this visit */ }
    apply();
    mark();
  }

  function open() {
    if (!sheet) build();
    mark();
    sheet.showModal();
    document.getElementById('skin-key')?.setAttribute('aria-expanded', 'true');
    (sheet.querySelector('.skin-card[aria-checked="true"]:not(:disabled)') || sheet.querySelector('#skins-close')).focus();
  }

  addEventListener('DOMContentLoaded', () => {
    const key = document.getElementById('skin-key');
    if (key) {
      key.setAttribute('aria-expanded', 'false');
      key.addEventListener('click', open);
      now = document.createElement('span');
      now.id = 'skin-now';
      now.hidden = true;  // a description is said all the same
      document.body.appendChild(now);
      key.setAttribute('aria-describedby', now.id);
      tell();
    }
    paintBar();
  });

  return {
    list: LIST,
    // From the state of the board: the band's skin, a number of LIST or 0
    band(number) {
      const n = Number(number) || 0;
      if (n === band) return;
      band = n;
      apply();
      mark();
    },
    // The main board's page: its own pick stays, and send(number) sets the band's
    mainBoard(send) {
      mainBoard = true;
      sendBand = send;
      apply();
      mark();
    },
    pick,
    open,
    get shown() { return shown(); },
  };
})();
