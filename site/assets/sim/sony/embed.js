// M-Film Sony on the website: one camera at a time on the Try page (and the Home teaser), like the
// Canon EOS one (../embed.js). The app's own screens (view.js, ported from the Sony app) on HNGSeries'
// photo of the camera's back, with its buttons pressable where they sit.
//
//   const sim = await import('./sony/embed.js');
//   const cam = sim.mount(host, { platform: 'ILCE-5000', under: host.nextElementSibling, onStep });
//   cam.destroy();

import { SonyApp, K } from './app.js';
import { SCREEN } from './view.js';
import { FONT } from './gfx.js';
import { sonyBody } from './bodies.js';

const T = (en, th) => `<span class="en">${en}</span><span class="th">${th ?? en}</span>`;
const HERE = (p) => new URL(p, import.meta.url).href;

const SAY = {
  start: () => T('Starting M-Film…', 'กำลังเปิด M-Film…'),
  shelf: () => T('The film shelf: ◄ ► or the wheel picks a film, ENTER loads it', 'ชั้นฟิล์ม: ◄ ► หรือหมุนวงล้อเพื่อเลือกฟิล์ม กด ENTER เพื่อใส่ฟิล์ม'),
  menu: () => T('M-Film is open: MENU or ENTER goes back to shooting', 'M-Film เปิดอยู่: กด MENU หรือ ENTER เพื่อกลับไปถ่าย'),
  dark: () => T('Darkroom: ENTER on a developed roll shows its prints', 'Darkroom: กด ENTER ที่ม้วนที่ล้างแล้วเพื่อดูรูป'),
  home: () => T('HOME: Load film starts a new roll, Darkroom shows the rolls you shot', 'หน้า HOME: Load film เริ่มม้วนใหม่ Darkroom ดูม้วนที่ถ่ายแล้ว'),
  roll: (n, of) => T(`Shooting · frame ${n} of ${of} · Space or the shutter takes a picture`, `กำลังถ่าย · รูปที่ ${n} จาก ${of} · กด Space หรือชัตเตอร์เพื่อถ่าย`),
  finished: () => T('Roll finished: press ENTER to rewind it', 'ฟิล์มหมดม้วนแล้ว กด ENTER เพื่อกรอฟิล์มกลับ'),
  shelfDev: () => T('Rewound. Load a new roll here, or Delete (TRASH) for HOME, then Darkroom to develop', 'กรอกลับแล้ว ใส่ม้วนใหม่ได้เลย หรือกด Delete (ถังขยะ) ไปหน้า HOME แล้วเข้า Darkroom เพื่อล้างฟิล์ม'),
  rewound: () => T('A rolled-up film is waiting: Darkroom on HOME develops it', 'มีฟิล์มที่กรอกลับแล้วรออยู่: เข้า Darkroom ในหน้า HOME เพื่อล้าง'),
  developing: () => T('Developing in the camera…', 'กำลังล้างฟิล์มในกล้อง…'),
  developed: () => T('Developed: ENTER shows the prints', 'ล้างเสร็จแล้ว กด ENTER เพื่อดูรูป'),
  prints: () => T('The prints: ◄ ► for the next, ENTER zooms', 'รูปที่ล้างแล้ว: ◄ ► ดูรูปถัดไป กด ENTER เพื่อซูม'),
  off: () => T('M-Film is closed: any button opens it again', 'ปิด M-Film แล้ว กดปุ่มใดก็ได้เพื่อเปิดใหม่'),
};

const KEYMAP = {
  ArrowLeft: K.LEFT, ArrowRight: K.RIGHT, ArrowUp: K.UP, ArrowDown: K.DOWN, Enter: K.ENTER,
  m: K.MENU, M: K.MENU, p: K.PLAY, P: K.PLAY, r: K.MOVIE, R: K.MOVIE, Backspace: K.TRASH, Delete: K.TRASH,
  '[': K.DIAL_PREV, ']': K.DIAL_NEXT,
};

// ---------------------------------------------------------------- fonts: the Barlow cuts the app ships
let fontsReady = null;
function loadFonts() {
  if (fontsReady) return fontsReady;
  const faces = [[FONT.regular, '../../fonts/Barlow-Medium.ttf'], [FONT.bold, '../../fonts/Barlow-SemiBold.ttf'], [FONT.cond, '../../fonts/BarlowCondensed-SemiBold.ttf']];
  fontsReady = Promise.all(faces.map(([name, url]) => {
    const f = new FontFace(name, `url(${HERE(url)})`);
    document.fonts.add(f);
    return f.load().catch(() => null);
  }));
  return fontsReady;
}

// ---------------------------------------------------------------- live view: two Bangkok scenes, hand-held
class Live {
  constructor(canvas) {
    this.ctx = canvas.getContext('2d');
    this.canvas = canvas;
    this.t0 = performance.now();
    this.scenes = ['day', 'night'].map((s) => { const i = new Image(); i.decoding = 'async'; i.src = HERE(`../../img/compare/${s}/digital.jpg`); return [s, i]; });
    this.draw = this.draw.bind(this);
    this.raf = requestAnimationFrame(this.draw);
  }
  index(t) { return Math.floor(t / 9000) % 2; }
  current() { return this.scenes[this.index(Math.max(0, performance.now() - this.t0))][0]; }
  stop() { cancelAnimationFrame(this.raf); }
  draw(now) {
    const { ctx, canvas: { width: w, height: h } } = this;
    const t = Math.max(0, now - this.t0), per = 9000, i = this.index(t), f = (t % per) / per;
    const dx = Math.sin(t / 2300) * 0.012 + Math.sin(t / 900) * 0.002, dy = Math.cos(t / 2900) * 0.010 + Math.cos(t / 700) * 0.002;
    const a = this.scenes[i][1], b = this.scenes[(i + 1) % 2][1];
    ctx.fillStyle = '#111'; ctx.fillRect(0, 0, w, h);
    cover(ctx, a, w, h, dx, dy, 1.04 + f * 0.03);
    if (f > 0.93) { ctx.globalAlpha = (f - 0.93) / 0.07; cover(ctx, b, w, h, dx, dy, 1.04); ctx.globalAlpha = 1; }
    this.raf = requestAnimationFrame(this.draw);
  }
}
function cover(ctx, img, w, h, dx, dy, zoom) {
  if (!img.complete || !img.naturalWidth) return;
  const s = Math.max(w / img.naturalWidth, h / img.naturalHeight) * zoom, dw = img.naturalWidth * s, dh = img.naturalHeight * s;
  ctx.drawImage(img, (w - dw) / 2 + dx * w, (h - dh) / 2 + dy * h, dw, dh);
}

// ---------------------------------------------------------------- the camera on the page
export function mount(host, { platform = 'ILCE-5000', under = null, onStep = null } = {}) {
  const body = sonyBody(platform);
  const [VW, VH] = body.view;
  const pc = (v, of) => (v / of * 100).toFixed(3) + '%';
  const [sx0, sy0, sx1, sy1] = body.screen;
  const ac = new AbortController();
  const on = (el, type, fn, opts = {}) => el.addEventListener(type, fn, { ...opts, signal: ac.signal });

  const keyHtml = body.keys.map(([k, x, y, r, w]) => {
    const ww = w || r * 2, hh = r * 2;
    return `<button type="button" class="sk ${w ? 'pill' : ''}" data-k="${k}" aria-label="${k}" style="left:${pc(x - ww / 2, VW)};top:${pc(y - hh / 2, VH)};width:${pc(ww, VW)};height:${pc(hh, VH)}"></button>`;
  }).join('');
  const wl = body.wheel;
  const sh = body.shutter;
  host.innerHTML = `<div class="sim-frame swap sony-frame" style="--arn:${(VW / VH).toFixed(3)}">
    <div class="sonycam" style="aspect-ratio:${VW}/${VH}">
      <div class="sscreen" style="left:${pc(sx0, VW)};top:${pc(sy0, VH)};width:${pc(sx1 - sx0, VW)};height:${pc(sy1 - sy0, VH)}">
        <canvas class="lv" width="854" height="480"></canvas><canvas class="ui" width="1708" height="960"></canvas>
        <div class="blackout"></div><div class="loading"><span>${T('Loading M-Film…', 'กำลังโหลด M-Film…')}</span></div>
      </div>
      <img class="body" src="${HERE(`../../img/sony-backs/${body.id}.webp`)}" alt="${body.name}" draggable="false">
      ${keyHtml}
      <div class="swheel" style="left:${pc(wl.x - wl.r, VW)};top:${pc(wl.y - wl.r, VH)};width:${pc(wl.r * 2, VW)};height:${pc(wl.r * 2, VH)}" role="group" aria-label="Control wheel">
        <button type="button" class="sk ring" aria-label="Control wheel: press its edge for ▲ ▼ ◄ ►, turn it to step"></button>
        <button type="button" class="sk center" data-k="ENTER" aria-label="ENTER" style="--c:${(wl.c / wl.r * 100).toFixed(1)}%"></button>
      </div>
      ${sh ? `<button type="button" class="sk shutter" aria-label="Shutter" style="left:${pc(sh[0] - sh[2] / 2, VW)};top:${pc(sh[1] - sh[3] / 2, VH)};width:${pc(sh[2], VW)};height:${pc(sh[3], VH)}"></button>` : ''}
    </div></div>`;
  const cam = host.querySelector('.sonycam');
  const screen = cam.querySelector('.sscreen');

  // status and helpers, under the camera
  const note = under && under.querySelector('.mode-note');
  let tools = null;
  if (note) {
    note.innerHTML = `<span class="dot-sim"></span><span class="sim-text"></span>`;
    note.classList.remove('live', 'work');
    tools = document.createElement('span');
    tools.className = 'sim-tools';
    tools.innerHTML = `<button type="button" class="mini" data-dial="-1" aria-label="Turn the wheel left">⟲</button>
      <button type="button" class="mini" data-dial="1" aria-label="Turn the wheel right">⟳</button>
      <button type="button" class="mini shutter-mini" data-shutter>${T('Shutter', 'ชัตเตอร์')}</button>
      <button type="button" class="mini" data-reset title="Start again with an empty card">${T('New card', 'การ์ดใหม่')}</button>
      <span class="sony-pad" aria-label="Camera buttons">${[['LEFT', '◄'], ['UP', '▲'], ['DOWN', '▼'], ['RIGHT', '►'], ['ENTER', 'ENTER'], ['MENU', 'MENU'], ['PLAY', 'PLAY'], ['MOVIE', 'MOVIE'], ['TRASH', '🗑']]
        .map(([k, l]) => `<button type="button" class="mini" data-pad="${k}" aria-label="${k}">${l}</button>`).join('')}</span>`;
    note.after(tools);
  }
  const text = note && note.querySelector('.sim-text');
  const say = (id, ...a) => { if (text) text.innerHTML = SAY[id](...a); };
  const flag = (cls, v) => { if (note) note.classList.toggle(cls, v); };
  const step = (s) => { if (onStep) onStep(s); };
  say('start');

  const live = new Live(screen.querySelector('.lv'));
  let app = null;
  const sounds = {};
  const play = (name) => {
    try {
      const a = sounds[name] || (sounds[name] = new Audio(HERE(`sounds/${name}.wav`)));
      a.currentTime = 0;
      a.play().catch(() => {});
    } catch {}
  };

  // the status line follows the app
  function status() {
    if (!app) return;
    const m = app.m, r = app.st.activeRoll;
    flag('live', m.screen === SCREEN.SHOOTING);
    flag('work', m.screen === SCREEN.DEVELOP && !m.devDone);
    if (m.screen === SCREEN.OFF) return say('off');
    if (m.screen === SCREEN.SHOOTING && r) return r.frames.length >= r.exposures ? say('finished') : say('roll', r.frames.length + 1 > r.exposures ? r.exposures : r.frames.length + 1, r.exposures);
    const undeveloped = app.st.rolls.some((x) => (x.prints || 0) < x.frames.length);
    if (m.screen === SCREEN.SHELF) return say(!r && undeveloped ? 'shelfDev' : 'shelf');
    if (m.screen === SCREEN.DEVELOP) return say(m.devDone ? 'developed' : 'developing');
    if (m.screen === SCREEN.PRINTS) return say('prints');
    if (m.screen === SCREEN.DARK && !undeveloped) return say('dark');
    if (m.screen === SCREEN.DARK || (!r && app.st.rolls.length && m.screen !== SCREEN.BOOT)) return say(undeveloped ? 'rewound' : 'home');
    if (m.screen === SCREEN.BOOT) return say('start');
    say(r ? 'menu' : 'home');
  }

  loadFonts().then(() => {
    if (ac.signal.aborted) return;
    app = new SonyApp(screen.querySelector('.ui'), live, body.model);
    window.mfilmSony = app;
    screen.querySelector('.loading').classList.add('gone');
    on(app, 'change', status);
    on(app, 'sound', (e) => play(e.detail.name));
    on(app, 'shutter', () => { const b = screen.querySelector('.blackout'); b.classList.remove('on'); void b.offsetWidth; b.classList.add('on'); cam.classList.add('shot-once'); });
    on(app, 'loaded', () => step('shoot'));
    on(app, 'finished', () => step('develop'));
    on(app, 'rewound', () => step('develop'));
    on(app, 'developing', (e) => { if (!e.detail.on) step('prints'); });
    on(app, 'prints', () => step('done'));
    on(app, 'rest', (e) => screen.classList.toggle('rest', e.detail.level === 2));
    step(app.st.activeRoll ? 'shoot' : app.st.rolls.length ? 'develop' : 'load');
    status();
  });

  // ------------------------------------------------------------ the buttons
  const press = (k) => { if (app) app.press(k); };
  for (const el of cam.querySelectorAll('.sk[data-k]')) {
    on(el, 'pointerdown', (e) => { e.preventDefault(); el.classList.add('down'); press(K[el.dataset.k]); });
    const up = () => el.classList.remove('down');
    on(el, 'pointerup', up); on(el, 'pointercancel', up); on(el, 'pointerleave', up);
    on(el, 'keydown', (e) => { if ((e.key === 'Enter' || e.key === ' ') && !e.repeat) { e.preventDefault(); e.stopPropagation(); press(K[el.dataset.k]); } });
  }

  // the control wheel: press its edge for ▲ ▼ ◄ ►, drag it round (or the mouse wheel over it) to turn it
  const wheel = cam.querySelector('.swheel'), ring = wheel.querySelector('.ring');
  let drag = null;
  const click = (dir) => {
    press(dir > 0 ? K.DIAL_NEXT : K.DIAL_PREV);
  };
  const angleOf = (e) => { const r = wheel.getBoundingClientRect(); return Math.atan2(e.clientY - (r.top + r.height / 2), e.clientX - (r.left + r.width / 2)) * 180 / Math.PI; };
  on(ring, 'pointerdown', (e) => { e.preventDefault(); ring.setPointerCapture(e.pointerId); drag = { a: angleOf(e), acc: 0, moved: 0, start: angleOf(e) }; });
  on(ring, 'pointermove', (e) => {
    if (!drag) return;
    const a = angleOf(e);
    let d = a - drag.a;
    if (d > 180) d -= 360;
    if (d < -180) d += 360;
    drag.a = a; drag.acc += d; drag.moved += Math.abs(d);
    if (drag.moved >= 10) { wheel.classList.add('turning'); wheel.style.setProperty('--grip', `${a + 90}deg`); }
    while (drag.acc >= 22) { click(1); drag.acc -= 22; }
    while (drag.acc <= -22) { click(-1); drag.acc += 22; }
  });
  const endDrag = () => {
    wheel.classList.remove('turning');
    if (!drag) return;
    if (drag.moved < 10) {
      const a = drag.start;   // -90 top, 0 right, 90 bottom, 180 left
      const k = a >= -135 && a < -45 ? K.UP : a >= -45 && a < 45 ? K.RIGHT : a >= 45 && a < 135 ? K.DOWN : K.LEFT;
      wheel.dataset.press = k; setTimeout(() => { delete wheel.dataset.press; }, 140);
      press(k);
    }
    drag = null;
  };
  on(ring, 'pointerup', endDrag);
  on(ring, 'pointercancel', () => { drag = null; wheel.classList.remove('turning'); });
  on(ring, 'keydown', (e) => {
    const k = { ArrowUp: K.UP, ArrowDown: K.DOWN, ArrowLeft: K.LEFT, ArrowRight: K.RIGHT }[e.key];
    if (k) { e.preventDefault(); e.stopPropagation(); press(k); }
  });
  let wheelAcc = 0;
  on(wheel, 'wheel', (e) => {
    e.preventDefault();
    wheelAcc += e.deltaY;
    while (wheelAcc >= 40) { click(1); wheelAcc -= 40; }
    while (wheelAcc <= -40) { click(-1); wheelAcc += 40; }
  }, { passive: false });

  // the shutter: on the camera's top (a5000, a5100), under the camera, and Space
  const fire = () => { if (app) app.shutter(); };
  const shutterEl = cam.querySelector('.sk.shutter');
  if (shutterEl) on(shutterEl, 'pointerdown', (e) => { e.preventDefault(); shutterEl.classList.add('down'); fire(); setTimeout(() => shutterEl.classList.remove('down'), 140); });
  if (tools) {
    for (const b of tools.querySelectorAll('[data-dial]')) on(b, 'click', () => click(+b.dataset.dial));
    on(tools.querySelector('[data-shutter]'), 'click', fire);
    for (const b of tools.querySelectorAll('[data-pad]')) on(b, 'click', () => press(K[b.dataset.pad]));
    on(tools.querySelector('[data-reset]'), 'click', () => { if (app && confirmReset()) { app.reset(); step('load'); } });
  }

  // the keyboard, while the camera is on screen
  const inView = () => { const r = cam.getBoundingClientRect(); return r.bottom > 80 && r.top < innerHeight - 80; };
  on(window, 'keydown', (e) => {
    if (e.metaKey || e.ctrlKey || e.altKey || !inView()) return;
    if (e.target.closest('input, textarea, select, summary, a, .top, dialog, .model-list, .brand-tabs, .film-chips, .sim-tools') || document.querySelector('dialog[open]')) return;
    if (e.target.closest('.sonycam .sk')) return;
    if (e.key === ' ') { e.preventDefault(); if (!e.repeat) fire(); return; }
    const k = KEYMAP[e.key];
    if (k === undefined) return;
    e.preventDefault();
    if (k === K.DIAL_PREV || k === K.DIAL_NEXT) return click(k === K.DIAL_NEXT ? 1 : -1);
    if (!e.repeat || [K.LEFT, K.RIGHT, K.UP, K.DOWN].includes(k)) press(k);
  });

  return {
    body,
    get app() { return app; },
    destroy() {
      ac.abort();
      if (app) app.destroy();
      if (window.mfilmSony === app) window.mfilmSony = null;
      live.stop();
      if (tools) tools.remove();
      if (note) note.classList.remove('live', 'work');
      host.innerHTML = '';
    },
  };
}

/** "New card" clears the rolls kept in this browser: only once the visitor says so. */
function confirmReset() {
  return window.confirm('Start again with an empty card? The rolls shot here will be gone.');
}
