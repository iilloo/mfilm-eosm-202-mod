# PyInstaller spec for M-Film Sony Installer.
#   PMCA_RE=<Sony-PMCA-RE checkout> pyinstaller installer/mfilm-installer.spec
# Before it: put the APK in installer/apk/ and run installer/make_icons.py installer/build/icons
# Windows: one portable .exe.  macOS: one .app (zipped by the workflow).
import glob
import os
import sys

from PyInstaller.utils.hooks import collect_submodules

HERE = os.path.abspath(SPECPATH)
PMCA = os.path.abspath(os.environ.get('PMCA_RE', os.path.join(HERE, 'pmca-re')))
ICONS = os.path.join(HERE, 'build', 'icons')

apks = glob.glob(os.path.join(HERE, 'apk', '*.apk'))
if len(apks) != 1:
    raise SystemExit('Put exactly one M-Film APK in installer/apk/ (found %d)' % len(apks))

excludes = ['cffi', 'Crypto', 'gmpy', 'gmpy2', 'M2Crypto', 'numpy', 'tack']
hidden = []
if sys.platform == 'win32':
    excludes.append('pmca.usb.driver.osx')
    # wpd.py builds comtypes wrappers at import; the workflow generates them first so they ship inside
    hidden += collect_submodules('comtypes.gen')
else:
    excludes.append('pmca.usb.driver.windows')

datas = [
    (os.path.join(PMCA, 'certs', '*'), 'certs'),
    (os.path.join(PMCA, 'LICENSE.txt'), '.'),
    (apks[0], 'apk'),
    (os.path.join(ICONS, 'icon.png'), '.'),
    (os.path.join(ICONS, 'icon-64.png'), '.'),
]

a = Analysis([os.path.join(HERE, 'mfilm_installer.py')], pathex=[PMCA], datas=datas,
             hiddenimports=hidden, excludes=excludes,
             # tlslite-ng's AES goes through a deprecation shim that reads its own source lines; without the
             # .py files it fails with "'NoneType' object is not iterable" (first A5000 run, 2026-12-14)
             module_collection_mode={'tlslite': 'pyz+py'})
a.datas = [d for d in a.datas if not (d[0].startswith('certifi') and not d[0].endswith('cacert.pem'))]
a.datas = [(('PMCA-RE-LICENSE.txt' if d[0] == 'LICENSE.txt' else d[0]), d[1], d[2]) for d in a.datas]
pyz = PYZ(a.pure)

if sys.platform == 'darwin':
    exe = EXE(pyz, a.scripts, [], exclude_binaries=True, name='M-Film Sony Installer', console=False,
              icon=os.path.join(ICONS, 'icon.icns'))
    coll = COLLECT(exe, a.binaries, a.datas, name='M-Film Sony Installer')
    app = BUNDLE(coll, name='M-Film Sony Installer.app', icon=os.path.join(ICONS, 'icon.icns'),
                 bundle_identifier='app.mfilm.sony.installer',
                 info_plist={'CFBundleDisplayName': 'M-Film Sony Installer',
                             'CFBundleShortVersionString': os.environ.get('INSTALLER_VERSION', '1.0'),
                             'NSHighResolutionCapable': True,
                             'LSMinimumSystemVersion': '11.0'})
else:
    exe = EXE(pyz, a.scripts, a.binaries, a.datas, name='MFilm-Sony-Installer', console=False,
              icon=os.path.join(ICONS, 'icon.ico'), upx=False)
