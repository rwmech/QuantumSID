/*
 * click.js
 * Description: the click of the Looper page, in this browser, on the beats of the band's clock
 * Status: complete
 * Required: main.js (state, cameAt, beatMs()), Web Audio. loops.js says which beats click
 *
 * The board says in every state where its clock is: beat, and ms since that beat. The time at
 * which a state arrives is late by however long it took, never early, so beat 0 is placed at the
 * earliest of the times the states of the last 10 s imply. That follows a clock that drifts and
 * leaves out a message that was held up. A new tempo, a clock that starts or stops, or a beat 0
 * that moves by more than half a beat starts afresh.
 *
 * Each click is handed to Web Audio up to 200 ms before it sounds, at the time of the sound
 * card: getOutputTimestamp() says which time of the audio clock is heard at which moment of the
 * page, so the latency of the output is taken off. The sounds are made here, two short sine
 * pings, the first beat of a bar higher and louder. Nothing is fetched. A longer, higher one on the
 * beat where a take begins and a low one when it has ended are for who has switched them on.
 *
 * A browser lets a page sound only after somebody has pressed something on it. Every press on
 * the page tries, so the first press of Record, Play or the Metronome is enough. Not Tap: starting
 * the audio holds the page up for 0.2 to 1.2 s, measured in Brave, and the first tap would go to
 * the board that much late. The first click starts it then, the page has been pressed by that time.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

const CLICK = (() => {
  const AHEAD_MS = 200;      // handed to the audio this far before it sounds
  const EVERY_MS = 25;       // how often that is looked at
  const WINDOW_MS = 10000;   // states that are looked at for beat 0
  const IDLE_MS = 30000;     // without a click: the audio is suspended
  let audio = null, pings = null, timer = 0;
  let wants = () => 0;       // beat -> 0 for none, 1 for a click, 2 for the first beat of a bar, 3 where a take begins
  let seen = 0, kind = '', heard = [], zero = 0;  // the states, and beat 0 on the clock of this page
  let next = null, playing = [], lastClick = 0;
  const given = new Set();   // the beats that were handed to the audio and are not taken back
  const log = [];            // what was handed to the audio, for the tests: { beat, at, accent, kind }

  // A ping of ms, at hz, that dies away in about 3 times last, in s
  function ping(hz, loud, ms, last = 0.009) {
    const rate = audio.sampleRate, n = Math.round((rate * ms) / 1000);
    const b = audio.createBuffer(1, n, rate), d = b.getChannelData(0);
    for (let i = 0; i < n; i++) {
      const t = i / rate;
      d[i] = loud * Math.min(1, t * 2000) * Math.exp(-t / last) * (Math.sin(2 * Math.PI * hz * t) + 0.3 * Math.sin(4 * Math.PI * hz * t));
    }
    return b;
  }

  function wake() {
    try {
      if (!audio) {
        audio = new AudioContext({ latencyHint: 'interactive' });
        pings = [ping(1046.5, 0.35, 40), ping(1568, 0.6, 50), ping(2093, 0.5, 150, 0.035), ping(523.25, 0.6, 250, 0.06)];
      }
      if (audio.state === 'suspended') audio.resume().catch(() => {});
    } catch (e) {
      audio = null;  // no Web Audio here: no click, the rest works
    }
  }

  // The moment of the page at which a time of the audio is heard, and the other way round
  function audioTime(pageMs) {
    const t = audio.getOutputTimestamp ? audio.getOutputTimestamp() : {};
    if (t.contextTime > 0 && t.performanceTime > 0) return t.contextTime + (pageMs - t.performanceTime) / 1000;
    return audio.currentTime + (pageMs - performance.now()) / 1000 - (audio.outputLatency || audio.baseLatency || 0);
  }

  function silence() {
    for (const p of playing) {
      try { p.stop(); } catch (e) { /* it has ended */ }
    }
    playing = [];
    given.clear();
    next = null;
  }

  // Beat 0 from the states that came
  function follow() {
    const c = state?.clock;
    if (!c) return false;
    const now = [c.running, c.tempo, c.beats].join(' ');
    if (now !== kind) {
      kind = now;
      heard = [];
      silence();
    }
    if (!c.running) return false;
    if (cameAt !== seen) {
      seen = cameAt;
      const implied = cameAt - c.ms - c.beat * beatMs();
      if (heard.length && Math.abs(implied - zero) > beatMs() / 2) {  // the clock was set anew
        heard = [];
        silence();
      }
      heard.push({ at: cameAt, zero: implied });
      heard = heard.filter((h) => h.at > cameAt - WINDOW_MS);
      zero = Math.min(...heard.map((h) => h.zero));
    }
    return heard.length > 0;
  }

  function tick() {
    const running = follow();
    const now = performance.now();
    if (audio && audio.state === 'running' && now - lastClick > IDLE_MS) audio.suspend().catch(() => {});
    if (!running || document.hidden) {
      silence();
      return;
    }
    const ms = beatMs();
    const until = Math.floor((now + AHEAD_MS - zero) / ms);
    if (next === null || next > until + 1) next = Math.ceil((now - zero) / ms);
    for (const beat of given) if (beat < next - 8) given.delete(beat);
    for (; next <= until; next++) {
      const kindOf = given.has(next) ? 0 : wants(next);
      if (!kindOf) continue;
      lastClick = now;
      wake();
      if (!audio || audio.state !== 'running') break;  // until it runs, or until somebody presses something
      const at = zero + next * ms;
      if (at < now - 5) continue;
      const source = audio.createBufferSource();
      source.buffer = pings[kindOf - 1];
      source.connect(audio.destination);
      source.when = Math.max(audio.currentTime, audioTime(at));
      source.beat = next;
      source.kind = kindOf;
      source.start(source.when);
      source.onended = () => { playing = playing.filter((p) => p !== source); };
      playing.push(source);
      given.add(next);
      log.push({ beat: next, at, accent: kindOf > 1, kind: kindOf });
      if (log.length > 500) log.splice(0, 100);
    }
  }

  // Now, and not on a beat: a take has ended
  function end() {
    lastClick = performance.now();
    wake();
    if (!audio || audio.state !== 'running' || document.hidden) return;
    const source = audio.createBufferSource();
    source.buffer = pings[3];
    source.connect(audio.destination);
    source.start();
    log.push({ beat: null, at: lastClick, accent: false, kind: 4 });
  }

  return {
    end,
    // which: beat -> 0 to 3, see wants
    start(which) {
      wants = which;
      if (!timer) timer = setInterval(tick, EVERY_MS);
      const pressed = (e) => { if (!e.target.closest?.('#tap')) wake(); };
      for (const kind of ['pointerdown', 'keydown']) addEventListener(kind, pressed, { capture: true, passive: true });
    },
    // Beats of the plan changed: what is handed to the audio, has not begun and is another one now, goes.
    // The rest stays, or a click close to its beat would be taken back and be too late for a second time.
    // So the new plan is looked at here and not at the next turn. A click that sounds already is not cut short
    again() {
      playing = playing.filter((p) => {
        if (!audio || p.when <= audio.currentTime || wants(p.beat) === p.kind) return true;
        try { p.stop(); } catch (e) { /* it has ended */ }
        given.delete(p.beat);
        return false;
      });
      next = null;
      if (timer) tick();
    },
    zero: () => zero,
    sounds: () => !!audio && audio.state === 'running',
    log,
  };
})();
