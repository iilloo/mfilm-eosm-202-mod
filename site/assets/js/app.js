/* M-Film website: the page script (plain JS, no build step).
   Versions, repositories and download files come from config.js (window.MF_CONFIG);
   films and EOS cameras from data.js. The Canon EOS simulator is assets/sim/embed.js (an ES module,
   loaded when a camera is shown); the download buttons are assets/js/downloads.js. */

const T = (en, th) => `<span class="en">${en}</span><span class="th">${th ?? en}</span>`;
const $ = (s, r = document) => r.querySelector(s);
const $$ = (s, r = document) => [...r.querySelectorAll(s)];
/* localStorage throws when storage is off (some private windows, blocked cookies): the page works without it */
const store = {
  get: k => { try { return localStorage.getItem(k); } catch { return null; } },
  set: (k, v) => { try { localStorage.setItem(k, v); } catch {} },
};
const IMG = 'assets/img/';
const FILMS = window.MF_FILMS || [];
const EOS = window.MF_EOS || [];
const CFG = window.MF_CONFIG;
const GH = r => `${CFG.github.web}/${r}`;
const asset = (repo, tag, name) => `${CFG.github.web}/${repo}/releases/download/${tag}/${name}`;
/* ๆ keeps to the word before it (Thai headings): a no-break space, so it never starts a line by itself */
const MAI = s => s.replace(/ ๆ/g, ' ๆ');
/* A page drawn from ?f= or ?cam= gets its own title, description and address, for search engines (they run
   this script) and for links shared from the page: the HTML's own are the page's in general. */
function setMeta(title, desc, path) {
  const url = 'https://mfilm.app/' + path;
  const set = (attr, key, v) => {
    let m = document.head.querySelector(`meta[${attr}="${key}"]`);
    if (!m) { m = document.createElement('meta'); m.setAttribute(attr, key); document.head.appendChild(m); }
    m.setAttribute('content', v);
  };
  document.title = title;
  set('name', 'description', desc); set('property', 'og:title', title); set('property', 'og:description', desc);
  set('property', 'og:url', url);
  let c = document.head.querySelector('link[rel="canonical"]');
  if (!c) { c = document.createElement('link'); c.rel = 'canonical'; document.head.appendChild(c); }
  c.href = url;
}

/* ---------- the three families (one entry per repo; add a fourth here) ---------- */
const FAMILIES = {
  eos: {
    key: 'eos', name: 'Canon EOS', sys: 'Magic Lantern', status: 'stable',
    statusText: T('Stable', 'พร้อมใช้'), release: CFG.eos.fallback, releaseKind: T('release', 'release'),
    repo: GH(CFG.eos.repo), public: true,
    sim: 'wasm',
    blurb: T('DSLRs and the EOS M that run Magic Lantern. The film OS runs in your browser, the same code as on the camera.',
             'DSLR และ EOS M ที่รัน Magic Lantern ได้ มีตัวจำลองกล้องเล่นบนเบราว์เซอร์ ใช้โค้ดเดียวกับในกล้อง'),
  },
  pshot: {
    key: 'pshot', name: 'Canon PowerShot', sys: 'CHDK', status: 'alpha',
    statusText: T('Alpha', 'รุ่นทดสอบ (Alpha)'), release: CFG.chdk.tag, releaseKind: T('pre-release', 'pre-release'),
    repo: GH(CFG.chdk.repo), public: true,
    sim: 'preview',
    blurb: T('Compact PowerShots running CHDK 1.7.0. An alpha for testers: built and tested on a PC, never run on a camera yet.',
             'PowerShot ที่รัน CHDK 1.7.0 เป็นรุ่นทดสอบสำหรับผู้ทดสอบ ทดสอบบน PC แล้ว แต่ยังไม่เคยรันบนกล้องจริง'),
  },
  sony: {
    key: 'sony', name: 'Sony', sys: 'PlayMemories Camera Apps', status: 'stable',
    statusText: T('Ready on a5000', 'a5000 พร้อมใช้'), release: CFG.sony.version,
    releaseKind: T('release', 'release'),
    repo: GH(CFG.sony.release) + '/releases/tag/' + CFG.sony.tag, public: true,
    sim: 'sony',
    blurb: T('An in-camera app for five Sony bodies, with all 79 films. One-click installer for Windows and Mac. Tested on the a5000; the a5100, a6000, a6300 and a6500 are waiting for their first real-camera test.',
             'แอปในกล้องสำหรับ Sony 5 รุ่น ฟิล์มครบ 79 แบบ มีโปรแกรมติดตั้งคลิกเดียวทั้ง Windows และ Mac ทดสอบบน a5000 แล้ว ส่วน a5100, a6000, a6300, a6500 รอทดสอบบนกล้องจริง'),
  },
};

/* PowerShot cameras and risk groups: from the v0.1.0-alpha.1 release notes */
const PSHOT = [
  { id: 'G7X', n: 'PowerShot G7 X', build: 'DIGIC6 (d6)', risk: 'lower' },
  { id: 'G5X', n: 'PowerShot G5 X', build: 'DIGIC6 (d6)', risk: 'lower' },
  { id: 'G16', n: 'PowerShot G16', build: 'DIGIC6 (d6)', risk: 'lower' },
  { id: 'G15', n: 'PowerShot G15', build: 'DIGIC4-5 (d45)', risk: 'medium' },
  { id: 'S110', n: 'PowerShot S110', build: 'DIGIC4-5 (d45)', risk: 'medium' },
  { id: 'G1X', n: 'PowerShot G1 X', build: 'DIGIC4-5 (d45)', risk: 'medium' },
  { id: 'SX50', n: 'PowerShot SX50 HS', build: 'DIGIC4-5 (d45)', risk: 'medium' },
  { id: 'G12', n: 'PowerShot G12', build: 'DIGIC4-5 (d45)', risk: 'higher' },
  { id: 'S95', n: 'PowerShot S95', build: 'DIGIC4-5 (d45)', risk: 'higher' },
  { id: 'G7X2', n: 'PowerShot G7 X Mark II', build: 'DIGIC7 (d7)', risk: 'experimental' },
];
const RISK = {
  lower: T('Lower risk · start here', 'เสี่ยงต่ำ · เริ่มที่นี่'),
  medium: T('Medium risk', 'เสี่ยงปานกลาง'),
  higher: T('Higher risk', 'เสี่ยงสูง'),
  experimental: T('Experimental', 'ทดลอง'),
};
const PSHOT_FILMS = ['portra400', 'gold200', 'ektar100', 'superia400', 'hp5', 'trix400', 'cinestill800t', 'velvia50'];
const SONY = CFG.sony.models;
const SONY_FILMS = CFG.sony.films === 'all' ? FILMS.length : CFG.sony.films.length;
const SHELF_TH = { 'Colour negative': 'ฟิล์มสีเนกาทีฟ', 'Slide and cross-processed': 'สไลด์และ cross-process', 'Black and white': 'ขาวดำ', 'Cinema': 'ฟิล์มภาพยนตร์' };
/* Bangkok set: Mark's photos developed through the real M-Film v0.2.7 colour tables
   (mfilm-photo-library/v027-developed-4x3). Order alternates day and night. The fallback when
   assets/data/photos.json (all 79 films) does not load. */
const BKK = ['c200', 'xtra400', 'e100', 'vision500t', 'vision250d', 'portra800p2', 'ultramax400', 'vision50d', 'verita200d', 'portra800p1'];
/* assets/data/photos.json (scripts/develop-web-photos.py), when it is there: a Bangkok frame for each
   film it lists, developed through the real colour tables, and the compare-slider set. Loaded before the page draws. */
let PHOTOS = null;
const isBkk = k => !!(PHOTOS && PHOTOS.films && PHOTOS.films[k]) || BKK.includes(k);
const photo = (k, small) => {
  const p = PHOTOS && PHOTOS.films && PHOTOS.films[k];
  if (p) return small ? p.small : p.src;
  return `${IMG}bkk/${k}${small ? '-s' : ''}.jpg`;   // where the script writes every film
};
const ICON = {
  menu: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true"><path d="M4 7h16M4 12h16M4 17h16"/></svg>',
  close: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true"><path d="M6 6l12 12M18 6L6 18"/></svg>',
  pause: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><rect x="6" y="5" width="4" height="14" rx="1"/><rect x="14" y="5" width="4" height="14" rx="1"/></svg>',
  play: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M7 5v14l12-7z"/></svg>',
};

/* Back photos of the EOS bodies (view and screen glass in px, from site/js/bodies.js) */
const BACKS = {
  eosm: [[1400, 905], [178, 238, 795, 531]], '100d': [[1400, 1202], [118, 572, 775, 522]],
  '1100d': [[1400, 1172], [149, 583, 628, 452]], '500d': [[1400, 1200], [113, 612, 680, 514]],
  '550d': [[1400, 1162], [116, 579, 698, 469]], '600d': [[1400, 1110], [195, 513, 702, 484]],
  '650d': [[1400, 1130], [217, 527, 697, 453]], '700d': [[1400, 1126], [219, 525, 694, 454]],
  '60d': [[1400, 1124], [177, 552, 639, 436]], '70d': [[1400, 1138], [199, 543, 669, 458]],
  '6d': [[1400, 1155], [185, 532, 659, 463]], '5d3': [[1400, 1191], [207, 586, 629, 430]],
  '5d2': [[1400, 1126], [213, 547, 550, 410]], '50d': [[1400, 1179], [129, 542, 613, 450]],
};
const backOf = id => BACKS[id.split('.')[0].toLowerCase()] ? id.split('.')[0].toLowerCase() : null;
/* Back photos of the Sony bodies (2720 x 1530, the LCD cut out; from assets/sim/sony/bodies.js) */
const SONY_BACKS = {
  'ILCE-5000': ['a5000', [375, 531, 1374, 774]], 'ILCE-5100': ['a5100', [261, 495, 1524, 878]],
  'ILCE-6000': ['a6000', [472, 626, 1105, 625]], 'ILCE-6300': ['a6300', [346, 591, 1304, 743]],
  'ILCE-6500': ['a6500', [366, 586, 1282, 736]],
};

const ST = {
  working: ['stable', T('Working', 'ใช้ได้')], issues: ['issues', T('Issues', 'มีปัญหาที่รู้')],
  testing: ['alpha', T('Testing', 'รอทดสอบ')], alpha: ['alpha', T('Alpha', 'Alpha')],
  stable: ['stable', T('Stable', 'พร้อมใช้')], dev: ['dev', T('In development', 'กำลังพัฒนา')],
  beta: ['alpha', T('Beta', 'Beta')],
};
const stMark = (k, text) => `<span class="st ${ST[k][0]}"><i></i>${text ?? ST[k][1]}</span>`;
const famMark = f => `<span class="st ${f.status}"><i></i>${f.statusText}</span>`;

/* ---------- language ---------- */
function setLang(l) {
  document.documentElement.dataset.lang = l;
  document.documentElement.lang = l;
  store.set('mf-lang', l);
  const b = $('.lang'); if (b) b.textContent = l === 'th' ? 'EN' : 'TH';
}

/* ---------- header / footer ---------- */
const PAGES = [
  ['index.html', 'home', T('Home', 'หน้าแรก')],
  ['try.html', 'try', T('Try a camera', 'ลองเล่นกล้อง')],
  ['films.html', 'films', T('Films', 'ฟิล์ม')],
  ['cameras.html', 'cameras', T('Cameras', 'กล้อง')],
  ['install.html', 'install', T('Install', 'ติดตั้ง')],
  ['darkrooms.html', 'darkrooms', 'Darkrooms'],
  ['faq.html', 'faq', T('FAQ & Download', 'คำถาม & ดาวน์โหลด')],
];
function chrome() {
  const page = document.body.dataset.page;
  const idx = PAGES.findIndex(p => p[1] === page || (page === 'film' && p[1] === 'films'));
  const n = String(idx + 1).padStart(2, '0');
  const hdr = document.createElement('header');
  hdr.className = 'top';
  hdr.innerHTML = `<div class="wrap">
    <a class="brand" href="index.html"><img src="${IMG}mfilm.png" alt=""> M·FILM</a>
    <span class="counter tnum" title="Frame"><b>${n}</b> / ${String(PAGES.length).padStart(2, '0')}</span>
    <nav class="nav" id="nav">
      ${PAGES.slice(1).map(p => `<a href="${p[0]}" ${p[1] === page || (page === 'film' && p[1] === 'films') ? 'aria-current="page"' : ''}>${p[2]}</a>`).join('')}
      <button class="lang" type="button" aria-label="ภาษาไทย / English">TH</button>
      <a class="btn sm" href="faq.html#download">${T('Download', 'ดาวน์โหลด')}</a>
    </nav>
    <button class="menu-btn" type="button" aria-label="Menu" aria-controls="nav" aria-expanded="false">${ICON.menu}</button>
  </div>`;
  document.body.prepend(hdr);
  /* skip link: first stop for keyboard users */
  const main = $('main'); if (main) { main.id = main.id || 'main'; main.tabIndex = -1; }
  hdr.insertAdjacentHTML('beforebegin', `<a class="skip" href="#${main ? main.id : 'main'}">${T('Skip to content', 'ข้ามไปที่เนื้อหา')}</a>`);
  const mb = $('.menu-btn'), nav = $('#nav');
  const setMenu = open => { nav.classList.toggle('open', open); mb.setAttribute('aria-expanded', open); mb.innerHTML = open ? ICON.close : ICON.menu; };
  mb.onclick = () => setMenu(!nav.classList.contains('open'));
  addEventListener('keydown', e => { if (e.key === 'Escape' && nav.classList.contains('open')) { setMenu(false); mb.focus(); } });

  const ft = document.createElement('footer');
  ft.innerHTML = `<div class="wrap"><div class="foot">
    <div><a class="brand" href="index.html"><img src="${IMG}mfilm.png" alt="" style="width:24px;height:24px"> M·FILM</a>
      <p style="margin-top:12px">${T('Your camera, shot like film.', 'กล้องของคุณ ถ่ายแบบฟิล์ม')}</p></div>
    <div><b>${T('Cameras', 'กล้อง')}</b>${Object.values(FAMILIES).map(f => `<a href="cameras.html#${f.key}">${f.name}</a>`).join('')}</div>
    <div><b>${T('Project', 'โปรเจกต์')}</b>
      <a href="${FAMILIES.eos.repo}">GitHub · EOS</a><a href="${FAMILIES.pshot.repo}">GitHub · PowerShot</a>
      <a href="${GH(CFG.darkrooms.repo)}">GitHub · Darkrooms</a>
      <a href="${FAMILIES.eos.repo}/blob/main/TESTING.md">${T('Test a camera', 'ช่วยทดสอบกล้อง')}</a></div>
    <div><b>${T('Follow', 'ติดตาม')}</b><a href="${CFG.site.instagram}">Instagram</a>
      <a href="${CFG.site.threads}">Threads</a><a href="${CFG.site.x}">X</a></div>
  </div>
  <p class="foot-small">M-Film by HNGSeries · GPL · ${T('Built on Magic Lantern and CHDK. Not affiliated with Canon or Sony.', 'สร้างบน Magic Lantern และ CHDK ไม่มีส่วนเกี่ยวข้องกับ Canon หรือ Sony')}</p></div>`;
  document.body.append(ft);

  $('.lang').onclick = () => setLang(document.documentElement.dataset.lang === 'th' ? 'en' : 'th');
}

/* ---------- develop + reveal on scroll ---------- */
function watch() {
  const io = new IntersectionObserver(es => es.forEach(e => {
    if (e.isIntersecting) { e.target.classList.add('in'); io.unobserve(e.target); }
  }), { threshold: .15 });
  $$('.rv, .develop').forEach(el => io.observe(el));
}
function redevelop(img, src) {
  img.classList.remove('in'); img.classList.add('develop');
  img.onload = () => requestAnimationFrame(() => requestAnimationFrame(() => img.classList.add('in')));
  img.src = src;
}

/* ---------- film strip (hero) ---------- */
function strip(el) {
  const item = (f, dup) => `<a href="film.html?f=${f.k}" ${dup ? 'tabindex="-1" aria-hidden="true"' : ''}><img src="${photo(f.k, true)}" alt="" loading="lazy"><span>${f.n}</span></a>`;
  const fs = BKK.map(k => FILMS.find(f => f.k === k));
  el.innerHTML = `<div class="strip-track">${fs.map(f => item(f)).join('')}${fs.map(f => item(f, true)).join('')}</div>
    <button class="strip-ctl" type="button" aria-label="${document.documentElement.lang === 'en' ? 'Pause the film strip' : 'หยุดแถบฟิล์ม'}">${ICON.pause}</button>`;
  const b = $('.strip-ctl', el);
  b.onclick = () => { const p = el.classList.toggle('paused'); b.innerHTML = p ? ICON.play : ICON.pause; b.setAttribute('aria-label', p ? 'Play / เล่นต่อ' : 'Pause / หยุด'); };
  b.setAttribute('aria-label', 'Pause / หยุด');
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) b.hidden = true;
}

/* ---------- camera bodies without a photo: drawn, neutral (not product art) ---------- */
function drawnBody(kind) {
  const g = { fill: '#1c1b19', stroke: '#3a3835' };
  if (kind === 'compact') return { view: [1400, 1000], screen: [170, 250, 720, 480], svg:
    `<svg class="body" viewBox="0 0 1400 1000" aria-hidden="true"><rect x="80" y="160" width="1240" height="680" rx="70" fill="${g.fill}" stroke="${g.stroke}" stroke-width="3"/>
    <rect x="150" y="230" width="760" height="520" rx="14" fill="#0e0e0d" stroke="${g.stroke}"/>
    <circle cx="1120" cy="520" r="120" fill="none" stroke="${g.stroke}" stroke-width="16"/><circle cx="1120" cy="520" r="44" fill="${g.stroke}"/>
    <circle cx="1020" cy="300" r="28" fill="${g.stroke}"/><circle cx="1220" cy="300" r="28" fill="${g.stroke}"/><circle cx="1020" cy="740" r="28" fill="${g.stroke}"/><circle cx="1220" cy="740" r="28" fill="${g.stroke}"/>
    <rect x="1000" y="120" width="150" height="40" rx="12" fill="${g.stroke}"/></svg>` };
  if (kind === 'mirrorless') return { view: [1400, 1000], screen: [150, 300, 780, 440], svg:
    `<svg class="body" viewBox="0 0 1400 1000" aria-hidden="true"><path d="M70 240 H1180 Q1330 240 1330 400 V820 Q1330 860 1290 860 H110 Q70 860 70 820 Z" fill="${g.fill}" stroke="${g.stroke}" stroke-width="3"/>
    <rect x="130" y="280" width="820" height="480" rx="10" fill="#0e0e0d" stroke="${g.stroke}"/>
    <circle cx="1140" cy="600" r="110" fill="none" stroke="${g.stroke}" stroke-width="16"/><circle cx="1140" cy="600" r="40" fill="${g.stroke}"/>
    <circle cx="1050" cy="380" r="26" fill="${g.stroke}"/><circle cx="1230" cy="380" r="26" fill="${g.stroke}"/><circle cx="1230" cy="790" r="26" fill="${g.stroke}"/>
    <rect x="1080" y="200" width="140" height="40" rx="12" fill="${g.stroke}"/></svg>` };
  return { view: [1400, 1100], screen: [190, 520, 690, 460], svg:
    `<svg class="body" viewBox="0 0 1400 1100" aria-hidden="true"><path d="M60 360 H480 L560 200 H860 L940 360 H1260 Q1340 360 1340 440 V1000 Q1340 1060 1280 1060 H120 Q60 1060 60 1000 Z" fill="${g.fill}" stroke="${g.stroke}" stroke-width="3"/>
    <rect x="170" y="500" width="730" height="500" rx="14" fill="#0e0e0d" stroke="${g.stroke}"/>
    <circle cx="1100" cy="800" r="130" fill="none" stroke="${g.stroke}" stroke-width="16"/><circle cx="1100" cy="800" r="46" fill="${g.stroke}"/>
    <circle cx="1000" cy="450" r="28" fill="${g.stroke}"/><circle cx="1200" cy="450" r="28" fill="${g.stroke}"/></svg>` };
}

/* ---------- the stage: one camera, its screen, and what the screen can honestly show ---------- */
function modelsOf(fam) {
  if (fam === 'eos') return EOS.map(c => ({ id: c.id, n: c.n.replace(/^Canon /, ''), st: c.st, fw: c.fw }));
  if (fam === 'pshot') return PSHOT.map(c => ({ id: c.id, n: c.n, st: 'alpha' }));
  return SONY.map(c => ({ id: c.id, n: c.n, st: c.st }));
}

/* the playable cameras: the real Canon EOS film OS (assets/sim/embed.js) and the M-Film Sony app's
   screens (assets/sim/sony/embed.js). One per stage, put in when the stage is on screen (lazy) or at
   once, and taken out when the visitor picks another body or family */
const SIMS = { wasm: '../sim/embed.js?v=28', sony: '../sim/sony/embed.js?v=28' };
const simModules = {};
const loadSim = kind => simModules[kind] || (simModules[kind] = import(SIMS[kind]));
function unmountSim(host) {
  host._simToken = null;
  if (host._io) { host._io.disconnect(); host._io = null; }
  if (host._sim) { host._sim.destroy(); host._sim = null; }
}
function mountSim(host, kind, platform, opts) {
  if (host._sim && host._sim.platform === platform) return true;
  if (host._simToken && host._simPlatform === platform) return true;   // already on its way
  unmountSim(host);
  const token = host._simToken = {};
  host._simPlatform = platform;
  const under = host.nextElementSibling && host.nextElementSibling.classList.contains('cam-under') ? host.nextElementSibling : null;
  const go = () => loadSim(kind).then(m => {
    if (host._simToken !== token) return;
    host._sim = m.mount(host, { platform, under, onStep: opts.onStep });
    host._sim.platform = platform;
  }).catch(e => {
    console.error(e);
    const note = under && $('.mode-note', under);
    if (note) note.innerHTML = `<span class="dot-still"></span>${T('The camera could not load here. Try a newer browser.', 'โหลดกล้องไม่ได้ ลองเบราว์เซอร์ที่ใหม่กว่า')}`;
  });
  if (opts.lazy && 'IntersectionObserver' in window) {
    host._io = new IntersectionObserver(es => { if (es.some(e => e.isIntersecting)) { host._io.disconnect(); host._io = null; go(); } }, { rootMargin: '200px 0px' });
    host._io.observe(host);
    return false;
  }
  go();
  return false;
}

function renderStage(host, fam, modelId, filmKey, opts = {}) {
  const F = FAMILIES[fam];
  const live = F.sim in SIMS;
  if (live) {
    if (mountSim(host, F.sim, modelId, opts)) return;   // this body is already there
    // until the camera module is in (or the stage scrolls into view), the back photo stands in for it
  } else unmountSim(host);
  let body, img = '';
  const back = fam === 'eos' ? backOf(modelId) : null;
  const sback = fam === 'sony' ? SONY_BACKS[modelId] : null;
  if (back) { const [v, s] = BACKS[back]; body = { view: v, screen: s }; img = `<img class="body" src="${IMG}backs/${back}.webp" alt="">`; }
  else if (sback) { body = { view: [2720, 1530], screen: sback[1] }; img = `<img class="body" src="${IMG}sony-backs/${sback[0]}.webp" alt="">`; }
  else { body = drawnBody(fam === 'pshot' ? 'compact' : fam === 'sony' ? 'mirrorless' : 'dslr'); img = body.svg; }
  const [W, H] = body.view, [sx, sy, sw, sh] = body.screen;
  const pos = `left:${sx / W * 100}%;top:${sy / H * 100}%;width:${sw / W * 100}%;height:${sh / H * 100}%`;
  let screen;
  if (live) screen = `<div style="color:var(--muted);font-size:14px">${F.sim === 'sony' ? T('Loading M-Film…', 'กำลังโหลด M-Film…') : T('Loading the film OS…', 'กำลังโหลด film OS…')}</div>`;
  else if (F.sim === 'preview') {
    const ps = PHOTOS && PHOTOS.powershot && PHOTOS.powershot.films[filmKey];
    screen = ps
      ? `<img src="${ps}" alt=""><div class="scr-note">${T('Preview of the film look on a Bangkok RAW, developed through the real colour table; not the camera’s screen', 'พรีวิวโทนฟิล์มบน RAW จากกรุงเทพฯ ล้างผ่านตารางสีจริง ไม่ใช่หน้าจอจริงของกล้อง')}</div>`
      : `<img src="${photo(filmKey)}" alt=""><div class="scr-note">${T('Preview of the film look, not the camera’s screen', 'พรีวิวโทนฟิล์ม ไม่ใช่หน้าจอจริงของกล้อง')}</div>`;
  }
  else screen = `<div style="text-align:center;padding:8%"><div style="font:700 clamp(16px,2.4vw,28px) var(--mark);letter-spacing:.1em">M·FILM</div>
    <div style="margin-top:8px;font-size:clamp(11px,1.2vw,14px);color:var(--faint)">${T('In development · no simulator yet', 'กำลังพัฒนา · ยังไม่มีตัวจำลอง')}</div></div>`;
  host.innerHTML = `<div class="cam-frame swap" style="--ar:${W}/${H};--arn:${(W / H).toFixed(3)}">${img}<div class="cam-screen boot" style="${pos}">${screen}</div></div>`;
  const under = host.nextElementSibling;
  if (under && under.classList.contains('cam-under')) {
    under.querySelector('.mode-note').innerHTML = live
      ? `<span class="dot-live"></span>${F.sim === 'sony' ? T('Playable: the app’s own screens', 'เล่นได้จริง: หน้าจอเดียวกับแอปในกล้อง') : T('Playable: the same code as on the camera', 'เล่นได้จริง: โค้ดเดียวกับในกล้อง')}`
      : F.sim === 'preview'
        ? `<span class="dot-still"></span>${T('Preview mode: film looks only, no simulator yet', 'โหมดพรีวิว: ดูโทนฟิล์ม ยังไม่มีตัวจำลอง')}`
        : `<span class="dot-still"></span>${T('Not playable yet', 'ยังเล่นไม่ได้')}`;
  }
}

/* ---------- home teaser + Try page share this controller ---------- */
function stageController(root, opts = {}) {
  const state = { fam: 'eos', model: store.get('mf-eos') || 'EOSM.202', film: BKK[0] };
  if (!EOS.some(c => c.id === state.model)) state.model = 'EOSM.202';
  const q = new URLSearchParams(location.search);
  if (opts.url && Object.hasOwn(FAMILIES, q.get('cam') || '')) {
    state.fam = q.get('cam');
    const ms = modelsOf(state.fam);
    state.model = ms.some(m => m.id === q.get('model')) ? q.get('model') : state.fam === 'eos' ? state.model : ms[0].id;
  }
  const tabs = $('.brand-tabs', root), stage = $('.stage-host', root), list = $('.model-list', root);
  tabs.innerHTML = Object.values(FAMILIES).map(f => `<button role="tab" data-fam="${f.key}">${f.name}${famMark(f)}</button>`).join('');
  /* film chips under the stage: the PowerShot preview only (the EOS camera has its own film shelf) */
  function films() {
    if (state.fam === 'pshot') return PSHOT_FILMS;
    return [];
  }
  function draw() {
    $$('button', tabs).forEach(b => b.setAttribute('aria-selected', b.dataset.fam === state.fam));
    if (!films().includes(state.film) && films().length) state.film = films()[0];
    if (state.fam === 'eos') store.set('mf-eos', state.model);
    renderStage(stage, state.fam, state.model, state.film, { lazy: !!opts.lazy, onStep: opts.onStep });
    if (list) list.innerHTML = modelsOf(state.fam).map(m => `<li><button data-id="${m.id}" aria-pressed="${m.id === state.model}"><span>${m.n}</span>${stMark(m.st, '')}</button></li>`).join('');
    const sel = $('select.model-select', root);
    if (sel) sel.innerHTML = modelsOf(state.fam).map(m => `<option value="${m.id}" ${m.id === state.model ? 'selected' : ''}>${m.n}</option>`).join('');
    if (opts.onChange) opts.onChange(state);
    if (opts.url) history.replaceState(null, '', `?cam=${state.fam}&model=${encodeURIComponent(state.model)}`);
  }
  const firstModel = fam => fam === 'eos' ? (EOS.some(c => c.id === store.get('mf-eos')) ? store.get('mf-eos') : 'EOSM.202') : modelsOf(fam)[0].id;
  tabs.onclick = e => { const b = e.target.closest('button'); if (!b || b.dataset.fam === state.fam) return; state.fam = b.dataset.fam; state.model = firstModel(state.fam); draw(); };
  if (list) list.onclick = e => { const b = e.target.closest('button'); if (!b) return; state.model = b.dataset.id; draw(); };
  const sel = $('select.model-select', root); if (sel) sel.onchange = () => { state.model = sel.value; draw(); };
  /* keyboard: [ and ] switch the family, like turning a dial. On the EOS camera they turn its dial instead. */
  if (opts.keys) addEventListener('keydown', e => {
    if (e.target.matches('input,select,textarea') || state.fam === 'eos') return;
    const ks = Object.keys(FAMILIES), i = ks.indexOf(state.fam);
    if (e.key === ']' || e.key === '[') { state.fam = ks[(i + (e.key === ']' ? 1 : ks.length - 1)) % ks.length]; state.model = firstModel(state.fam); draw(); }
  });
  state.setFilm = k => { state.film = k; draw(); };
  state.films = films;
  draw();
  return state;
}

/* ---------- PAGES ---------- */
const PAGE = {
  home() {
    strip($('#strip'));
    $('#mounts').innerHTML = Object.values(FAMILIES).map(f => `<a href="cameras.html#${f.key}"><span class="label">${f.sys}</span><b>${f.name}</b>${famMark(f)}</a>`).join('');
    stageController($('#teaser'), { lazy: true });
    // showcase
    const frame = $('#sc-img'), cap = $('#sc-cap');
    const list = $('#sc-list');
    const show = k => {
      const f = FILMS.find(x => x.k === k);
      redevelop(frame, photo(k));
      frame.alt = `${f.n}: Bangkok`;
      cap.innerHTML = `<b>${f.n}</b><span class="faint tnum">ISO ${f.iso} · ${f.p}</span>`;
      $$('button', list).forEach(b => b.setAttribute('aria-pressed', b.dataset.k === k));
    };
    list.innerHTML = BKK.map(k => { const f = FILMS.find(x => x.k === k); return `<li><button data-k="${k}"><img src="${photo(k, true)}" alt=""><span>${f.n}</span><span class="iso">${f.iso}</span></button></li>`; }).join('');
    /* auto-advance (WCAG 2.2.2): stops for good on any choice, pauses on hover/focus, and has its own button */
    const pb = $('#sc-play');
    let i = 0, auto = 0, stopped = matchMedia('(prefers-reduced-motion: reduce)').matches, held = false;
    const tick = () => { if (!held) show(BKK[i = (i + 1) % BKK.length]); };
    const run = on => { clearInterval(auto); auto = on ? setInterval(tick, 4200) : 0; pb.innerHTML = (on ? ICON.pause : ICON.play) + (on ? T('Pause', 'หยุดเลื่อน') : T('Play', 'เลื่อนอัตโนมัติ')); pb.setAttribute('aria-pressed', !on); };
    pb.onclick = () => { stopped = !!auto; run(!auto); };
    list.onclick = e => { const b = e.target.closest('button'); if (b) { i = BKK.indexOf(b.dataset.k); show(b.dataset.k); stopped = true; run(false); } };
    const sc = $('.showcase');
    sc.addEventListener('pointerenter', () => held = true); sc.addEventListener('pointerleave', () => held = false);
    sc.addEventListener('focusin', () => held = true); sc.addEventListener('focusout', () => held = false);
    show(BKK[0]); run(!stopped);
    $$('.n-films').forEach(e => e.textContent = FILMS.length);
    $('#fams').innerHTML = famCols();
    if ($('#new027')) $('#new027').innerHTML = whatsNew();
  },

  try() {
    const guide = $('#guide'), chips = $('#chips'), callout = $('#callout');
    /* the guide follows the camera: load → shoot → develop → prints */
    const STEP = { load: 0, shoot: 1, develop: 2, prints: 3, done: 3 };
    const onStep = s => { if (!(s in STEP)) return; $$('li', guide).forEach((li, j) => { li.classList.toggle('on', j === STEP[s]); li.classList.toggle('done', j < STEP[s] || s === 'done'); }); };
    const ctl = stageController($('#try'), { url: true, keys: true, onStep, onChange: s => {
      const F = FAMILIES[s.fam];
      $('#fam-name').textContent = F.name; $('#fam-sys').textContent = F.sys;
      $('#fam-st').innerHTML = famMark(F);
      $$('.sim-keys [data-keys]').forEach(e => { e.hidden = e.dataset.keys !== F.sim; });
      if (F.sim === 'wasm') guide.innerHTML = `
        <li class="on"><b>${T('Load a roll', 'ใส่ฟิล์ม')}</b>${T('Turn the dial along the shelf, SET to load.', 'หมุนปุ่มเลือกฟิล์มบนชั้น กด SET เพื่อใส่')}</li>
        <li><b>${T('Shoot the roll', 'ถ่ายให้หมดม้วน')}</b>${T('Shutter or Space. No picture comes up: that’s the point.', 'กดชัตเตอร์หรือ Space ไม่มีภาพขึ้นให้ดู นั่นคือความตั้งใจ')}</li>
        <li><b>${T('Develop it', 'ล้างฟิล์ม')}</b>${T('When the roll ends the camera asks. Watch the darkroom work.', 'หมดม้วนแล้วกล้องจะถาม ดูห้องมืดทำงาน')}</li>
        <li><b>${T('See the prints', 'ดูภาพที่ได้')}</b>${T('PLAY shows the contact sheet.', 'กด PLAY ดู contact sheet และทุกภาพ')}</li>`;
      else if (F.sim === 'sony') guide.innerHTML = `
        <li class="on"><b>${T('Load a roll', 'ใส่ฟิล์ม')}</b>${T('◄ ► or the wheel picks a film on the shelf, ENTER loads it.', 'กด ◄ ► หรือหมุนวงล้อเลือกฟิล์มบนชั้น กด ENTER เพื่อใส่')}</li>
        <li><b>${T('Shoot the roll', 'ถ่ายให้หมดม้วน')}</b>${T('Shutter or Space. MOVIE changes the mode, MENU opens M-Film.', 'กดชัตเตอร์หรือ Space ปุ่ม MOVIE เปลี่ยนโหมด ปุ่ม MENU เปิด M-Film')}</li>
        <li><b>${T('Develop it', 'ล้างฟิล์ม')}</b>${T('Rewind the roll, then Darkroom on HOME. Watch the trays work.', 'กรอฟิล์มกลับ แล้วเข้า Darkroom ในหน้า HOME ดูห้องมืดทำงาน')}</li>
        <li><b>${T('See the prints', 'ดูภาพที่ได้')}</b>${T('Each frame in the film’s real colours. ENTER zooms.', 'ดูทุกภาพด้วยสีฟิล์มจริง กด ENTER เพื่อซูม')}</li>`;
      else if (F.sim === 'preview') guide.innerHTML = `
        <li class="on"><b>${T('Pick a film', 'เลือกฟิล์ม')}</b>${T('This build has 8 film looks. See each one on the screen.', 'รุ่นนี้มี 8 ฟิล์ม เลือกแล้วดูโทนบนจอ')}</li>
        <li><b>${T('Check your camera', 'เช็กรุ่นกล้อง')}</b>${T('10 PowerShots, grouped by risk.', 'รองรับ 10 รุ่น แบ่งตามระดับความเสี่ยง')}</li>
        <li><b>${T('Help test it', 'ช่วยทดสอบ')}</b>${T('Own one? The alpha needs testers.', 'มีกล้องรุ่นนี้? เรากำลังหาคนช่วยทดสอบ')}</li>`;
      else guide.innerHTML = `
        <li class="on"><b>${T('What exists', 'ตอนนี้มีอะไร')}</b>${T(`M-Film Sony ${CFG.sony.version}: all ${SONY_FILMS} films, film shelf, rolls, an in-camera darkroom. Five bodies.`, `M-Film Sony ${CFG.sony.version}: ฟิล์มครบ ${SONY_FILMS} แบบ ชั้นฟิล์ม ม้วนฟิล์ม และห้องมืดในกล้อง รองรับ 5 รุ่น`)}</li>
        <li><b>${T('Where it stands', 'สถานะล่าสุด')}</b>${T('a5000: Beta, tested on a real camera. a5100, a6000, a6300, a6500: supported by the same build, not yet tested on a real camera. Compressed RAW only.', 'a5000: Beta (ทดสอบบนกล้องจริงแล้ว) ส่วน a5100, a6000, a6300, a6500: build เดียวกันรองรับ แต่ยังไม่ทดสอบบนกล้องจริง ล้างได้เฉพาะ RAW แบบบีบอัด')}</li>
        <li><b>${T('Get it', 'โหลดไปใช้')}</b>${T('One-click installer for Windows and Mac, or install the app by hand.', 'มีโปรแกรมติดตั้งคลิกเดียวทั้ง Windows และ Mac หรือจะลงแอปเองก็ได้')} <a class="link" href="install.html?cam=sony">${T('Install →', 'ติดตั้ง →')}</a></li>`;
      const fs = s.films();
      chips.parentElement.hidden = !fs.length;
      chips.innerHTML = fs.map(k => `<button data-k="${k}" aria-pressed="${k === s.film}">${FILMS.find(f => f.k === k).n.replace(/^(Kodak|Fujifilm|Fujicolor|Fujichrome|Ilford) /, '')}</button>`).join('');
      callout.innerHTML = F.sim === 'wasm'
        ? `<b>${T('Playable now.', 'เล่นได้แล้ว')}</b> ${T(`This is the real film OS (M-Film ${CFG.eos.fallback}) compiled to WebAssembly, running in your browser. Switch bodies to see where each camera keeps its buttons.`, `นี่คือ film OS ตัวจริง (M-Film ${CFG.eos.fallback}) ที่คอมไพล์เป็น WebAssembly ทำงานอยู่ในเบราว์เซอร์ของคุณ สลับรุ่นเพื่อดูตำแหน่งปุ่มของแต่ละกล้อง`)} <a class="link" href="install.html?cam=eos">${T('Install →', 'ติดตั้ง →')}</a>`
        : F.sim === 'preview'
          ? `<b>${T('Preview, not a simulator.', 'พรีวิว ไม่ใช่ตัวจำลอง')}</b> ${T('The PowerShot screens are not in the browser yet. What you see is the film look on a sample photo.', 'ยังไม่มีหน้าจอ PowerShot บนเบราว์เซอร์ สิ่งที่เห็นคือโทนฟิล์มบนภาพตัวอย่าง')} <a class="link" href="install.html?cam=pshot">${T('Tester guide →', 'คู่มือผู้ทดสอบ →')}</a>`
          : F.sim === 'sony'
            ? `<b>${T('Playable now.', 'เล่นได้แล้ว')}</b> ${T(`The screens of M-Film Sony ${CFG.sony.version}, redrawn in your browser, on the back of each body. The prints use the films’ real colour tables on sample photos; the camera develops your own RAW files.`, `หน้าจอของ M-Film Sony ${CFG.sony.version} วาดใหม่ในเบราว์เซอร์ บนด้านหลังของกล้องแต่ละรุ่น รูปที่ล้างใช้ตารางสีฟิล์มจริงกับภาพตัวอย่าง ส่วนในกล้องจะล้าง RAW ของคุณเอง`)} <a class="link" href="install.html?cam=sony">${T('Install →', 'ติดตั้ง →')}</a>`
            : `<b>${T('Not playable here yet.', 'ยังเล่นบนเว็บไม่ได้')}</b> <a class="link" href="install.html?cam=${F.key}">${T('Install →', 'ติดตั้ง →')}</a>`;
    } });
    chips.onclick = e => { const b = e.target.closest('button'); if (b) ctl.setFilm(b.dataset.k); };
  },

  films() {
    const shelves = [...new Set(FILMS.map(f => f.s))];
    const tabs = $('#shelf-tabs'), grid = $('#lt'), q = $('#q');
    const th = SHELF_TH;
    let shelf = 'all', only = 'all';
    tabs.innerHTML = [`<button role="tab" data-s="all">${T('All', 'ทั้งหมด')}<span>${FILMS.length}</span></button>`]
      .concat(shelves.map(s => `<button role="tab" data-s="${s}">${T(s, th[s])}<span>${FILMS.filter(f => f.s === s).length}</span></button>`)).join('');
    const draw = () => {
      $$('button', tabs).forEach(b => b.setAttribute('aria-selected', b.dataset.s === shelf));
      const t = q.value.trim().toLowerCase();
      const list = FILMS.filter(f => (shelf === 'all' || f.s === shelf) && (only === 'all' || PSHOT_FILMS.includes(f.k)) && (!t || (f.n + f.d + f.iso + f.p).toLowerCase().includes(t)));
      grid.innerHTML = list.map(f => `<a href="film.html?f=${f.k}"><div class="ph"><img src="${photo(f.k, true)}" alt="" loading="lazy">${isBkk(f.k) ? `<span class="ph-tag">${T('Bangkok · v0.2.7', 'กรุงเทพฯ · v0.2.7')}</span>` : ''}</div>
        <div class="meta"><b>${f.n}</b><span class="iso">ISO ${f.iso}</span></div><div class="d">${f.p} · ${f.d}</div></a>`).join('') || `<p class="muted">${T('No film matches.', 'ไม่พบฟิล์มที่ค้นหา')}</p>`;
      $('#count').textContent = list.length;
    };
    tabs.onclick = e => { const b = e.target.closest('button'); if (b) { shelf = b.dataset.s; draw(); } };
    q.oninput = draw;
    $$('input[name=on]').forEach(r => r.onchange = () => { only = r.value; draw(); });
    $$('.n-films').forEach(e => e.textContent = FILMS.length);
    draw();
  },

  film() {
    const k = new URLSearchParams(location.search).get('f') || 'portra400';
    const i = Math.max(0, FILMS.findIndex(f => f.k === k)), f = FILMS[i];
    setMeta(`${f.n} film look · M-Film`,
      `${f.n}, ISO ${f.iso}, ${f.p}: ${f.d}. One of ${FILMS.length} film looks in M-Film for Canon and Sony cameras.`, `film.html?f=${f.k}`);
    $('#f-shelf').innerHTML = T(f.s, SHELF_TH[f.s]);
    $('#f-name').textContent = f.n; $('#f-desc').textContent = f.d;
    const other = f.s === 'Black and white' ? (f.k === 'trix400' ? 'hp5' : 'trix400') : (f.k === 'portra400' ? 'ektar100' : 'portra400');
    const a = $('#cmp-a'), b = $('#cmp-b'), sel = $('#cmp-sel');
    /* compare set (photos.json → compare): one RAW per scene, developed through every film, plus the
       plain digital version. Without it, each film's own frame. */
    const C = PHOTOS && PHOTOS.compare;
    const scenes = C ? Object.keys(C).filter(s => C[s] && C[s].films && C[s].films[f.k]) : [];
    const night = /\d+t$/.test(f.k) || ((PHOTOS && PHOTOS.films && PHOTOS.films[f.k]) || {}).time === 'night';
    let scene = scenes.includes(night ? 'night' : 'day') ? (night ? 'night' : 'day') : scenes[0];
    const nameOf = key => key === 'digital' ? (document.documentElement.lang === 'en' ? 'Digital (no film)' : 'ดิจิทัล (ไม่ใส่ฟิล์ม)') : FILMS.find(x => x.k === key).n;
    const srcOf = key => scene ? (key === 'digital' ? C[scene].digital : C[scene].films[key]) : photo(key);
    const fillSel = keep => {
      const keys = scene ? ['digital', ...FILMS.map(x => x.k).filter(x => x !== f.k && C[scene].films[x])] : FILMS.map(x => x.k).filter(x => x !== f.k);
      const pick = keys.includes(keep) ? keep : keys[0];
      sel.innerHTML = keys.map(x => `<option value="${x}" ${x === pick ? 'selected' : ''}>${nameOf(x)}</option>`).join('');
      a.src = srcOf(pick); b.src = srcOf(f.k);
    };
    $('#cmp').classList.toggle('c43', !!scene);
    fillSel(scene ? 'digital' : other);
    const sw = $('#cmp-scene');
    if (sw) {
      sw.hidden = scenes.length < 2;
      sw.innerHTML = scenes.map(s => `<button type="button" class="chip" data-scene="${s}" aria-pressed="${s === scene}">${s === 'night' ? T('Night', 'กลางคืน') : T('Day', 'กลางวัน')}</button>`).join('');
      sw.onclick = e => { const bt = e.target.closest('button'); if (!bt) return; scene = bt.dataset.scene; $$('button', sw).forEach(x => x.setAttribute('aria-pressed', x === bt)); fillSel(sel.value); setTags(); };
    }
    /* the film's own Bangkok frame sits above; the slider shows one shared scene so both sides match */
    const fp = $('#f-photo');
    if (fp) fp.innerHTML = isBkk(f.k)
      ? `<img src="${photo(f.k)}" alt="${f.n}: Bangkok" width="1600" height="1200"><figcaption>${T('Bangkok, developed through the real M-Film colour table for this film.', 'กรุงเทพฯ ล้างผ่านตารางสีจริงของฟิล์มนี้ใน M-Film')}</figcaption>`
      : '';
    if (fp) fp.hidden = !isBkk(f.k);
    $('#cmp-cap').innerHTML = scene
      ? T('One RAW frame from Bangkok, developed through each film’s real M-Film colour table. “Digital” is the same RAW with no film.', 'ภาพ RAW เดียวกันจากกรุงเทพฯ ล้างผ่านตารางสีจริงของแต่ละฟิล์มใน M-Film ส่วน “ดิจิทัล” คือ RAW เดียวกันที่ไม่ใส่ฟิล์ม')
      : T('Two films, each on its own Bangkok frame.', 'ฟิล์มสองแบบ แต่ละแบบบนภาพกรุงเทพฯ ของตัวเอง');
    const cmp = $('#cmp');
    const setTags = () => { $('#tag-a').textContent = nameOf(sel.value); $('#tag-b').textContent = f.n; const v = parseFloat(cmp.style.getPropertyValue('--x')) || 50; cmp.setAttribute('aria-valuenow', Math.round(v)); cmp.setAttribute('aria-valuetext', `${Math.round(v)}% ${f.n}`); };
    sel.onchange = () => { a.src = srcOf(sel.value); setTags(); }; setTags();
    /* slider: drag, or keyboard (arrows, Home/End); announced as a slider */
    const setX = x => { x = Math.min(100, Math.max(0, x)); cmp.style.setProperty('--x', x + '%'); cmp.setAttribute('aria-valuenow', Math.round(x)); cmp.setAttribute('aria-valuetext', `${Math.round(x)}% ${f.n}`); };
    const move = e => { const r = cmp.getBoundingClientRect(); setX((e.clientX - r.left) / r.width * 100); };
    cmp.onpointerdown = e => { cmp.setPointerCapture(e.pointerId); move(e); cmp.onpointermove = move; };
    cmp.onpointerup = cmp.onpointercancel = () => { cmp.onpointermove = null; };
    Object.assign(cmp, { tabIndex: 0 });
    cmp.setAttribute('role', 'slider'); cmp.setAttribute('aria-valuemin', 0); cmp.setAttribute('aria-valuemax', 100);
    cmp.setAttribute('aria-label', document.documentElement.lang === 'en' ? 'Compare two films' : 'เลื่อนเทียบฟิล์มสองแบบ');
    cmp.onkeydown = e => { const cur = parseFloat(cmp.style.getPropertyValue('--x')) || 50;
      const k = { ArrowLeft: cur - 5, ArrowDown: cur - 5, ArrowRight: cur + 5, ArrowUp: cur + 5, Home: 0, End: 100 }[e.key];
      if (k !== undefined) { e.preventDefault(); setX(k); } };
    setX(50);
    const yes = T('Yes', 'มี'), tbc = T('To be confirmed', 'รอยืนยัน');
    $('#spec').innerHTML = [
      ['ISO', f.iso], [T('Process', 'กระบวนการล้าง'), f.p], [T('Shelf', 'ชั้น'), T(f.s, SHELF_TH[f.s])], [T('Look', 'ที่มาของโทน'), f.st || '—'],
      ['Canon EOS', yes], ['Canon PowerShot', PSHOT_FILMS.includes(f.k) ? T('Yes · optional films zip', 'มี · ใน zip ฟิล์มเสริม') : '—'],
      ['Sony', CFG.sony.films === 'all' || CFG.sony.films.includes(f.k)
        ? T(`Yes · ${CFG.sony.version}`, `มี · ${CFG.sony.version}`) : tbc],
    ].map(([d, v]) => `<div><dt>${d}</dt><dd>${v}</dd></div>`).join('');
    const prev = FILMS[(i - 1 + FILMS.length) % FILMS.length], next = FILMS[(i + 1) % FILMS.length];
    $('#pn').innerHTML = `<a href="film.html?f=${prev.k}">← ${prev.n}</a><span class="faint tnum">${i + 1} / ${FILMS.length}</span><a href="film.html?f=${next.k}">${next.n} →</a>`;
    $('#more').innerHTML = FILMS.filter(x => x.s === f.s && x.k !== f.k).slice(0, 4).map(x => `<a href="film.html?f=${x.k}"><div class="ph"><img src="${photo(x.k, true)}" alt="" loading="lazy">${isBkk(x.k) ? `<span class="ph-tag">${T('Bangkok · v0.2.7', 'กรุงเทพฯ · v0.2.7')}</span>` : ''}</div><div class="meta"><b>${x.n}</b><span class="iso">ISO ${x.iso}</span></div></a>`).join('');
  },

  cameras() {
    const counts = s => EOS.filter(c => c.st === s).length;
    $('#eos-sum').innerHTML = `${stMark('working')} <span class="tnum faint">${counts('working')}</span> &nbsp; ${stMark('issues')} <span class="tnum faint">${counts('issues')}</span> &nbsp; ${stMark('testing')} <span class="tnum faint">${counts('testing')}</span>`;
    $('#eos-rows').innerHTML = EOS.map(c => {
      const b = backOf(c.id);
      return `<tr><td>${b ? `<img class="thumb" src="${IMG}backs/${b}.webp" alt="" loading="lazy">` : ''}</td><td><b>${c.n.replace(/^Canon /, '')}</b></td>
        <td class="fw hide-s">${c.fw}</td><td>${stMark(c.st)}</td>
        <td><details class="nd"><summary>${T('Notes', 'หมายเหตุ')}</summary><p><span class="en">${md(c.note)}</span><span class="th">${md(c.noteth || c.note)}</span></p></details></td>
        <td><a class="link" href="try.html?cam=eos&model=${encodeURIComponent(c.id)}">${T('Try', 'ลอง')}</a></td></tr>`;
    }).join('');
    $('#eos-later').innerHTML = `${T('Not yet (Magic Lantern itself is experimental there):', 'ยังไม่รองรับ (Magic Lantern บนรุ่นเหล่านี้ยังเป็นรุ่นทดลอง):')} ${(window.MF_EOS_LATER || []).map(n => n.replace(/^Canon /, '')).join(' · ')}`;
    $('#ps-rows').innerHTML = PSHOT.map(c => `<tr><td><b>${c.n}</b></td><td class="fw">${c.build}</td><td>${RISK[c.risk]}</td><td>${stMark('alpha', T('Alpha · untested on camera', 'Alpha · ยังไม่ทดสอบบนกล้อง'))}</td>
      <td><a class="link" href="try.html?cam=pshot&model=${c.id}">${T('Preview', 'พรีวิว')}</a></td></tr>`).join('');
    $('#fams').innerHTML = famCols(true);
    if ($('#eos-new')) $('#eos-new').innerHTML = whatsNew();
    // sticky family nav follows the scroll
    const links = $$('.fam-nav a');
    const io = new IntersectionObserver(es => es.forEach(e => { if (e.isIntersecting) links.forEach(a => a.classList.toggle('on', a.hash === '#' + e.target.id)); }), { rootMargin: '-40% 0px -55% 0px' });
    $$('.fam-sec').forEach(s => io.observe(s));
  },

  install() {
    const pick = $('#pick3'), out = $('#wizard'), eosGuide = $('#eos-guide');
    const q = new URLSearchParams(location.search);
    /* ?cam=<family>; ?camera=<EOS body> is the old install page's link: the Canon EOS guide (#eos-guide,
       assets/eos/install.js, which keeps its step in #s1 … #s7). The PowerShot step is &step=<n>. */
    let fam = Object.hasOwn(FAMILIES, q.get('cam') || '') ? q.get('cam') : q.get('camera') ? 'eos' : null;
    let step = Math.max(0, (parseInt(q.get('step'), 10) || 1) - 1);
    const url = () => {
      const p = new URLSearchParams(location.search);
      p.set('cam', fam);
      if (fam === 'pshot' || fam === 'sony') p.set('step', step + 1); else p.delete('step');
      if (fam !== 'eos') p.delete('camera');
      history.replaceState(null, '', '?' + p + (fam === 'eos' ? location.hash : ''));
    };
    pick.innerHTML = Object.values(FAMILIES).map(f => `<button data-fam="${f.key}" aria-pressed="${f.key === fam}">
      <span class="label">${f.sys}</span><b>${f.name}</b>${famMark(f)}<span class="meta tnum">${f.release} · ${f.releaseKind}</span></button>`).join('');
    pick.onclick = e => {
      const b = e.target.closest('button'); if (!b) return;
      fam = b.dataset.fam; step = 0; url(); draw(true);
      (fam === 'eos' ? eosGuide : out).scrollIntoView({ behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth', block: 'start' });
    };
    function draw(anim) {
      $$('button', pick).forEach(b => b.setAttribute('aria-pressed', b.dataset.fam === fam));
      if (fam) setMeta(`Install M-Film on ${fam === 'sony' ? 'Sony a5000, a6000 and more' : FAMILIES[fam].name} · M-Film`,
        `How to install M-Film, the film camera interface, on ${fam === 'sony' ? 'the Sony a5000, a5100, a6000, a6300 and a6500' : FAMILIES[fam].name} (${FAMILIES[fam].sys}), step by step.`,
        `install.html?cam=${fam}`);
      eosGuide.hidden = fam !== 'eos';
      out.hidden = fam === 'eos';
      if (fam === 'eos') { out.innerHTML = ''; return; }
      if (!fam) { out.innerHTML = `<p class="muted" style="padding:40px 0">${T('Choose your camera family above: each has its own steps.', 'เลือกตระกูลกล้องด้านบนก่อน แต่ละแบบมีขั้นตอนของตัวเอง')}</p>`; return; }
      const steps = fam === 'sony' ? sonySteps() : psSteps();
      step = Math.min(step, steps.length - 1);
      out.innerHTML = `<div class="ig">
        <div class="ig-bar"><span class="tnum faint">${T('Step', 'ขั้นที่')} <b style="color:var(--ink)">${step + 1}</b> / ${steps.length}</span>
          <div class="ig-segs">${steps.map((_, j) => `<i class="${j <= step ? 'on' : ''}"></i>`).join('')}</div>
          <div style="display:flex;gap:8px"><button class="btn ghost sm" data-go="-1" ${step === 0 ? 'disabled' : ''}>←</button><button class="btn sm" data-go="1" ${step === steps.length - 1 ? 'disabled' : ''} id="next">${T('Next', 'ถัดไป')} →</button></div></div>
        <section class="ig-step ${anim ? 'anim' : ''}"><div class="n">${step + 1}</div>${steps[step]}</section></div>`;
      $$('[data-go]', out).forEach(b => b.onclick = () => { step += +b.dataset.go; url(); draw(true); });
      const gate = $('#gate', out); if (gate) { $('#next').disabled = !gate.checked; gate.onchange = () => { $('#next').disabled = !gate.checked; }; }
    }
    if (fam) url();
    draw(false);
  },

  darkrooms() {},
  faq() {},
};

/* Darkrooms screenshots (assets/img/darkrooms/shots.json, scripts/develop-web-photos.py --darkrooms):
   each <img data-shot="slot"> gets the real 0.3.4 capture when there is one, and loses its mockup tag.
   A figure marked data-shot-only stays hidden until its capture exists. */
function darkroomShots(shots) {
  $$('img[data-shot]').forEach(img => {
    const s = shots && shots[img.dataset.shot];
    const fig = img.closest('figure');
    if (!s) { if (fig && fig.hasAttribute('data-shot-only')) fig.hidden = true; return; }
    img.src = s.src; if (s.w) { img.width = s.w; img.height = s.h; }
    if (s.alt) img.alt = s.alt;
    if (fig) { fig.hidden = false; fig.classList.remove('mock'); const tag = $('.mock-tag', fig); if (tag) tag.remove(); }
    const cap = fig && $('figcaption .src', fig); if (cap) cap.innerHTML = T(`Darkrooms ${s.version || ''} screenshot`, `ภาพหน้าจอ Darkrooms ${s.version || ''}`);
  });
}

/* cameras.txt notes: `code`, *emphasis*, [text](TESTING.md#…) and #issue numbers (same idea as site/js/sections.js) */
function md(s) {
  if (!s) return '—';
  const esc = s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/"/g, '&quot;');
  const repo = FAMILIES.eos.repo;
  return esc.replace(/`([^`]+)`/g, '<code>$1</code>')
    .replace(/\*([^*]+)\*/g, '<em>$1</em>')
    .replace(/\[([^\]]+)\]\(([^)]+)\)/g, (_, t, u) => `<a class="link" href="${/^https?:/.test(u) ? u : repo + '/blob/main/' + u}">${t}</a>`)
    .replace(/(^|[\s(,])#(\d+)/g, (_, p, n) => `${p}<a class="link" href="${repo}/issues/${n}">#${n}</a>`);
}

/* M-Film EOS v0.3.0: what a user gets (from the v0.2.6 to v0.3.0 release notes; "not tried on a camera" is their wording) */
function whatsNew() {
  const untried = `<span class="st alpha"><i></i>${T('Not tried on a camera yet', 'ยังไม่ได้ลองบนกล้องจริง')}</span>`;
  const items = [
    [T('M-Film Core on the EOS M', 'M-Film Core บน EOS M'), 'v0.3.0', T('The EOS M starts straight into M-Film, with no Magic Lantern menu. Shelf 13.5 → 20-28 frames a second, a Medium print 72-89 s → 48-50 s a frame.', 'EOS M เปิดแล้วเข้า M-Film เลย ไม่มีเมนู Magic Lantern ชั้นฟิล์ม 13.5 → 20-28 เฟรมต่อวินาที ล้างรูป Medium 72-89 → 48-50 วินาทีต่อเฟรม'), ''],
    [T('25 languages', '25 ภาษา'), 'v0.3.0', T('Settings → Language: the EOS M’s menu languages, Thai, Chinese, Japanese, Korean and Arabic included.', 'Settings → Language: ตามภาษาเมนูของ EOS M รวมไทย จีน ญี่ปุ่น เกาหลี และอาหรับ'), ''],
    [T('Rewind from the Darkroom', 'กรอฟิล์มจากหน้า Darkroom'), 'v0.3.0', T('SET on the roll in the camera rewinds it; it then waits in the list to be developed.', 'กด SET ที่ม้วนในกล้องเพื่อกรอ แล้วม้วนนั้นรอล้างในรายการ'), ''],
    [T('Settings → Flash', 'Settings → Flash'), 'v0.3.0', T('Turns Canon’s flash firing on and off, on a camera that can.', 'เปิดปิดการยิงแฟลชของ Canon บนกล้องที่ทำได้'), untried],
    [T('A faster film shelf', 'ชั้นฟิล์มเร็วขึ้น'), 'v0.2.8', T('A new shelf and a roll’s loading start sooner. A camera that can’t keep up spins the shelf with simpler canisters, sharp again when it stops. The frame rate on a camera has not been measured yet.', 'เปลี่ยนชั้นและใส่ฟิล์มเริ่มเร็วขึ้น กล้องที่ช้าจะหมุนชั้นด้วยกลักแบบวาดเร็ว หยุดแล้วกลับมาคมเท่าเดิม ยังไม่ได้วัดความเร็วบนกล้องจริง'), ''],
    [T('An interrupted develop recovers', 'ล้างฟิล์มที่ค้างต่อได้'), 'v0.2.8', T('A develop cut off by a flat battery is found and finished, and a frame stopped halfway leaves no half picture behind.', 'ถ้าแบตหมดตอนกำลังล้าง Darkroom จะหาเฟรมที่ไม่ครบแล้วล้างใหม่ และเฟรมที่หยุดกลางคันจะไม่ทิ้งรูปครึ่งเดียวไว้'), ''],
    [T('79 films, four shelves', 'ฟิล์ม 79 แบบ ใน 4 ชั้น'), 'v0.2.6', T('COLOUR 30 · SLIDE 20 · B&W 22 · CINE 7, plus RECENT and FAVORITES tabs.', 'สี 30 · สไลด์ 20 · ขาวดำ 22 · ภาพยนตร์ 7 และแท็บ RECENT กับ FAVORITES'), ''],
    [T('Real canister art', 'ภาพกลักฟิล์มจริง'), 'v0.2.6', T('Each film shows its own canister on the shelf (FOSCANS.BIN).', 'ทุกฟิล์มมีภาพกลักของตัวเองบนชั้น (FOSCANS.BIN)'), untried],
    [T('FAVORITES', 'ฟิล์มโปรด (FAVORITES)'), 'v0.2.6', T('Star up to 5 films with TRASH (AV on the 1100D, two fingers on touch screens); they get their own tab.', 'กด TRASH เพื่อติดดาวได้ถึง 5 ฟิล์ม (1100D ใช้ AV จอสัมผัสใช้สองนิ้ว) แล้วขึ้นในแท็บของตัวเอง'), untried],
    [T('ISO lock', 'ล็อก ISO ตามฟิล์ม'), 'v0.2.7', T('Settings → Film ISO: Free or Locked. Locked snaps the dial back to the film’s ISO.', 'Settings → Film ISO: Free หรือ Locked ถ้าล็อก หมุนปุ่มแล้วจะเด้งกลับเป็น ISO ของฟิล์ม'), untried],
    [T('Develop again', 'ล้างใหม่อีกครั้ง'), 'v0.2.7', T('In the Darkroom, RIGHT on a developed roll, then SET: it is developed again from the RAWs.', 'ในห้องมืด กด RIGHT บนม้วนที่ล้างแล้ว แล้วกด SET จะล้างใหม่จากไฟล์ RAW'), ''],
    [T('Date stamp colour', 'สีของตัวเลขวันที่'), 'v0.2.7', T('White on black-and-white films, orange on colour.', 'ฟิล์มขาวดำเป็นสีขาว ฟิล์มสีเป็นสีส้ม'), ''],
    [T('Support page', 'หน้า Support'), 'v0.2.7', T('The last item in Settings: a QR code to buy the maker a coffee, and the socials.', 'เมนูสุดท้ายใน Settings: QR code เลี้ยงกาแฟผู้พัฒนา และช่องทางโซเชียล'), ''],
  ];
  return `<ul class="feats">${items.map(([h, v, p, s]) => `<li><span class="v">${v}</span><b>${h}</b><p>${p}</p>${s ? `<div style="margin-top:8px">${s}</div>` : ''}</li>`).join('')}</ul>`;
}

function famCols(withLinks) {
  return Object.values(FAMILIES).map((f, i) => `<a class="fam" href="${withLinks ? '#' + f.key : 'cameras.html#' + f.key}">
    <span class="num">0${i + 1} · ${f.sys}</span><h3>${f.name}</h3>${famMark(f)}<p>${f.blurb}</p>
    <dl><dt>${T('Release', 'เวอร์ชัน')}</dt><dd>${f.release} <span class="faint">(${f.releaseKind})</span></dd>
    <dt>${T('Cameras', 'กล้อง')}</dt><dd>${f.key === 'eos' ? EOS.length + T(' entries', ' รายการ') : f.key === 'pshot' ? PSHOT.length : SONY.length + T(' (a5000 tested)', ' (ทดสอบแล้ว: a5000)')}</dd>
    <dt>${T('Films', 'ฟิล์ม')}</dt><dd>${f.key === 'eos' ? FILMS.length : f.key === 'pshot' ? PSHOT_FILMS.length : SONY_FILMS}</dd>
    <dt>${T('Try in browser', 'ลองบนเว็บ')}</dt><dd>${f.sim in SIMS ? T('Playable', 'เล่นได้จริง') : f.sim === 'preview' ? T('Film preview', 'พรีวิวฟิล์ม') : T('Not yet', 'ยังไม่มี')}</dd></dl>
    <span class="go">${T('Details →', 'ดูรายละเอียด →')}</span></a>`).join('');
}

/* ---------- install steps ---------- */
function path(...p) { return `<div class="path">${p.map(x => `<span>${x}</span>`).join('<i>→</i>')}</div>`; }
function psSteps() {
  return [
    `<h2>${T('Read this first: it is an alpha', 'อ่านก่อน: นี่คือรุ่นทดสอบ')}</h2>
     <div class="warn"><b>${T('This build has never run on a real camera.', 'รุ่นนี้ยังไม่เคยรันบนกล้องจริง')}</b>
     <p>${T('Built and tested on a PC with real .CR2 files. It may hang or draw screens wrongly: take the battery out if it does. Use a spare card with nothing on it you need.', 'ทดสอบบน PC ด้วยไฟล์ .CR2 จริง อาจค้างหรือแสดงจอผิดได้ ถ้าค้างให้ถอดแบต ใช้การ์ดสำรองที่ไม่มีข้อมูลสำคัญ')}</p></div>
     <label class="gate"><input type="checkbox" id="gate"> ${T('I understand, and I have a spare card.', 'เข้าใจแล้ว และมีการ์ดสำรอง')}</label>`,
    `<h2>${T('Is your camera on the list?', 'กล้องของคุณอยู่ในรายการไหม')}</h2>
     <table class="risk"><tr><th>${T('Risk', 'ความเสี่ยง')}</th><th>${T('Cameras', 'กล้อง')}</th><th>${T('Module build', 'module build')}</th></tr>
     ${['lower', 'medium', 'higher', 'experimental'].map(r => `<tr><td>${RISK[r]}</td><td>${PSHOT.filter(c => c.risk === r).map(c => c.n.replace('PowerShot ', '')).join(', ')}</td><td class="tnum">${PSHOT.find(c => c.risk === r).build}</td></tr>`).join('')}</table>
     <p class="tip">${T('Other PowerShots are not supported.', 'PowerShot รุ่นอื่นยังไม่รองรับ')}</p>`,
    `<h2>${T('Install CHDK 1.7.0 (full)', 'ติดตั้ง CHDK 1.7.0 (แบบ full)')}</h2><p>${T('The build for your camera and firmware. Checked against build 6358. CHDK 1.6.x does not work.', 'เลือก build ตามรุ่นและ firmware ของกล้อง ตรวจสอบกับ build 6358 แล้ว ถ้าเป็น CHDK 1.6.x จะใช้ไม่ได้')}</p><a class="btn ghost" href="${CFG.chdk.chdkTrunk}" target="_blank" rel="noopener">${T('CHDK 1.7.0 trunk builds ↗', 'ดาวน์โหลด CHDK 1.7.0 (trunk) ↗')}</a>`,
    `<h2>${T('Set up the Canon menu', 'ตั้งค่าเมนู Canon')}</h2>${path('Image quality', 'RAW')}${path('File Numbering', 'Continuous')}`,
    psDownload(),
    `<h2>${T('Copy to the card, as INSTALL.txt says', 'คัดลอกลงการ์ดตาม INSTALL.txt')}</h2><p>${T('Pick the folder that matches your camera’s module build. The zip’s INSTALL.txt is the reference.', 'เลือกโฟลเดอร์ที่ตรงกับ module build ของกล้อง ยึด INSTALL.txt ใน zip เป็นหลัก')}</p>`,
    `<h2>${T('Test, following the testing guide', 'ทดสอบตามคู่มือผู้ทดสอบ')}</h2><p>${T('The guide says what to try first and what to write down. Photos develop at size S on the camera for now.', 'คู่มือบอกว่าควรลองอะไรก่อนและต้องจดอะไร ตอนนี้ล้างภาพในกล้องได้เฉพาะขนาด S')}</p><a class="btn ghost" href="${FAMILIES.pshot.repo}/blob/main/docs/TESTING.md">TESTING.md ↗</a>`,
    `<h2>${T('Tell us what happened', 'ส่งผลการทดสอบ')}</h2><p>${T('Worked or not, every report helps. Removing it: delete CHDK/MODULES/MFILM.FLT, CHDK/SCRIPTS/MFILMPRB.LUA and the MFILM folder.', 'ได้หรือไม่ได้ก็ช่วยเราได้ทั้งนั้น ถ้าจะลบออก: ลบ CHDK/MODULES/MFILM.FLT, CHDK/SCRIPTS/MFILMPRB.LUA และโฟลเดอร์ MFILM')}</p><a class="btn" href="${FAMILIES.pshot.repo}/issues/new/choose">${T('Send a test report ↗', 'ส่งรายงานผลทดสอบ ↗')}</a>`,
  ];
}
/* PowerShot files: fixed names on the pre-release, so plain links (no API call needed) */
function psDownload() {
  const { repo, tag, files } = CFG.chdk, u = n => asset(repo, tag, n);
  return `<h2>${T('Download and check', 'ดาวน์โหลดและตรวจไฟล์')}</h2>
    <p>${T('The module, and, optional, the films zip (8 film looks). Check each against its .sha256.', 'ตัวโมดูล และ zip ฟิล์มเสริม (โทนฟิล์ม 8 แบบ ถ้าต้องการ) ตรวจแต่ละไฟล์กับ .sha256 ของมัน')}</p>
    <p class="warn small">${T('Never run on a real camera yet.', 'ยังไม่เคยรันบนกล้องจริง')}</p>
    <div style="display:flex;gap:12px;flex-wrap:wrap">
      <a class="btn" href="${u(files.module)}">${T('Download', 'ดาวน์โหลด')} ${files.module}</a>
      <a class="btn ghost" href="${u(files.films)}">${T('Films zip', 'zip ฟิล์มเสริม')}</a></div>
    <p class="small" style="margin-top:14px"><a class="link" href="${u(files.module + '.sha256')}">${files.module}.sha256</a> · <a class="link" href="${u(files.films + '.sha256')}">${files.films}.sha256</a> · <a class="link" href="${GH(repo)}/releases/tag/${tag}">${T('Release page ↗', 'หน้า release ↗')}</a></p>`;
}
/* Sony: fixed names on the release (CFG.sony), so plain links. One installer for all five bodies. */
function sonyOS() {
  const p = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || navigator.userAgent;
  return /win/i.test(p) ? 'win' : /mac/i.test(p) ? 'mac' : 'other';
}
function sonySteps() {
  const S = CFG.sony, u = n => asset(S.release, S.tag, n), os = sonyOS();
  const code = c => `<pre class="code" style="white-space:pre-wrap;overflow-wrap:anywhere;margin:10px 0">${c}</pre>`;
  const win = `<a class="btn${os === 'win' ? '' : ' ghost'}" href="${u(S.files.win)}">Windows 10/11</a>`;
  const macs = `<a class="btn${os === 'mac' ? '' : ' ghost'}" href="${u(S.files.macArm)}">${T('Mac, Apple chip (M1–M4)', 'Mac ชิป Apple (M1–M4)')}</a>
      <a class="btn ghost" href="${u(S.files.macIntel)}">${T('Mac, Intel chip', 'Mac ชิป Intel')}</a>`;
  return [
    `<h2>${T('Is your camera on the list?', 'กล้องของคุณอยู่ในรายการไหม')}</h2>
     <p class="muted">${T(`M-Film Sony ${S.version} is an in-camera app (PlayMemories Camera Apps) with all ${SONY_FILMS} films, film shelf, rolls and an in-camera darkroom. One app, one installer, for all five bodies.`, `M-Film Sony ${S.version} เป็นแอปในกล้อง (PlayMemories Camera Apps) ฟิล์มครบ ${SONY_FILMS} แบบ มีชั้นฟิล์ม ม้วนฟิล์ม และห้องมืดในกล้อง แอปเดียว โปรแกรมติดตั้งเดียว ใช้ได้ทั้ง 5 รุ่น`)}</p>
     <ul class="sony-models" style="margin:20px 0 0;padding:0;list-style:none;display:grid;gap:10px;max-width:70ch">
      ${SONY.map(m => `<li style="display:flex;gap:12px;align-items:baseline;flex-wrap:wrap"><b style="min-width:12ch">${m.n}</b>${stMark(m.st)}<span class="muted small">${T(m.note[0], m.note[1])}</span></li>`).join('')}</ul>
     <p class="tip" style="margin-top:18px">${T(S.limits[0], S.limits[1])} ${T('The a6100, a6400 and newer, the a7 III and newer, ZV and RX100 VA and newer cannot install apps at all.', 'a6100, a6400 ขึ้นไป, a7 III ขึ้นไป, ZV และ RX100 VA ขึ้นไป ลงแอปไม่ได้เลย')}</p>
     <div class="warn"><b>${T('Ready on the a5000; beta on the other four.', 'a5000 พร้อมใช้ ส่วนอีก 4 รุ่นยังเป็น Beta')}</b><p>${T('If the camera hangs, take the battery out and put it back. Use a card with nothing on it you need.', 'ถ้ากล้องค้าง ให้ถอดแบตแล้วใส่ใหม่ และใช้การ์ดที่ไม่มีข้อมูลสำคัญ')}</p></div>`,

    `<h2>${T('Download the installer', 'ดาวน์โหลดโปรแกรมติดตั้ง')}</h2>
     <p>${T('A portable program with the app built in: nothing to install on the computer. Pick your computer, then unzip the file.', 'โปรแกรมพกพาที่มีแอปอยู่ในตัวแล้ว ไม่ต้องติดตั้งลงคอม เลือกตามเครื่องของคุณ แล้วแตกไฟล์ zip')}</p>
     <div style="display:flex;gap:12px;flex-wrap:wrap">${os === 'mac' ? macs + win : win + macs}</div>
     <p class="small" style="margin-top:14px">${T('Not sure which Mac? Apple menu › About This Mac: “Chip: Apple M…” is Apple, “Processor: Intel” is Intel.', 'ไม่แน่ใจว่า Mac แบบไหน? เมนู Apple › About This Mac ถ้าเขียน “Chip: Apple M…” คือชิป Apple ถ้าเขียน “Processor: Intel” คือ Intel')}</p>
     <p class="small"><a class="link" href="${u(S.files.sums)}">SHA256SUMS.txt</a> · <a class="link" href="${GH(S.release)}/releases/tag/${S.tag}">${T('Release page ↗', 'หน้า release ↗')}</a></p>`,

    `<h2>${T('Install with one click', 'ติดตั้งแบบคลิกเดียว')}</h2>
     <ol class="steps-list" style="display:grid;gap:12px;padding-left:1.2em">
      <li>${T('On the camera:', 'ที่กล้อง:')} ${path('MENU', 'Setup', 'USB Connection', 'MTP')}</li>
      <li>${T('Open the installer.', 'เปิดโปรแกรมติดตั้ง')}
        <p class="small muted">${T('<b>Windows</b>, the first time: “Windows protected your PC” › <b>More info</b> › <b>Run anyway</b>.', '<b>Windows</b> ครั้งแรก: ถ้าขึ้น “Windows protected your PC” กด <b>More info</b> › <b>Run anyway</b>')}<br>
        ${T('<b>Mac</b>, the first time: if it can’t be opened, System Settings › Privacy &amp; Security › <b>Open Anyway</b>, then open it again. Quit Photos and Image Capture first.', '<b>Mac</b> ครั้งแรก: ถ้าเปิดไม่ได้ ไปที่ System Settings › Privacy &amp; Security › กด <b>Open Anyway</b> แล้วเปิดอีกครั้ง ปิดแอป Photos และ Image Capture ก่อน')}</p></li>
      <li>${T('Connect the camera with a USB cable that carries data, straight into the computer.', 'เสียบสาย USB จากกล้องเข้าคอมตรงๆ (ใช้สายที่ส่งข้อมูลได้ ไม่ผ่าน hub)')}</li>
      <li>${T('Wait about a minute, until it says <b>Done!</b> in green. Then unplug the camera.', 'รอราว 1 นาที จนขึ้น <b>Done!</b> สีเขียว แล้วถอดสาย')}</li></ol>
     <p class="tip">${T('The installer names your camera. On the a5100, a6000, a6300 and a6500 it says the app is not yet tested on that body and installs anyway. On any other PlayMemories camera it stops and asks: press “Install anyway” only if you want to try.', 'โปรแกรมจะบอกว่าเสียบกล้องรุ่นไหน ถ้าเป็น a5100, a6000, a6300, a6500 จะบอกว่ายังไม่เคยทดสอบบนรุ่นนี้แล้วลงต่อเลย ถ้าเป็นกล้อง PlayMemories รุ่นอื่นจะหยุดถามก่อน กด “Install anyway” เฉพาะถ้าอยากลอง')}</p>
     <p class="small">${T('Not found? Check the camera is on and set to MTP (Mass Storage works on Windows too), unplug and plug in again, press “Try again”. Still stuck: press “Copy log” and send it to us.', 'ไม่เจอกล้อง? เช็กว่ากล้องเปิดอยู่และตั้งเป็น MTP (บน Windows ใช้ Mass Storage ก็ได้) ถอดสายแล้วเสียบใหม่ กด “Try again” ถ้ายังไม่ได้ กด “Copy log” แล้วส่งมาให้เรา')}</p>`,

    `<h2>${T('Or install it yourself', 'หรือติดตั้งเอง')}</h2>
     <p>${T('If the one-click installer doesn’t work for you, install the app file with Sony-PMCA-RE by ma1co, the free tool the installer is built on.', 'ถ้าโปรแกรมคลิกเดียวใช้ไม่ได้ ติดตั้งไฟล์แอปเองด้วย Sony-PMCA-RE ของ ma1co ซึ่งเป็นเครื่องมือฟรีตัวเดียวกับที่โปรแกรมคลิกเดียวใช้อยู่ข้างใน')}</p>
     <div style="display:flex;gap:12px;flex-wrap:wrap"><a class="btn" href="${u(S.files.apk)}">${T('Download', 'ดาวน์โหลด')} ${S.files.apk}</a><a class="btn ghost" href="${S.pmca}" target="_blank" rel="noopener">Sony-PMCA-RE ↗</a></div>
     <h3 style="margin-top:22px">${T('With a window (pmca-gui)', 'แบบมีหน้าต่าง (pmca-gui)')}</h3>
     <ol style="display:grid;gap:8px;padding-left:1.2em">
      <li>${T('From the Sony-PMCA-RE release page, download <b>pmca-gui</b> for Windows (<code>-win.exe</code>) or Mac (<code>-osx</code>).', 'จากหน้า release ของ Sony-PMCA-RE ดาวน์โหลด <b>pmca-gui</b> ของ Windows (<code>-win.exe</code>) หรือ Mac (<code>-osx</code>)')}</li>
      <li>${T('On the camera:', 'ที่กล้อง:')} ${path('MENU', 'Setup', 'USB Connection', 'MTP')} ${T('Connect it with USB.', 'แล้วเสียบสาย USB')}</li>
      <li>${T('Open pmca-gui, tab <b>Install app</b> › <b>Select an apk</b> › <b>Open apk…</b> › pick', 'เปิด pmca-gui ไปแท็บ <b>Install app</b> › เลือก <b>Select an apk</b> › กด <b>Open apk…</b> › เลือกไฟล์')} <code>${S.files.apk}</code></li>
      <li>${T('Press <b>Install selected app</b> and wait until it says the task completed.', 'กด <b>Install selected app</b> แล้วรอจนขึ้นว่าเสร็จ (Task completed)')}</li></ol>
     <h3 style="margin-top:22px">${T('From the command line (pmca-console)', 'แบบพิมพ์คำสั่ง (pmca-console)')}</h3>
     <p class="small">${T('Put pmca-console and the app file in one folder, open a terminal there, and run:', 'วาง pmca-console กับไฟล์แอปไว้โฟลเดอร์เดียวกัน เปิด terminal ที่โฟลเดอร์นั้น แล้วพิมพ์:')}</p>
     <p class="label">Windows (PowerShell)</p>${code(`Get-FileHash .\\${S.files.apk}\n.\\pmca-console-v0.18-win.exe install -f .\\${S.files.apk}`)}
     <p class="label">Mac (Terminal)</p>${code(`shasum -a 256 ${S.files.apk}\nchmod +x pmca-console-v0.18-osx\nxattr -d com.apple.quarantine pmca-console-v0.18-osx\n./pmca-console-v0.18-osx install -f ${S.files.apk}`)}
     <p class="tip">${T('Check the SHA256 against SHA256SUMS.txt first. Use only the <code>install</code> command: the tool can do other things to a camera that you don’t want. On a Mac, quit Photos and Image Capture; if the camera still isn’t found, run <code>killall PTPCamera ptpcamerad</code> and try again.', 'เช็กค่า SHA256 ให้ตรงกับ SHA256SUMS.txt ก่อน ใช้แค่คำสั่ง <code>install</code> เท่านั้น เครื่องมือนี้ทำอย่างอื่นกับกล้องได้อีกซึ่งเราไม่ต้องการ บน Mac ให้ปิด Photos และ Image Capture ถ้ายังไม่เจอกล้อง พิมพ์ <code>killall PTPCamera ptpcamerad</code> แล้วลองใหม่')}</p>`,

    `<h2>${T('Shoot your first roll', 'ถ่ายม้วนแรก')}</h2>
     ${path('MENU', 'Application List', 'M-Film')}
     <p>${T('Set the camera’s Quality to RAW+JPEG (compressed RAW): the darkroom develops the RAW files. Load a film from the shelf and shoot from inside the app; pictures taken outside M-Film are not on the roll.', 'ตั้ง Quality ของกล้องเป็น RAW+JPEG (RAW แบบบีบอัด) เพราะห้องมืดล้างจากไฟล์ RAW เลือกฟิล์มจากชั้นแล้วถ่ายจากในแอป รูปที่ถ่ายนอก M-Film จะไม่อยู่ในม้วน')}</p>
     <p class="small muted">${T('New version later: run the new installer the same way; your rolls and settings stay. Removing it: MENU › Application List › Application Management.', 'มีเวอร์ชันใหม่: ใช้โปรแกรมติดตั้งตัวใหม่แบบเดิม ม้วนและค่าที่ตั้งไว้ยังอยู่ครบ ถ้าจะลบแอป: MENU › Application List › Application Management')}</p>`,

    `<h2>${T('Tell us how it went', 'บอกผลให้เรารู้')}</h2>
     <p>${T('Especially on the a5100, a6000, a6300 and a6500: send the file <code>MFILM/MFILM.LOG</code> from the card, worked or not. It says which camera and firmware it ran on.', 'โดยเฉพาะ a5100, a6000, a6300, a6500: ส่งไฟล์ <code>MFILM/MFILM.LOG</code> จากการ์ดมาให้เรา ได้หรือไม่ได้ก็ตาม ในไฟล์บอกรุ่นกล้องและเฟิร์มแวร์ที่ใช้')}</p>
     <div style="display:flex;gap:12px;flex-wrap:wrap"><a class="btn" href="${FAMILIES.eos.repo}/issues/new/choose">${T('Send a report ↗', 'ส่งรายงาน ↗')}</a><a class="btn ghost" href="${CFG.site.instagram}">Instagram ↗</a></div>`,
  ];
}

/* ---------- boot ---------- */
/* the visitor's choice (mf-lang; mfilm.lang on the old site), else Thai for a Thai browser and English for the rest */
const savedLang = store.get('mf-lang') || store.get('mfilm.lang');
setLang(savedLang === 'th' || savedLang === 'en' ? savedLang : /^th\b/i.test(navigator.language || '') ? 'th' : 'en');
chrome();
setLang(document.documentElement.dataset.lang);
/* the photo and screenshot lists are optional: without them the page uses the images it ships with */
const getJson = u => fetch(u, { cache: 'no-cache' }).then(r => r.ok ? r.json() : null).catch(() => null);
const page = document.body.dataset.page;
const needShots = !!$('img[data-shot]');
Promise.all([getJson(CFG.data.photos), needShots ? getJson(CFG.data.darkroomShots) : null]).then(([p, shots]) => {
  PHOTOS = p;
  if (needShots) darkroomShots(shots);
  (PAGE[page] || (() => {}))();
  $$('.n-films').forEach(e => e.textContent = FILMS.length);
  $$('h1 .th, h2 .th, h3 .th').forEach(e => { if (e.innerHTML.includes(' ๆ')) e.innerHTML = MAI(e.innerHTML); });
  watch();
  import('./downloads.js?v=28').catch(e => console.error(e));
});
