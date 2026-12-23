// The Canon EOS guide's strings (install.html, #eos-guide), in English and Thai, by key: each element with
// data-i18n="<key>" gets its text. The language is the site's own (app.js: <html data-lang>, its TH/EN button
// and the 'mf-lang' setting); onLang says when it changes.

const STR = { en: {}, th: {} };

export const currentLang = () => (document.documentElement.dataset.lang === 'th' ? 'th' : 'en');

// strings from each module of the guide (install.js, easyinstall.js)
export function addStrings(o) { for (const l in o) Object.assign(STR[l], o[l]); }

export function T(id, ...args) {
  const v = STR[currentLang()][id] ?? STR.en[id] ?? id;
  return typeof v === 'function' ? v(...args) : v;
}

export function applyLang(root = document) {
  const l = currentLang();
  for (const el of root.querySelectorAll('[data-i18n]')) {
    const v = STR[l][el.dataset.i18n];
    if (typeof v === 'string') el.innerHTML = v;
  }
}

// after app.js has switched the language: the guide's strings first, then what else the caller redraws
export function onLang(fn) {
  let was = currentLang();
  new MutationObserver(() => {
    if (currentLang() === was) return;
    was = currentLang();
    applyLang();
    fn();
  }).observe(document.documentElement, { attributes: true, attributeFilter: ['data-lang'] });
}

// every key the guide has, for ml-dev/filmos/web/i18ntest.mjs
export const keys = () => ({ en: Object.keys(STR.en), th: Object.keys(STR.th) });
