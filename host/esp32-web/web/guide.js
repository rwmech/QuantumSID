/*
 * guide.js
 * Description: the guided tours of a page: a guide mark in a corner of each area, a Guide key in
 *              the header with a sheet of all tours, and the offer of a tour on the first visit
 * Status: complete
 * Required: tours.js before it (GUIDE and TOURS, made by docs/manuals/tools/manual.py from the
 *           manual), guide.css. Works on the page of the SID and on the page of the main board.
 *
 * The tour only points and explains. It never presses anything that sounds, and it lays nothing
 * over the page that takes a pointer or a key away from it: the dark around the control lets
 * every click through, and of the keys it only takes the arrows, and only where they move
 * nothing else. Changing to another screen lets go of the keys held on the screen piano, so a
 * tour of another screen does not start while one is held.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const guide = (() => {
  const tours = typeof TOURS === 'undefined' ? [] : TOURS;
  const about = typeof GUIDE === 'undefined' ? { name: document.title, manual: '' } : GUIDE;
  const NS = 'http://www.w3.org/2000/svg';
  const byId = (id) => document.getElementById(id);
  const make = (tag, props = {}, ...children) => {
    const e = document.createElement(tag);
    for (const [key, value] of Object.entries(props)) {
      if (key in e) e[key] = value;
      else e.setAttribute(key, value);
    }
    e.append(...children);
    return e;
  };
  // An area with display: contents has no box of its own, its children have
  function rectOf(node) {
    if (node.getClientRects().length) return node.getBoundingClientRect();
    const boxes = [...node.children].map((c) => c.getClientRects().length && c.getBoundingClientRect()).filter((r) => r && (r.width || r.height));
    if (!boxes.length) return null;
    const left = Math.min(...boxes.map((r) => r.left));
    const top = Math.min(...boxes.map((r) => r.top));
    return new DOMRect(left, top, Math.max(...boxes.map((r) => r.right)) - left, Math.max(...boxes.map((r) => r.bottom)) - top);
  }
  const shown = (node) => !!node && !!rectOf(node)
    && (node.getClientRects().length ? node.checkVisibility({ visibilityProperty: true }) : [...node.children].some((c) => c.checkVisibility({ visibilityProperty: true })));
  const find = (selector) => {
    try {
      return selector ? document.querySelector(selector) : null;
    } catch (e) {
      return null;
    }
  };
  // Keys held on the screen piano or the computer keyboard, on the page of the SID
  const holding = () => typeof heldKeys !== 'undefined' && heldKeys.size > 0;

  // What this browser remembers. Without storage it lasts until the page closes.
  const memory = new Map();
  const KEY = 'quantumsid-guide-offered';
  const offered = () => {
    if (memory.has(KEY)) return true;
    try {
      return localStorage.getItem(KEY) !== null;
    } catch (e) {
      return false;
    }
  };
  const answer = (how) => {
    memory.set(KEY, how);
    try {
      localStorage.setItem(KEY, how);
    } catch (e) { /* memory has it */ }
  };

  // A signpost, drawn on the grid of 12 by 9 that all icons of the page use
  function mark() {
    const svg = document.createElementNS(NS, 'svg');
    svg.setAttribute('viewBox', '0 0 12 9');
    svg.setAttribute('aria-hidden', 'true');
    const path = document.createElementNS(NS, 'path');
    path.setAttribute('d', 'M4 0h6v1h-6zM4 1h7v1h-7zM4 2h6v1h-6zM1 3h6v1h-6zM0 4h7v1h-7zM1 5h6v1h-6zM5 6h2v2h-2zM3 8h6v1h-6z');
    svg.append(path);
    return svg;
  }

  // The tour that is open --------------------------------------------------

  let tour = null;      // the one open
  let at = 0;           // its step, -1 for the words before the first one
  let target = null;    // what the step points at
  let cameFrom = null;  // focus before the tour, gets it back afterwards
  let tabsBefore = [];  // tabs that were chosen, chosen again afterwards
  let opened = [];      // what the tour opened to show a control, closed again afterwards
  let drawn = '';       // where spot and card are, so that a frame with no change costs nothing
  let frame = 0;        // the one frame asked for, 0 while none is: one loop, whatever happens
  const spot = make('div', { id: 'guide-spot', hidden: true });
  const card = make('div', { id: 'guide-card', role: 'dialog', 'aria-labelledby': 'guide-title', hidden: true });
  const count = make('p', { id: 'guide-count' });
  // Each step puts the focus here, so that a screen reader reads it with the words below. Enter goes on
  const title = make('h2', { id: 'guide-title', tabIndex: -1, 'aria-describedby': 'guide-count guide-text' });
  const words = make('p', { id: 'guide-text' });
  const back = make('button', { type: 'button', className: 'key', textContent: 'Back' });
  const next = make('button', { type: 'button', className: 'key strong', textContent: 'Next' });
  const close = make('button', { type: 'button', className: 'guide-x', textContent: '\u00d7', 'aria-label': 'Close the guide' });
  card.append(make('div', { className: 'guide-head' }, count, close), title, words, make('div', { className: 'guide-keys' }, back, next));

  // Where the focus goes when nothing else is left to take it. The small pages have no <main>
  function toPage() {
    const page = byId('main') || document.querySelector('body > h1');
    if (!page) return;
    if (!page.hasAttribute('tabindex')) page.tabIndex = -1;
    page.style.outline = 'none';
    page.focus({ preventScroll: true });
  }

  // Empty once the tour has ended, so that a late click or key does nothing
  const steps = () => (tour ? tour.steps : []);

  function show(where) {
    if (!tour) return;
    let step = where;
    // Steps whose control is not on the screen now are left out, in the direction of travel
    for (const way = where >= at ? 1 : -1; step >= 0 && step < steps().length; step += way) {
      const s = steps()[step];
      // What opens the way to it, one after the other: a panel, then a tab in it
      let node = find(s.target);
      for (const way of (s.show || '').split('|').filter(Boolean)) {
        if (shown(node)) break;
        const opener = find(way);
        // A key that opens and closes is pressed only to open
        if (opener && shown(opener) && opener.getAttribute('aria-expanded') !== 'true' && !opener.closest('details[open] > summary')) {
          if (!opened.includes(opener)) opened.push(opener);
          opener.click();
        }
        node = find(s.target);
      }
      if (shown(node) || !s.optional) break;
    }
    if (step >= steps().length) return end();
    at = Math.max(-1, step);
    const s = at < 0 ? null : steps()[at];
    target = s ? find(s.target) : find(tour.area);
    if (!shown(target)) target = null;
    const total = steps().length;
    count.textContent = at < 0 ? tour.title : 'Step ' + (at + 1) + ' of ' + total;
    title.textContent = s ? s.title : tour.title;
    words.textContent = s ? s.text : tour.intro;
    back.disabled = at < 0;
    next.textContent = at === total - 1 ? 'Done' : at < 0 ? 'Start' : 'Next';
    card.dataset.step = s ? s.id : tour.id;
    const into = target && (target.getClientRects().length ? target : target.firstElementChild);
    if (into) into.scrollIntoView({ block: 'nearest', inline: 'nearest' });
    if (into && !inView(rectOf(target))) into.scrollIntoView({ block: 'center', inline: 'nearest' });
    drawn = '';
    place();
    if (!frame) frame = requestAnimationFrame(follow);
    title.focus({ preventScroll: true });
  }

  // Spot and card follow their control while the page moves under them, once a frame
  function follow() {
    frame = 0;
    if (!tour) return;
    place();
    frame = requestAnimationFrame(follow);
  }

  // Not under the header that stays on top, nor under the bars at the bottom
  function inView(r) {
    const floor = innerHeight - bottomBars();
    return r.top >= topBar() && r.bottom <= floor;
  }
  // What stays on top while the page scrolls: the clock of the main board, the name of a sound
  const topBar = () => {
    let low = 0;
    for (const bar of document.querySelectorAll('header.top, .transport, .patch-pick.stuck')) {
      if (!shown(bar) || !/sticky|fixed/.test(getComputedStyle(bar).position) || (target && bar.contains(target))) continue;
      const r = bar.getBoundingClientRect();
      if (r.top <= 1) low = Math.max(low, r.bottom);
    }
    return low;
  };
  function bottomBars() {
    let high = 0;
    for (const bar of document.querySelectorAll('footer.deck, #keys')) {
      if (!shown(bar) || getComputedStyle(bar).position !== 'fixed') continue;
      high = Math.max(high, innerHeight - bar.getBoundingClientRect().top);
    }
    return target && target.closest('footer.deck, #keys') ? 0 : high;
  }

  function place() {
    if (!tour) return;
    const r = target && target.isConnected ? rectOf(target) : null;
    const key = r ? [r.left, r.top, r.width, r.height].map(Math.round).join() : 'none';
    const now = key + ',' + innerWidth + ',' + innerHeight + ',' + card.offsetHeight;
    if (now !== drawn) {
      drawn = now;
      const pad = 6;
      spot.hidden = false;
      card.hidden = false;
      if (r) {
        Object.assign(spot.style, { left: r.left - pad + 'px', top: r.top - pad + 'px', width: r.width + 2 * pad + 'px', height: r.height + 2 * pad + 'px' });
        spot.classList.remove('none');
      } else {
        Object.assign(spot.style, { left: innerWidth / 2 + 'px', top: innerHeight / 2 + 'px', width: '0px', height: '0px' });
        spot.classList.add('none');
      }
      // Below, above, right or left of the control, whichever has room, else over its lower part
      const w = card.offsetWidth;
      const h = card.offsetHeight;
      const gap = 14;
      const fit = (x, y) => x >= 8 && y >= 8 && x + w <= innerWidth - 8 && y + h <= innerHeight - 8;
      const side = (x) => Math.min(Math.max(8, x), innerWidth - w - 8);
      let x = (innerWidth - w) / 2;
      let y = (innerHeight - h) / 2;
      if (r) {
        const tries = [
          [side(r.left), r.bottom + pad + gap],
          [side(r.left), r.top - pad - gap - h],
          [r.right + pad + gap, Math.max(8, r.top)],
          [r.left - pad - gap - w, Math.max(8, r.top)],
        ];
        const good = tries.find(([tx, ty]) => fit(tx, ty));
        if (good) [x, y] = good;
        else [x, y] = [side(r.left), Math.min(innerHeight - h - 8, Math.max(8, r.bottom - h))];
      }
      card.style.left = Math.round(x) + 'px';
      card.style.top = Math.round(y) + 'px';
    }
  }

  function start(chosen, from = -1) {
    sheet.hidePopover?.();
    if (tour) end(true);
    const area = find(chosen.area);
    if (!shown(area) && chosen.go) {
      if (holding()) {
        if (typeof toast === 'function') toast('Let go of the keys first. The guide waits.');
        return false;
      }
      location.hash = chosen.go;
      let tries = 0;
      const wait = () => {
        if (shown(find(chosen.area))) start(chosen, from);
        else if (++tries < 20) setTimeout(wait, 50);
      };
      setTimeout(wait, 50);
      return true;
    }
    if (typeof hideHelp === 'function') hideHelp();  // or the first Escape would be for that, without a word
    offer.hidden = true;
    if (!offered()) answer('took');  // a tour started any way is an answer to the offer
    tour = chosen;
    at = from;
    cameFrom = document.activeElement;
    tabsBefore = [...document.querySelectorAll('[role="tab"][aria-selected="true"]')];
    opened = [];
    document.body.append(spot, card);
    document.body.dataset.guide = chosen.id;
    show(from);
    return true;
  }

  function end(quiet) {
    if (!tour) return;
    const inside = card.contains(document.activeElement);
    tour = null;
    target = null;
    cancelAnimationFrame(frame);
    frame = 0;
    spot.hidden = true;
    card.hidden = true;
    delete document.body.dataset.guide;
    // All as it was, as clicks would put it, so that the page keeps what it stores of them: first
    // the tabs, while what holds them is still open, then what the tour opened, the last first
    for (const tab of tabsBefore) if (tab.isConnected && tab.getAttribute('aria-selected') !== 'true' && shown(tab)) tab.click();
    for (const opener of opened.reverse()) {
      if (!opener.isConnected || !shown(opener)) continue;
      const fold = opener.closest('details > summary') && opener.closest('details');
      if (fold ? fold.open : opener.getAttribute('aria-expanded') === 'true') opener.click();
    }
    opened = [];
    if (!quiet && cameFrom && cameFrom.isConnected && cameFrom !== document.body) cameFrom.focus({ preventScroll: true });
    if (inside && (quiet || document.activeElement !== cameFrom || cameFrom === document.body)) toPage();
  }

  back.addEventListener('click', () => show(at - 1));
  next.addEventListener('click', () => (at === steps().length - 1 ? end() : show(at + 1)));
  close.addEventListener('click', () => end());

  // Only the arrows and Escape, and the arrows only where they do nothing else
  const busy = (t) => t.closest?.('input, select, textarea, [role="slider"], [role="tablist"], [role="listbox"], [role="menu"], [role="radiogroup"], [popover]:not(#guide-sheet), #sound-list, #piano, [contenteditable="true"], dialog');
  addEventListener('keydown', (e) => {
    if (!tour || e.ctrlKey || e.altKey || e.metaKey) return;
    if (e.key === 'Escape') {
      end();
      return;
    }
    if (e.key === 'Tab') {  // stays in the card, which is at the end of the page
      const keys = [close, back, next].filter((k) => !k.disabled), at = e.shiftKey ? 0 : keys.length - 1;
      if (document.activeElement !== keys[at]) return;
      keys[keys.length - 1 - at].focus();
      e.preventDefault();
      return;
    }
    if (e.key === 'Enter' && e.target === title) {
      e.preventDefault();
      next.click();
      return;
    }
    if (busy(e.target) && !card.contains(e.target)) return;
    if (e.key === 'ArrowRight') next.click();
    else if (e.key === 'ArrowLeft' && !back.disabled) back.click();
    else return;
    e.preventDefault();
  });
  addEventListener('resize', () => { drawn = ''; });

  // The sheet with all tours ----------------------------------------------

  const sheet = make('div', { id: 'guide-sheet', popover: 'auto', role: 'dialog', 'aria-labelledby': 'guide-sheet-title' });
  function buildSheet() {
    const groups = new Map();
    for (const t of tours) {
      if (!groups.has(t.group)) groups.set(t.group, []);
      groups.get(t.group).push(t);
    }
    const head = make('div', { className: 'guide-head' },
      make('h2', { id: 'guide-sheet-title', textContent: 'Guide', tabIndex: -1 }),
      make('button', { type: 'button', className: 'guide-x', textContent: '\u00d7', 'aria-label': 'Close', popoverTargetElement: sheet, popoverTargetAction: 'hide' }));
    const intro = make('p', { className: 'quiet', textContent: 'A short walk through one part of the page. It only points and explains, nothing you hold or hear stops. The same mark sits in a corner of each part.' });
    sheet.replaceChildren(head, intro);
    for (const [group, list] of groups) {
      sheet.append(make('h3', { textContent: group }));
      const ul = make('ul');
      for (const t of list) {
        const go = make('button', { type: 'button', className: 'guide-pick' }, make('b', { textContent: t.title }), make('span', { textContent: t.steps.length + (t.steps.length === 1 ? ' step' : ' steps') }));
        go.dataset.tour = t.id;
        go.addEventListener('click', () => start(t));
        ul.append(make('li', {}, go));
      }
      sheet.append(ul);
    }
    if (about.manual) sheet.append(make('p', { className: 'quiet', textContent: about.manual }));
  }
  // The browser neither moves the focus into it nor closes it for who leaves it with Tab. Closed from
  // inside, it gives the focus back to the key by itself
  sheet.addEventListener('toggle', (e) => { if (e.newState === 'open') byId('guide-sheet-title').focus({ preventScroll: true }); });
  sheet.addEventListener('focusout', (e) => { if (e.relatedTarget && !sheet.contains(e.relatedTarget) && sheet.matches(':popover-open')) sheet.hidePopover(); });
  sheet.addEventListener('keydown', (e) => {
    if (e.key !== 'Escape') return;
    e.preventDefault();
    e.stopPropagation();
    sheet.hidePopover();
  });

  // The marks in the corners ----------------------------------------------

  function placeMarks() {
    for (const t of tours) {
      if (document.querySelector('.guide-go[data-tour="' + t.id + '"]')) continue;
      const area = find(t.area);
      if (!area) continue;
      const go = make('button', { type: 'button', className: 'guide-go', title: 'Guide: ' + t.title, 'aria-label': 'Guide: ' + t.title });
      go.dataset.tour = t.id;
      go.append(mark());
      go.addEventListener('click', (e) => {
        e.stopPropagation();
        start(t);
      });
      const after = find(t.icon);
      if (after) {
        go.classList.add('beside');
        if (t.inside) after.append(go);
        else after.after(go);
      } else {
        if (getComputedStyle(area).position === 'static') area.classList.add('guide-room');
        go.classList.add('corner');
        area.append(go);
      }
    }
  }

  // The offer on the first visit ------------------------------------------

  const hint = make('p', { className: 'guide-hint', role: 'status' });  // for a screen reader, on the page before it has words
  const offer = make('div', { id: 'guide-offer', role: 'region', 'aria-label': 'Guide', hidden: true });
  function buildOffer() {
    const yes = make('button', { type: 'button', className: 'key strong', textContent: 'Show me around' });
    const no = make('button', { type: 'button', className: 'key', textContent: 'No, thanks' });
    const sample = make('span', { className: 'guide-go sample' }, mark());
    offer.append(make('p', {}, make('b', { textContent: 'New to ' + about.name + '?' })),
      make('p', {}, 'Each part of this page has a short guide. It sits behind this mark ', sample, ' in a corner, and Guide at the top lists them all.'),
      make('div', { className: 'guide-keys' }, no, yes));
    yes.addEventListener('click', () => {
      answer('yes');
      toPage();
      offer.hidden = true;
      const first = tours.find((t) => shown(find(t.area)));
      if (first) start(first);
      else sheet.showPopover();
    });
    no.addEventListener('click', () => {
      answer('no');
      toPage();
      offer.hidden = true;
    });
    // Under the header, where it stands in the page when the window is narrow, see guide.css. The
    // small pages of the synth and the bridge have no <main>: there under their heading
    const main = document.querySelector('main'), heading = document.querySelector('body > h1');
    if (main) main.before(offer);
    else if (heading) heading.after(offer);
    else document.body.append(offer);
  }
  // Once, and not over the first Wi-Fi setup or a question that is open
  function maybeOffer() {
    if (offered() || tour || document.body.dataset.setup !== undefined || document.querySelector('dialog[open]')) return;
    if (!tours.some((t) => shown(find(t.area)))) return;
    offer.hidden = false;
    // Said once: what this page is, and that there is a guide
    hint.textContent = (document.querySelector('meta[name="description"]')?.content || about.name) + ' New here? Show me around, near the top of the page, starts a short guide.';
    setTimeout(() => { hint.textContent = ''; }, 15000);
  }

  function init() {
    if (!tours.length) return;
    const key = make('button', { type: 'button', id: 'guide-key', className: 'guide-key', title: 'Guide: all tours of this page', 'aria-label': 'Guide', popoverTargetElement: sheet, 'aria-haspopup': 'dialog' }, mark(), make('span', { textContent: 'Guide' }));
    // In the header, before the lamps. A page without them marks a place with data-guide-key
    const home = document.querySelector('[data-guide-key]');
    const header = document.querySelector('header.top');
    const lamps = header?.querySelector('.lamps');
    if (home) home.append(key);
    else if (lamps) lamps.before(key);
    else header?.append(key);
    buildSheet();
    document.body.append(sheet, hint);
    placeMarks();
    buildOffer();
    addEventListener('hashchange', () => {
      placeMarks();
      if (tour && !shown(find(tour.area))) end(true);
    });
    // Parts of the page are built later, or again. One look a frame at most
    let looking = false;
    new MutationObserver(() => {
      if (looking) return;
      looking = true;
      requestAnimationFrame(() => {
        looking = false;
        placeMarks();
      });
    }).observe(document.querySelector('main') || document.body, { childList: true, subtree: true });
    setTimeout(function again() {
      maybeOffer();
      if (!offered() && offer.hidden) setTimeout(again, 1500);
    }, 1500);
  }

  init();
  return { start, end, tours, open: () => tour, step: () => at, offer, sheet, card, maybeOffer, frames: () => frame };
})();
