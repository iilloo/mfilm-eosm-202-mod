// Releases from GitHub's API, for the download buttons and the Canon EOS guide (install.html). The same zip
// names as ml-dev/tools/zipname.py (ml-dev/filmos/web/zipnametest.mjs checks they agree), any repository,
// and a pre-release by its tag (the PowerShot alpha). Each list is kept for an hour in sessionStorage.
// window.MF_CONFIG (config.js) is read when it is needed, so parseZip and cameraZip work without a page too.

const C = () => globalThis.MF_CONFIG;
const lists = {};

async function releases(repo) {
  if (lists[repo]) return lists[repo];
  const key = 'mf.releases.' + repo;
  try {
    const kept = JSON.parse(sessionStorage.getItem(key) || 'null');
    if (kept && Date.now() - kept.t < 3600e3) return (lists[repo] = kept.list);
  } catch {}
  const r = await fetch(`${C().github.api}/repos/${repo}/releases?per_page=30`, { headers: { accept: 'application/vnd.github+json' } });
  if (!r.ok) throw new Error('GitHub ' + r.status);
  const list = (lists[repo] = (await r.json()).filter((x) => !x.draft).map(slim));
  try { sessionStorage.setItem(key, JSON.stringify({ t: Date.now(), list })); } catch {}
  return list;
}
const slim = (x) => ({
  tag: x.tag_name, at: x.published_at, pre: !!x.prerelease, url: x.html_url,
  assets: x.assets.map((a) => ({ name: a.name, size: a.size, url: a.browser_download_url })),
});

// the newest public (not pre-) release in a repository whose tag passes the test, or null
export async function latestRelease(repo, test) {
  try {
    const all = (await releases(repo)).filter((x) => !x.pre && test.test(x.tag));
    all.sort((a, b) => (a.at < b.at ? 1 : -1));
    return all[0] || null;
  } catch (e) {
    console.warn('releases:', e);
    return null;
  }
}

// one release by its tag (pre-releases too), or null
export async function releaseByTag(repo, tag) {
  try {
    return (await releases(repo)).find((x) => x.tag === tag) || null;
  } catch (e) {
    console.warn('releases:', e);
    return null;
  }
}

// a file in a release that is known by name, without asking GitHub
export const assetUrl = (repo, tag, name) => `${C().github.web}/${repo}/releases/download/${tag}/${name}`;
export const releasePage = (repo, tag) => `${C().github.web}/${repo}/releases/${tag ? 'tag/' + tag : 'latest'}`;

// A release zip's name, new or old, as ml-dev/tools/zipname.py reads it:
//   mfilm-<model>-<fw>-<version>[-<variant>][_BETA].zip   from 0.2.5   mfilm-eosm2-103-0.2.7_BETA.zip
//   mfilm-<version>-tables.zip                                         mfilm-0.2.7-tables.zip
//   M-Film-<version>-camera-<platform>[-<variant>].zip     0.2.4        M-Film-0.2.4-camera-EOSM.202.zip
//   M-Film-camera-<platform>.zip                           before       M-Film-camera-EOSM.202.zip
//   M-Film-<version>-tables.zip, M-Film-tables.zip
// -> { kind: 'camera' | 'tables', platform, version, variant, beta }, or null
const NEW_CAMERA = /^mfilm-([a-z0-9]+)-([0-9]+)-([0-9][0-9a-z.]*)(?:-([a-z]+))?(_BETA)?\.zip$/;
const NEW_TABLES = /^mfilm-([0-9][0-9a-z.]*)-tables\.zip$/;
const OLD_CAMERA = /^M-Film-(?:([0-9][\w.]*)-)?camera-([A-Z0-9]+\.[0-9]+)(?:-([a-z]+))?\.zip$/;
const OLD_TABLES = /^M-Film-(?:([0-9][\w.]*)-)?tables\.zip$/;
export function parseZip(name) {
  let m = NEW_CAMERA.exec(name);
  if (m) return { kind: 'camera', platform: `${m[1].toUpperCase()}.${m[2]}`, version: m[3], variant: m[4] || '', beta: !!m[5] };
  m = NEW_TABLES.exec(name) || OLD_TABLES.exec(name);
  if (m) return { kind: 'tables', platform: null, version: m[1] || null, variant: '', beta: false };
  m = OLD_CAMERA.exec(name);
  if (m) return { kind: 'camera', platform: m[2], version: m[1] || null, variant: m[3] || '', beta: false };
  return null;
}

// a camera's zip in a release (EOSM.202 and so on), by either name (above), not a variant such as -nodark:
// { name, size, url }, or null
export function cameraZip(release, platform) {
  if (!release) return null;
  return release.assets.find((a) => {
    const z = parseZip(a.name);
    return z && z.kind === 'camera' && z.platform === platform && !z.variant;
  }) || null;
}
