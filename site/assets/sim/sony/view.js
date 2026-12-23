// M-Film Sony's screens in the browser: a line-for-line port of the app's drawing code
// (HNGSeries/mfilm-sony-film-simulation 0.1.3 Beta: app/MFilmOverlayView.java, ScenePainter.java,
// HudPainter.java) onto gfx.js. Same 854 x 480 logical screen, same colours, type, sizes and motion.
// What the web leaves out: the cached layers and dithering for the camera's 16-level LCD (a browser
// paints every frame in full colour), and the vector cartridge is only a fallback for the drawn ones.

import { Canvas, Paint, Path, RectF, Matrix, LinearGradient, RadialGradient, FONT } from './gfx.js';
import { Settings, Exp, GROUP_NAMES, byKey, EXPOSURE_CHOICES, Roll } from './model.js';
import { DONATE } from './films.js';

export const SCREEN = { HOME: 0, SHELF: 1, ROLL: 2, SETTINGS: 3, SHOOTING: 4, BOOT: 5, DARK: 6, DEVELOP: 7, PRINTS: 8, SUPPORT: 9, OFF: 10 };
export const HOME = { HERO: 0, CHANGE: 1, SETTINGS: 2, EXIT: 3, DARK: 4 };
const HOME_WITH_ROLL = [HOME.HERO, HOME.CHANGE, HOME.DARK, HOME.SETTINGS, HOME.EXIT];
const HOME_NO_ROLL = [HOME.HERO, HOME.DARK, HOME.SETTINGS, HOME.EXIT];
export const SETTINGS_VISIBLE = 7;
const SET_Y0 = 112, SET_PITCH = 44;
export const BANNER = { INFO: 0, WARN: 1, AMBER: 2 };
export const W = 854, H = 480;
export const BOOT_MS = 1700, REWIND_MS = 2400, LOAD_MS = 1700, DARK_ROWS = 4;

const C = {
  BG: 0xFF0B0B0A, PANEL: 0xFF141413, PANEL_HI: 0xFF242321, LINE: 0xFF2B2A27, LINE_STRONG: 0xFF3D3B37,
  TEXT: 0xFFECE8E1, TEXT2: 0xFFB0A99F, TEXT3: 0xFF7A756E, AMBER: 0xFFECA834, AMBER_DIM: 0xFF9C6E20, RED: 0xFFE0442F,
  DIMMED: 0xFF5C5852, KEYCAP: 0xFF4A4742, HUD_BAR: 0xE60B0B0A, SHEET: 0xFF161615, SCRIM: 0x99000000,
  EXP_CHIP: 0xFF221B0F, ROLL_PILL: 0xFF1A1918, SPOOL: 0xFF2C2B29, LEADER: 0xFF3A2F26, SLOT_EMPTY: 0xFF2A2926,
  DIAL_INNER: 0xFF181817, LABEL_BAND: 0xE6141413,
};
const C_SAFE_BG = 0xFF110000, C_SAFE_TRAY = 0xFF1C0606, C_SAFE_LINE = 0xFF4A120C, C_SAFE_RED = 0xFFE0442F;
const C_FRAME = 0xE6F2EFE8, C_SHADOW = 0x99000000;
const UP = '\u25b2', DOWN = '\u25bc', LEFT = '\u25c4', RIGHT = '\u25ba';
const SLOT_U = { CX: [-40, 120, 262, 427, 592, 734, 894], U: [34, 46, 62, 86, 62, 46, 34], DIM: [255, 166, 89, 0, 89, 166, 255] };
const SHELF_FLOOR = 266, CAR_SLOTS = 7, SHELF_MS = 280, SHELF_MAX_LAG = 1.35;
const SETTINGS_CAPS = Settings.LABELS.map((s) => s.toUpperCase());

export const hasRoll = (m) => !!(m.storeState && m.storeState.activeRoll);
export const homeItemCount = (m) => (hasRoll(m) ? HOME_WITH_ROLL : HOME_NO_ROLL).length;
export const homeItem = (m, i) => { const rows = hasRoll(m) ? HOME_WITH_ROLL : HOME_NO_ROLL; return rows[clamp(i, 0, rows.length - 1)]; };
const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const easeOut = (t) => { const u = 1 - t; return 1 - u * u * u; };
const easeOutBack = (t) => { const s = 1.6, u = t - 1; return 1 + (s + 1) * u * u * u + s * u * u; };
const lerp = (a, b, t) => a + (b - a) * t;
const c01 = (t) => (t < 0 ? 0 : t > 1 ? 1 : t);
const withAlpha = (color, alpha) => ((((((color >>> 24) * alpha) / 255) | 0) << 24) | (color & 0xFFFFFF)) >>> 0;
const slotLerp = (a, p) => { const q = p + 3; if (q <= 0) return a[0]; if (q >= CAR_SLOTS - 1) return a[CAR_SLOTS - 1]; const i = q | 0; return lerp(a[i], a[i + 1], q - i); };
const shortLabel = (name) => (!name ? '' : name.length <= 10 ? name : (name.indexOf(' ') > 0 ? name.slice(0, name.indexOf(' ')) : name.slice(0, 10)));
const storageLabel = (f) => (!f ? 'RAW+JPG' : f === 'rawjpeg' ? 'RAW+JPG' : f === 'raw' ? 'RAW' : f.toUpperCase());
const freeText = (mb) => (mb >= 1024 ? (mb / 1024).toFixed(1) + ' GB free' : mb >= 0 ? mb + ' MB free' : 'card ?');

// ---------------------------------------------------------------- what the screens show (UiModel)
export class UiModel {
  constructor() {
    Object.assign(this, {
      screen: SCREEN.SHELF, homeCursor: 0, groupIndex: 0, visibleFilms: [], filmCursor: 0, expCursor: 2,
      shelfNote: null, shelfNoteWarn: false, loading: false, loadFilm: null, dLoadName: '', dLoadSub: '',
      sheetOpen: false, sheetThenLoad: false, settingsCursor: 0, settingsTop: 0, dBootLine: '', rewinding: false,
      darkRolls: null, darkCursor: 0, darkTop: 0, dDarkSub: '', dDevTitle: '', dDevFrame: '', dDevStage: '',
      devPreview: null, devAlpha: 255, devPermille: 0, devRest: 0, devDone: false, devError: false, devStopping: false,
      print: null, dPrintMsg: '', printBusy: false, printInfo: true, dPrintLeft: '', dPrintMid: '', dPrintRight: '', displayInfo: '',
      exposureLive: true, expMode: Exp.MODE_M, focusSlot: Exp.SLOT_SS, apertureKnown: true, ssNum: 1, ssDen: 125,
      apertureX100: 560, iso: 400, ev: 0, badgeFlash: false, expPill: false, isoLocked: false,
      storeState: null, demoMode: false, saving: false, jpegOnly: false, storageFmt: 'rawjpeg', batteryPct: 82,
      cardFreeMb: 29100, heapShort: '6.2/24MB', versionText: '0.1.3 Beta', uiPerf: '', bannerText: null, bannerKind: BANNER.INFO,
      dCanFilm: new Array(CAR_SLOTS).fill(null), dCanStar: new Array(CAR_SLOTS).fill(false),
      dFrameNo: [], dFrameFile: [], dFrameInfo: [], dSet: [], dSlot: ['--', 'f/--', 'ISO --', '\u00b10.0'],
    });
  }

  refreshDerived() {
    const m = this;
    m.dCard = m.cardFreeMb >= 1024 ? (m.cardFreeMb / 1024).toFixed(1) + 'GB' : m.cardFreeMb >= 0 ? m.cardFreeMb + 'MB' : 'CARD?';
    m.dBatt = m.batteryPct >= 0 ? m.batteryPct + '%' : '--%';
    const cardLow = m.cardFreeMb >= 0 && m.cardFreeMb < 100;
    const storage = storageLabel(m.storageFmt);
    const r = m.storeState ? m.storeState.activeRoll : null;
    m.dRollFilm = r ? byKey(r.filmKey) : null;
    if (r) {
      const full = Roll.isFull(r), shot = Roll.shotCount(r);
      m.dRollName = m.dRollFilm ? m.dRollFilm.name : r.filmKey;
      m.dShortFilm = shortLabel(m.dRollName);
      m.dHudFilm = (m.dRollFilm ? m.dRollFilm.displayName() : r.filmKey).toUpperCase();
      m.dRollLabel = 'ROLL ' + Roll.rollId(r);
      if (m.jpegOnly) { m.dPill = 'JPEG ONLY!'; m.dPillRed = true; }
      else if (full) { m.dPill = 'END OF ROLL'; m.dPillRed = true; }
      else { m.dPill = m.dShortFilm + ' ' + shot + '/' + r.exposures; m.dPillRed = false; }
      m.dHomeStatusRed = full;
      m.dHomeStatus = full ? 'End of roll \u00b7 rewind to load' : shot + ' shot \u00b7 ' + Roll.remaining(r) + ' left';
      if (full) { m.dHeroTitle = 'Finish Roll ' + Roll.rollId(r); m.dHeroSub = shot + ' of ' + r.exposures + ' \u00b7 rewind to load next'; }
      else { m.dHeroTitle = m.dRollName + ' \u00b7 ' + shot + ' of ' + r.exposures; m.dHeroSub = Roll.remaining(r) + ' left \u00b7 last frames \u00b7 rewind roll'; }
      const group = m.dRollFilm && m.dRollFilm.group >= 0 ? GROUP_NAMES[m.dRollFilm.group + 1] : 'FILM';
      m.dRollMeta = group + ' \u00b7 ISO ' + (m.dRollFilm ? m.dRollFilm.iso : 0) + ' \u00b7 ' + r.exposures + ' exposures';
      m.dRollQualityRed = m.jpegOnly;
      m.dRollQuality = (m.jpegOnly ? 'JPEG ONLY!' : storage) + ' \u00b7 ' + freeText(m.cardFreeMb);
      const n = r.frames.length;
      m.dFrameCount = Math.min(4, n);
      for (let i = 0; i < m.dFrameCount; i++) {
        const f = r.frames[n - 1 - i];
        m.dFrameNo[i] = '#' + f.no;
        m.dFrameFile[i] = f.filename;
        const fs = f.fstop || '';
        m.dFrameInfo[i] = f.jpegOnly ? (fs ? fs + ' [JPG]' : '[JPG]') : fs;
      }
      m.dSheetTitle = full ? 'Roll ' + Roll.rollId(r) + ' is finished' : 'Rewind Roll ' + Roll.rollId(r) + '?';
      m.dSheetBody = 'Closes ' + Roll.fileName(r.rollNumber) + ' for the darkroom. Photos in DCIM stay untouched.';
      m.dSheetAction = m.sheetThenLoad ? 'Rewind & Load' : 'Rewind & New Roll';
      m.dCount = String(shot);
      m.dTotal = '/' + r.exposures;
    } else {
      Object.assign(m, { dPill: null, dPillRed: false, dRollName: '', dShortFilm: '', dHudFilm: '', dRollLabel: '', dHomeStatus: '',
        dHomeStatusRed: false, dHeroTitle: 'Load film', dHeroSub: 'Choose a stock and start shooting', dRollMeta: '', dRollQuality: '',
        dFrameCount: 0, dCount: '0', dTotal: '/--' });
    }

    const nFilms = m.visibleFilms ? m.visibleFilms.length : 0;
    const fav = m.storeState ? m.storeState.favorites : null;
    if (nFilms > 0) {
      const cur = clamp(m.filmCursor, 0, nFilms - 1);
      const f = m.visibleFilms[cur];
      Object.assign(m, { dShelfBrand: f.brand, dShelfName: f.name, dShelfDesc: f.desc, dIsoVal: String(f.iso), dProcVal: f.process });
      m.dShelfStar = !!fav && fav.includes(f.key);
      m.dShelfEmptyFav = false;
      for (let k = -3; k <= 3; k++) {
        let idx = cur + k;
        if (nFilms >= 5) idx = ((idx % nFilms) + nFilms) % nFilms;
        const cf = idx >= 0 && idx < nFilms ? m.visibleFilms[idx] : null;
        m.dCanFilm[k + 3] = cf;
        m.dCanStar[k + 3] = !!cf && !!fav && fav.includes(cf.key);
      }
    } else {
      m.dShelfEmptyFav = m.groupIndex === 0;
      m.dShelfBrand = '';
      m.dShelfName = m.dShelfEmptyFav ? 'No favorites yet' : 'No films';
      m.dShelfDesc = m.dShelfEmptyFav ? 'DOWN for the other shelves, then MOVIE stars a film (up to 5)' : '';
      m.dIsoVal = ''; m.dProcVal = ''; m.dShelfStar = false;
      m.dCanFilm.fill(null); m.dCanStar.fill(false);
    }
    m.dExpVal = String(EXPOSURE_CHOICES[clamp(m.expCursor, 0, EXPOSURE_CHOICES.length - 1)]);

    const st = m.storeState;
    m.dHudValue = Settings.valueName(st, Settings.HUD);
    m.dModeValue = m.expMode >= 0 && m.expMode <= 3 ? Exp.MODE_LETTERS[m.expMode] + ' \u00b7 ' + Exp.MODE_NAMES[m.expMode] : '--';
    m.dStorageRed = m.jpegOnly;
    m.dStorageValue = m.jpegOnly ? 'JPEG ONLY!' : storage;
    m.dMemValue = 'Heap ' + m.heapShort + ' \u00b7 ' + m.dCard;
    m.dAbout = m.versionText;
    m.dAboutMore = m.uiPerf ? m.uiPerf + ' \u00b7 ' + m.displayInfo : m.displayInfo;
    for (let i = 0; i < Settings.ROWS; i++) {
      if (i === Settings.MODE) m.dSet[i] = m.dModeValue;
      else if (i === Settings.STORAGE) m.dSet[i] = m.dStorageValue;
      else if (i === Settings.MEMORY) m.dSet[i] = m.dMemValue;
      else if (i === Settings.ABOUT) m.dSet[i] = m.dAbout;
      else if (i === Settings.SUPPORT) m.dSet[i] = 'Coffee & socials';
      else m.dSet[i] = Settings.valueName(st, i);
    }

    m.dModeLetter = Exp.letter(m.expMode);
    m.dSlot[0] = Exp.formatShutter(m.ssNum, m.ssDen);
    m.dSlot[1] = Exp.formatAperture(m.apertureX100);
    m.dSlot[2] = Exp.formatIso(m.iso);
    m.dSlot[3] = Exp.formatEv(m.ev);
    m.isoLocked = !!r && Settings.on(st, Settings.ISO_LOCK);

    m.dAlertRed = true;
    if (m.saving) { m.dAlertLong = 'SAVING... DO NOT POWER OFF'; m.dAlertShort = m.dAlertLong; }
    else if (m.jpegOnly) { m.dAlertLong = 'JPEG ONLY! SET RAW+JPG'; m.dAlertShort = 'JPEG ONLY!'; }
    else if (cardLow) { m.dAlertLong = 'CARD LOW (<100 MB)'; m.dAlertShort = 'CARD LOW!'; }
    else if (r && Roll.isFull(r)) { m.dAlertLong = 'ROLL COMPLETE - PRESS ENTER'; m.dAlertShort = 'ROLL COMPLETE (ENTER)'; m.dAlertRed = false; }
    else { m.dAlertLong = null; m.dAlertShort = null; }
  }
}

// ---------------------------------------------------------------- the cartridge pictures (art/canisters, drawn larger for the web)
// <key>.webp: body 172 px wide, no leader; <key>_l.webp: 152 px, leader out. Laid out as render.py box(): the
// canister's centre line 2 + 0.56u from the left, its floor 2 + 2.03u from the top.
const CANS = new URL('./cans/', import.meta.url).href;
const SPRITE = { plain: 172, leader: 152 };
const sprites = new Map();
function spriteImg(key, leader) {
  const id = key + (leader ? '_l' : '');
  let s = sprites.get(id);
  if (!s) {
    s = { img: new Image(), ok: false, dims: new Map() };
    s.img.decoding = 'async';
    s.img.onload = () => { s.ok = true; };
    s.img.src = CANS + id + '.webp';
    sprites.set(id, s);
  }
  return s;
}
export function preloadCans(keys) { for (const k of keys) spriteImg(k, false); }
/** The picture faded toward the background by step/32 (the shelf's depth), made once per step. */
function dimmed(s, step, bg) {
  if (step <= 0) return s.img;
  let c = s.dims.get(step);
  if (!c) {
    c = document.createElement('canvas');
    c.width = s.img.naturalWidth; c.height = s.img.naturalHeight;
    const x = c.getContext('2d');
    x.drawImage(s.img, 0, 0);
    x.globalCompositeOperation = 'source-atop';
    x.fillStyle = `rgba(${(bg >>> 16) & 255},${(bg >>> 8) & 255},${bg & 255},${Math.min(1, step / 32)})`;
    x.fillRect(0, 0, c.width, c.height);
    s.dims.set(step, c);
  }
  return c;
}

// ---------------------------------------------------------------- the view
export class SonyView {
  constructor(canvas, model) {
    this.canvasEl = canvas;
    this.m = model;
    this.c = new Canvas(canvas.getContext('2d'));
    this.fill = new Paint(); this.fill.setStyle('fill');
    this.stroke = new Paint(); this.stroke.setStyle('stroke');
    this.tp = new Paint();
    this.shade = new Paint();
    this.dashed = new Paint(); this.dashed.setStyle('stroke'); this.dashed.setStrokeWidth(2); this.dashed.setColor(C.LINE_STRONG); this.dashed.setPathEffect([8, 6]);
    this.glow = new Paint(); this.glow.setShader(new RadialGradient(427, 196, 130, 0x40ECA834, 0x00ECA834));
    this.previewSky = new Paint(); this.previewSky.setShader(new LinearGradient(0, 164, 0, 320, 0xFF3A4250, 0xFF1E1D1B));
    this.ramp = new Paint(); this.ramp.setShader(new LinearGradient(552, 0, 814, 0, 0xFF000000, 0xFF5A4630));
    this.safelight = new Paint(); this.safelight.setShader(new RadialGradient(427, 196, 300, 0x66E0301C, 0x00E0301C));
    this.metalGrad = new LinearGradient(0, 0, 1, 0, [0xFF555555, 0xFFBBBBBB, 0xFF444444], [0, 0.35, 1]);
    this.cylGrad = new LinearGradient(0, 0, 1, 0, [0x77000000, 0x10FFFFFF, 0x38FFFFFF, 0x00000000, 0x88000000], [0, 0.18, 0.32, 0.55, 1]);
    this.spPaint = new Paint();
    this.rect = new RectF(); this.rect2 = new RectF(); this.spDst = new RectF();
    this.path = new Path(); this.sil = new Path(); this.starPath = new Path(); this.hex = new Path(); this.matrix = new Matrix();
    this.hexPath = new Path();
    for (let i = 0; i < 6; i++) {
      const a = (60 * i - 90) * Math.PI / 180;
      const x = 33 + 9.5 * Math.cos(a), y = 23 + 9.5 * Math.sin(a);
      if (i === 0) this.hexPath.moveTo(x, y); else this.hexPath.lineTo(x, y);
    }
    this.hexPath.close();
    this.pointerPath = new Path();
    this.pointerPath.moveTo(212, 84); this.pointerPath.lineTo(228, 84); this.pointerPath.lineTo(220, 98); this.pointerPath.close();
    this.gAlpha = 255;
    this.cBg = C.BG;
    this.carP = new Array(CAR_SLOTS).fill(0);
    this.carOrder = new Array(CAR_SLOTS).fill(0);
    // motion state (all times performance.now(), 0 = idle)
    Object.assign(this, {
      frameNow: 0, freeze: false, motionOff: false, shelfFrom: 0, shelfDir: 1, bootStarted: false, bootFired: false, bootDone: null,
      pScreen: -1, pFilmCursor: 0, pGroup: 0, pHome: 0, pSettings: 0, pFocus: -1, pMode: -1, pShot: -1, pRollNo: -1,
      pSheet: false, pPill: false, pRewinding: false, tRewind: 0, pLoading: false, tLoad: 0, pBanner: null, pCount: '0',
      tScreen: 0, tShelf: 0, tTab: 0, tHomeSel: 0, tSetSel: 0, tSheet: 0, tBanner: 0, tMode: 0, tSlot: 0, tPillIn: 0, tPillOut: 0, tCount: 0,
      homeSelValid: false, homeSelTop: 0, homeSelBot: 0, homeFromTop: 0, homeFromBot: 0, setSelValid: false, setSelY: 0, setFromY: 0,
      tabValid: false, tabX: 0, tabFromX: 0, slotShown: -1, slotFrom: -1, countFrom: null, countPending: false,
    });
    this.hintsHome = hints(UP + DOWN, 'Select', 'ENTER', 'Open', 'PLAY', 'Rewind', 'MENU/TRASH', 'Camera');
    this.hintsHomeNoRoll = hints(UP + DOWN, 'Select', 'ENTER', 'Open', 'MENU/TRASH', 'Exit');
    this.hintsShelf = hints(LEFT + RIGHT + '/DIAL', 'Film', UP + DOWN, 'Shelf', 'PLAY', 'Exp', 'MOVIE', 'Favorite', 'ENTER', 'Load', 'TRASH', 'Back');
    this.hintsShelfNoRoll = hints(LEFT + RIGHT + '/DIAL', 'Film', UP + DOWN, 'Shelf', 'PLAY', 'Exp', 'MOVIE', 'Favorite', 'ENTER', 'Load', 'TRASH', 'Home');
    this.hintsRoll = hints('ENTER', 'Rewind roll', 'TRASH/MENU', 'Back');
    this.hintsSettings = hints(UP + DOWN, 'Select', LEFT + RIGHT + '/ENTER', 'Change', 'TRASH/MENU', 'Back');
    this.hintsSettingsOpen = hints(UP + DOWN, 'Select', 'ENTER', 'Open', 'TRASH/MENU', 'Back');
  }

  /** Rebuilds the derived text and notes what changed, so the next frames animate it. */
  refresh() {
    const m = this.m;
    m.refreshDerived();
    this.motionOff = !Settings.on(m.storeState, Settings.MOTION);
    this.noteChanges(performance.now());
  }

  noteChanges(now) {
    const m = this.m;
    const r = m.storeState ? m.storeState.activeRoll : null;
    const shot = r ? r.frames.length : -1, rollNo = r ? r.rollNumber : -1;
    const nFilms = m.visibleFilms ? m.visibleFilms.length : 0;
    if (m.rewinding && !this.pRewinding) this.tRewind = now;
    this.pRewinding = m.rewinding;
    if (m.loading && !this.pLoading) this.tLoad = now;
    this.pLoading = m.loading;
    if (m.screen !== this.pScreen) {
      this.tScreen = m.screen === SCREEN.SHOOTING ? 0 : now;
      if (m.screen === SCREEN.BOOT) { this.bootStarted = false; this.bootFired = false; }
      Object.assign(this, { tShelf: 0, tTab: 0, tHomeSel: 0, tSetSel: 0, tSheet: 0, tSlot: 0, tPillIn: 0, tPillOut: 0, tCount: 0,
        countPending: false, homeSelValid: false, setSelValid: false, tabValid: false, slotShown: -1 });
    } else if (m.screen === SCREEN.SHELF) {
      if (m.groupIndex !== this.pGroup) {
        this.shelfDir = wrapDir(m.groupIndex - this.pGroup, GROUP_NAMES.length);
        this.shelfFrom = this.shelfDir;
        this.tShelf = now;
        if (this.tabValid) { this.tabFromX = this.tabX; this.tTab = now; }
      } else if (m.filmCursor !== this.pFilmCursor && nFilms > 0) {
        this.shelfDir = nFilms >= 5 ? wrapDir(m.filmCursor - this.pFilmCursor, nFilms) : (m.filmCursor > this.pFilmCursor ? 1 : -1);
        const lag = this.shelfOffsetAt(now) + this.shelfDir;
        this.shelfFrom = Math.max(-SHELF_MAX_LAG, Math.min(SHELF_MAX_LAG, lag));
        this.tShelf = now;
      }
    } else if (m.screen === SCREEN.HOME) {
      if (m.homeCursor !== this.pHome && this.homeSelValid) { this.homeFromTop = this.homeSelTop; this.homeFromBot = this.homeSelBot; this.tHomeSel = now; }
    } else if (m.screen === SCREEN.SETTINGS) {
      if (m.settingsCursor !== this.pSettings && this.setSelValid) { this.setFromY = this.setSelY; this.tSetSel = now; }
    } else if (m.screen === SCREEN.ROLL) {
      if (m.sheetOpen && !this.pSheet) this.tSheet = now;
    } else if (m.screen === SCREEN.SHOOTING) {
      if (m.bannerText != null && m.bannerText !== this.pBanner) this.tBanner = now;
      if (m.expMode !== this.pMode && this.pMode !== Exp.MODE_UNKNOWN) this.tMode = now;
      if (m.focusSlot !== this.pFocus) { this.slotFrom = this.slotShown; this.tSlot = now; }
      if (m.expPill && !this.pPill) { this.tPillIn = now; this.tPillOut = 0; }
      else if (!m.expPill && this.pPill) this.tPillOut = now;
      if (rollNo === this.pRollNo && shot > this.pShot && this.pShot >= 0) { this.countFrom = this.pCount; this.countPending = true; }
    }
    if (this.countPending && !m.saving && m.screen === SCREEN.SHOOTING) { this.tCount = now; this.countPending = false; }
    Object.assign(this, { pScreen: m.screen, pFilmCursor: m.filmCursor, pGroup: m.groupIndex, pHome: m.homeCursor, pSettings: m.settingsCursor,
      pFocus: m.focusSlot, pMode: m.expMode, pShot: shot, pRollNo: rollNo, pSheet: m.sheetOpen, pPill: m.expPill, pBanner: m.bannerText, pCount: m.dCount });
  }

  shelfOffsetAt(t) {
    if (this.tShelf === 0 || this.motionOff) return 0;
    const d = t - this.tShelf;
    if (d >= SHELF_MS) return 0;
    const p = d <= 0 ? 0 : d / SHELF_MS;
    return this.shelfFrom * (1 - easeOut(p));
  }
  prog(start, dur) {
    if (start === 0 || this.freeze || this.motionOff) return 1;
    const d = this.frameNow - start;
    if (d >= dur) return 1;
    return d <= 0 ? 0 : d / dur;
  }
  progAlways(start, dur) {
    if (start === 0) return 1;
    const d = this.frameNow - start;
    if (d >= dur) return 1;
    return d <= 0 ? 0 : d / dur;
  }
  animArea() {}

  /** One frame. The shooting screen is drawn transparent over live view; every other screen is opaque. */
  draw(now) {
    const m = this.m, c = this.c, w = c.getWidth(), h = c.getHeight();
    this.frameNow = now;
    this.freeze = false;
    this.gAlpha = 255;
    c.ctx.setTransform(1, 0, 0, 1, 0, 0);
    c.ctx.clearRect(0, 0, w, h);
    if (m.screen === SCREEN.BOOT && !this.bootStarted) { this.bootStarted = true; this.tScreen = now; }
    const menu = m.screen !== SCREEN.SHOOTING && m.screen !== SCREEN.BOOT && m.screen !== SCREEN.PRINTS && m.screen !== SCREEN.OFF;
    let es = 1;
    if (menu) es = easeOut(this.prog(this.tScreen, 240));
    const rise = es < 1 ? (1 - es) * 16 : 0;
    c.save();
    c.scale(w / W, h / H);
    if (menu) { c.drawColor(this.cBg); }
    if (rise > 0) c.translate(0, rise);
    this.drawScreen(c);
    if (es < 1) {
      this.gAlpha = 255;
      this.fill.setColor((((1 - es) * 255) << 24 | (this.cBg & 0xFFFFFF)) >>> 0);
      c.drawRect(0, -20, W, H + 20, this.fill);
    }
    this.gAlpha = 255;
    c.restore();
    if (m.screen === SCREEN.BOOT && !this.bootFired && this.progAlways(this.tScreen, BOOT_MS + 120) >= 1) {
      this.bootFired = true;
      if (this.bootDone) setTimeout(this.bootDone, 0);
    }
  }

  drawScreen(c) {
    switch (this.m.screen) {
      case SCREEN.HOME: return this.drawHome(c);
      case SCREEN.SHELF: return this.drawShelf(c);
      case SCREEN.ROLL: return this.drawRoll(c);
      case SCREEN.SETTINGS: return this.drawSettings(c);
      case SCREEN.SHOOTING: return this.drawShooting(c);
      case SCREEN.BOOT: return this.drawBoot(c);
      case SCREEN.DARK: return this.drawDark(c);
      case SCREEN.DEVELOP: return this.drawDevelop(c);
      case SCREEN.PRINTS: return this.drawPrints(c);
      case SCREEN.SUPPORT: return this.drawSupport(c);
      case SCREEN.OFF: return this.drawOff(c);
      default:
    }
  }

  // ------------------------------------------------------------ HOME
  drawHome(c) {
    const m = this.m;
    const r = m.storeState ? m.storeState.activeRoll : null;
    const n = homeItemCount(m);
    const tight = n > 4;
    const heroH = tight ? 92 : 104, rowH = tight ? 58 : 74, gap = tight ? 8 : 12;
    const total = heroH + (n - 1) * (rowH + gap);
    let y = 240 - total / 2;
    c.drawColor(this.cBg);
    this.drawTopBar(c, 'HOME');
    this.roundRect(c, 24, 56, 316, 424, 16, C.PANEL);
    this.text(15, C.TEXT3, true);
    this.tracked(c, 'IN CAMERA', 170, 84, 2.5, 1);
    if (r) {
      if (!this.drawSprite(c, 150, 262, 76, m.dRollFilm, 0, true)) this.drawCanister(c, 150, 262, 76, m.dRollFilm, true, 0);
      this.text(15, C.AMBER, true);
      this.tracked(c, m.dRollLabel, 170, 294, 2.5, 1);
      this.textCond(32, C.TEXT);
      this.fit(c, m.dRollName, 170, 330, 268, 1);
      this.text(18, m.dHomeStatusRed ? C.RED : C.TEXT2, m.dHomeStatusRed);
      this.fit(c, m.dHomeStatus, 170, 398, 268, 1);
    } else {
      this.rect.set(132, 108, 208, 256);
      c.drawRoundRect(this.rect, 10, 10, this.dashed);
      this.text(26, C.TEXT, true);
      this.centered(c, 'No film', 170, 318);
      this.text(18, C.TEXT3, false);
      this.centered(c, 'Load a roll to start', 170, 348);
    }
    this.roundRect(c, 342, y, 830, y + heroH, 14, C.PANEL);
    this.strokeRound(c, 342, y, 830, y + heroH, 14, C.LINE, 1);
    this.drawHints(c, r ? this.hintsHome : this.hintsHomeNoRoll);

    if (r) this.drawFilmStrip(c, r);
    const cur = clamp(m.homeCursor, 0, n - 1);
    const selTop = cur === 0 ? y : y + heroH + gap + (cur - 1) * (rowH + gap);
    const selBot = selTop + (cur === 0 ? heroH : rowH);
    if (!this.homeSelValid || this.tHomeSel === 0) { this.homeFromTop = selTop; this.homeFromBot = selBot; }
    const es = easeOut(this.prog(this.tHomeSel, 200));
    this.homeSelTop = lerp(this.homeFromTop, selTop, es);
    this.homeSelBot = lerp(this.homeFromBot, selBot, es);
    this.homeSelValid = true;
    this.roundRect(c, 342, this.homeSelTop, 830, this.homeSelBot, 13, C.PANEL_HI);
    this.roundRect(c, 342, this.homeSelTop + 10, 347, this.homeSelBot - 10, 2, C.AMBER);
    for (let i = 0; i < n; i++) {
      const item = homeItem(m, i), sel = i === m.homeCursor;
      if (item === HOME.HERO) {
        const mid = y + heroH / 2;
        if (sel) { this.gAlpha = (255 * es) | 0; this.strokeRound(c, 342, y, 830, y + heroH, 14, C.AMBER, 2.5); this.gAlpha = 255; }
        this.drawCanisterGlyph(c, 382, mid, sel ? C.AMBER : C.TEXT2);
        this.text(28, C.TEXT, true);
        this.fit(c, m.dHeroTitle, 414, mid - 6, 370, 0);
        this.text(18, C.TEXT2, false);
        this.fit(c, m.dHeroSub, 414, mid + 26, 370, 0);
        this.triangle(c, 806, mid, 12, RIGHT, sel ? C.AMBER : C.TEXT3);
        y += heroH + gap;
      } else {
        let title, sub;
        if (item === HOME.CHANGE) { title = 'Change film'; sub = 'Rewinds this roll first'; }
        else if (item === HOME.DARK) { title = 'Darkroom'; sub = 'Develop finished rolls in the camera'; }
        else if (item === HOME.SETTINGS) { title = 'Settings'; sub = m.dHudValue + ' viewfinder \u00b7 Camera status'; }
        else { title = 'Exit M-Film'; sub = 'Return to Sony camera'; }
        this.text(tight ? 22 : 24, C.TEXT, true);
        c.drawText(title, 366, y + (tight ? 26 : 34), this.tp);
        this.text(tight ? 16 : 18, C.TEXT2, false);
        c.drawText(sub, 366, y + (tight ? 47 : 60), this.tp);
        if (sel) this.triangle(c, 806, y + rowH / 2, 10, RIGHT, C.AMBER);
        y += rowH + gap;
      }
    }
  }

  drawFilmStrip(c, r) {
    this.roundRect(c, 40, 344, 300, 368, 4, this.cBg);
    const n = Math.max(1, r.exposures), shot = r.frames.length;
    const pf = this.prog(this.tScreen, 600);
    const filled = shot * easeOut(pf);
    const gap = n > 24 ? 2 : 3;
    const slotW = (252 - (n - 1) * gap) / n;
    let x = 44;
    for (let i = 0; i < n; i++) {
      const col = i < filled ? C.AMBER_DIM : i === shot ? C.AMBER : C.SLOT_EMPTY;
      this.rectFill(c, x, 348, x + slotW, 364, col);
      x += slotW + gap;
    }
  }

  drawCanisterGlyph(c, cx, cy, color) {
    this.stroke.setColor(color);
    this.stroke.setStrokeWidth(2.5);
    this.rect.set(cx - 10, cy - 12, cx + 6, cy + 16);
    c.drawRoundRect(this.rect, 3, 3, this.stroke);
    this.rectFill(c, cx - 5, cy - 17, cx + 1, cy - 12, color);
    this.rect.set(cx + 6, cy - 4, cx + 17, cy + 10);
    c.drawRect(this.rect, this.stroke);
  }

  // ------------------------------------------------------------ SHELF
  drawShelf(c) {
    const m = this.m;
    if (m.loading) {
      c.drawColor(this.cBg);
      this.drawTopBar(c, 'FILM');
      this.drawLoad(c);
      return;
    }
    c.drawColor(this.cBg);
    this.drawTopBar(c, 'FILM');
    this.text(20, C.TEXT3, true);
    let total = 0;
    for (const g of GROUP_NAMES) total += this.tabWidth(g);
    total += 34 * (GROUP_NAMES.length - 1);
    let tx = 427 - total / 2, tabTarget = 427;
    for (let i = 0; i < GROUP_NAMES.length; i++) {
      const act = i === m.groupIndex, label = GROUP_NAMES[i], lw = this.tabWidth(label);
      this.tp.setColor(act ? C.AMBER : C.TEXT3);
      this.tracked(c, label, tx, 80, 1.5, 0);
      if (act) tabTarget = tx + lw / 2;
      tx += lw + 34;
    }
    c.drawCircle(427, 196, 130, this.glow);
    this.stroke.setColor(C.LINE);
    this.stroke.setStrokeWidth(1);
    c.drawLine(40, SHELF_FLOOR, 814, SHELF_FLOOR, this.stroke);
    this.drawHints(c, hasRoll(m) ? this.hintsShelf : this.hintsShelfNoRoll);

    if (!this.tabValid || this.tTab === 0) this.tabFromX = tabTarget;
    const pTab = this.prog(this.tTab, 220);
    this.tabX = lerp(this.tabFromX, tabTarget, easeOut(pTab));
    this.tabValid = true;
    this.rectFill(c, this.tabX - 14, 87, this.tabX + 14, 90, C.AMBER);

    const off = this.shelfOffsetAt(this.frameNow);
    for (let k = 0; k < CAR_SLOTS; k++) { this.carP[k] = k - 3 + off; this.carOrder[k] = k; }
    this.carOrder.sort((a, b) => Math.abs(this.carP[b]) - Math.abs(this.carP[a]));
    for (let i = 0; i < CAR_SLOTS; i++) {
      const k = this.carOrder[i], f = m.dCanFilm[k], p = this.carP[k];
      if (!f || p < -3 || p > 3) continue;
      const u = slotLerp(SLOT_U.U, p), cx = slotLerp(SLOT_U.CX, p), dim = slotLerp(SLOT_U.DIM, p) | 0;
      this.fill.setColor((((0x80 * (255 - dim) / 255) | 0) << 24) >>> 0);
      this.rect.set(cx - u * 0.66, SHELF_FLOOR - 4, cx + u * 0.66, SHELF_FLOOR + 6);
      c.drawOval(this.rect, this.fill);
      if (!this.drawSprite(c, cx, SHELF_FLOOR, u, f, dim, false)) this.drawCanister(c, cx, SHELF_FLOOR, u, f, false, dim);
      if (m.dCanStar[k] && dim < 200) {
        const sr = Math.max(5, u * 0.13), sx = cx + u * 0.5, sy = SHELF_FLOOR - u * 1.78;
        this.fill.setColor(withAlpha(this.cBg, 255 - dim));
        c.drawCircle(sx, sy, sr * 1.55, this.fill);
        this.star(c, sx, sy, sr, withAlpha(C.AMBER, 255 - dim));
      }
    }

    const n = m.visibleFilms ? m.visibleFilms.length : 0;
    if (n > 0) {
      const cur = clamp(m.filmCursor, 0, n - 1);
      const shown = Math.min(17, n);
      const start = clamp(cur - (shown >> 1), 0, n - shown);
      const width = (shown - 1) * 12 + 12;
      let x = 427 - width / 2;
      for (let i = start; i < start + shown; i++) {
        if (i === cur) { this.roundRect(c, x - 3, 283, x + 15, 289, 3, C.AMBER); x += 24; }
        else { this.fill.setColor(C.LINE_STRONG); c.drawCircle(x, 286, 3, this.fill); x += 12; }
      }
    }

    const et = easeOut(this.prog(this.tShelf, 240));
    c.save();
    if (et < 1) c.translate(this.shelfDir * (1 - et) * 28, 0);
    this.gAlpha = (255 * et) | 0;
    this.text(17, C.AMBER, true);
    this.tracked(c, m.dShelfBrand, 427, 318, 3, 1);
    this.textCond(m.dShelfEmptyFav ? 40 : 48, m.dShelfEmptyFav ? C.TEXT2 : C.TEXT);
    this.fit(c, m.dShelfName, 427, m.dShelfEmptyFav ? 206 : 364, 800, 1);
    this.text(20, C.TEXT2, false);
    this.fit(c, m.dShelfDesc, 427, m.dShelfEmptyFav ? 244 : 392, 800, 1);
    this.gAlpha = 255;
    c.restore();
    if (m.dShelfEmptyFav) this.star(c, 427, 142, 20, C.AMBER_DIM);
    if (m.dShelfStar && n > 0) {
      this.text(17, C.AMBER, true);
      const bw = this.tp.measureText(m.dShelfBrand) + 3 * Math.max(0, m.dShelfBrand.length - 1);
      this.star(c, 427 - bw / 2 - 16, 312, 8, C.AMBER);
    }
    if (n > 0) {
      this.text(18, C.TEXT3, true);
      const w1 = this.chipWidth('ISO', m.dIsoVal), w2 = this.chipWidth('PROCESS', m.dProcVal), w3 = this.chipWidth('EXP', m.dExpVal);
      let x = 427 - (w1 + w2 + w3 + 28) / 2;
      x = this.drawChip(c, x, 'ISO', m.dIsoVal, false) + 14;
      x = this.drawChip(c, x, 'PROCESS', m.dProcVal, false) + 14;
      this.drawChip(c, x, 'EXP', m.dExpVal, true);
    }
    const warn = m.jpegOnly ? 'JPEG ONLY! SET RAW+JPG' : (m.cardFreeMb >= 0 && m.cardFreeMb < 100 ? 'CARD LOW (<100 MB)' : null);
    if (warn) {
      this.text(18, C.TEXT, true);
      const ww = this.tp.measureText(warn) + 32;
      this.roundRect(c, 427 - ww / 2, 96, 427 + ww / 2, 124, 14, C.RED);
      this.centered(c, warn, 427, 116);
    } else if (m.shelfNote != null) {
      this.text(18, m.shelfNoteWarn ? C.TEXT : C.AMBER, true);
      const ww = this.tp.measureText(m.shelfNote) + 32;
      this.roundRect(c, 427 - ww / 2, 96, 427 + ww / 2, 124, 14, m.shelfNoteWarn ? C.RED : C.PANEL_HI);
      if (!m.shelfNoteWarn) this.strokeRound(c, 427 - ww / 2, 96, 427 + ww / 2, 124, 14, C.AMBER_DIM, 1.5);
      this.centered(c, m.shelfNote, 427, 116);
    }
  }

  star(c, cx, cy, r, color) {
    const p = this.starPath;
    p.reset();
    for (let i = 0; i < 10; i++) {
      const a = (36 * i - 90) * Math.PI / 180, rr = (i & 1) === 0 ? r : r * 0.42;
      const x = cx + rr * Math.cos(a), y = cy + rr * Math.sin(a);
      if (i === 0) p.moveTo(x, y); else p.lineTo(x, y);
    }
    p.close();
    this.fill.setColor(this.a(color));
    c.drawPath(p, this.fill);
  }
  tabWidth(label) { return this.tp.measureText(label) + 1.5 * (label.length - 1); }
  chipWidth(label, value) { return this.tp.measureText(label) + 6 + this.tp.measureText(value) + 28; }
  drawChip(c, x, label, value, amber) {
    const lw = this.tp.measureText(label), vw = this.tp.measureText(value);
    const r = x + lw + 6 + vw + 28;
    if (amber) this.roundRect(c, x, 402, r, 432, 15, C.EXP_CHIP);
    this.strokeRound(c, x, 402, r, 432, 15, amber ? C.AMBER : C.LINE_STRONG, 1.5);
    this.tp.setColor(amber ? C.AMBER_DIM : C.TEXT3);
    c.drawText(label, x + 14, 423, this.tp);
    this.tp.setColor(amber ? C.AMBER : C.TEXT);
    c.drawText(value, x + 14 + lw + 6, 423, this.tp);
    return r;
  }

  // ------------------------------------------------------------ the cartridge
  /** The drawn cartridge of film f, body width u, standing on floor and centred on cx; false until its picture is in. */
  drawSprite(c, cx, floor, u, f, dim, leader) {
    if (dim >= 255) return true;
    if (!f) return false;
    const s = spriteImg(f.key, leader);
    if (!s.ok) return false;
    const su = leader ? SPRITE.leader : SPRITE.plain;
    const k = u / su;
    const left = cx - (2 + 0.56 * su) * k, top = floor - (2 + 2.03 * su) * k;
    this.spDst.set(left, top, left + s.img.naturalWidth * k, top + s.img.naturalHeight * k);
    const step = ((dim * 32 + 128) / 256) | 0;
    this.spPaint.setAlpha(this.gAlpha);
    this.spPaint.setFilterBitmap(true);
    c.drawImage(dimmed(s, step, this.cBg), this.spDst, this.spPaint);
    return true;
  }

  /** The vector 135 cartridge (the app's own fallback), for while the pictures load. */
  drawCanister(c, cx, floor, u, f, leader, dimAlpha) {
    if (dimAlpha >= 255) return;
    const cw = u * 1.08, ec = cw * 0.2, eb = u * 0.2, nw = u * 0.36, en = nw * 0.24;
    const botH = u * 0.10, bodyH = u * 1.50, capH = u * 0.12, nubH = u * 0.15;
    const yB = floor - ec / 2, yBodyBot = yB - botH, yBodyTop = yBodyBot - bodyH, yCapTop = yBodyTop - capH, yNubTop = yCapTop - nubH;
    const bl = cx - u / 2, br = cx + u / 2, cl = cx - cw / 2, cr = cx + cw / 2;
    const accent = f ? f.accentColor : C.LINE_STRONG;
    const { rect, path, fill, stroke, shade } = this;
    this.matrix.setScale(cw); this.matrix.postTranslate(cl); this.metalGrad.setLocalMatrix(this.matrix);
    shade.setShader(this.metalGrad);
    c.drawRect(cl, yBodyBot, cr, yB, shade);
    rect.set(cl, yB - ec / 2, cr, yB + ec / 2); c.drawOval(rect, shade);
    fill.setColor(accent);
    c.drawRect(bl, yBodyTop, br, yBodyBot, fill);
    rect.set(bl, yBodyBot - eb / 2, br, yBodyBot + eb / 2); c.drawOval(rect, fill);
    const bandTop = yBodyTop + bodyH * 0.24, bandBot = yBodyTop + bodyH * 0.76;
    path.reset();
    rect.set(bl, bandTop - eb / 2, br, bandTop + eb / 2); path.arcTo(rect, 180, -180, true);
    rect.set(bl, bandBot - eb / 2, br, bandBot + eb / 2); path.arcTo(rect, 0, 180, false);
    path.close();
    fill.setColor(C.LABEL_BAND); c.drawPath(path, fill);
    if (f && u >= 40) {
      const maxW = u * 0.86;
      this.text(Math.round(u * 0.15), C.TEXT2, true); this.fit(c, f.brand, cx, bandTop + u * 0.24, maxW, 1);
      this.textCond(Math.round(u * 0.30), C.TEXT); this.fit(c, f.name, cx, bandTop + u * 0.51, maxW, 1);
      this.text(Math.round(u * 0.14), C.AMBER, true); this.centered(c, 'ISO ' + f.iso, cx, bandTop + u * 0.70);
    }
    this.matrix.setScale(u); this.matrix.postTranslate(bl); this.cylGrad.setLocalMatrix(this.matrix);
    shade.setShader(this.cylGrad);
    c.drawRect(bl, yBodyTop, br, yBodyBot, shade);
    rect.set(bl, yBodyBot - eb / 2, br, yBodyBot + eb / 2); c.drawArc(rect, 0, 180, true, shade);
    rect.set(br - u * 0.07, yBodyTop + u * 0.02, br + u * 0.025, yBodyBot + u * 0.02);
    fill.setColor(0xFF15110E); c.drawRoundRect(rect, u * 0.02, u * 0.02, fill);
    shade.setShader(this.metalGrad);
    c.drawRect(cl, yCapTop, cr, yBodyTop, shade);
    rect.set(cl, yBodyTop - ec / 2, cr, yBodyTop + ec / 2); c.drawArc(rect, 0, 180, true, shade);
    shade.setShader(null);
    rect.set(cl, yCapTop - ec / 2, cr, yCapTop + ec / 2); fill.setColor(0xFF9C9A95); c.drawOval(rect, fill);
    rect.set(cx - cw * 0.4, yCapTop - ec * 0.4, cx + cw * 0.4, yCapTop + ec * 0.4); fill.setColor(0xFF7A7873); c.drawOval(rect, fill);
    const nl = cx - nw / 2, nr = cx + nw / 2;
    fill.setColor(C.SPOOL); c.drawRect(nl, yNubTop, nr, yCapTop, fill);
    rect.set(nl, yNubTop - en / 2, nr, yNubTop + en / 2); fill.setColor(0xFF4C4A46); c.drawOval(rect, fill);
    if (dimAlpha > 0) {
      fill.setColor(((dimAlpha << 24) | (this.cBg & 0xFFFFFF)) >>> 0);
      c.drawRect(cl, yNubTop - en, cr + u * 0.03, yB + ec / 2, fill);
    }
    void stroke;
  }

  // ------------------------------------------------------------ ROLL
  drawRoll(c) {
    const m = this.m;
    const r = m.storeState ? m.storeState.activeRoll : null;
    c.drawColor(this.cBg);
    this.drawTopBar(c, 'ROLL');
    if (!r) {
      this.text(24, C.TEXT2, true);
      this.centered(c, 'No roll loaded', 427, 240);
      this.drawHints(c, this.hintsRoll);
      return;
    }
    if (!m.rewinding) {
      this.drawRollInfo(c);
      if (!m.sheetOpen) this.drawHints(c, this.hintsRoll);
    }
    this.drawDial(c, r);
    if (m.rewinding) this.drawRewind(c, r);
    else if (m.sheetOpen) this.drawSheet(c);
  }

  drawRollInfo(c) {
    const m = this.m;
    this.text(16, C.AMBER, true); this.tracked(c, m.dRollLabel, 420, 104, 2.5, 0);
    this.textCond(42, C.TEXT); this.fit(c, m.dRollName, 420, 148, 406, 0);
    this.text(20, C.TEXT2, false); this.fit(c, m.dRollMeta, 420, 178, 406, 0);
    this.text(18, m.dRollQualityRed ? C.RED : C.TEXT3, m.dRollQualityRed); this.fit(c, m.dRollQuality, 420, 206, 406, 0);
    this.line(c, 420, 232, 826, 232, C.LINE, 1);
    this.text(15, C.TEXT3, true); this.tracked(c, 'LAST FRAMES', 420, 256, 2.5, 0);
    if (m.dFrameCount === 0) { this.text(20, C.TEXT3, false); c.drawText('No frames yet', 420, 290, this.tp); }
    for (let i = 0; i < m.dFrameCount; i++) {
      const y = 290 + i * 34;
      this.text(22, C.AMBER, true); c.drawText(m.dFrameNo[i], 420, y, this.tp);
      this.text(22, C.TEXT, false); this.fit(c, m.dFrameFile[i], 482, y, 200, 0);
      this.text(18, C.TEXT2, false); this.fit(c, m.dFrameInfo[i], 690, y, 136, 0);
    }
  }

  drawSheet(c) {
    const m = this.m;
    const e = easeOut(this.prog(this.tSheet, 260));
    this.gAlpha = (255 * e) | 0;
    this.rectFill(c, 0, -20, W, H + 20, C.SCRIM);
    this.gAlpha = 255;
    c.save();
    if (e < 1) c.translate(0, (1 - e) * 170);
    this.roundRect(c, 16, 320, 838, 476, 18, C.SHEET);
    this.strokeRound(c, 16, 320, 838, 476, 18, C.LINE_STRONG, 1.5);
    this.text(30, C.TEXT, true); this.fit(c, m.dSheetTitle, 48, 364, 760, 0);
    this.text(20, C.TEXT2, false); this.fit(c, m.dSheetBody, 48, 398, 760, 0);
    let x = this.drawKeycap(c, 'ENTER', 48, 444);
    this.text(22, C.AMBER, true); c.drawText(m.dSheetAction, x + 10, 444, this.tp);
    x += 10 + this.tp.measureText(m.dSheetAction) + 40;
    x = this.drawKeycap(c, 'TRASH', x, 444);
    this.text(22, C.TEXT, false); c.drawText('Cancel', x + 10, 444, this.tp);
    c.restore();
  }

  drawDial(c, r) {
    const m = this.m, cx = 220, cy = 242;
    this.fill.setColor(C.PANEL); c.drawCircle(cx, cy, 148, this.fill);
    this.stroke.setColor(C.LINE); this.stroke.setStrokeWidth(2); c.drawCircle(cx, cy, 148, this.stroke);
    this.fill.setColor(C.DIAL_INNER); c.drawCircle(cx, cy, 104, this.fill);
    this.stroke.setStrokeWidth(1); c.drawCircle(cx, cy, 104, this.stroke);
    const exp = Math.max(1, r.exposures), shot = r.frames.length;
    const wind = m.rewinding ? this.rewindWind() : easeOut(this.prog(this.tScreen, 700));
    const shotF = shot * wind;
    const deg = Math.min(18, 330 / (exp + 3));
    for (let k = -2; k <= exp; k++) {
      if (k === -1) continue;
      const a = (k - shotF) * deg;
      if (a < -168 || a > 168) continue;
      const rad = a * Math.PI / 180, sn = Math.sin(rad), cs = Math.cos(rad);
      if (k === -2) { this.text(18, C.RED, true); this.centered(c, 'S', cx + sn * 120, cy - cs * 120 + 6); }
      else {
        const even = k % 2 === 0, rIn = even ? 132 : 139;
        this.line(c, cx + sn * 146, cy - cs * 146, cx + sn * rIn, cy - cs * rIn, even ? C.TEXT2 : C.TEXT3, even ? 2 : 1.5);
        if (even) { this.text(16, k === shot ? C.AMBER : C.TEXT2, true); this.centered(c, String(k), cx + sn * 118, cy - cs * 118 + 6); }
      }
    }
    this.fill.setColor(C.AMBER); c.drawPath(this.pointerPath, this.fill);
    this.textCond(84, C.TEXT);
    const shown = (shotF + 0.5) | 0;
    this.centered(c, wind < 1 ? String(shown) : m.dCount, cx, 270);
    this.text(15, C.TEXT3, true); this.tracked(c, 'FRAMES', cx, 298, 3, 1);
  }

  // ------------------------------------------------------------ SETTINGS
  drawSettings(c) {
    const m = this.m;
    const cur = clamp(m.settingsCursor, 0, Settings.ROWS - 1), top = clamp(m.settingsTop, 0, Settings.ROWS - SETTINGS_VISIBLE);
    c.drawColor(this.cBg);
    this.drawTopBar(c, 'SETTINGS');
    this.text(30, C.TEXT, true); c.drawText('Settings', 24, 90, this.tp);
    this.text(15, C.TEXT3, true); this.tracked(c, cur + 1 + ' / ' + Settings.ROWS, 508, 88, 2, 2);
    this.drawSettingsPanel(c, cur);
    this.drawHints(c, cur === Settings.ABOUT || cur === Settings.SUPPORT ? this.hintsSettingsOpen : this.hintsSettings);
    const selTarget = SET_Y0 + (cur - top) * SET_PITCH;
    if (!this.setSelValid || this.tSetSel === 0) this.setFromY = selTarget;
    this.setSelY = lerp(this.setFromY, selTarget, easeOut(this.prog(this.tSetSel, 180)));
    this.setSelValid = true;
    this.roundRect(c, 24, this.setSelY, 510, this.setSelY + 40, 10, C.PANEL_HI);
    this.rectFill(c, 24, this.setSelY + 7, 28, this.setSelY + 33, C.AMBER);
    for (let i = 0; i < SETTINGS_VISIBLE && top + i < Settings.ROWS; i++) {
      const row = top + i, y = SET_Y0 + i * SET_PITCH, sel = row === cur, info = Settings.isInfo(row);
      this.text(20, info ? C.TEXT2 : C.TEXT, false);
      c.drawText(Settings.LABELS[row], 44, y + 27, this.tp);
      const value = m.dSet[row] || '';
      const red = row === Settings.STORAGE && m.dStorageRed;
      this.text(info ? 17 : 20, red ? C.RED : info ? C.TEXT3 : sel ? C.AMBER : C.TEXT2, !info || red);
      const right = !info && sel ? 474 : 494;
      const vw = Math.min(this.tp.measureText(value), 200);
      this.fit(c, value, right - vw, y + 27, 200, 0);
      if (!info && sel) { this.triangle(c, right - vw - 14, y + 20, 10, LEFT, C.AMBER); this.triangle(c, 488, y + 20, 10, RIGHT, C.AMBER); }
    }
    if (top > 0) this.triangle(c, 267, 103, 10, UP, C.TEXT3);
    if (top + SETTINGS_VISIBLE < Settings.ROWS) this.triangle(c, 267, 426, 10, DOWN, C.TEXT3);
  }

  drawSettingsPanel(c, row) {
    const m = this.m;
    this.roundRect(c, 536, 104, 830, 420, 14, C.PANEL);
    this.text(15, C.AMBER, true); this.tracked(c, SETTINGS_CAPS[row], 552, 138, 2.5, 0);
    if (row === Settings.HUD || row === Settings.FOCUS || row === Settings.BATTERY) {
      c.drawRect(552, 164, 814, 320, this.previewSky);
      this.fill.setColor(0xFF2A2926);
      const p = this.path;
      p.reset(); p.moveTo(552, 290); p.lineTo(610, 250); p.lineTo(650, 272); p.lineTo(720, 232); p.lineTo(814, 284); p.lineTo(814, 320); p.lineTo(552, 320); p.close();
      c.drawPath(p, this.fill);
      this.hudPreview(c, Settings.get(m.storeState, Settings.HUD), Settings.get(m.storeState, Settings.FOCUS), Settings.on(m.storeState, Settings.BATTERY));
    } else {
      const red = row === Settings.STORAGE && m.dStorageRed;
      this.textCond(46, red ? C.RED : C.TEXT); this.fit(c, m.dSet[row] || '', 552, 232, 262, 0);
      this.line(c, 552, 262, 814, 262, C.LINE, 1);
      if (row === Settings.ABOUT) {
        this.text(16, C.TEXT3, false); this.fit(c, m.dAboutMore, 552, 292, 262, 0);
        this.text(16, C.TEXT2, false); this.fit(c, 'Instagram, Threads: @mfilm.official', 552, 320, 262, 0);
      } else if (row === Settings.SUPPORT) {
        this.star(c, 562, 291, 8, C.AMBER);
        this.text(17, C.TEXT2, false); this.fit(c, 'M-Film is free.', 580, 297, 234, 0);
        this.text(16, C.TEXT3, false); this.fit(c, 'A coffee keeps it going.', 552, 324, 262, 0);
      } else if (row === Settings.SCREEN) {
        c.drawRect(552, 280, 814, 324, this.ramp);
      }
    }
    this.text(17, C.TEXT2, false);
    this.fit(c, Settings.HELP[row][0], 552, 358, 262, 0);
    this.fit(c, Settings.HELP[row][1], 552, 386, 262, 0);
  }

  // ------------------------------------------------------------ SHOOTING
  drawShooting(c) {
    const m = this.m;
    const r = m.storeState ? m.storeState.activeRoll : null;
    if (!r) return;
    this.freeze = m.saving;
    const st = m.storeState;
    const hud = Settings.get(st, Settings.HUD), focus = Settings.get(st, Settings.FOCUS), batt = Settings.on(st, Settings.BATTERY);
    if (focus !== 0) this.focusScreen(c, focus, hud === Settings.HUD_RANGEFINDER);
    if (hud === Settings.HUD_MINIMAL) this.drawMinimal(c, batt);
    else if (hud === Settings.HUD_RANGEFINDER) this.rangefinder(c, r, batt);
    else if (hud === Settings.HUD_CLEAN) { this.alerts(c); this.counter(c, 840, batt); if (m.dAlertLong == null) this.exposurePill(c); }
    else if (hud === Settings.HUD_OFF) { this.alerts(c); if (m.dAlertLong == null) this.exposurePill(c); }
    else this.drawClassic(c, r, batt);
  }

  drawClassic(c, r, batt) {
    const m = this.m;
    this.alerts(c);
    this.rectFill(c, 0, 420, W, H, C.HUD_BAR);
    const ec = easeOut(this.prog(this.tCount, 300));
    const shotNow = r.frames.length - (1 - ec);
    const prog = r.exposures > 0 ? Math.max(0, Math.min(1, shotNow / r.exposures)) : 0;
    if (prog > 0) this.rectFill(c, 0, 420, W * prog, 423, C.AMBER);
    this.drawBadge(c, this.badgePop(), 23, 18, 6, 22, 8, m.badgeFlash ? 2.5 : 1.5);
    this.drawSlots(c, 74, 504, 450, 458, 38, 22, 20);
    this.textCond(36, C.RED);
    this.drawRollingCount(c, 528, 463, ec, 424, 476);
    this.textCond(36, C.RED);
    const cw = this.tp.measureText(m.dCount);
    this.text(20, C.TEXT2, false);
    c.drawText(m.dTotal, 530 + cw, 462, this.tp);
    this.text(18, C.TEXT, true);
    this.fit(c, m.dHudFilm, 838, batt ? 446 : 457, 186, 2);
    if (batt) { this.text(16, C.TEXT2, false); this.fit(c, m.dBatt, 838, 470, 186, 2); }
  }

  drawMinimal(c, batt) {
    const m = this.m;
    if (m.bannerText != null && !m.saving) this.popBanner(c, m.bannerText, m.bannerKind);
    this.roundRect(c, 540, 428, 840, 472, 6, C.HUD_BAR);
    this.text(18, C.TEXT2, true); c.drawText(m.dModeLetter, 552, 457, this.tp);
    if (batt) this.drawBattery(c, 806, 444, C.TEXT2);
    this.text(18, C.TEXT2, false);
    const tw = this.tp.measureText(m.dTotal), totalX = (batt ? 798 : 828) - tw;
    c.drawText(m.dTotal, totalX, 457, this.tp);
    this.textCond(32, C.RED);
    const cw = this.tp.measureText(m.dCount), countX = totalX - 2 - cw;
    this.drawRollingCount(c, countX, 459, easeOut(this.prog(this.tCount, 300)), 430, 470);
    this.text(18, C.TEXT2, false);
    this.fit(c, m.dShortFilm, 576, 457, Math.max(10, countX - 584), 0);
    if (m.dAlertShort != null) {
      this.text(18, m.dAlertRed ? C.TEXT : C.AMBER, true);
      const aw = this.tp.measureText(m.dAlertShort) + 32;
      if (m.dAlertRed) this.roundRect(c, 14, 428, 14 + aw, 472, 6, C.RED);
      else { this.roundRect(c, 14, 428, 14 + aw, 472, 6, C.HUD_BAR); this.strokeRound(c, 14, 428, 14 + aw, 472, 6, C.AMBER, 2); }
      c.drawText(m.dAlertShort, 30, 457, this.tp);
    } else this.exposurePill(c);
  }

  exposurePill(c) {
    const m = this.m;
    let e;
    if (m.expPill) e = easeOut(this.prog(this.tPillIn, 200));
    else { const out = this.prog(this.tPillOut, 180); e = this.tPillOut !== 0 && out < 1 ? 1 - out : 0; }
    if (e <= 0) return;
    c.save();
    if (e < 1) c.translate(0, (1 - e) * 36);
    this.gAlpha = (255 * e) | 0;
    this.roundRect(c, 14, 428, 524, 472, 6, C.HUD_BAR);
    this.drawBadge(c, this.badgePop(), 17, 16, 5, 20, 7, 1.5);
    this.drawSlots(c, 64, 520, 450, 457, 34, 20, 18);
    this.gAlpha = 255;
    c.restore();
  }

  alerts(c) {
    const m = this.m;
    if (m.saving) this.banner(c, m.dAlertLong, BANNER.WARN);
    else if (m.bannerText != null) this.popBanner(c, m.bannerText, m.bannerKind);
    else if (m.dAlertLong != null) this.banner(c, m.dAlertLong, m.dAlertRed ? BANNER.WARN : BANNER.AMBER);
  }

  counter(c, right, battery) {
    const m = this.m;
    this.text(18, C.TEXT2, false);
    const tw = this.tp.measureText(m.dTotal);
    this.textCond(32, C.RED);
    const cw = this.tp.measureText(m.dCount);
    const left = right - tw - cw - 30 - (battery ? 34 : 0);
    this.roundRect(c, left, 428, right, 472, 6, C.HUD_BAR);
    const x = left + 14;
    this.textCond(32, C.RED);
    this.drawRollingCount(c, x, 461, easeOut(this.prog(this.tCount, 300)), 430, 470);
    this.text(18, C.TEXT2, false);
    c.drawText(m.dTotal, x + cw + 3, 459, this.tp);
    if (battery) this.drawBattery(c, right - 38, 444, C.TEXT2);
  }

  rangefinder(c, r, battery) {
    const m = this.m, l = 112, t = 34, rt = 742, b = 404, leg = 74;
    for (let pass = 0; pass < 2; pass++) {
      const o = pass === 0 ? 1.5 : 0, col = pass === 0 ? C_SHADOW : C_FRAME, w = 3;
      this.line(c, l + o, t + o, l + leg + o, t + o, col, w); this.line(c, l + o, t + o, l + o, t + leg + o, col, w);
      this.line(c, rt + o, t + o, rt - leg + o, t + o, col, w); this.line(c, rt + o, t + o, rt + o, t + leg + o, col, w);
      this.line(c, l + o, b + o, l + leg + o, b + o, col, w); this.line(c, l + o, b + o, l + o, b - leg + o, col, w);
      this.line(c, rt + o, b + o, rt - leg + o, b + o, col, w); this.line(c, rt + o, b + o, rt + o, b - leg + o, col, w);
      this.line(c, 409 + o, t + o, 445 + o, t + o, col, w); this.line(c, 409 + o, b + o, 445 + o, b + o, col, w);
      this.line(c, l + o, 205 + o, l + o, 233 + o, col, w); this.line(c, rt + o, 205 + o, rt + o, 233 + o, col, w);
    }
    this.alerts(c);
    this.roundRect(c, 14, 428, 64, 472, 6, C.HUD_BAR);
    this.drawBadge(c, this.badgePop(), 17, 16, 5, 20, 7, m.badgeFlash ? 2.5 : 1.5);
    this.roundRect(c, 207, 428, 647, 472, 6, C.HUD_BAR);
    this.drawSlots(c, 213, 641, 450, 457, 34, 20, 18);
    this.counter(c, 840, battery);
  }

  focusScreen(c, kind, rfStyle) {
    const col = 0x99F2EFE8;
    if (kind === 1) {
      if (rfStyle) { this.roundRect(c, 392, 196, 462, 242, 3, 0x30ECA834); this.strokeRound(c, 392, 196, 462, 242, 3, 0x99ECA834, 1.5); }
      else {
        this.stroke.setColor(this.a(col)); this.stroke.setStrokeWidth(1.5);
        c.drawCircle(427, 219, 44, this.stroke); c.drawCircle(427, 219, 66, this.stroke);
        this.line(c, 383, 219, 471, 219, col, 1.5);
      }
    } else if (kind === 2) {
      this.line(c, 307, 0, 307, 480, 0x66F2EFE8, 1); this.line(c, 547, 0, 547, 480, 0x66F2EFE8, 1);
      this.line(c, 67, 160, 787, 160, 0x66F2EFE8, 1); this.line(c, 67, 320, 787, 320, 0x66F2EFE8, 1);
    } else if (kind === 3) {
      this.line(c, 397, 219, 417, 219, col, 1.5); this.line(c, 437, 219, 457, 219, col, 1.5);
      this.line(c, 427, 189, 427, 209, col, 1.5); this.line(c, 427, 229, 427, 249, col, 1.5);
    }
  }

  hudPreview(c, hud, focus, battery) {
    const l = 552, r = 814, b = 320;
    if (battery && hud === Settings.HUD_CLASSIC) { this.text(8, C.TEXT2, false); c.drawText('82%', 792, 313, this.tp); }
    else if (battery && hud !== Settings.HUD_OFF) { this.strokeRound(c, 794, 288, 807, 295, 1, C.TEXT2, 1); this.rectFill(c, 796, 290, 803, 293, C.TEXT2); }
    if (hud === Settings.HUD_CLASSIC) {
      this.rectFill(c, l, 298, r, b, C.HUD_BAR);
      this.rectFill(c, l, 298, l + 262 * 0.33, 299.5, C.AMBER);
      this.strokeRound(c, 557, 302, 571, 316, 2, C.LINE_STRONG, 1);
      this.text(9, C.TEXT, true); c.drawText('M', 561, 313, this.tp); c.drawText('1/250  f/2.8  ISO 400', 580, 313, this.tp);
      this.text(13, C.RED, true); c.drawText('12', 724, 314, this.tp);
      this.text(9, C.TEXT2, false); c.drawText('/36', 741, 314, this.tp);
    } else if (hud === Settings.HUD_RANGEFINDER) {
      const fl = 590, ft = 176, fr = 776, fb = 290, leg = 22, col = C_FRAME;
      this.line(c, fl, ft, fl + leg, ft, col, 1.5); this.line(c, fl, ft, fl, ft + leg, col, 1.5);
      this.line(c, fr, ft, fr - leg, ft, col, 1.5); this.line(c, fr, ft, fr, ft + leg, col, 1.5);
      this.line(c, fl, fb, fl + leg, fb, col, 1.5); this.line(c, fl, fb, fl, fb - leg, col, 1.5);
      this.line(c, fr, fb, fr - leg, fb, col, 1.5); this.line(c, fr, fb, fr, fb - leg, col, 1.5);
      this.roundRect(c, 628, 300, 738, 316, 3, C.HUD_BAR);
      this.text(9, C.TEXT, true); this.centered(c, '1/250  f/2.8  400', 683, 312);
      this.roundRect(c, 772, 300, 810, 316, 3, C.HUD_BAR);
      this.text(11, C.RED, true); c.drawText('12', 778, 312, this.tp);
    } else if (hud === Settings.HUD_MINIMAL) {
      this.roundRect(c, 714, 300, 810, 317, 3, C.HUD_BAR);
      this.text(9, C.TEXT2, true); c.drawText('M  Portra', 720, 312, this.tp);
      this.text(12, C.RED, true); c.drawText('12', 772, 313, this.tp);
      this.text(9, C.TEXT2, false); c.drawText('/36', 788, 313, this.tp);
    } else if (hud === Settings.HUD_CLEAN) {
      this.roundRect(c, 766, 300, 810, 317, 3, C.HUD_BAR);
      this.text(12, C.RED, true); c.drawText('12', 772, 313, this.tp);
      this.text(9, C.TEXT2, false); c.drawText('/36', 788, 313, this.tp);
    }
    if (focus === 1) {
      if (hud === Settings.HUD_RANGEFINDER) this.roundRect(c, 669, 224, 697, 242, 2, 0x40ECA834);
      else {
        this.stroke.setColor(0x99F2EFE8); this.stroke.setStrokeWidth(1);
        c.drawCircle(683, 236, 16, this.stroke); c.drawCircle(683, 236, 24, this.stroke);
        this.line(c, 667, 236, 699, 236, 0x99F2EFE8, 1);
      }
    } else if (focus === 2) {
      this.line(c, 639, 164, 639, 320, 0x66F2EFE8, 1); this.line(c, 727, 164, 727, 320, 0x66F2EFE8, 1);
      this.line(c, l, 216, r, 216, 0x66F2EFE8, 1); this.line(c, l, 268, r, 268, 0x66F2EFE8, 1);
    } else if (focus === 3) {
      this.line(c, 673, 236, 693, 236, 0x99F2EFE8, 1); this.line(c, 683, 226, 683, 246, 0x99F2EFE8, 1);
    }
  }

  badgePop() {
    const e = this.prog(this.tMode, 280);
    return e >= 1 ? 1 : 1 + 0.3 * (1 - easeOut(e));
  }
  drawBadge(c, s, hw, hh, rad, textSize, baseOff, strokeW) {
    const m = this.m;
    this.strokeRound(c, 39 - hw * s, 450 - hh * s, 39 + hw * s, 450 + hh * s, rad * s, m.badgeFlash ? C.AMBER : C.LINE_STRONG, strokeW);
    this.text(Math.round(textSize * s), m.badgeFlash ? C.AMBER : C.TEXT, true);
    this.centered(c, m.dModeLetter, 39, 450 + baseOff * s);
  }
  drawRollingCount(c, x, y, e, top, bottom) {
    const m = this.m, tp = this.tp;
    if (e >= 1 || this.countFrom == null) { c.drawText(m.dCount, x, y, tp); return; }
    const dy = bottom - top, base = tp.getColor();
    c.save();
    c.clipRect(x - 40, top, x + 120, bottom);
    tp.setColor(withAlpha(base, (255 * (1 - e)) | 0));
    const ow = tp.measureText(this.countFrom), nw = tp.measureText(m.dCount);
    c.drawText(this.countFrom, x + nw - ow, y - dy * e, tp);
    tp.setColor(withAlpha(base, (255 * e) | 0));
    c.drawText(m.dCount, x, y + dy * (1 - e), tp);
    tp.setColor(base);
    c.restore();
  }
  popBanner(c, s, kind) {
    const e = this.prog(this.tBanner, 240);
    if (e >= 1) { this.banner(c, s, kind); return; }
    c.save();
    c.translate(0, -14 * (1 - easeOutBack(e)));
    this.gAlpha = (255 * Math.min(1, e * 2.5)) | 0;
    this.banner(c, s, kind);
    this.gAlpha = 255;
    c.restore();
  }
  drawSlots(c, left, right, cy, baseline, pillH, activeSize, dimSize) {
    const m = this.m;
    const sw = (right - left) / 4;
    let target = -1;
    if (m.focusSlot >= 0 && m.focusSlot < 4 && m.exposureLive && Exp.slotAvailable(m.expMode, m.focusSlot, m.apertureKnown)
        && !(m.isoLocked && m.focusSlot === Exp.SLOT_ISO)) target = m.focusSlot;
    if (target >= 0) {
      const e = easeOut(this.prog(this.tSlot, 170));
      const slide = this.slotFrom >= 0;
      const pos = slide ? lerp(this.slotFrom, target, e) : target;
      this.slotShown = pos;
      const saved = this.gAlpha;
      if (!slide) this.gAlpha = (this.gAlpha * ((255 * e) | 0) / 255) | 0;
      const l = left + sw * pos;
      this.roundRect(c, l + 3, cy - pillH / 2, l + sw - 3, cy + pillH / 2, 6, C.PANEL_HI);
      this.strokeRound(c, l + 3, cy - pillH / 2, l + sw - 3, cy + pillH / 2, 6, C.AMBER, 2.5);
      this.gAlpha = saved;
    } else this.slotShown = -1;
    for (let s = 0; s < 4; s++) {
      const locked = m.isoLocked && s === Exp.SLOT_ISO;
      const avail = m.exposureLive && Exp.slotAvailable(m.expMode, s, m.apertureKnown) && !locked;
      const active = avail && s === m.focusSlot;
      const l = left + sw * s, cx = l + sw / 2;
      if (active) this.text(activeSize, C.AMBER, true);
      else if (avail) this.text(activeSize, C.TEXT, true);
      else if (locked) {
        this.text(dimSize, C.TEXT2, true);
        const tw = Math.min(this.tp.measureText(m.dSlot[s]), sw - 30);
        this.padlock(c, cx - tw / 2 - 9, baseline - 6, C.AMBER_DIM);
        this.fit(c, m.dSlot[s], cx + 7, baseline, sw - 30, 1);
        continue;
      } else this.text(dimSize, C.DIMMED, false);
      this.fit(c, m.dSlot[s], cx, baseline, sw - 14, 1);
    }
  }
  padlock(c, cx, cy, color) {
    this.stroke.setColor(this.a(color)); this.stroke.setStrokeWidth(1.8);
    this.rect.set(cx - 3.5, cy - 8, cx + 3.5, cy + 1);
    c.drawArc(this.rect, 180, 180, false, this.stroke);
    this.roundRect(c, cx - 5.5, cy - 3, cx + 5.5, cy + 6, 1.5, color);
  }
  banner(c, s, kind) {
    if (s == null) return;
    this.text(20, C.TEXT, true);
    const tw = Math.min(this.tp.measureText(s), 760), half = tw / 2 + 24;
    if (kind === BANNER.WARN) { this.roundRect(c, 427 - half, 14, 427 + half, 56, 8, C.RED); this.tp.setColor(this.a(C.TEXT)); }
    else if (kind === BANNER.AMBER) {
      this.roundRect(c, 427 - half, 14, 427 + half, 56, 8, C.HUD_BAR); this.strokeRound(c, 427 - half, 14, 427 + half, 56, 8, C.AMBER, 2);
      this.tp.setColor(this.a(C.AMBER));
    } else {
      this.roundRect(c, 427 - half, 14, 427 + half, 56, 8, C.HUD_BAR); this.strokeRound(c, 427 - half, 14, 427 + half, 56, 8, C.LINE_STRONG, 1);
      this.tp.setColor(this.a(C.TEXT));
    }
    this.fit(c, s, 427, 42, 760, 1);
  }

  // ------------------------------------------------------------ BOOT, REWIND, LOAD (ScenePainter)
  drawBoot(c) {
    const m = this.m;
    c.drawColor(0xFF000000);
    const p = this.progAlways(this.tScreen, BOOT_MS), ms = p * BOOT_MS;
    const a = c01(ms / 420), s = 0.72 + 0.28 * easeOutBack(a);
    const cx = 427, cy = 178, rad = 58 * s;
    const hex = this.hex;
    hex.reset();
    for (let i = 0; i < 6; i++) {
      const ang = (60 * i - 90 + (1 - a) * 60) * Math.PI / 180;
      const x = cx + rad * Math.cos(ang), y = cy + rad * Math.sin(ang);
      if (i === 0) hex.moveTo(x, y); else hex.lineTo(x, y);
    }
    hex.close();
    this.fill.setColor(withAlpha(C.AMBER, (255 * a) | 0));
    c.drawPath(hex, this.fill);
    const open = easeOut(c01((ms - 180) / 520)), hole = 22 * s * open;
    if (hole > 0.5) {
      for (let i = 0; i < 6; i++) {
        const a0 = (60 * i - 90) * Math.PI / 180, a1 = (60 * i - 90 + 78) * Math.PI / 180;
        this.line(c, cx + rad * Math.cos(a0), cy + rad * Math.sin(a0), cx + hole * Math.cos(a1), cy + hole * Math.sin(a1), 0xFF8A5F14, 2);
      }
      this.fill.setColor(0xFF000000);
      c.drawCircle(cx, cy, hole, this.fill);
    }
    const word = 'M\u00b7FILM', track = 8;
    this.textCond(76, C.TEXT);
    const tw = this.tp.measureText(word) + track * (word.length - 1);
    let x = 427 - tw / 2;
    for (let i = 0; i < word.length; i++) {
      const e = easeOut(c01((ms - 320 - i * 70) / 280));
      const ch = word[i], cw = this.tp.measureText(ch);
      if (e > 0) {
        this.tp.setColor(withAlpha(i === 1 ? C.AMBER : C.TEXT, (255 * e) | 0));
        c.drawText(ch, x, 318 + (1 - e) * 16, this.tp);
      }
      x += cw + track;
    }
    const lw = easeOut(c01((ms - 820) / 380)) * 132;
    if (lw > 0) this.rectFill(c, 427 - lw, 342, 427 + lw, 344, C.AMBER);
    const e2 = c01((ms - 960) / 320);
    if (e2 > 0) { this.gAlpha = (255 * e2) | 0; this.text(16, C.TEXT2, true); this.tracked(c, '35 MM FILM SYSTEM', 427, 376, 5, 1); this.gAlpha = 255; }
    const e3 = c01((ms - 1150) / 320);
    if (e3 > 0) { this.gAlpha = (255 * e3) | 0; this.text(14, C.TEXT3, false); this.tracked(c, m.dBootLine, 427, 404, 2.5, 1); this.gAlpha = 255; }
  }

  rewindWind() {
    const p = this.progAlways(this.tRewind, REWIND_MS);
    const t = c01((p - 0.08) / 0.80);
    return 1 - t * t * (3 - 2 * t);
  }

  drawRewind(c) {
    const m = this.m;
    const p = this.progAlways(this.tRewind, REWIND_MS), wind = this.rewindWind();
    this.text(16, C.AMBER, true); this.tracked(c, 'REWINDING', 420, 104, 4, 0);
    this.textCond(42, C.TEXT); this.fit(c, m.dRollName, 420, 148, 406, 0);
    this.text(20, C.TEXT2, false); c.drawText(m.dRollLabel, 420, 178, this.tp);
    const canX = 474, floor = 376, u = 86;
    const x0 = canX + u * 0.60, x1 = x0 + (826 - x0) * (0.05 + 0.95 * wind);
    const top = floor - u * 1.52, bot = floor - u * 0.26;
    c.save();
    c.clipRect(x0 - 2, top - 2, x1, bot + 2);
    this.rectFill(c, x0 - 2, top, 830, bot, 0xFF33200F);
    const run = p * 1700, phase = run % 22;
    for (let hx = x0 - phase; hx < x1 + 22; hx += 22) {
      this.rectFill(c, hx, top + 5, hx + 11, top + 13, this.cBg);
      this.rectFill(c, hx, bot - 13, hx + 11, bot - 5, this.cBg);
    }
    const fphase = run % 110;
    for (let fx = x0 - fphase; fx < x1 + 110; fx += 110) this.rectFill(c, fx, top + 19, fx + 102, bot - 19, 0xFF553318);
    c.restore();
    if (!this.drawSprite(c, canX, floor, u, m.dRollFilm, 0, false)) this.drawCanister(c, canX, floor, u, m.dRollFilm, false, 0);
    this.text(18, C.TEXT3, false);
    c.drawText(p < 0.9 ? 'Winding the film back into its cartridge' : 'Rewound', 420, 416, this.tp);
  }

  drawLoad(c) {
    const m = this.m;
    const p = this.progAlways(this.tLoad, LOAD_MS), ms = p * LOAD_MS;
    this.rectFill(c, 0, 47, 854, 480, this.cBg);
    this.text(16, C.AMBER, true); this.tracked(c, 'LOADING', 427, 92, 4, 1);
    this.textCond(42, C.TEXT); this.fit(c, m.dLoadName, 427, 136, 760, 1);
    this.text(18, C.TEXT2, false); this.centered(c, m.dLoadSub, 427, 164);
    const floor = 392, u = 86, canX = 214, top = floor - u * 1.52, bot = floor - u * 0.26;
    this.roundRect(c, 132, 190, 722, 410, 16, C.PANEL);
    this.strokeRound(c, 132, 190, 722, 410, 16, C.LINE, 1.5);
    this.roundRect(c, 322, top + 12, 532, bot - 12, 3, 0xFF050505);
    this.strokeRound(c, 322, top + 12, 532, bot - 12, 3, C.LINE_STRONG, 1);
    const spoolX = 640, spoolY = (top + bot) / 2;
    this.fill.setColor(C.SPOOL); c.drawCircle(spoolX, spoolY, 46, this.fill);
    this.fill.setColor(C.PANEL); c.drawCircle(spoolX, spoolY, 14, this.fill);
    const drop = easeOut(c01(ms / 380));
    const pull = c01((ms - 380) / 620), pe = pull * pull * (3 - 2 * pull);
    const wind = c01((ms - 1000) / 600);
    const x0 = canX + u * 0.60, x1 = x0 + (spoolX - 34 - x0) * pe;
    if (pe > 0) {
      c.save();
      c.clipRect(x0 - 2, top - 2, x1, bot + 2);
      this.rectFill(c, x0 - 2, top, 730, bot, 0xFF33200F);
      const run = (pe + wind) * 330, phase = run % 22;
      for (let hx = x0 + phase - 22; hx < x1 + 22; hx += 22) {
        this.rectFill(c, hx, top + 5, hx + 11, top + 13, this.cBg);
        this.rectFill(c, hx, bot - 13, hx + 11, bot - 5, this.cBg);
      }
      c.restore();
    }
    const ang = (-40 + wind * 400) * Math.PI / 180;
    this.line(c, spoolX - 14 * Math.cos(ang), spoolY - 14 * Math.sin(ang), spoolX + 44 * Math.cos(ang), spoolY + 44 * Math.sin(ang),
      wind > 0 ? 0xFF553318 : C.LINE_STRONG, 4);
    const cy = floor - (1 - drop) * 150;
    this.gAlpha = (255 * Math.min(1, drop * 1.6)) | 0;
    if (!this.drawSprite(c, canX, cy, u, m.loadFilm, 0, false)) this.drawCanister(c, canX, cy, u, m.loadFilm, false, 0);
    this.gAlpha = 255;
    const ready = ms >= 1450;
    this.roundRect(c, 750, 262, 822, 338, 10, C.PANEL);
    this.strokeRound(c, 750, 262, 822, 338, 10, ready ? C.AMBER : C.LINE, 1.5);
    this.textCond(48, ready ? C.TEXT : C.RED); this.centered(c, ready ? '1' : 'S', 786, 318);
    this.text(13, C.TEXT3, true); this.tracked(c, 'FRAME', 786, 358, 2.5, 1);
    this.text(18, C.TEXT3, false);
    this.centered(c, ms < 380 ? 'Cartridge in' : ms < 1000 ? 'Drawing the leader across' : ready ? 'Ready for frame 1' : 'Winding on to the first frame', 427, 446);
  }

  // ------------------------------------------------------------ DARKROOM (ScenePainter)
  drawDark(c) {
    const m = this.m;
    const n = m.darkRolls ? m.darkRolls.length : 0;
    c.drawColor(this.cBg);
    this.drawTopBar(c, 'DARKROOM');
    this.text(32, C.TEXT, true); c.drawText('Darkroom', 24, 92, this.tp);
    this.text(18, C.TEXT3, false); this.fit(c, m.dDarkSub, 24, 122, 800, 0);
    this.line(c, 0, 434, 854, 434, C.LINE, 1);
    let x = 24;
    x = this.hint(c, UP + DOWN, 'Roll', x);
    x = this.hint(c, 'ENTER', 'Develop', x);
    x = this.hint(c, 'PLAY', 'Prints', x);
    x = this.hint(c, 'MOVIE', 'Develop again', x);
    this.hint(c, 'TRASH', 'Back', x);
    if (n === 0) {
      this.text(24, C.TEXT2, true);
      this.centered(c, m.darkRolls == null ? 'Reading the rolls...' : 'No finished rolls yet', 427, 252);
      if (m.darkRolls != null) { this.text(18, C.TEXT3, false); this.centered(c, 'Shoot a roll and rewind it, then develop it here.', 427, 284); }
      return;
    }
    const cur = Math.max(0, Math.min(m.darkCursor, n - 1));
    const top = Math.max(0, Math.min(m.darkTop, Math.max(0, n - DARK_ROWS)));
    for (let i = 0; i < DARK_ROWS && top + i < n; i++) {
      const d = m.darkRolls[top + i], y = 140 + i * 72, sel = top + i === cur;
      this.roundRect(c, 24, y, 830, y + 64, 12, sel ? C.PANEL_HI : C.PANEL);
      if (sel) this.rectFill(c, 24, y + 10, 28, y + 54, C.AMBER);
      if (!this.drawSprite(c, 62, y + 61, 28, d.film, 0, false)) this.drawCanister(c, 62, y + 61, 28, d.film, false, 0);
      this.text(15, C.AMBER, true); this.tracked(c, d.label, 98, y + 24, 2.5, 0);
      this.textCond(28, C.TEXT); this.fit(c, d.name, 98, y + 52, 240, 0);
      this.text(18, C.TEXT2, false); this.fit(c, d.meta, 352, y + 39, 280, 0);
      this.text(16, d.statusKind === 0 ? C.AMBER : d.statusKind === 3 ? C.RED : C.TEXT2, true);
      this.tracked(c, d.status, 808, y + 38, 1.5, 2);
    }
    if (top > 0) this.triangle(c, 842, 150, 10, UP, C.TEXT3);
    if (top + DARK_ROWS < n) this.triangle(c, 842, 418, 10, DOWN, C.TEXT3);
  }

  hint(c, key, label, x) {
    x = this.drawKeycap(c, key, x, 463) + 8;
    this.text(18, C.TEXT2, false);
    c.drawText(label, x, 463, this.tp);
    return x + this.tp.measureText(label) + 22;
  }

  drawDevelop(c) {
    const m = this.m;
    c.drawColor(C_SAFE_BG);
    c.drawRect(127, 0, 727, 434, this.safelight);
    this.roundRect(c, 245, 66, 609, 314, 8, C_SAFE_TRAY);
    this.strokeRound(c, 245, 66, 609, 314, 8, C_SAFE_LINE, 1.5);
    this.line(c, 0, 434, 854, 434, C_SAFE_LINE, 1);
    if (m.devRest !== 0 && !m.devDone) {
      c.drawColor(0xFF000000);
      this.text(18, 0xFF551408, true); this.centered(c, m.dDevFrame, 427, 236);
      this.roundRect(c, 327, 252, 527, 256, 2, 0xFF220804);
      const fr = c01(m.devPermille / 1000);
      if (fr > 0) this.roundRect(c, 327, 252, 327 + 200 * fr, 256, 2, 0xFF551408);
      this.text(15, 0xFF3A0C06, false); this.centered(c, 'ENTER: screen off  \u00b7  any other key: screen on', 427, 292);
      return;
    }
    this.text(15, C_SAFE_RED, true); this.tracked(c, m.dDevTitle, 427, 46, 4, 1);
    const b = m.devPreview;
    if (b) {
      // the picture in the tray: 340 x 227 at most, red under the safelight until the roll is done
      const s = Math.min(340 / b.width, 227 / b.height), w = b.width * s, h = b.height * s;
      this.spDst.set(427 - w / 2, 190 - h / 2, 427 + w / 2, 190 + h / 2);
      this.spPaint.setAlpha(Math.max(0, Math.min(255, m.devAlpha)));
      c.drawImage(b, this.spDst, this.spPaint);
    } else {
      this.text(18, 0xFF7A2A20, false); this.centered(c, m.devDone ? '' : 'The picture comes up here', 427, 196);
    }
    this.text(13, C_SAFE_RED, true); this.tracked(c, 'WANT IT FASTER?', 628, 92, 2, 0);
    this.text(16, C.TEXT2, false);
    c.drawText('Darkrooms on your computer', 628, 118, this.tp);
    c.drawText('develops a whole roll in', 628, 140, this.tp);
    c.drawText('seconds, from this card.', 628, 162, this.tp);
    this.text(15, C.TEXT, true);
    c.drawText('github.com/HNGSeries/', 628, 192, this.tp);
    c.drawText('Darkrooms-app', 628, 212, this.tp);
    this.textCond(44, C.TEXT); this.centered(c, m.dDevFrame, 427, 366);
    this.text(18, m.devError ? C_SAFE_RED : C.TEXT2, m.devError); this.fit(c, m.dDevStage, 427, 394, 800, 1);
    this.roundRect(c, 227, 408, 627, 416, 4, 0xFF3A0C08);
    const f = c01(m.devPermille / 1000);
    if (f > 0) this.roundRect(c, 227, 408, 227 + 400 * f, 416, 4, C_SAFE_RED);
    let x = 24;
    if (m.devDone) { x = this.hint(c, 'ENTER', 'See the prints', x); this.hint(c, 'TRASH', 'Back', x); }
    else { x = this.hint(c, 'TRASH', m.devStopping ? 'Stopping after this frame' : 'Stop after this frame', x); this.hint(c, 'ENTER', 'Dim the screen (saves battery)', x); }
  }

  drawPrints(c) {
    const m = this.m;
    c.drawColor(0xFF000000);
    const pr = m.print;
    if (pr && pr.img) {
      // the print fills the screen's height (it is 3:2, the screen 16:9); zoomed, a part of it fills the screen
      const img = pr.img, iw = img.naturalWidth || img.width, ih = img.naturalHeight || img.height;
      const s = Math.min(W / iw, H / ih) * pr.zoom;
      const dw = iw * s, dh = ih * s;
      let l = 427 - dw / 2, t = 240 - dh / 2;
      if (pr.zoom > 1) {
        l = Math.min(0, Math.max(W - dw, 427 - pr.cx * dw));
        t = Math.min(0, Math.max(H - dh, 240 - pr.cy * dh));
        if (dw < W) l = 427 - dw / 2;
      }
      this.spDst.set(l, t, l + dw, t + dh);
      this.spPaint.setAlpha(255);
      c.drawImage(img, this.spDst, this.spPaint);
      if (m.printBusy) {
        this.rectFill(c, 327, 16, 527, 48, C.HUD_BAR);
        this.text(18, C.AMBER, true); this.centered(c, 'Loading...', 427, 38);
      }
    } else {
      this.text(22, C.TEXT2, true); this.centered(c, m.dPrintMsg, 427, 236);
    }
    if (!m.printInfo) return;
    this.rectFill(c, 0, 440, 854, 480, C.HUD_BAR);
    this.text(18, C.AMBER, true); c.drawText(m.dPrintLeft, 24, 467, this.tp);
    const x = 24 + this.tp.measureText(m.dPrintLeft) + 18;
    this.text(18, C.TEXT2, false); this.fit(c, m.dPrintMid, x, 467, 420, 0);
    const rx = 830;
    this.text(18, C.TEXT, true);
    const rw = this.tp.measureText(m.dPrintRight);
    c.drawText(m.dPrintRight, rx - rw, 467, this.tp);
    this.triangle(c, rx - rw - 16, 461, 10, RIGHT, C.TEXT3);
    this.triangle(c, rx - rw - 30, 461, 10, LEFT, C.TEXT3);
  }

  drawSupport(c) {
    const m = this.m;
    c.drawColor(this.cBg);
    this.drawTopBar(c, 'ABOUT');
    const rows = DONATE.ROWS, n = rows.length, Q = 8;
    const size = n * Q, quiet = 4 * Q;
    const l = 40, t = Math.round((434 + 46 - size - 2 * quiet) / 2);
    const g = c.ctx;
    g.fillStyle = '#fff';
    g.fillRect(l, t, size + 2 * quiet, size + 2 * quiet);
    g.fillStyle = '#000';
    for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) if (rows[y][x] === '1') g.fillRect(l + quiet + x * Q, t + quiet + y * Q, Q + 0.3, Q + 0.3);
    const tx = l + size + 2 * quiet + 36, maxW = 830 - tx;
    this.text(15, C.AMBER, true); this.tracked(c, 'SUPPORT M-FILM', tx, 94, 2.5, 0);
    this.textCond(36, C.TEXT); this.fit(c, DONATE.LABEL, tx, 134, maxW, 0);
    this.text(18, C.TEXT2, false);
    this.fit(c, 'M-Film is free and open source. If it gave', tx, 168, maxW, 0);
    this.fit(c, 'you pictures you like, scan the code with', tx, 192, maxW, 0);
    this.fit(c, 'your phone. Every coffee keeps it going.', tx, 216, maxW, 0);
    this.text(15, C.TEXT3, false); this.fit(c, DONATE.URL.replace('https://', ''), tx, 244, maxW, 0);
    this.line(c, tx, 264, 830, 264, C.LINE, 1);
    this.text(15, C.AMBER, true); this.tracked(c, 'FOLLOW M-FILM', tx, 292, 2.5, 0);
    let y = 322;
    for (const [name, handle] of DONATE.FOLLOW) {
      this.text(19, C.TEXT2, false); c.drawText(name, tx, y, this.tp);
      this.text(19, C.TEXT, true); this.fit(c, handle, tx + 118, y, maxW - 118, 0);
      y += 27;
    }
    this.text(18, C.AMBER, true); c.drawText('Thank you!', tx, 416, this.tp);
    this.text(15, C.TEXT3, false); this.fit(c, 'M-Film ' + m.versionText, 830, 416, 200, 2);
    this.line(c, 0, 434, 854, 434, C.LINE, 1);
    this.hint(c, 'TRASH', 'Back', 24);
  }

  /** Not the app's: the camera's own screen after Exit M-Film, in the browser. */
  drawOff(c) {
    c.drawColor(0xFF000000);
    this.text(16, C.TEXT3, true); this.tracked(c, 'SONY CAMERA', 427, 214, 4, 1);
    this.text(20, C.TEXT2, false); this.centered(c, 'M-Film is closed. Any button opens it again.', 427, 250);
  }

  // ------------------------------------------------------------ shared chrome
  drawTopBar(c, page) {
    const m = this.m;
    this.line(c, 0, 46, W, 46, C.LINE, 1);
    this.fill.setColor(C.AMBER); c.drawPath(this.hexPath, this.fill);
    this.fill.setColor(this.cBg); c.drawCircle(33, 23, 3.5, this.fill);
    this.text(18, C.TEXT, true); c.drawText('M\u00b7FILM', 50, 29, this.tp);
    let x = 50 + this.tp.measureText('M\u00b7FILM') + 10;
    this.tp.setColor(C.LINE_STRONG); c.drawText('|', x, 29, this.tp);
    x += this.tp.measureText('|') + 10;
    this.text(18, C.TEXT3, false); c.drawText(page, x, 29, this.tp);
    let rx = 830;
    this.drawBattery(c, rx - 24, 17, C.TEXT2);
    rx -= 32;
    this.text(18, C.TEXT2, false);
    const bw = this.tp.measureText(m.dBatt);
    c.drawText(m.dBatt, rx - bw, 29, this.tp);
    rx -= bw + 18;
    const cw = this.tp.measureText(m.dCard);
    c.drawText(m.dCard, rx - cw, 29, this.tp);
    rx -= cw + 18;
    if (m.dPill != null) {
      this.text(16, C.TEXT, true);
      const pw = this.tp.measureText(m.dPill) + 44;
      this.roundRect(c, rx - pw, 9, rx, 37, 14, C.ROLL_PILL);
      this.fill.setColor(m.dPillRed ? C.RED : C.AMBER);
      c.drawCircle(rx - pw + 16, 23, 4, this.fill);
      c.drawText(m.dPill, rx - pw + 28, 29, this.tp);
    }
  }

  drawBattery(c, x, y, color) {
    this.stroke.setColor(color); this.stroke.setStrokeWidth(1.5);
    this.rect.set(x, y, x + 22, y + 12);
    c.drawRoundRect(this.rect, 2, 2, this.stroke);
    this.rectFill(c, x + 22, y + 3, x + 24, y + 9, color);
    const pct = this.m.batteryPct;
    if (pct >= 0) this.rectFill(c, x + 2, y + 2, x + 2 + 18 * Math.min(100, pct) / 100, y + 10, pct <= 15 ? C.RED : color);
  }

  drawHints(c, hs) {
    this.line(c, 0, 434, W, 434, C.LINE, 1);
    let total = 0;
    for (let i = 0; i < hs.keys.length; i++) {
      this.text(16, C.TEXT, true); total += this.keyWidth(hs.keys[i]) + 16 + 8;
      this.text(18, C.TEXT2, false); total += this.tp.measureText(hs.labels[i]);
    }
    total += 22 * (hs.keys.length - 1);
    const f = total > 806 ? 806 / total : 1;
    c.save();
    if (f < 1) c.scale(f, f, 24, 463);
    let x = 24;
    for (let i = 0; i < hs.keys.length; i++) {
      x = this.drawKeycap(c, hs.keys[i], x, 463) + 8;
      this.text(18, C.TEXT2, false);
      c.drawText(hs.labels[i], x, 463, this.tp);
      x += this.tp.measureText(hs.labels[i]) + 22;
    }
    c.restore();
  }

  drawKeycap(c, key, x, y) {
    this.text(16, C.TEXT, true);
    const kw = this.keyWidth(key);
    this.strokeRound(c, x, y - 20, x + kw + 16, y + 8, 6, C.KEYCAP, 1.5);
    let tx = x + 8;
    for (const ch of key) {
      if (isArrow(ch)) { this.triangle(c, tx + 5, y - 6, 9, ch, C.TEXT); tx += 12; }
      else { this.tp.setColor(C.TEXT); c.drawText(ch, tx, y, this.tp); tx += this.tp.measureText(ch); }
    }
    return x + kw + 16;
  }
  keyWidth(key) {
    let w = 0;
    for (const ch of key) w += isArrow(ch) ? 12 : this.tp.measureText(ch);
    return w;
  }
  triangle(c, cx, cy, size, dir, color) {
    const h = size / 2, p = this.path;
    p.reset();
    if (dir === UP) { p.moveTo(cx - h, cy + h * 0.8); p.lineTo(cx + h, cy + h * 0.8); p.lineTo(cx, cy - h * 0.8); }
    else if (dir === DOWN) { p.moveTo(cx - h, cy - h * 0.8); p.lineTo(cx + h, cy - h * 0.8); p.lineTo(cx, cy + h * 0.8); }
    else if (dir === LEFT) { p.moveTo(cx + h * 0.8, cy - h); p.lineTo(cx + h * 0.8, cy + h); p.lineTo(cx - h * 0.8, cy); }
    else { p.moveTo(cx - h * 0.8, cy - h); p.lineTo(cx - h * 0.8, cy + h); p.lineTo(cx + h * 0.8, cy); }
    p.close();
    this.fill.setColor(color);
    c.drawPath(p, this.fill);
  }

  // ------------------------------------------------------------ primitives
  text(size, color, bold) { this.tp.setTextSize(size); this.tp.setColor(this.a(color)); this.tp.setTypeface(bold ? FONT.bold : FONT.regular); }
  textCond(size, color) { this.tp.setTextSize(size); this.tp.setColor(this.a(color)); this.tp.setTypeface(FONT.cond); }
  tracked(c, s, x, y, track, align) {
    if (!s) return;
    const tw = this.tp.measureText(s) + track * (s.length - 1);
    let px = align === 1 ? x - tw / 2 : align === 2 ? x - tw : x;
    for (const ch of s) { c.drawText(ch, px, y, this.tp); px += this.tp.measureText(ch) + track; }
  }
  a(color) { return this.gAlpha >= 255 ? color : withAlpha(color, this.gAlpha); }
  centered(c, s, cx, y) { if (s != null) c.drawText(s, cx - this.tp.measureText(s) / 2, y, this.tp); }
  fit(c, s, x, y, maxW, align) {
    if (!s) return;
    const size = this.tp.getTextSize();
    let tw = this.tp.measureText(s);
    if (tw > maxW && tw > 0) { this.tp.setTextSize(Math.max(1, Math.floor(size * maxW / tw))); tw = this.tp.measureText(s); }
    c.drawText(s, align === 1 ? x - tw / 2 : align === 2 ? x - tw : x, y, this.tp);
    this.tp.setTextSize(size);
  }
  rectFill(c, l, t, r, b, color) { this.fill.setColor(this.a(color)); c.drawRect(l, t, r, b, this.fill); }
  roundRect(c, l, t, r, b, rad, color) { this.fill.setColor(this.a(color)); this.rect.set(l, t, r, b); c.drawRoundRect(this.rect, rad, rad, this.fill); }
  strokeRound(c, l, t, r, b, rad, color, width) {
    this.stroke.setColor(this.a(color)); this.stroke.setStrokeWidth(width); this.rect.set(l, t, r, b); c.drawRoundRect(this.rect, rad, rad, this.stroke);
  }
  line(c, x1, y1, x2, y2, color, width) { this.stroke.setColor(this.a(color)); this.stroke.setStrokeWidth(width); c.drawLine(x1, y1, x2, y2, this.stroke); }
}

function hints(...pairs) {
  const keys = [], labels = [];
  for (let i = 0; i < pairs.length; i += 2) { keys.push(pairs[i]); labels.push(pairs[i + 1]); }
  return { keys, labels };
}
function wrapDir(d, n) {
  if (n > 1) { if (d > n / 2) d -= n; else if (d < -n / 2) d += n; }
  return d >= 0 ? 1 : -1;
}
const isArrow = (ch) => ch === UP || ch === DOWN || ch === LEFT || ch === RIGHT;
