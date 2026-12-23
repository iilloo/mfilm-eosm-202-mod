// What M-Film Sony does when a button is pressed: a port of the app's key handling and roll keeping
// (HNGSeries/mfilm-sony-film-simulation 0.1.3 Beta: app/MFilmActivity.java, DarkroomController.java,
// PrintViewer.java), with the camera, the card and the in-camera developer stood in for:
//  - the camera: live view is a photo, the shutter takes it, P/A/S/M and the exposure steps are kept here;
//  - the card: rolls and settings are kept in this browser (localStorage);
//  - the darkroom: a print is the same scene developed by the real M-Film colour tables on a PC
//    (assets/img/compare/<scene>/<film>.jpg), brought up a frame at a time as the camera does, only faster.

import { SCREEN, HOME, BANNER, SETTINGS_VISIBLE, BOOT_MS, REWIND_MS, LOAD_MS, DARK_ROWS, UiModel, SonyView, homeItem, homeItemCount, hasRoll, preloadCans } from './view.js';
import { Settings, Exp, Favorites, EXPOSURE_CHOICES, GROUP_NAMES, byKey, forGroup, Roll, pad3 } from './model.js';
import { FILMS } from './films.js';

export const K = { UP: 'up', DOWN: 'down', LEFT: 'left', RIGHT: 'right', ENTER: 'enter', MENU: 'menu', TRASH: 'trash', PLAY: 'play',
  MOVIE: 'movie', DIAL_PREV: 'dialprev', DIAL_NEXT: 'dialnext' };

const SHUTTERS = [[30, 1], [15, 1], [8, 1], [4, 1], [2, 1], [1, 1], [1, 2], [1, 4], [1, 8], [1, 15], [1, 30], [1, 60], [1, 125], [1, 250], [1, 500], [1, 1000], [1, 2000], [1, 4000]];
const APERTURES = [350, 400, 450, 500, 560, 630, 710, 800, 900, 1000, 1100, 1300, 1400, 1600, 1800, 2000, 2200];
const STORE = 'mf-sony-sim';
const MODE_TOAST_MS = 1500;

function freshState() {
  return { prefs: {}, favorites: [], activeRoll: null, rolls: [], lastFilmKey: 'portra400', lastExposures: 36,
    shootMode: Exp.MODE_A, iso: 400, ev: 0, ss: 12, ap: 4, nextRollNumber: 1, dsc: 5800 };
}
function loadState() {
  try {
    const s = JSON.parse(localStorage.getItem(STORE) || 'null');
    if (s && s.prefs && Array.isArray(s.rolls)) return Object.assign(freshState(), s);
  } catch {}
  return freshState();
}

export class SonyApp extends EventTarget {
  /**
   * canvas: the screen (854 x 480 logical); live: the live view (current(): 'day' | 'night');
   * model: the camera's name for About (ILCE-5000 ...).
   */
  constructor(canvas, live, model) {
    super();
    this.live = live;
    this.m = new UiModel();
    this.st = loadState();
    this.m.storeState = this.st;
    this.m.displayInfo = model + ' \u00b7 web simulator';
    this.m.dBootLine = 'SONY \u00b7 FULL 0.1.3 BETA';
    this.view = new SonyView(canvas, this.m);
    this.timers = {};
    this.saving = false;
    this.dev = null;
    this.viewer = null;
    this.resetShelfSelection();
    const m = this.m;
    m.expMode = this.st.shootMode;
    m.focusSlot = Exp.defaultSlot(m.expMode, true);
    this.applyExposure();
    preloadCans(FILMS.map((f) => f.key));
    this.view.bootDone = () => this.endBoot();
    this.start();
    this.frame = this.frame.bind(this);
    this.raf = requestAnimationFrame(this.frame);
  }

  start() {
    const m = this.m, st = this.st;
    const startHome = Settings.get(st, Settings.START) !== 0;
    this.bootTarget = st.activeRoll ? (startHome ? SCREEN.HOME : SCREEN.SHOOTING) : (startHome ? SCREEN.HOME : SCREEN.SHELF);
    this.startBanner = st.activeRoll ? ['RESUMED ROLL ' + Roll.rollId(st.activeRoll) + ' (' + Roll.shotCount(st.activeRoll) + '/' + st.activeRoll.exposures + ')', BANNER.INFO, 3000] : null;
    if (Settings.on(st, Settings.BOOT)) {
      m.screen = SCREEN.BOOT;
      this.later('boot', () => this.endBoot(), BOOT_MS + 3000);
    } else {
      m.screen = this.bootTarget;
      this.showStartBanner();
    }
    this.redraw();
  }

  destroy() {
    cancelAnimationFrame(this.raf);
    for (const k in this.timers) clearTimeout(this.timers[k]);
    this.dead = true;
  }

  frame(now) {
    if (this.dead) return;
    this.view.draw(now);
    this.raf = requestAnimationFrame(this.frame);
  }

  later(name, fn, ms) { clearTimeout(this.timers[name]); this.timers[name] = setTimeout(fn, ms); }
  cancel(name) { clearTimeout(this.timers[name]); }
  redraw() { this.view.refresh(); this.emit('change'); }
  emit(type, detail = {}) { this.dispatchEvent(new CustomEvent(type, { detail })); }
  save() { try { localStorage.setItem(STORE, JSON.stringify(this.st)); } catch {} }
  saveSoon() { this.later('save', () => this.save(), 400); }

  /** A fresh card and settings, as if the app had just been installed. */
  reset() {
    this.st = freshState();
    this.m.storeState = this.st;
    this.save();
    this.resetShelfSelection();
    this.m.expMode = this.st.shootMode;
    this.applyExposure();
    this.m.screen = -1;
    this.start();
  }

  endBoot() {
    this.cancel('boot');
    if (this.m.screen !== SCREEN.BOOT) return;
    this.m.screen = this.bootTarget;
    if (this.bootTarget === SCREEN.HOME) this.m.homeCursor = 0;
    this.showStartBanner();
    this.redraw();
  }
  showStartBanner() {
    if (!this.startBanner) return;
    const [t, k, ms] = this.startBanner;
    this.startBanner = null;
    this.showBanner(t, k, ms);
  }
  showBanner(text, kind, ms) {
    this.m.bannerText = text;
    this.m.bannerKind = kind;
    this.redraw();
    this.later('banner', () => { this.m.bannerText = null; this.m.bannerKind = BANNER.INFO; this.redraw(); }, ms);
  }

  // ------------------------------------------------------------ keys
  press(k) {
    const m = this.m;
    if (k === K.TRASH) return this.backOrTrash();
    if (m.screen === SCREEN.OFF) { this.reopen(); return; }
    if (m.screen === SCREEN.BOOT) { this.endBoot(); return; }
    if (m.rewinding || m.loading) return;
    switch (m.screen) {
      case SCREEN.HOME: return this.homeKey(k);
      case SCREEN.SHELF: return this.shelfKey(k);
      case SCREEN.ROLL: return this.rollKey(k);
      case SCREEN.SETTINGS: return this.settingsKey(k);
      case SCREEN.SHOOTING: return this.shootingKey(k);
      case SCREEN.DARK: case SCREEN.DEVELOP: case SCREEN.PRINTS: return this.darkKey(k);
      case SCREEN.SUPPORT: if (k === K.ENTER || k === K.MENU) this.closeSupport(); return;
      default:
    }
  }

  backOrTrash() {
    const m = this.m;
    if (m.screen === SCREEN.OFF) return this.reopen();
    if (m.screen === SCREEN.BOOT) return this.endBoot();
    if (m.rewinding || m.loading) return;
    if (this.saving) return this.showBanner('WAIT: SAVING FRAME TO CARD', BANNER.WARN, 2000);
    switch (m.screen) {
      case SCREEN.SUPPORT: return this.closeSupport();
      case SCREEN.DARK: case SCREEN.DEVELOP: case SCREEN.PRINTS: return this.darkBack();
      case SCREEN.SHOOTING: return this.finish();
      case SCREEN.HOME: return hasRoll(m) ? this.goShooting() : this.finish();
      case SCREEN.SHELF: return this.goHome();
      case SCREEN.ROLL: return m.sheetOpen ? this.closeSheet() : this.leaveRoll();
      case SCREEN.SETTINGS: return this.goHome();
      default: return this.finish();
    }
  }

  /** Exit M-Film: the camera's own screen, until any button opens the app again. */
  finish() {
    this.setScreen(SCREEN.OFF);
    this.save();
    this.redraw();
    this.emit('exit');
  }
  reopen() { this.m.screen = -1; this.start(); }

  setScreen(s) {
    const from = this.m.screen;
    if (from !== s) {
      if (from === SCREEN.PRINTS) { this.viewer = null; this.m.print = null; }
      if (from === SCREEN.DEVELOP) this.m.devPreview = null;
    }
    this.m.screen = s;
  }

  goHome() {
    const fromDark = this.m.screen === SCREEN.DARK;
    this.setScreen(SCREEN.HOME);
    this.m.homeCursor = 0;
    if (fromDark) for (let i = 0; i < homeItemCount(this.m); i++) if (homeItem(this.m, i) === HOME.DARK) this.m.homeCursor = i;
    this.m.sheetOpen = false; this.m.sheetThenLoad = false;
    this.redraw();
  }
  goShooting() {
    if (!hasRoll(this.m)) return this.goHome();
    this.setScreen(SCREEN.SHOOTING);
    this.m.sheetOpen = false; this.m.sheetThenLoad = false;
    this.redraw();
  }
  goShelf() {
    this.setScreen(SCREEN.SHELF);
    this.m.sheetOpen = false; this.m.sheetThenLoad = false;
    this.redraw();
  }
  goRoll(openSheet, thenLoad) {
    if (!hasRoll(this.m)) return this.goShelf();
    this.setScreen(SCREEN.ROLL);
    this.m.sheetOpen = openSheet || Roll.isFull(this.st.activeRoll);
    this.m.sheetThenLoad = thenLoad;
    this.redraw();
  }
  closeSheet() {
    const fromShelf = this.m.sheetThenLoad;
    this.m.sheetOpen = false; this.m.sheetThenLoad = false;
    if (fromShelf) this.goShelf(); else this.redraw();
  }
  leaveRoll() { if (hasRoll(this.m)) this.goShooting(); else this.goHome(); }

  shelfFilms(g) { return g === 0 ? Favorites.films(this.st.favorites) : forGroup(g - 1); }
  resetShelfSelection() {
    const m = this.m, last = byKey(this.st.lastFilmKey);
    m.groupIndex = this.st.favorites.length ? 0 : (last ? last.group + 1 : 1);
    m.visibleFilms = this.shelfFilms(m.groupIndex);
    m.filmCursor = Math.max(0, m.visibleFilms.findIndex((f) => f.key === this.st.lastFilmKey));
    const ei = EXPOSURE_CHOICES.indexOf(this.st.lastExposures);
    m.expCursor = ei >= 0 ? ei : EXPOSURE_CHOICES.length - 1;
  }

  openSupport() { this.setScreen(SCREEN.SUPPORT); this.redraw(); }
  closeSupport() { this.setScreen(SCREEN.SETTINGS); this.redraw(); }

  // ---- HOME
  homeKey(k) {
    const m = this.m, n = homeItemCount(m);
    if (k === K.UP || k === K.DIAL_PREV) { m.homeCursor = (m.homeCursor + n - 1) % n; this.redraw(); }
    else if (k === K.DOWN || k === K.DIAL_NEXT) { m.homeCursor = (m.homeCursor + 1) % n; this.redraw(); }
    else if (k === K.ENTER) {
      switch (homeItem(m, Math.min(m.homeCursor, n - 1))) {
        case HOME.HERO:
          if (!hasRoll(m)) this.goShelf();
          else if (Roll.isFull(this.st.activeRoll)) this.goRoll(true, false);
          else this.goShooting();
          break;
        case HOME.CHANGE: this.goShelf(); break;
        case HOME.DARK: this.openDark(); break;
        case HOME.SETTINGS: this.setScreen(SCREEN.SETTINGS); m.settingsCursor = 0; m.settingsTop = 0; this.redraw(); break;
        case HOME.EXIT: this.finish(); break;
        default:
      }
    } else if (k === K.PLAY) { if (hasRoll(m)) this.goRoll(false, false); }
    else if (k === K.MENU) { if (hasRoll(m)) this.goShooting(); else this.finish(); }
  }

  // ---- SHELF
  shelfKey(k) {
    const m = this.m, n = m.visibleFilms.length;
    if (k === K.LEFT || k === K.DIAL_PREV) { if (n > 0) { m.filmCursor = (m.filmCursor + n - 1) % n; this.redraw(); } }
    else if (k === K.RIGHT || k === K.DIAL_NEXT) { if (n > 0) { m.filmCursor = (m.filmCursor + 1) % n; this.redraw(); } }
    else if (k === K.UP) this.switchFilmGroup(-1);
    else if (k === K.DOWN) this.switchFilmGroup(1);
    else if (k === K.PLAY || k === K.MENU) { const c = EXPOSURE_CHOICES.length; m.expCursor = (m.expCursor + c - 1) % c; this.redraw(); }
    else if (k === K.MOVIE) this.toggleFavorite();
    else if (k === K.ENTER) {
      if (n === 0) return;
      if (hasRoll(m)) this.goRoll(true, true); else this.beginLoad();
    }
  }
  toggleFavorite() {
    const m = this.m, films = m.visibleFilms;
    if (!films.length) return this.shelfNote('Pick a film on another shelf first', true);
    const cur = Math.max(0, Math.min(m.filmCursor, films.length - 1)), film = films[cur];
    const res = Favorites.toggle(this.st.favorites, film.key);
    if (res === Favorites.FULL) return this.shelfNote('Favorites are full (' + Favorites.MAX + '): unstar one first', true);
    this.saveSoon();
    if (m.groupIndex === 0) { m.visibleFilms = this.shelfFilms(0); m.filmCursor = Math.max(0, Math.min(cur, m.visibleFilms.length - 1)); }
    this.shelfNote(res === Favorites.ADDED ? film.name + ' starred (' + this.st.favorites.length + ' of ' + Favorites.MAX + ')' : film.name + ' unstarred', false);
  }
  shelfNote(text, warn) {
    this.m.shelfNote = text; this.m.shelfNoteWarn = warn;
    this.later('note', () => { this.m.shelfNote = null; this.redraw(); }, 2200);
    this.redraw();
  }
  switchFilmGroup(delta) {
    const m = this.m, g = GROUP_NAMES.length;
    const keep = m.visibleFilms.length ? m.visibleFilms[Math.max(0, Math.min(m.filmCursor, m.visibleFilms.length - 1))].key : null;
    m.groupIndex = (m.groupIndex + g + delta) % g;
    m.visibleFilms = this.shelfFilms(m.groupIndex);
    m.filmCursor = Math.max(0, m.visibleFilms.findIndex((f) => f.key === keep));
    this.redraw();
  }
  beginLoad() {
    const m = this.m;
    if (m.loading || !m.visibleFilms.length) return;
    const film = m.visibleFilms[Math.max(0, Math.min(m.filmCursor, m.visibleFilms.length - 1))];
    m.loadFilm = film;
    m.dLoadName = film.displayName();
    m.dLoadSub = 'ISO ' + film.iso + ' \u00b7 ' + film.process + ' \u00b7 ' + EXPOSURE_CHOICES[m.expCursor] + ' exposures';
    m.shelfNote = null;
    m.loading = true;
    this.redraw();
    this.later('load', () => { if (!m.loading) return; m.loading = false; this.loadSelectedRoll(); }, Settings.on(this.st, Settings.MOTION) ? LOAD_MS + 200 : 250);
  }
  loadSelectedRoll() {
    const m = this.m, st = this.st;
    const film = m.visibleFilms[Math.max(0, Math.min(m.filmCursor, m.visibleFilms.length - 1))];
    if (!film) return this.redraw();
    const exp = EXPOSURE_CHOICES[m.expCursor];
    const roll = { rollNumber: st.nextRollNumber, filmKey: film.key, exposures: exp, loaded: stamp(), rewound: null, frames: [], prints: 0 };
    st.nextRollNumber = Math.min(999, st.nextRollNumber + 1);
    st.activeRoll = roll;
    st.lastFilmKey = film.key;
    st.lastExposures = exp;
    this.applyFilmIso(film);
    this.save();
    this.goShooting();
    this.showBanner('LOADED ROLL ' + Roll.rollId(roll) + ': ' + film.displayName().toUpperCase(), BANNER.INFO, 2200);
    this.emit('loaded', { film });
  }
  applyFilmIso(film) {
    const iso = Exp.nearestIso(film.iso);
    this.st.iso = iso;
    this.applyExposure();
  }
  lockedFilmIso() {
    if (!hasRoll(this.m) || !Settings.on(this.st, Settings.ISO_LOCK)) return -1;
    return Exp.nearestIso(byKey(this.st.activeRoll.filmKey).iso);
  }

  // ---- ROLL
  rollKey(k) {
    const m = this.m;
    if (m.sheetOpen) {
      if (k === K.ENTER) this.beginRewind();
      else if (k === K.MENU) this.closeSheet();
      return;
    }
    if (k === K.ENTER) { if (hasRoll(m)) { m.sheetOpen = true; m.sheetThenLoad = false; this.redraw(); } }
    else if (k === K.MENU || k === K.PLAY) this.leaveRoll();
  }
  beginRewind() {
    const m = this.m;
    if (!hasRoll(m) || m.rewinding) return;
    if (!Settings.on(this.st, Settings.FILM_MODE)) { this.emit('sound', { name: 'rewshort' }); return this.rewindActiveRoll(); }
    this.emit('sound', { name: 'rewind' });
    m.sheetOpen = false;
    m.rewinding = true;
    this.redraw();
    this.later('rewind', () => { if (!m.rewinding) return; m.rewinding = false; this.rewindActiveRoll(); }, REWIND_MS + 250);
  }
  rewindActiveRoll() {
    const m = this.m, st = this.st;
    const thenLoad = m.sheetThenLoad;
    const r = st.activeRoll;
    const id = Roll.rollId(r), count = Roll.shotCount(r);
    r.rewound = stamp();
    st.rolls.push(r);
    st.activeRoll = null;
    this.save();
    m.sheetOpen = false; m.sheetThenLoad = false;
    this.emit('rewound', { roll: r });
    if (thenLoad) { this.goShelf(); this.beginLoad(); return; }
    this.resetShelfSelection();
    this.goShelf();
    this.showBanner('REWOUND ROLL ' + id + ' (' + count + ' FRAMES) - READY FOR THE DARKROOM', BANNER.INFO, 3500);
  }

  // ---- SETTINGS
  settingsKey(k) {
    const m = this.m, n = Settings.ROWS;
    if (k === K.UP) return this.moveSettings((m.settingsCursor + n - 1) % n);
    if (k === K.DOWN) return this.moveSettings((m.settingsCursor + 1) % n);
    let dir = 0;
    if (k === K.LEFT || k === K.DIAL_PREV) dir = -1;
    else if (k === K.RIGHT || k === K.DIAL_NEXT || k === K.ENTER) dir = 1;
    else if (k === K.MENU) return this.goHome();
    if (!dir) return;
    const row = m.settingsCursor;
    if (row === Settings.ABOUT || row === Settings.SUPPORT) { if (k === K.ENTER) this.openSupport(); return; }
    if (row === Settings.MODE) {
      const md = m.expMode;
      this.changeMode(dir > 0 ? Exp.nextMode(md) : (md < 0 || md > 3 ? 0 : (md + 3) % 4), false);
    } else if (!Settings.isInfo(row)) {
      Settings.step(this.st, row, dir);
      if (row === Settings.ISO_LOCK && Settings.on(this.st, row) && hasRoll(m)) this.applyFilmIso(byKey(this.st.activeRoll.filmKey));
      this.saveSoon();
      this.redraw();
    }
  }
  moveSettings(row) {
    const m = this.m;
    m.settingsCursor = row;
    if (row < m.settingsTop) m.settingsTop = row;
    if (row >= m.settingsTop + SETTINGS_VISIBLE) m.settingsTop = row - SETTINGS_VISIBLE + 1;
    this.redraw();
  }

  // ---- SHOOTING
  shootingKey(k) {
    const m = this.m;
    if (k === K.DIAL_PREV || k === K.DIAL_NEXT) return this.adjustFocusedSlot(k === K.DIAL_NEXT ? 1 : -1);
    if (k === K.MOVIE) return this.changeMode(Exp.nextMode(m.expMode), true);
    if (k === K.LEFT || k === K.RIGHT) {
      if (this.saving) return;
      const dir = k === K.RIGHT ? 1 : -1;
      let slot = Exp.moveSlot(m.expMode, m.focusSlot, dir, true);
      if (slot === Exp.SLOT_ISO && this.lockedFilmIso() > 0) {
        slot = Exp.moveSlot(m.expMode, slot, dir, true);
        if (slot === Exp.SLOT_ISO) slot = m.focusSlot;
      }
      m.focusSlot = slot;
      this.popExposurePill();
      return this.redraw();
    }
    if (k === K.DOWN) {
      if (this.saving) return;
      m.focusSlot = Exp.downToggle(m.expMode, m.focusSlot, true);
      this.popExposurePill();
      return this.redraw();
    }
    if (this.saving) return;
    if (k === K.UP) {
      Settings.step(this.st, Settings.HUD, 1);
      this.saveSoon();
      this.showBanner('VIEWFINDER: ' + Settings.valueName(this.st, Settings.HUD).toUpperCase(), BANNER.INFO, 1200);
    } else if (k === K.MENU) this.goHome();
    else if (k === K.ENTER) { if (hasRoll(m) && Roll.isFull(this.st.activeRoll)) this.goRoll(true, false); else this.goHome(); }
    else if (k === K.PLAY) this.goRoll(false, false);
  }

  changeMode(mode, fromMovie) {
    const m = this.m;
    if (this.saving) return;
    this.st.shootMode = mode;
    m.expMode = mode;
    m.focusSlot = Exp.defaultSlot(mode, true);
    this.applyExposure();
    this.saveSoon();
    if (fromMovie) {
      this.showBanner(Exp.modeToast(mode), BANNER.INFO, MODE_TOAST_MS);
      m.badgeFlash = true;
      this.later('badge', () => { m.badgeFlash = false; this.redraw(); }, MODE_TOAST_MS);
      this.popExposurePill();
    }
    this.redraw();
  }

  adjustFocusedSlot(dir) {
    const m = this.m, st = this.st;
    if (this.saving) return;
    const slot = Exp.sanitizeSlot(m.expMode, m.focusSlot, true);
    m.focusSlot = slot;
    if (slot === Exp.SLOT_SS) st.ss = clampI(st.ss + dir, 0, SHUTTERS.length - 1);
    else if (slot === Exp.SLOT_F) st.ap = clampI(st.ap + dir, 0, APERTURES.length - 1);
    else if (slot === Exp.SLOT_ISO) {
      if (this.lockedFilmIso() > 0) return this.showBanner('ISO IS LOCKED TO THE FILM (SETTINGS > FILM ISO)', BANNER.INFO, 1800);
      st.iso = Exp.stepIso(st.iso, dir);
    } else if (slot === Exp.SLOT_EV) st.ev = clampI(st.ev + dir, -9, 9);
    this.applyExposure();
    this.saveSoon();
    this.popExposurePill();
    this.redraw();
  }

  /** What the camera would read back: in A, S and P it picks the rest itself (here: for a bright day). */
  applyExposure() {
    const m = this.m, st = this.st;
    const locked = this.lockedFilmIso();
    if (locked > 0) st.iso = locked;
    m.iso = st.iso; m.ev = st.ev;
    let ss = st.ss, ap = st.ap;
    // the scene wants EV 13 at ISO 100: shutter steps and f-stops trade one for one (near enough)
    const isoStops = Math.round(Math.log2(Math.max(100, st.iso || 400) / 100));
    const want = 13 + isoStops - Math.round(st.ev / 3);
    const evOf = (s, a) => Math.log2((APERTURES[a] / 100) ** 2 * SHUTTERS[s][1] / SHUTTERS[s][0]);
    if (m.expMode === Exp.MODE_A) ss = bestBy(SHUTTERS.length, (s) => Math.abs(evOf(s, ap) - want));
    else if (m.expMode === Exp.MODE_S) ap = bestBy(APERTURES.length, (a) => Math.abs(evOf(ss, a) - want));
    else if (m.expMode === Exp.MODE_P) { ap = 8; ss = bestBy(SHUTTERS.length, (s) => Math.abs(evOf(s, ap) - want)); }
    if (m.expMode !== Exp.MODE_M) { m.autoSs = ss; m.autoAp = ap; }
    [m.ssNum, m.ssDen] = SHUTTERS[ss];
    m.apertureX100 = APERTURES[ap];
  }

  popExposurePill() {
    this.m.expPill = true;
    this.later('pill', () => { this.m.expPill = false; this.redraw(); }, 2000);
  }

  /** The shutter, all the way down. Returns what happened, for the page. */
  shutter() {
    const m = this.m, st = this.st;
    if (m.screen === SCREEN.OFF) { this.reopen(); return 'off'; }
    if (m.screen === SCREEN.BOOT) this.endBoot();
    if (m.rewinding || m.loading) return 'busy';
    if (!hasRoll(m)) {
      if (m.screen !== SCREEN.SHELF) this.goShelf();
      this.showBanner('LOAD A ROLL FIRST', BANNER.WARN, 2000);
      return 'noroll';
    }
    if (m.screen !== SCREEN.SHOOTING) { this.goShooting(); return 'tolive'; }
    if (this.saving) return 'busy';
    const r = st.activeRoll;
    if (Roll.isFull(r)) { this.showBanner('ROLL COMPLETE - PRESS ENTER', BANNER.AMBER, 2500); return 'full'; }
    const scene = this.live ? this.live.current() : 'day';
    this.saving = true;
    m.saving = true;
    this.redraw();
    this.emit('shutter');
    this.later('shot', () => {
      st.dsc = (st.dsc + 1) % 10000;
      r.frames.push({ no: r.frames.length + 1, filename: 'DSC0' + String(st.dsc).padStart(4, '0') + '.JPG', fstop: Exp.formatAperture(m.apertureX100),
        jpegOnly: false, when: stamp(), scene });
      m.cardFreeMb = Math.max(0, m.cardFreeMb - 45);
      this.saving = false;
      m.saving = false;
      this.save();
      this.redraw();
      this.emit('shot', { n: r.frames.length, of: r.exposures });
      if (Roll.isFull(r)) this.emit('finished');
    }, 380);
    return 'shot';
  }

  // ------------------------------------------------------------ the darkroom
  describe(r) {
    const film = byKey(r.filmKey), raw = r.frames.length, prints = Math.min(raw, r.prints || 0);
    const day = r.rewound ? r.rewound.slice(0, 10) : '';
    const n = r.frames.length;
    const d = { roll: r, film, label: 'ROLL ' + Roll.rollId(r), name: film ? film.name : r.filmKey, raw, prints,
      meta: n + (n === 1 ? ' frame' : ' frames') + (day ? ' \u00b7 ' + day : '') };
    if (raw === 0) { d.status = 'NO RAW'; d.statusKind = 3; }
    else if (prints === 0) { d.status = 'TO DEVELOP'; d.statusKind = 0; }
    else if (prints < raw) { d.status = prints + '/' + raw + ' PRINTS'; d.statusKind = 1; }
    else { d.status = 'DEVELOPED'; d.statusKind = 2; }
    return d;
  }
  openDark() {
    const m = this.m;
    this.setScreen(SCREEN.DARK);
    m.darkRolls = this.st.rolls.slice().reverse().map((r) => this.describe(r));
    const todo = m.darkRolls.filter((d) => d.statusKind <= 1).length;
    m.dDarkSub = !m.darkRolls.length ? 'Develop a finished roll into prints, here in the camera'
      : todo === 0 ? 'Every finished roll is developed' : todo + (todo === 1 ? ' roll' : ' rolls') + ' to develop';
    m.darkCursor = Math.min(m.darkCursor, Math.max(0, m.darkRolls.length - 1));
    this.againAsked = -1;
    this.scrollDark();
    this.redraw();
  }
  scrollDark() {
    const m = this.m;
    if (m.darkCursor < m.darkTop) m.darkTop = m.darkCursor;
    if (m.darkCursor >= m.darkTop + DARK_ROWS) m.darkTop = m.darkCursor - DARK_ROWS + 1;
    if (m.darkTop < 0) m.darkTop = 0;
  }
  say(s) { this.m.dDarkSub = s; this.redraw(); }

  darkKey(k) {
    const m = this.m;
    if (m.screen === SCREEN.DARK) return this.listKey(k);
    if (m.screen === SCREEN.DEVELOP) {
      if (this.dev && this.dev.running) {
        if (k === K.ENTER) m.devRest = m.devRest === 2 ? 0 : m.devRest + 1;
        else if (m.devRest !== 0) m.devRest = 0;
        this.emit('rest', { level: m.devRest });
        return this.redraw();
      }
      if (k === K.ENTER || k === K.PLAY) { if (this.dev) this.showPrints(this.dev.d); }
      else if (k === K.MENU) this.openDark();
      return;
    }
    if (m.screen === SCREEN.PRINTS) {
      if (k === K.PLAY || k === K.MENU) return this.openDark();
      this.viewerKey(k);
    }
  }
  darkBack() {
    const m = this.m;
    if (m.screen === SCREEN.DARK) return this.goHome();
    if (m.screen === SCREEN.DEVELOP) {
      if (this.dev && this.dev.running && m.devRest !== 0) { m.devRest = 0; this.emit('rest', { level: 0 }); return this.redraw(); }
      if (this.dev && this.dev.running) { this.dev.stop = true; m.devStopping = true; return this.redraw(); }
      return this.openDark();
    }
    if (m.screen === SCREEN.PRINTS) {
      if (this.viewer && this.viewer.zoomIdx > 0) { this.viewer.zoomIdx = 0; this.viewer.cx = this.viewer.cy = 0.5; return this.showPrint(); }
      this.openDark();
    }
  }
  listKey(k) {
    const m = this.m, n = m.darkRolls ? m.darkRolls.length : 0;
    if (k !== K.MOVIE) this.againAsked = -1;
    if (k === K.UP || k === K.DIAL_PREV) { if (n > 0 && m.darkCursor > 0) { m.darkCursor--; this.scrollDark(); this.redraw(); } return; }
    if (k === K.DOWN || k === K.DIAL_NEXT) { if (n > 0 && m.darkCursor < n - 1) { m.darkCursor++; this.scrollDark(); this.redraw(); } return; }
    const d = n ? m.darkRolls[Math.max(0, Math.min(m.darkCursor, n - 1))] : null;
    if (k === K.ENTER) { if (!d) return; if (d.statusKind === 2) this.showPrints(d); else this.startDevelop(d); }
    else if (k === K.MOVIE) {
      if (!d) return;
      if (d.prints === 0) this.startDevelop(d);
      else if (this.againAsked !== d.roll.rollNumber) {
        this.againAsked = d.roll.rollNumber;
        this.say('Develop Roll ' + Roll.rollId(d.roll) + ' again, replacing its ' + d.prints + (d.prints === 1 ? ' print' : ' prints') + '? Press MOVIE once more');
      } else { this.againAsked = -1; d.roll.prints = 0; this.startDevelop(d); }
    } else if (k === K.PLAY) {
      if (!d) return;
      if (d.prints > 0) this.showPrints(d); else this.say('No prints of Roll ' + Roll.rollId(d.roll) + ' yet: ENTER develops it');
    } else if (k === K.MENU) this.goHome();
  }

  printUrl(roll, f) {
    return new URL(`../../img/compare/${f.scene === 'night' ? 'night' : 'day'}/${roll.filmKey}.jpg`, import.meta.url).href;
  }

  /** A roll through the darkroom: each frame read, developed and fixed, its picture coming up red in the tray. */
  startDevelop(d) {
    const m = this.m;
    if (this.dev && this.dev.running) return;
    if (d.raw === 0) return this.say('Roll ' + Roll.rollId(d.roll) + ' was shot as JPEG only: there is no RAW to develop');
    const r = d.roll, n = r.frames.length, film = d.film ? d.film.displayName() : r.filmKey;
    const dev = this.dev = { d, running: true, stop: false };
    this.setScreen(SCREEN.DEVELOP);
    Object.assign(m, { dDevTitle: ('DEVELOPING ROLL ' + Roll.rollId(r) + ' \u00b7 ' + film).toUpperCase(), dDevFrame: 'Roll ' + Roll.rollId(r),
      dDevStage: 'Mixing the chemistry', devPermille: 0, devDone: false, devError: false, devStopping: false, devRest: 0, devPreview: null, devAlpha: 255 });
    this.redraw();
    this.emit('developing', { on: true });
    const start = r.prints || 0;
    let i = start;
    const STEP = 1400;
    const next = () => {
      if (this.dead || this.dev !== dev) return;
      if (i >= n || dev.stop) return this.finishDevelop(dev, n, i - start, start);
      const f = r.frames[i], idx = i, frameText = 'Frame ' + (idx + 1) + ' of ' + n;
      const img = new Image();
      img.src = this.printUrl(r, f);
      const stages = [['Reading the negative', 0], ['In the developer', 0.3], ['Fixed and washed', 0.85]];
      let s = 0;
      const tick = () => {
        if (this.dead || this.dev !== dev) return;
        if (s < stages.length) {
          const [name, at] = stages[s];
          m.dDevFrame = frameText;
          m.dDevStage = name;
          m.devPermille = ((idx + at) * 1000 / n) | 0;
          if (s === 1) this.trayPicture(img, true);
          s++;
          this.redraw();
          this.later('dev', tick, STEP / 3);
        } else {
          r.prints = idx + 1;
          i++;
          this.save();
          next();
        }
      };
      tick();
    };
    this.later('dev', next, 700);
  }
  /** The picture in the tray: small, and red under the safelight until the roll is done. */
  trayPicture(img, red) {
    const go = () => {
      const s = Math.min(340 / img.naturalWidth, 227 / img.naturalHeight);
      const c = document.createElement('canvas');
      c.width = Math.round(img.naturalWidth * s * 2); c.height = Math.round(img.naturalHeight * s * 2);
      const x = c.getContext('2d', { willReadFrequently: true });
      x.drawImage(img, 0, 0, c.width, c.height);
      if (red) {
        const px = x.getImageData(0, 0, c.width, c.height), d = px.data;
        for (let i = 0; i < d.length; i += 4) {
          const l = 0.3 * d[i] + 0.59 * d[i + 1] + 0.11 * d[i + 2];
          d[i] = l * 0.95; d[i + 1] = l * 0.16; d[i + 2] = l * 0.10;
        }
        x.putImageData(px, 0, 0);
      }
      if (this.m.screen === SCREEN.DEVELOP) { this.m.devPreview = c; this.redraw(); }
    };
    if (img.complete && img.naturalWidth) go(); else img.addEventListener('load', go, { once: true });
  }
  finishDevelop(dev, n, made, had) {
    const m = this.m, r = dev.d.roll;
    dev.running = false;
    m.devRest = 0;
    const total = Math.min(n, had + made);
    m.devDone = true;
    m.devStopping = false;
    if (dev.stop && total < n) { m.dDevFrame = 'Stopped'; m.dDevStage = total + ' of ' + n + ' prints so far \u00b7 develop the roll again for the rest'; }
    else {
      m.dDevFrame = total + (total === 1 ? ' print' : ' prints');
      m.dDevStage = 'In MFILM/ROLL' + pad3(r.rollNumber) + ' on the card';
      m.devPermille = 1000;
      const last = r.frames[total - 1];
      if (last) { const img = new Image(); img.src = this.printUrl(r, last); this.trayPicture(img, false); }
    }
    dev.d.prints = total;
    this.save();
    this.redraw();
    this.emit('developing', { on: false });
  }

  showPrints(d) {
    const r = d.roll, n = Math.min(r.frames.length, r.prints || 0);
    if (!n) return this.say('No prints of Roll ' + Roll.rollId(r) + ' yet: ENTER develops it');
    const film = d.film ? d.film.displayName() : r.filmKey;
    this.setScreen(SCREEN.PRINTS);
    this.m.print = null;
    this.viewer = { r, n, index: 0, zoomIdx: 0, cx: 0.5, cy: 0.5, rollText: 'Roll ' + Roll.rollId(r) + ' \u00b7 ' + film + ' \u00b7 ', imgs: new Map() };
    this.m.printInfo = true;
    this.showPrint();
    this.emit('prints');
  }
  viewerKey(k) {
    const v = this.viewer;
    if (!v) return;
    const zoomed = v.zoomIdx > 0, step = (d) => { v.index = (((v.index + d) % v.n) + v.n) % v.n; this.showPrint(); };
    const pan = (dx, dy) => { const by = 0.3 / [1, 2, 4][v.zoomIdx]; v.cx = c01(v.cx + dx * by); v.cy = c01(v.cy + dy * by); this.showPrint(); };
    if (k === K.DIAL_PREV) step(-1);
    else if (k === K.DIAL_NEXT) step(1);
    else if (k === K.LEFT) zoomed ? pan(-1, 0) : step(-1);
    else if (k === K.RIGHT) zoomed ? pan(1, 0) : step(1);
    else if (k === K.UP) zoomed ? pan(0, -1) : this.toggleInfo();
    else if (k === K.DOWN) zoomed ? pan(0, 1) : this.toggleInfo();
    else if (k === K.ENTER) { v.zoomIdx = (v.zoomIdx + 1) % 3; if (!v.zoomIdx) v.cx = v.cy = 0.5; this.showPrint(); }
    else if (k === K.MOVIE) this.toggleInfo();
  }
  toggleInfo() { this.m.printInfo = !this.m.printInfo; this.redraw(); }
  showPrint() {
    const m = this.m, v = this.viewer;
    const f = v.r.frames[v.index];
    m.dPrintLeft = v.index + 1 + ' / ' + v.n;
    m.dPrintMid = v.rollText + 'R' + pad3(v.r.rollNumber) + '_F' + String(f.no).padStart(2, '0') + '.JPG';
    m.dPrintRight = v.zoomIdx === 0 ? 'ENTER Zoom' : 'Zoom ' + [1, 2, 4][v.zoomIdx] + 'x';
    const url = this.printUrl(v.r, f);
    let img = v.imgs.get(url);
    if (!img) { img = new Image(); img.src = url; v.imgs.set(url, img); }
    const put = () => { if (this.viewer !== v) return; m.printBusy = false; m.print = { img, zoom: [1, 2, 4][v.zoomIdx], cx: v.cx, cy: v.cy }; this.redraw(); };
    if (img.complete && img.naturalWidth) put();
    else {
      m.printBusy = !!m.print;
      if (!m.print) m.dPrintMsg = 'Bringing up the print...';
      img.addEventListener('load', put, { once: true });
    }
    this.redraw();
  }
}

const clampI = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const c01 = (t) => (t < 0 ? 0 : t > 1 ? 1 : t);
const bestBy = (n, cost) => { let b = 0, bc = Infinity; for (let i = 0; i < n; i++) { const c = cost(i); if (c < bc) { bc = c; b = i; } } return b; };
function stamp() {
  const d = new Date(), p = (x) => String(x).padStart(2, '0');
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`;
}
