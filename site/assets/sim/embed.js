// The real M-Film film OS (mfilm.wasm, v0.2.7) on the website: one camera at a time, in the
// Home teaser and on the Try page. A port of the EOS site's site/js/main.js (v0.2.7) that can
// be put in a host element and taken out again (destroy) when the visitor picks another body.
//
//   const sim = await import('./embed.js');
//   const cam = sim.mount(host, { platform: 'EOSM.202', under: host.nextElementSibling });
//   cam.destroy();

import { Camera, KEY, OPEN } from './camera.js';
import { LiveView } from './liveview.js';
import { bodyFor, buildCamera } from './bodies.js';

const T = (en, th) => `<span class="en">${en}</span><span class="th">${th ?? en}</span>`;

// what the camera is doing, under it (same wording as the EOS site's i18n.js)
const SAY = {
  boot: () => T('Starting…', 'กำลังเปิดกล้อง…'),
  menu: () => T('M-Film is open: pick a film', 'M-Film เปิดอยู่: เลือกฟิล์ม'),
  open: () => T('M-Film is open: half-press the shutter to go back', 'M-Film เปิดอยู่: แตะชัตเตอร์ครึ่งทางเพื่อกลับไปถ่าย'),
  noroll: () => T('No film in the camera: load a roll first', 'ยังไม่มีฟิล์มในกล้อง ใส่ม้วนก่อน'),
  roll: (n, of) => T(`LiveView · frame ${n} of ${of}`, `LiveView · รูปที่ ${n} จาก ${of}`),
  wind: () => T('Press SET to wind on', 'กด SET เพื่อขึ้นฟิล์ม'),
  plate: (n, of) => T(`Viewfinder · frame ${n} of ${of} · LV for LiveView`, `ช่องมองภาพ · รูปที่ ${n} จาก ${of} · กด LV เพื่อเปิด LiveView`),
  finished: () => T('Roll finished: press SET to develop it', 'ฟิล์มหมดม้วนแล้ว กด SET เพื่อล้าง'),
  developing: () => T('Developing in the camera…', 'กำลังล้างฟิล์มในกล้อง…'),
  developed: () => T('Developed: PLAY shows the prints', 'ล้างเสร็จแล้ว กด PLAY เพื่อดูรูป'),
  canonmenu: (id) => id.startsWith('eosm')
    ? T('On the camera MENU opens Canon’s own menu. To open M-Film, tap the screen with two fingers or hold ▼ (here: ⌫ or Delete)',
        'บนกล้อง MENU คือเมนูของ Canon ถ้าจะเปิด M-Film ให้แตะจอสองนิ้ว หรือกด ▼ ค้าง (ในหน้านี้: ⌫ หรือ Delete)')
    : id === '1100d'
    ? T('On the camera MENU opens Canon’s own menu. To open M-Film, press Av (here: ⌫ or Delete)',
        'บนกล้อง MENU คือเมนูของ Canon ถ้าจะเปิด M-Film ให้กด Av (ในหน้านี้: ⌫ หรือ Delete)')
    : T('On the camera MENU opens Canon’s own menu. To open M-Film, press the trash button (here: ⌫ or Delete)',
        'บนกล้อง MENU คือเมนูของ Canon ถ้าจะเปิด M-Film ให้กดปุ่มถังขยะ (ในหน้านี้: ⌫ หรือ Delete)'),
  crash: () => T('The camera stopped. Reload the page to start again.', 'กล้องหยุดทำงาน รีโหลดหน้าเพื่อเริ่มใหม่'),
  nowasm: () => T('This browser can’t run the camera (it needs WebAssembly). Try a newer one.', 'เบราว์เซอร์นี้รันกล้องไม่ได้ (ต้องรองรับ WebAssembly) ลองเบราว์เซอร์ที่ใหม่กว่า'),
};

// the stills LiveView shows (assets/img/samples/), beside this folder
const STILLS = ['portra400', 'gold200', 'ektar100', 'superia400'].map((k) => new URL(`../img/samples/${k}.jpg`, import.meta.url).href);

const KEYMAP = {
  ArrowLeft: KEY.LEFT, ArrowRight: KEY.RIGHT, ArrowUp: KEY.UP, ArrowDown: KEY.DOWN,
  Enter: KEY.SET, m: KEY.MENU, M: KEY.MENU, i: KEY.INFO, I: KEY.INFO, p: KEY.PLAY, P: KEY.PLAY,
  Backspace: KEY.HOME, Delete: KEY.HOME, '[': KEY.WHEEL_L, ']': KEY.WHEEL_R,
};

/** The body for an M-Film platform id from data.js (EOSM.202, 6D.116 …). */
export function bodyOf(platform) {
  return bodyFor(String(platform || '').split('.')[0].toLowerCase());
}

/**
 * Put a working camera in host. under: the .cam-under row (its .mode-note gets the status,
 * and the dial and LiveView helpers are added to it). onStep(name): load, shoot, develop, prints, done.
 */
export function mount(host, { platform = 'EOSM.202', under = null, onStep = null } = {}) {
  const body = bodyOf(platform);
  const [W, H] = body.view;
  const ac = new AbortController();
  const on = (el, type, fn, opts = {}) => el.addEventListener(type, fn, { ...opts, signal: ac.signal });

  host.innerHTML = `<div class="sim-frame swap" style="--arn:${(W / H).toFixed(3)}">
    <div class="simcam"><img class="body" alt="" draggable="false">
      <div class="screen"><canvas class="lv" width="720" height="480"></canvas><canvas class="fos" width="720" height="480"></canvas>
        <div class="blackout"></div><div class="loading"><span>${T('Loading the film OS…', 'กำลังโหลด film OS…')}</span></div></div>
    </div></div>`;
  const frame = host.firstElementChild;
  const cam = frame.querySelector('.simcam');
  buildCamera(cam, body);
  cam.style.maxWidth = '';                     // the frame sizes it
  const screen = cam.querySelector('.screen');

  // ------------------------------------------------------------ status, under the camera
  const note = under && under.querySelector('.mode-note');
  let tools = null;
  if (note) {
    note.innerHTML = `<span class="dot-sim"></span><span class="sim-text"></span>`;
    note.classList.remove('live', 'work');
    tools = document.createElement('span');
    tools.className = 'sim-tools';
    tools.innerHTML = `<button type="button" class="mini" data-wheel="-1" aria-label="Turn the dial left">⟲</button>
      ${body.dslr ? `<button type="button" class="mini lvbtn" data-lv aria-label="LiveView on/off">LV</button>` : ''}
      <button type="button" class="mini" data-wheel="1" aria-label="Turn the dial right">⟳</button>`;
    note.after(tools);
  }
  const text = note && note.querySelector('.sim-text');
  const say = (id, ...args) => { if (text) text.innerHTML = SAY[id](...args); };
  const flag = (cls, v) => { if (note) note.classList.toggle(cls, v); };
  say('boot');

  const live = new LiveView(screen.querySelector('.lv'), { stills: STILLS });
  const camera = new Camera(screen.querySelector('.fos'), live);
  // for the console (mfilm.card, mfilm.roll) and ml-dev/filmos/web/pagetest.mjs: the camera on the page now
  window.mfilm = camera;

  // ------------------------------------------------------------ the guide's steps
  let developed = false, lastKey = 0;
  const step = (s) => { if (onStep) onStep(s); };
  const pressKey = camera.press.bind(camera);
  camera.press = (k) => { lastKey = k; pressKey(k); };
  step('load');

  function rollStatus() {
    const r = camera.roll;
    if (!r) return say('noroll');
    if (r.shot >= r.exposures) return say('finished');
    say(body.dslr && !camera.lvOn ? 'plate' : 'roll', r.shot, r.exposures);
  }
  on(camera, 'mode', (e) => {
    flag('live', !e.detail.ui);
    if (e.detail.ui) {
      if (developed && lastKey === KEY.PLAY) step('done');
      const r = camera.roll;
      return say(camera.busy ? 'developing' : r && r.shot >= r.exposures ? 'finished' : r ? 'open' : 'menu');
    }
    rollStatus();
  });
  on(camera, 'loaded', () => step('shoot'));
  const lvBtn = tools && tools.querySelector('[data-lv]');
  const setLvClass = (v) => { cam.classList.toggle('lv-on', v); if (lvBtn) lvBtn.classList.toggle('on', v); };
  for (const b of [...cam.querySelectorAll('[data-ctl="lv"]'), ...(lvBtn ? [lvBtn] : [])]) {
    b.hidden = !body.dslr;
    on(b, 'click', () => { if (!camera.ui) camera.setLv(!camera.lvOn); });
  }
  on(camera, 'lv', (e) => { setLvClass(!!e.detail.a); rollStatus(); });
  on(camera, 'screen', (e) => {
    screen.classList.remove('flip-2', 'flip-3');
    if (e.detail.a >= 2) screen.classList.add('flip-' + e.detail.a);
  });
  setLvClass(!body.dslr);
  on(camera, 'shot', (e) => {
    cam.classList.add('shot-once');
    say(body.dslr && !camera.lvOn ? 'plate' : 'roll', e.detail.a, e.detail.b);
  });
  on(camera, 'finished', () => { step('develop'); say('finished'); });
  on(camera, 'developing', (e) => {
    flag('work', !!e.detail.a);
    if (e.detail.a) say('developing');
    else { step('prints'); say('developed'); developed = true; }
  });
  on(camera, 'canonmenu', () => say('canonmenu', body.id));
  on(camera, 'crash', () => say('crash'));

  // ------------------------------------------------------------ the buttons
  const press = (el, k) => { el.classList.add('down'); camera.press(k); };
  const release = (el, k) => { el.classList.remove('down'); camera.release(k); };
  for (const el of cam.querySelectorAll('[data-key]:not([data-key=""])')) {
    const k = KEY[el.dataset.key];
    on(el, 'pointerdown', (e) => { e.preventDefault(); el.setPointerCapture(e.pointerId); press(el, k); });
    on(el, 'pointerup', () => release(el, k));
    on(el, 'pointercancel', () => release(el, k));
    on(el, 'keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); e.stopPropagation(); if (!e.repeat) press(el, k); } });
    on(el, 'keyup', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.stopPropagation(); release(el, k); } });
  }

  // the dials: drag the Quick Control Dial round, or the mouse wheel over it (a click every 24°)
  const dial = cam.querySelector('.dial.ring');
  const ring = dial && dial.querySelector('.dial-ring');
  let turn = 0, dragAngle = null, acc = 0;
  const click = (dir) => {
    camera.press(dir > 0 ? KEY.WHEEL_R : KEY.WHEEL_L);
    turn += dir * 12;
    if (ring) ring.style.setProperty('--turn', `${turn}deg`);
  };
  if (ring) {
    const angleOf = (e) => {
      const r = dial.getBoundingClientRect();
      return Math.atan2(e.clientY - (r.top + r.height / 2), e.clientX - (r.left + r.width / 2)) * 180 / Math.PI;
    };
    on(ring, 'pointerdown', (e) => { ring.setPointerCapture(e.pointerId); dragAngle = angleOf(e); acc = 0; dial.classList.add('turning'); });
    on(ring, 'pointermove', (e) => {
      if (dragAngle === null) return;
      const a = angleOf(e);
      let d = a - dragAngle;
      if (d > 180) d -= 360;
      if (d < -180) d += 360;
      dragAngle = a; acc += d;
      while (acc >= 24) { click(1); acc -= 24; }
      while (acc <= -24) { click(-1); acc += 24; }
    });
    const endDrag = () => { dragAngle = null; dial.classList.remove('turning'); };
    on(ring, 'pointerup', endDrag);
    on(ring, 'pointercancel', endDrag);
  }
  for (const el of cam.querySelectorAll('.dial.ring, .topdial')) {
    let wheelAcc = 0;
    on(el, 'wheel', (e) => {
      e.preventDefault();
      wheelAcc += e.deltaY;
      while (wheelAcc >= 40) { click(1); wheelAcc -= 40; }
      while (wheelAcc <= -40) { click(-1); wheelAcc += 40; }
    }, { passive: false });
  }
  if (tools) for (const b of tools.querySelectorAll('[data-wheel]')) on(b, 'click', () => click(+b.dataset.wheel));

  // the shutter: down is a half-press, up takes the picture; held, it keeps firing
  const shutter = cam.querySelector('.ctl.shutter');
  const blackout = screen.querySelector('.blackout');
  let held = null;
  on(camera, 'shutter', () => { blackout.classList.remove('on'); void blackout.offsetWidth; blackout.classList.add('on'); });
  async function fire() {
    const r = await camera.fire();
    if (r === 'noroll') { say('noroll'); camera.open(OPEN.SHELF); }
    else if (r === 'locked' && camera.roll && camera.roll.shot >= camera.roll.exposures) say('finished');
    else if (r === 'locked' && !camera.ui) say('wind');
    return r;
  }
  function shutterDown() {
    if (held) return;
    shutter.classList.add('half');
    camera.half(true);
    held = { t: setTimeout(function burst() {
      shutter.classList.add('down');
      fire().then((r) => { if (held && r === 'shot') held.t = setTimeout(burst, 280); });
    }, 650) };
  }
  function shutterUp() {
    if (!held) return;
    const wasBurst = shutter.classList.contains('down');
    clearTimeout(held.t);
    held = null;
    shutter.classList.add('down');
    setTimeout(() => shutter.classList.remove('down', 'half'), 120);
    camera.half(false);
    if (!wasBurst) fire();
  }
  on(shutter, 'pointerdown', (e) => { e.preventDefault(); shutter.setPointerCapture(e.pointerId); shutterDown(); });
  on(shutter, 'pointerup', shutterUp);
  on(shutter, 'pointercancel', shutterUp);
  on(cam.querySelector('.ctl.power'), 'click', () => camera.open(OPEN.BOOT));

  // ------------------------------------------------------------ the keyboard, while the camera is on screen
  const inView = () => { const r = cam.getBoundingClientRect(); return r.bottom > 80 && r.top < innerHeight - 80; };
  on(window, 'keydown', (e) => {
    if (e.metaKey || e.ctrlKey || e.altKey || !inView()) return;
    if (e.target.closest('input, textarea, select, summary, a, .top, dialog, .model-list, .brand-tabs, .film-chips') || document.querySelector('dialog[open]')) return;
    if (e.key === ' ') { e.preventDefault(); if (!e.repeat) shutterDown(); return; }
    const k = KEYMAP[e.key];
    if (k === undefined) return;
    e.preventDefault();
    if (k === KEY.WHEEL_L || k === KEY.WHEEL_R) return click(k === KEY.WHEEL_R ? 1 : -1);
    if (!e.repeat) camera.press(k);
  });
  on(window, 'keyup', (e) => {
    if (e.key === ' ') { shutterUp(); return; }
    const k = KEYMAP[e.key];
    if (k !== undefined && k !== KEY.WHEEL_L && k !== KEY.WHEEL_R) camera.release(k);
  });

  // ------------------------------------------------------------ go
  const loading = screen.querySelector('.loading');
  if (typeof WebAssembly !== 'object') {
    loading.querySelector('span').innerHTML = SAY.nowasm();
    say('nowasm');
  } else camera.start(body).then(() => {
    if (ac.signal.aborted) return;
    loading.classList.add('gone');
    say('menu');
  }).catch((e) => {
    console.error(e);
    loading.querySelector('span').innerHTML = SAY.crash();
    say('crash');
  });

  return {
    body, camera,
    destroy() {
      ac.abort();
      clearTimeout(held && held.t);
      camera.stop();
      if (window.mfilm === camera) window.mfilm = null;
      live.stop();
      if (tools) tools.remove();
      if (note) note.classList.remove('live', 'work');
      host.innerHTML = '';
    },
  };
}
