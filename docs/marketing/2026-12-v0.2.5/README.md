# v0.2.5 promo carousel

Draft social carousel for the v0.2.5 release. Not posted yet: posting needs คุณเฮง's approval.

- `slides/` the five 1080×1350 PNGs, in posting order
- `post.html` the source; each slide is `post.html#s1` to `#s5`
- `img/` camera backs (from `site/img/backs`), front cutouts of the 70D, M2 and 1200D (`cam-*.png`), the M-Film logo and app screenshots
- `img/film-*.jpg` the four photos on slide 2, one film each, developed by M-Film's own darkroom code (`devtest`, Large) from CC0 RAWs on [raw.pixls.us](https://raw.pixls.us):
  - `film-velvia50.jpg` Velvia 50, EOS 550D `IMG_4047.CR2`
  - `film-portra400.jpg` Portra 400, EOS 5D Mark II `08.canon.raw.cr2`
  - `film-ektar100.jpg` Ektar 100, EOS 650D `IMG_3517.CR2`
  - `film-superia400.jpg` Superia 400, EOS 50D `IMG_9516.CR2`
- `img/can-*.png` the four film canisters on slide 2, AI-generated in Google Flow (Nano Banana 3) as transparent PNGs. Labels show only the film name and ISO, with no maker logos
- `tools/devfour.py` develops chosen RAWs with chosen films the way `ml-dev/films/pictures.py` does (needs `devtest` built, in WSL or Linux)
- `photos/` the user's own photos (water lily, wild flower), developed from the original CR2s at 2400 px, kept for later posts (the CR2s stay out of git)
- `post-draft.md` captions for Instagram, Threads and X, plus what we chose not to claim

## Render again

`post.html` needs Barlow and Barlow Condensed (Google Fonts, OFL) in a `fonts/` folder next to it:
`Barlow-Medium.ttf`, `Barlow-SemiBold.ttf`, `Barlow-Bold.ttf`, `BarlowCondensed-Bold.ttf`.

```powershell
$d = "<this folder>"
foreach ($s in 1..5) {
  & "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe" --headless=new --disable-gpu --hide-scrollbars `
    --allow-file-access-from-files --virtual-time-budget=3000 --window-size=1080,1350 `
    --screenshot="$d\slides\mfilm-0.2.5-$s.png" "file:///$($d -replace '\\','/')/post.html#s$s"
}
```

Supported camera list on slide 4 follows `ml-dev/cameras.txt` at v0.2.5.
