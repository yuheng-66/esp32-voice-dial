#!/usr/bin/env node
// Repeatable virtual-clock interaction & autoplay tests for docs/index.html
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const htmlPath = path.resolve(__dirname, '../docs/index.html');
const html = fs.readFileSync(htmlPath, 'utf8');
const match = html.match(/<script>([\s\S]*?)<\/script>/);
if (!match) throw new Error('No <script> block found in docs/index.html');

// 1. JS syntax verification
new Function(match[1]);

function createHarness() {
  let now = 0;
  let nextId = 1;
  const scheduled = new Map();
  const listeners = {};
  const noop = () => {};

  const ctx = new Proxy(
    { fillStyle: '', strokeStyle: '', lineWidth: 1, font: '', textAlign: 'left', lineCap: 'butt', lineJoin: 'miter' },
    { get(target, key) { return key in target ? target[key] : noop; } }
  );

  const makeEl = (id) => ({
    id,
    innerHTML: '',
    textContent: '',
    className: '',
    disabled: false,
    style: {},
    dataset: {},
    classList: {
      set: new Set(),
      add(c) { this.set.add(c); },
      remove(c) { this.set.delete(c); },
      toggle(c, v) { v ? this.set.add(c) : this.set.delete(c); },
      contains(c) { return this.set.has(c); },
    },
    getContext: () => ctx,
    getBoundingClientRect: () => ({ left: 0, top: 0, width: 466, height: 466 }),
    addEventListener: (ev, fn) => { listeners[ev] = fn; },
    setPointerCapture: noop,
  });

  const els = {};
  for (const id of ['dial', 'editorArea', 'macBadge', 'stepText', 'stepDot', 'selectBtn', 'eventLog', 'paletteToast']) {
    els[id] = makeEl(id);
  }

  const sandbox = {
    document: {
      getElementById: (id) => els[id] || makeEl(id),
      querySelectorAll: () => [],
    },
    performance: { now: () => now },
    requestAnimationFrame: noop,
    setTimeout(fn, delay = 0) {
      const id = nextId++;
      scheduled.set(id, { id, runAt: now + Math.max(0, delay), fn });
      return id;
    },
    clearTimeout(id) {
      scheduled.delete(id);
    },
    Math,
    console,
    Array,
  };

  vm.createContext(sandbox);
  vm.runInContext(
    `${match[1]}
    this.__sim = sim;
    this.__runAutoplay = runAutoplay;
    this.__resetDemo = resetDemo;
    this.__setFace = setFace;
    this.__jumpLast15 = jumpLast15;
    this.__stopRecording = stopRecording;`,
    sandbox
  );

  function advanceBy(ms) {
    const target = now + ms;
    while (true) {
      let earliest = null;
      for (const task of scheduled.values()) {
        if (task.runAt <= target && (!earliest || task.runAt < earliest.runAt || (task.runAt === earliest.runAt && task.id < earliest.id))) {
          earliest = task;
        }
      }
      if (!earliest) break;
      scheduled.delete(earliest.id);
      now = earliest.runAt;
      earliest.fn();
    }
    now = target;
  }

  function fire(type, x, y) {
    listeners[type]({ clientX: x, clientY: y, pointerId: 1 });
  }

  return { sandbox, els, advanceBy, fire, pendingCount: () => scheduled.size };
}

function assert(cond, msg) {
  if (!cond) throw new Error(`FAIL: ${msg}`);
  console.log(`[PASS] ${msg}`);
}

// Test 1: Single runAutoplay() call advances automatically through entire flow to committed
{
  const h = createHarness();
  h.sandbox.__runAutoplay();
  h.advanceBy(450);
  assert(h.sandbox.__sim.flow === 'recording', 'Autoplay enters recording at 400ms');
  h.advanceBy(4600); // t=5050ms
  assert(h.sandbox.__sim.flow === 'transcribed', 'Autoplay finishes dictation -> transcribed');
  h.advanceBy(400); // t=5450ms
  assert(h.sandbox.__sim.flow === 'selected', 'Autoplay automatically selects transcript at 5300ms');
  h.advanceBy(1500); // t=6950ms
  assert(h.sandbox.__sim.flow === 'checklist', 'Autoplay automatically runs GPT -> checklist');
  h.advanceBy(1500); // t=8450ms
  assert(h.sandbox.__sim.flow === 'committed', 'Autoplay automatically runs Enter -> committed');
  assert(h.pendingCount() === 0, 'Autoplay leaves zero dangling timers');
}

// Test 2: resetDemo() mid-autoplay cancels all queued callbacks
{
  const h = createHarness();
  h.sandbox.__runAutoplay();
  h.advanceBy(1000);
  assert(h.sandbox.__sim.flow === 'recording', 'Mid-autoplay is recording before reset');
  h.sandbox.__resetDemo();
  h.advanceBy(10000);
  assert(h.sandbox.__sim.flow === 'idle' && h.pendingCount() === 0, 'resetDemo cancels all queued autoplay callbacks');
}

// Test 3: Manual stop mid-autoplay cancels remaining Select/GPT/Enter callbacks
{
  const h = createHarness();
  h.sandbox.__runAutoplay();
  h.advanceBy(1200);
  h.sandbox.__stopRecording(false);
  h.advanceBy(10000);
  assert(h.sandbox.__sim.flow === 'transcribed' && h.pendingCount() === 0, 'Manual stop cancels remaining autoplay steps');
}

// Test 4: Re-triggering runAutoplay() mid-flight cleanly restarts and finishes committed
{
  const h = createHarness();
  h.sandbox.__runAutoplay();
  h.advanceBy(2000);
  h.sandbox.__runAutoplay();
  h.advanceBy(9000);
  assert(h.sandbox.__sim.flow === 'committed' && h.pendingCount() === 0, 'Replay runAutoplay cleanly completes committed');
}

// Test 5: Gestures, MacroDeck, Quota Weekly/5h, Sleep wake guard, and Recording swipe lock
{
  const h = createHarness();
  h.fire('pointerdown', 350, 233); h.fire('pointermove', 200, 233); h.fire('pointerup', 200, 233);
  assert(h.sandbox.__sim.page === 'macro', 'Swipe left opens Vibe Macro Deck');

  h.fire('pointerdown', 152, 186); h.fire('pointermove', 210, 186); h.fire('pointerup', 154, 186);
  assert(h.sandbox.__sim.activeMacro === -1, 'Swipe-out-and-back cancels Tap');

  h.fire('pointerdown', 314, 186); h.fire('pointerup', 314, 186);
  assert(h.els.paletteToast.classList.contains('show'), 'Macro Palette (Cmd+Shift+P) opens toast');

  h.fire('pointerdown', 120, 233); h.fire('pointermove', 290, 233); h.fire('pointerup', 290, 233);
  assert(h.sandbox.__sim.page === 'home', 'Swipe right returns to Home');

  h.fire('pointerdown', 233, 75); h.fire('pointerup', 233, 75);
  assert(h.sandbox.__sim.page === 'quota', 'Tap AI Quota bar opens Quota Details');
  h.fire('pointerdown', 287, 92); h.fire('pointerup', 287, 92);
  assert(h.sandbox.__sim.quotaTab === 'fiveHour', 'Quota toggle switches to 5 Hours');
  h.fire('pointerdown', 233, 395); h.fire('pointerup', 233, 395);
  assert(h.sandbox.__sim.page === 'home', 'Back returns to Home');

  h.sandbox.__setFace('sleeping');
  h.fire('pointerdown', 233, 182); h.fire('pointerup', 233, 182);
  assert(h.sandbox.__sim.face === 'idle' && h.sandbox.__sim.flow === 'idle', 'Sleep wake suppresses Mic mistap');

  h.sandbox.__jumpLast15();
  assert(h.sandbox.__sim.flow === 'recording' && h.sandbox.__sim.remainingSec === 15, 'Last 15s starts amber countdown');
  h.fire('pointerdown', 350, 233); h.fire('pointermove', 180, 233); h.fire('pointerup', 180, 233);
  assert(h.sandbox.__sim.page === 'home', 'Swipe locked during recording');
}

console.log('All VoiceDial Orbit simulator autoplay & interaction tests passed.');
