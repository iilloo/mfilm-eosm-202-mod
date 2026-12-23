// Download buttons (loaded by app.js on every page).
//   [data-dl="eos"]        opens the Canon EOS dialog: pick the camera, get its zip straight from the release
//   [data-dr="win|winZip|macArm|macIntel"]   Darkrooms files of the newest app-v* release
//   [data-ver="eos|darkrooms"]   the version shown next to a button
//   [data-coffee]          the optional "buy the maker a coffee" link
// The download is free and comes straight from GitHub; nothing goes through the licence server.
import { latestRelease, cameraZip, assetUrl, releasePage } from './releases.js';

const C = window.MF_CONFIG;
const EOS = window.MF_EOS || [];
const T = (en, th) => `<span class="en">${en}</span><span class="th">${th ?? en}</span>`;
const $ = (s, r = document) => r.querySelector(s);
const $$ = (s, r = document) => [...r.querySelectorAll(s)];
const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/"/g, '&quot;');
const mb = (n) => (n / 1048576).toFixed(n < 10485760 ? 1 : 0) + ' MB';
const ST = {
  working: T('Working', 'ใช้ได้'), issues: T('Known issues', 'มีปัญหาที่รู้'), testing: T('Testing', 'รอทดสอบ'),
};

// ---------------------------------------------------------------- the coffee link
$$('[data-coffee]').forEach((a) => {
  if (!C.site.coffee) { a.remove(); return; }
  a.href = C.site.coffee; a.target = '_blank'; a.rel = 'noopener';
});

// ---------------------------------------------------------------- Darkrooms
const D = C.darkrooms;
const drLinks = (tag, rel) => {
  $$('[data-dr]').forEach((a) => {
    const name = D.files[a.dataset.dr];
    if (!name) return;
    const hit = rel && rel.assets.find((x) => x.name === name);
    if (rel && !hit) return;                      // the newest release has no such file: keep the last good link
    a.href = hit ? hit.url : assetUrl(D.repo, tag, name);
    if (hit) a.title = `${name} · ${mb(hit.size)}`;
  });
  $$('[data-ver="darkrooms"]').forEach((e) => { e.textContent = tag; });
};
if ($('[data-dr], [data-ver="darkrooms"]')) {
  drLinks(D.fallback, null);
  latestRelease(D.repo, D.tag).then((rel) => { if (rel) drLinks(rel.tag, rel); });
}

// ---------------------------------------------------------------- Canon EOS
let eosRel;                                       // the newest release, once GitHub answers (null if it can't)
const eosLatest = () => eosRel || (eosRel = latestRelease(C.eos.repo, C.eos.tag));
if ($('[data-ver="eos"]')) eosLatest().then((rel) => { if (rel) $$('[data-ver="eos"]').forEach((e) => { e.textContent = rel.tag; }); });

function dialog() {
  let d = $('#dl-eos');
  if (d) return d;
  let saved = null;
  try { saved = localStorage.getItem('mf-eos'); } catch {}
  const pick = EOS.some((c) => c.id === saved) ? saved : 'EOSM.202';
  d = document.createElement('dialog');
  d.id = 'dl-eos';
  d.className = 'dl';
  d.setAttribute('aria-labelledby', 'dl-eos-h');
  d.innerHTML = `<form method="dialog">
    <p class="label">Canon EOS · <span class="tnum" data-ver="eos">${esc(C.eos.fallback)}</span></p>
    <h3 id="dl-eos-h">${T('Download for your camera', 'ดาวน์โหลดสำหรับกล้องของคุณ')}</h3>
    <p class="muted small">${T('Each camera and firmware has its own zip. Free, straight from the release on GitHub.', 'กล้องแต่ละรุ่นและ firmware มี zip ของตัวเอง ฟรี โหลดตรงจาก release บน GitHub')}</p>
    <label class="small faint" for="dl-eos-cam" style="display:block;margin-top:18px">${T('Camera', 'กล้อง')}</label>
    <span class="select" style="display:block;margin-top:6px"><select id="dl-eos-cam" style="width:100%">${EOS.map((c) =>
      `<option value="${esc(c.id)}" ${c.id === pick ? 'selected' : ''}>${esc(c.n.replace(/^Canon /, ''))} · firmware ${esc(c.fw)}</option>`).join('')}</select></span>
    <p class="small" id="dl-eos-st" style="margin-top:10px"></p>
    <div style="display:flex;gap:10px;flex-wrap:wrap;align-items:center;margin-top:18px">
      <a class="btn" id="dl-eos-go" href="${esc(releasePage(C.eos.repo, C.eos.fallback))}"></a>
      <button class="btn ghost" value="close">${T('Close', 'ปิด')}</button>
    </div>
    <p class="faint small tnum" id="dl-eos-file" style="margin-top:10px"></p>
    <p class="muted small" style="margin-top:18px">${C.site.coffee ? T(`Free to use. Want to keep the project going? <a class="link" href="${esc(C.site.coffee)}" target="_blank" rel="noopener">Buy the maker a coffee ↗</a>`, `ใช้ฟรี อยากช่วยให้โปรเจกต์ไปต่อ <a class="link" href="${esc(C.site.coffee)}" target="_blank" rel="noopener">เลี้ยงกาแฟผู้พัฒนา ↗</a>`) : ''}
      <br><a class="link" id="dl-eos-all" href="${esc(releasePage(C.eos.repo, C.eos.fallback))}" target="_blank" rel="noopener">${T('All files of this release on GitHub ↗', 'ไฟล์ทั้งหมดของ release นี้บน GitHub ↗')}</a></p>
  </form>`;
  document.body.append(d);
  const sel = $('#dl-eos-cam', d), go = $('#dl-eos-go', d), file = $('#dl-eos-file', d), st = $('#dl-eos-st', d), all = $('#dl-eos-all', d);
  const draw = (rel) => {
    const c = EOS.find((x) => x.id === sel.value) || EOS[0];
    try { localStorage.setItem('mf-eos', c.id); } catch {}
    st.innerHTML = `${ST[c.st] || ''} ${T(`· check the camera says firmware <b class="tnum">${esc(c.fw)}</b> (MENU → Firmware ver.)`, `· ตรวจว่ากล้องเป็น firmware <b class="tnum">${esc(c.fw)}</b> (MENU → Firmware ver.)`)}`;
    const z = cameraZip(rel, c.id);
    if (z) {
      go.href = z.url;
      go.removeAttribute('target');
      go.innerHTML = T('Download the zip', 'ดาวน์โหลด zip');
      file.textContent = `${z.name} · ${mb(z.size)}${/_BETA\.zip$/.test(z.name) ? ' · BETA' : ''}`;
    } else {
      // GitHub has not answered (or this body has no zip in the newest release): the release page lists every file
      const tag = rel ? rel.tag : C.eos.fallback;
      go.href = releasePage(C.eos.repo, tag);
      go.target = '_blank'; go.rel = 'noopener';
      go.innerHTML = T(`Open ${esc(tag)} on GitHub ↗`, `เปิด ${esc(tag)} บน GitHub ↗`);
      file.innerHTML = rel === undefined ? T('Looking up the file…', 'กำลังหาไฟล์…') : T(`Pick the zip whose name has your camera and firmware in it, e.g. mfilm-${c.id.toLowerCase().replace('.', '-')}-….zip`, `เลือก zip ที่ชื่อมีรุ่นและ firmware ของคุณ เช่น mfilm-${c.id.toLowerCase().replace('.', '-')}-….zip`);
    }
    if (rel) { all.href = rel.url; $$('[data-ver="eos"]', d).forEach((e) => { e.textContent = rel.tag; }); }
  };
  let rel;                                        // undefined: still asking
  sel.onchange = () => draw(rel);
  draw(undefined);
  eosLatest().then((r) => { rel = r; draw(rel); });
  return d;
}

document.addEventListener('click', (e) => {
  const b = e.target.closest('[data-dl="eos"]');
  if (!b) return;
  e.preventDefault();
  const d = dialog();
  d._from = b;
  d.showModal();
  $('#dl-eos-cam', d).focus();
});
document.addEventListener('close', (e) => {
  if (e.target.id === 'dl-eos' && e.target._from) e.target._from.focus();
}, true);
