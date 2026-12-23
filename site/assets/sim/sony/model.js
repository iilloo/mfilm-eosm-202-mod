// M-Film Sony's rules that the screens read: Settings, the exposure model, favorites and rolls.
// Ported from HNGSeries/mfilm-sony-film-simulation 0.1.3 Beta (app/Settings.java, roll/ExposureModel.java,
// roll/Favorites.java, roll/RollLog.java, roll/RollStore.java). Same names, same values.

import { FILMS } from './films.js';

export const GROUP_NAMES = ['FAVORITES', 'COLOUR', 'SLIDE', 'B&W', 'CINE'];
export const byKey = (k) => FILMS.find((f) => f.key === k) || null;
export const forGroup = (g) => FILMS.filter((f) => g === -1 || f.group === g);

// ---------------------------------------------------------------- Settings
export const Settings = {
  HUD: 0, FOCUS: 1, BATTERY: 2, MODE: 3, ISO_LOCK: 4, FILM_MODE: 5, SOUND: 6, PRINT_SIZE: 7, STAMP: 8,
  GRAIN: 9, START: 10, BOOT: 11, MOTION: 12, SCREEN: 13, STORAGE: 14, MEMORY: 15, ABOUT: 16, SUPPORT: 17, ROWS: 18,
  HUD_CLASSIC: 0, HUD_MINIMAL: 1, HUD_RANGEFINDER: 2, HUD_CLEAN: 3, HUD_OFF: 4,
  LABELS: ['Viewfinder', 'Focusing screen', 'Battery in viewfinder', 'Shooting mode', 'Film ISO', 'Film mode',
    'Sounds', 'Print size', 'Date stamp', 'Grain', 'Start screen', 'Boot animation', 'Motion',
    'Screen colour', 'Storage quality', 'Memory & card', 'About', 'Support M-Film'],
  NAMES: ['hud', 'focus', 'batt', null, 'isoLock', 'filmMode', 'sound', 'printSize', 'stamp', 'grain', 'start',
    'boot', 'motion', 'screen', null, null, null, null],
  DEFAULTS: [0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0],
  CHOICES: [
    ['Classic', 'Minimal', 'Rangefinder', 'Clean', 'Off'], ['Off', 'Split image', 'Grid', 'Crosshair'], ['Off', 'On'], null,
    ['Adjustable', 'Locked'], ['Basic', 'Realistic'], ['Off', 'On'], ['Small', 'Medium'], ['Off', 'On'], ['Off', 'On'],
    ['Camera', 'Home'], ['Off', 'On'], ['Off', 'On'], ['12-bit', '16-bit', '24-bit'], null, null, null, null,
  ],
  HELP: [
    ['What the viewfinder shows while', 'shooting. UP (DISP) also steps it.'],
    ['A split-image circle, a grid or a', 'crosshair. Decoration only.'],
    ['Battery level beside the frame', 'counter while shooting.'],
    ['P, A, S or M. The MOVIE button', 'steps it while shooting.'],
    ['A new roll sets the film\'s own ISO.', 'Locked: it then cannot be changed.'],
    ['Basic: a finished roll just closes.', 'Realistic: watch it rewind first.'],
    ['Rewinding a roll can be heard.', 'Off is silent.'],
    ['Small 1364 x 908, Medium 2728 x 1816.', 'A Medium print takes twice as long.'],
    ['The day it was shot in the corner of', 'each print. MOVIE redevelops a roll.'],
    ['Film grain on the darkroom\'s prints,', 'as strong as the stock\'s own.'],
    ['Camera: straight to the viewfinder', 'when a roll is loaded. Home: the menu.'],
    ['The M-Film mark when the app', 'starts. Any key skips it.'],
    ['Sliding and fading between screens.', 'Off is quicker on a slow camera.'],
    ['How gradients are dithered. Pick the', 'one that shows no rings on your LCD.'],
    ['Set by the camera. M-Film needs', 'RAW or RAW+JPEG to develop a roll.'],
    ['Java heap in use and free space', 'on the memory card.'],
    ['M-Film for Sony cameras, free and', 'open source. ENTER: coffee, socials.'],
    ['ENTER: a code to scan for a coffee,', 'and where to follow M-Film.'],
  ],
  isInfo: (row) => row >= Settings.STORAGE,
  get(st, row) {
    const name = Settings.NAMES[row];
    if (!st || !name) return Settings.DEFAULTS[row];
    const v = st.prefs[name];
    const n = Settings.CHOICES[row].length;
    return v === undefined || v < 0 || v >= n ? Settings.DEFAULTS[row] : v;
  },
  set(st, row, value) {
    if (!st || !Settings.NAMES[row]) return;
    const n = Settings.CHOICES[row].length;
    st.prefs[Settings.NAMES[row]] = ((value % n) + n) % n;
  },
  step(st, row, dir) { Settings.set(st, row, Settings.get(st, row) + dir); },
  valueName: (st, row) => Settings.CHOICES[row][Settings.get(st, row)],
  on: (st, row) => Settings.get(st, row) !== 0,
};

// ---------------------------------------------------------------- ExposureModel
const SLOTS = [[true, true, true, false], [false, true, true, true], [true, false, true, true], [false, false, true, true]];
export const Exp = {
  MODE_UNKNOWN: -1, MODE_M: 0, MODE_A: 1, MODE_S: 2, MODE_P: 3,
  SLOT_NONE: -1, SLOT_SS: 0, SLOT_F: 1, SLOT_ISO: 2, SLOT_EV: 3, SLOT_COUNT: 4,
  MODE_LETTERS: ['M', 'A', 'S', 'P'],
  MODE_NAMES: ['MANUAL', 'APERTURE', 'SHUTTER', 'PROGRAM'],
  ISO_VALUES: [0, 100, 125, 160, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400, 8000, 10000, 12800, 16000],
  nextMode: (m) => (m < 0 || m > 3 ? 0 : (m + 1) % 4),
  letter: (m) => (m >= 0 && m <= 3 ? Exp.MODE_LETTERS[m] : '-'),
  modeToast: (m) => (m < 0 || m > 3 ? 'MODE: --' : 'MODE: ' + Exp.MODE_LETTERS[m] + ' \u00b7 ' + Exp.MODE_NAMES[m]),
  slotAvailable(mode, slot, apertureKnown) {
    if (mode < 0 || mode > 3 || slot < 0 || slot >= 4) return false;
    if (slot === 1 && !apertureKnown) return false;
    return SLOTS[mode][slot];
  },
  defaultSlot(mode, apertureKnown) {
    return [0, apertureKnown ? 1 : 3, 0, 3][mode] ?? -1;
  },
  moveSlot(mode, current, dir, ak) {
    if (mode < 0 || mode > 3) return -1;
    const step = dir >= 0 ? 1 : -1;
    let s = current >= 0 && current < 4 ? current : (step > 0 ? -1 : 4);
    for (let i = 0; i < 4; i++) { s = (s + step + 4) % 4; if (Exp.slotAvailable(mode, s, ak)) return s; }
    return -1;
  },
  sanitizeSlot: (mode, cur, ak) => (Exp.slotAvailable(mode, cur, ak) ? cur : Exp.defaultSlot(mode, ak)),
  downToggle(mode, cur, ak) {
    if (mode === 0) return cur === 0 && ak ? 1 : 0;
    return mode >= 1 && mode <= 3 ? 3 : -1;
  },
  stepIso(cur, dir) {
    const list = Exp.ISO_VALUES;
    let idx = list.indexOf(cur);
    if (idx < 0) return Exp.nearestIso(cur);
    idx = Math.max(0, Math.min(list.length - 1, idx + (dir >= 0 ? 1 : -1)));
    return list[idx];
  },
  nearestIso(filmIso) {
    let best = -1, bd = Infinity;
    for (const v of Exp.ISO_VALUES) {
      if (v <= 0) continue;
      const d = Math.abs(Math.log(v / Math.max(1, filmIso)));
      if (d < bd - 1e-9) { bd = d; best = v; }
    }
    return best;
  },
  formatIso: (iso) => (iso === 0 ? 'ISO AUTO' : iso < 0 ? 'ISO --' : 'ISO ' + iso),
  formatEv(t) {
    if (t === 0) return '\u00b10.0';
    const a = Math.abs(t), whole = Math.floor(a / 3), rem = a % 3;
    return (t > 0 ? '+' : '-') + whole + '.' + (rem === 0 ? 0 : rem === 1 ? 3 : 7);
  },
  formatShutter(n, d) {
    if (n <= 0 || d <= 0) return '--';
    if (n < d) return '1/' + Math.round(d / n);
    if (n % d === 0) return n / d + '"';
    return (n / d).toFixed(1) + '"';
  },
  formatAperture(fx100) {
    if (fx100 <= 0) return 'f/--';
    const f = fx100 / 100;
    return f >= 10 ? 'f/' + Math.round(f) : 'f/' + f.toFixed(1);
  },
};

// ---------------------------------------------------------------- Favorites
export const Favorites = {
  MAX: 5, ADDED: 1, REMOVED: 0, FULL: -1,
  toggle(keys, key) {
    if (!byKey(key)) return Favorites.FULL;
    const i = keys.indexOf(key);
    if (i >= 0) { keys.splice(i, 1); return Favorites.REMOVED; }
    if (keys.length >= Favorites.MAX) return Favorites.FULL;
    keys.push(key);
    return Favorites.ADDED;
  },
  films: (keys) => keys.map(byKey).filter(Boolean),
};

// ---------------------------------------------------------------- rolls
export const EXPOSURE_CHOICES = [12, 24, 36];
export const pad3 = (n) => String(n).padStart(3, '0');
export const Roll = {
  rollId: (r) => pad3(r.rollNumber),
  shotCount: (r) => r.frames.length,
  isFull: (r) => r.frames.length >= r.exposures,
  remaining: (r) => Math.max(0, r.exposures - r.frames.length),
  fileName: (n) => `ROLL_${pad3(n)}.TXT`,
};
