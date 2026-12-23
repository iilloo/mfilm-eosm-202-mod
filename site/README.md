# mfilm.app

The website for every M-Film camera family (Canon EOS, Canon PowerShot, Sony),
with the camera in it: M-Film's film OS compiled to WebAssembly
(`ml-dev/filmos/web/`), running on a photo or drawing of the camera's back. The
menus, the HUD, the darkroom and the prints are the camera's own code; the
shutter writes a CR2 from what LiveView shows (`sim/tools/mkcr2.c`), and the
darkroom develops it.

Published by `.github/workflows/pages.yml` on a push to `main`
(Settings → Pages → Source: **GitHub Actions**) at https://mfilm.app/
(custom domain set in Settings → Pages; DNS at Cloudflare, A records to GitHub
Pages, "DNS only"; the old hngseries.github.io address redirects there).
`site/CNAME` only records the domain: with an Actions deploy, GitHub reads it
from Settings, not from the file. The workflow builds
the film OS into `site/fos/` and puts the newest release's zips in `site/dl/`
(with `dl/index.json`, `ml-dev/filmos/web/dl.py`); both are built, not kept in git.

## Run it here

```bash
ml-dev/filmos/web/build.sh site/fos
```

```bash
python3 -m http.server -d site 8000
```

then open http://localhost:8000. Building needs clang, lld, `wasi-libc`,
`libclang-rt-18-dev-wasm32` and `binaryen` (Ubuntu packages), and numpy for
the films' colour tables. It fetches the Film-Luts LUTs once
(`ml-dev/films/getluts.py`, about 40 MB); `MFILM_PLAIN=1` builds without them.
Easy Install (install.html, step 5) needs `site/dl/`: `gh release download` the
newest `v*` release's zips into it, then `python3 ml-dev/filmos/web/dl.py site/dl <tag>`.

## Tests

```bash
node ml-dev/filmos/web/pagetest.mjs site      # shoots and develops a roll in the try page
node ml-dev/filmos/web/installtest.mjs site   # the Canon EOS guide and Easy Install
node ml-dev/filmos/web/i18ntest.mjs           # English and Thai, side by side
python3 ml-dev/tools/zipnametest.py           # zip names: releases.js against the build
```

The browser tests need `playwright` (`npx playwright install chromium`), or
`playwright-core` with `MFILM_BROWSER=chrome` (or `msedge`).

## Pages

| Page | What it is |
|---|---|
| `index.html` | Home. Old one-page links (`#darkrooms`, `#download`, `#films` …) are sent to their pages. |
| `try.html` | The camera in the browser (`?cam=eos&model=EOSM.202`). |
| `films.html`, `film.html` | The films, and one film (`?f=<key>`). |
| `cameras.html` | Every camera, by family, with its status. |
| `darkrooms.html` | The Darkrooms app. |
| `faq.html` | Questions, and the download (`#download`). |
| `install.html` | Installing: `?cam=eos` (or the old `?camera=<platform>`) is the Canon EOS guide with Easy Install, `?cam=pshot&step=<n>` the PowerShot CHDK wizard, `?cam=sony` Sony. |

English and Thai: the button in the header sets `<html data-lang>` (saved as `mf-lang`).

## Files

- `assets/js/config.js` (repos, release tags), `data.js` (films and cameras), `app.js` (every page),
  `downloads.js` (the download dialogs), `releases.js` (GitHub releases and the zip for a camera).
- `assets/eos/`: the Canon EOS install guide (`install.js`), writing the zip to an SD card from the
  browser (`easyinstall.js`) and its English and Thai (`i18n.js`).
- `assets/sim/`: the camera. `camera.js` runs `fos/mfilm.wasm` (its screen onto a canvas, the keys
  into it, the shutter); `wasi.js` is the memory card, in memory; `liveview.js` is what the sensor
  sees; `bodies.js` lists the bodies, each a photo of its back in `assets/img/backs/`; `embed.js`
  puts it in a page.
- `assets/img/`: photos (`samples/`, `bkk/`, `compare/`, from `ml-dev/filmos/web/photos/`),
  app screenshots, camera backs. `assets/data/photos.json` lists the developed photos.
