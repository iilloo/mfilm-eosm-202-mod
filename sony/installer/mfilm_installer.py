#!/usr/bin/env python3
"""M-Film Sony Installer: one window that puts M-Film on a Sony PlayMemories camera.

Open it, plug the camera in, and it installs by itself. The USB and install code is
Sony-PMCA-RE by ma1co (MIT, see PMCA-RE-LICENSE.txt); this file only drives it.

The APK comes from, in this order of preference (highest versionCode wins, a file the
person picks always wins):
  1. an mfilm-sony-*.apk next to the program (next to the .app on macOS),
  2. the APK built into the program (apk/ in the bundle).

Run from source:  PMCA_RE=/path/to/Sony-PMCA-RE python3 mfilm_installer.py
Headless check:   mfilm_installer --selftest report.txt   (no camera needed)
"""

import glob
import io
import os
import queue
import subprocess
import sys
import threading
import time
import traceback

APP_NAME = 'M-Film Sony Installer'
PACKAGE = 'app.mfilm.sony'
FROZEN = getattr(sys, 'frozen', False)
BASE = getattr(sys, '_MEIPASS', os.path.dirname(os.path.abspath(__file__)))

if not FROZEN:
    _pmca = os.environ.get('PMCA_RE') or os.path.join(BASE, 'pmca-re')
    sys.path.insert(0, _pmca)

# pmca prints its progress; keep every line for the log box. In a windowed build
# stdout is None, so this must be in place before pmca is imported.
_log_queue = queue.Queue()


class _LogWriter(io.TextIOBase):
    def __init__(self, parent=None):
        self.parent = parent

    def write(self, s):
        if s:
            _log_queue.put(('log', s))
            if self.parent:
                try:
                    self.parent.write(s)
                except Exception:
                    pass
        return len(s)

    def flush(self):
        if self.parent:
            try:
                self.parent.flush()
            except Exception:
                pass


sys.stdout = _LogWriter(sys.stdout)
sys.stderr = _LogWriter(sys.stderr)

from pmca.apk import ApkParser  # noqa: E402
from pmca import installer  # noqa: E402
from pmca.commands.usb import importDriver, listDevices, scriptRoot  # noqa: E402
from pmca.marketserver.server import LocalMarketServer, ServerContext  # noqa: E402
from pmca.usb.sony import (SonyAppInstallCamera, SonyAppInstallDevice,  # noqa: E402
                           SonyExtCmdCamera, SonyExtCmdDevice)
from pmca.usb.sony import InvalidCommandException  # noqa: E402


def _fast_tls():
    """Give tlslite-ng (the local server the camera downloads the app from) pycryptodomex's AES.

    tlslite only knows the old pycrypto, so it falls back to pure-Python AES: about a minute per MB in
    the frozen app, so the 12 MB app took many minutes. Same algorithms, same chaining: a CBC context
    keeps its IV across records like tlslite's own, and GCM is the standard AEAD.
    """
    from Cryptodome.Cipher import AES as _AES
    from tlslite import recordlayer, tlsconnection
    from tlslite.utils import aes, cipherfactory

    class CBC(aes.AES):
        def __init__(self, key, IV):
            aes.AES.__init__(self, key, 2, IV, 'pycryptodomex')
            self._ctx = _AES.new(bytes(key), _AES.MODE_CBC, bytes(IV))

        def encrypt(self, plaintext):
            return bytearray(self._ctx.encrypt(bytes(plaintext)))

        def decrypt(self, ciphertext):
            return bytearray(self._ctx.decrypt(bytes(ciphertext)))

    class GCM(object):
        isBlockCipher = False
        isAEAD = True
        nonceLength = 12
        tagLength = 16
        implementation = 'pycryptodomex'

        def __init__(self, key):
            self.key = bytes(key)
            self.name = 'aes128gcm' if len(key) == 16 else 'aes256gcm'

        def seal(self, nonce, plaintext, data):
            c = _AES.new(self.key, _AES.MODE_GCM, nonce=bytes(nonce), mac_len=16)
            c.update(bytes(data))
            ct, tag = c.encrypt_and_digest(bytes(plaintext))
            return bytearray(ct + tag)

        def open(self, nonce, ciphertext, data):
            if len(ciphertext) < 16:
                return None
            c = _AES.new(self.key, _AES.MODE_GCM, nonce=bytes(nonce), mac_len=16)
            c.update(bytes(data))
            try:
                return bytearray(c.decrypt_and_verify(bytes(ciphertext[:-16]), bytes(ciphertext[-16:])))
            except ValueError:
                return None

    def createAES(key, IV, implList=None):
        return CBC(key, IV)

    def createAESGCM(key, implList=None):
        return GCM(key)

    for mod in (cipherfactory, recordlayer, tlsconnection):
        if hasattr(mod, 'createAES'):
            mod.createAES = createAES
        if hasattr(mod, 'createAESGCM'):
            mod.createAESGCM = createAESGCM


try:
    if not os.environ.get('MFILM_SLOW_TLS'):
        _fast_tls()
except Exception:  # never stop the installer over a speed-up; tlslite's own AES still works
    traceback.print_exc()


# ---------------------------------------------------------------- APK choice

class Apk(object):
    def __init__(self, path, data, source):
        self.path = path
        self.data = data
        self.source = source  # 'built-in', 'next to the program', 'picked'
        p = ApkParser(io.BytesIO(data))
        self.package = p.getPackageName()
        self.version = p.getVersionName()
        self.code = p.getVersionCode()

    @property
    def label(self):
        return 'M-Film %s' % self.version


def _read_apk(path, source):
    try:
        with open(path, 'rb') as f:
            data = f.read()
        return Apk(path, data, source)
    except Exception:
        return None


def program_dir():
    """The folder the person sees the program in (the .app's folder on macOS)."""
    if not FROZEN:
        return os.path.dirname(os.path.abspath(__file__))
    exe = os.path.abspath(sys.executable)
    d = os.path.dirname(exe)
    if sys.platform == 'darwin' and d.endswith('.app/Contents/MacOS'):
        d = os.path.dirname(os.path.dirname(os.path.dirname(d)))
    return d


def find_apks():
    found = []
    for path in sorted(glob.glob(os.path.join(BASE, 'apk', '*.apk'))):
        a = _read_apk(path, 'built-in')
        if a:
            found.append(a)
    beside = program_dir()
    for path in sorted(glob.glob(os.path.join(beside, '*.apk'))):
        a = _read_apk(path, 'next to the program')
        if a:
            found.append(a)
    return [a for a in found if a.package == PACKAGE]


def best_apk(apks):
    if not apks:
        return None
    # newest versionCode; on a tie the file next to the program wins
    return sorted(apks, key=lambda a: (a.code, a.source != 'built-in'))[-1]


# ---------------------------------------------------------------- cameras

# Bodies M-Film is made for (same list as app/.../CameraBody.SUPPORTED). Tested = run on a real body.
CAMERAS = (
    ('ILCE-5000', 'Sony a5000', True),
    ('ILCE-5100', 'Sony a5100', False),
    ('ILCE-6000', 'Sony a6000', False),
    ('ILCE-6300', 'Sony a6300', False),
    ('ILCE-6500', 'Sony a6500', False),
)
# Other PlayMemories bodies, only so the window can name them (M-Film isn't made for these yet).
OTHER_NAMES = {
    'NEX-5R': 'Sony NEX-5R', 'NEX-5T': 'Sony NEX-5T', 'NEX-6': 'Sony NEX-6', 'ILCE-QX1': 'Sony QX1',
    'ILCE-7': 'Sony a7', 'ILCE-7R': 'Sony a7R', 'ILCE-7S': 'Sony a7S',
    'ILCE-7M2': 'Sony a7 II', 'ILCE-7RM2': 'Sony a7R II', 'ILCE-7SM2': 'Sony a7S II',
    'DSC-RX100M3': 'Sony RX100 III', 'DSC-RX100M4': 'Sony RX100 IV', 'DSC-RX100M5': 'Sony RX100 V',
    'DSC-RX10M2': 'Sony RX10 II', 'DSC-RX10M3': 'Sony RX10 III',
}
# The first app build that knows the group 1 bodies (a5100, a6000, a6300, a6500): 1.0.0 rc1 = 110.
GROUP1_VERSION_CODE = 110


def camera_info(model):
    """(display name, kind) for a model name such as 'ILCE-6000'. kind: tested, untested, other."""
    m = (model or '').strip().strip('\0').upper()
    for code, name, tested in CAMERAS:
        if m == code:
            return name, 'tested' if tested else 'untested'
    return OTHER_NAMES.get(m) or (model or '').strip().strip('\0') or 'Unknown camera', 'other'


def camera_note(model, apk):
    """One line for the window about this camera and this app file; None if there is nothing to say."""
    name, kind = camera_info(model)
    if kind == 'other':
        return 'other', ('%s: M-Film isn\'t made for this camera yet. It may not work, and darkroom colours will be '
                         'off. Press "Install anyway" only if you want to try.' % name)
    if kind == 'untested' and apk is not None and apk.code < GROUP1_VERSION_CODE:
        return 'old', ('%s: this app file (%s) is only for the a5000. Get the newer installer, or put a newer '
                       'mfilm-sony-*.apk next to it.' % (name, apk.label))
    if kind == 'untested':
        return 'untested', '%s found. Made for this camera, not yet tested on one: please send us MFILM.LOG.' % name
    return 'tested', '%s found.' % name


def supported_line():
    return 'Works with: ' + ', '.join(n.replace('Sony ', '') for _, n, _ in CAMERAS)


# ---------------------------------------------------------------- camera work

MSG = {
    'search': 'Looking for the camera… Plug in the USB cable and turn the camera on.',
    'none': 'No camera yet. Check that it is on and that USB Connection is set to MTP.',
    'many': 'More than one camera is connected. Unplug all but one.',
    'mode': 'The camera is in a USB mode that can\'t be used. Set USB Connection to MTP or Mass Storage.',
    'switch': 'Camera found. Switching it to app install mode…',
    'noapps': 'This camera can\'t install apps (it isn\'t a PlayMemories camera).',
    'ask': 'M-Film isn\'t made for this camera yet.',
    'old': 'This app file is only for the a5000.',
    'timeout': 'The camera didn\'t switch to install mode. Unplug and plug it back in; the installer keeps trying.',
    'install': 'Installing… Don\'t unplug the camera.',
    'done': 'Done! M-Film is installed. Unplug the camera and find it in MENU › Application List.',
    'fail': 'The install didn\'t finish. Unplug the camera, plug it back in and press "Try again".',
}


def _say(kind, text=None, percent=None):
    _log_queue.put(('status', (kind, text or MSG.get(kind, kind), percent)))


def _free_camera_on_mac():
    """macOS's photo import service grabs MTP cameras; it restarts by itself later."""
    if sys.platform != 'darwin':
        return
    for name in ('ptpcamerad', 'PTPCamera'):
        try:
            subprocess.call(['pkill', '-x', name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except Exception:
            pass


def _driver():
    # Windows: built-in MTP / mass-storage drivers only (no libusb driver needed).
    # macOS: libusb (bundled).
    return importDriver('native' if sys.platform == 'win32' else None)


def _scan(driver):
    _free_camera_on_mac()
    return list(listDevices(driver, True))


def _install(device, apk):
    cert = os.path.join(scriptRoot, 'certs', 'localtest.me.pem')
    with ServerContext(LocalMarketServer(cert)) as server:
        server.setApk(apk.data)
        xpd = server.getXpd()

        def status(s):
            print('%s %d%%' % (s.message, s.percent))
            _say('install', '%s  %d%%' % (MSG['install'], s.percent), s.percent)

        result = installer.install(SonyAppInstallCamera(device), *server.server_address, xpd, status)
        if result.code != 0:
            raise Exception('Communication error %d: %s' % (result.code, result.message))
        return server.getResult()


def run(apk, stop, allow_other=None):
    """Wait for one camera, install, return True on success. Runs on a worker thread.

    allow_other: an Event the window sets when the person presses "Install anyway" for a camera that is not in
    CAMERAS. None (command line) means install anyway."""
    print('Installing %s (%s, versionCode %s) from %s' % (apk.label, apk.package, apk.code, apk.source))
    with _driver() as driver:
        last = None
        while not stop.is_set():
            try:
                devices = _scan(driver)
            except Exception as e:
                if str(e) != last:
                    print('Scan error: %s' % e)
                    last = str(e)
                devices = []
            if not devices:
                _say('none')
                stop.wait(2)
                continue
            if len(devices) > 1:
                _say('many')
                stop.wait(2)
                continue
            device = devices[0]

            if isinstance(device, SonyExtCmdDevice):
                try:
                    model = SonyExtCmdCamera(device).getCameraInfo().modelName
                except Exception as e:
                    model = None
                    print('Could not read the camera model: %s' % e)
                if model is not None:
                    print('Camera model: %s' % model)
                    kind, note = camera_note(model, apk)
                    _log_queue.put(('camera', (kind, note)))
                    if kind == 'old':
                        _say('old', note, 0)
                        return False
                    if kind == 'other' and allow_other is not None and not allow_other.is_set():
                        _say('ask', note, 0)
                        while not allow_other.is_set():
                            if stop.wait(.3):
                                return False
                        print('Installing on %s at the person\'s request' % model)
                _say('switch')
                print('Switching to app install mode')
                try:
                    SonyExtCmdCamera(device).switchToAppInstaller()
                except InvalidCommandException:
                    _say('noapps')
                    return False
                device = None
                for _ in range(60):
                    if stop.wait(.5):
                        return False
                    try:
                        found = _scan(driver)
                    except Exception:
                        continue
                    if len(found) == 1 and isinstance(found[0], SonyAppInstallDevice):
                        device = found[0]
                        break
                if device is None:
                    _say('timeout')
                    stop.wait(3)
                    continue

            if isinstance(device, SonyAppInstallDevice):
                _say('install', percent=0)
                _install(device, apk)
                print('Task completed successfully')
                _say('done', percent=100)
                return True

            _say('mode')
            stop.wait(2)
    return False


# ---------------------------------------------------------------- self test

def selftest(report_path):
    """No camera needed: APK parses, local market server starts, USB drivers load."""
    ok = True
    lines = []

    def step(name, fn):
        nonlocal ok
        try:
            r = fn()
            lines.append('OK   %s%s' % (name, (': %s' % r) if r is not None else ''))
            return r
        except Exception:
            ok = False
            lines.append('FAIL %s\n%s' % (name, traceback.format_exc()))

    lines.append('%s selftest, frozen=%s, platform=%s, python=%s' % (APP_NAME, FROZEN, sys.platform, sys.version.split()[0]))
    apks = step('find APKs', lambda: ['%s %s (%s) %s' % (a.package, a.version, a.code, a.source) for a in find_apks()])
    apk = best_apk(find_apks()) if apks is not None else None
    if apk is None:
        ok = False
        lines.append('FAIL no %s APK found' % PACKAGE)
    else:
        lines.append('OK   would install %s, %d bytes' % (apk.label, len(apk.data)))

    def server():
        cert = os.path.join(scriptRoot, 'certs', 'localtest.me.pem')
        with ServerContext(LocalMarketServer(cert)) as s:
            if apk:
                s.setApk(apk.data)
            return '%d bytes of task data, port %d' % (len(s.getXpd()), s.server_address[1])
    step('local market server', server)

    def handshake(ciphers):
        # The camera talks TLS to the local server (AES-CBC); the first real-camera run failed here in the
        # frozen build, so do a real handshake and one request
        import socket
        import ssl

        def go():
            cert = os.path.join(scriptRoot, 'certs', 'localtest.me.pem')
            with ServerContext(LocalMarketServer(cert)) as s:
                s.setApk(apk.data if apk else b'\0' * 100000)
                t0 = time.time()
                ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
                ctx.check_hostname = False
                ctx.verify_mode = ssl.CERT_NONE
                ctx.minimum_version = ssl.TLSVersion.TLSv1_2
                ctx.maximum_version = ssl.TLSVersion.TLSv1_2
                ctx.set_ciphers(ciphers)
                with socket.create_connection(s.server_address, timeout=120) as raw:
                    with ctx.wrap_socket(raw) as c:
                        c.sendall(b'GET / HTTP/1.0\r\n\r\n')
                        # the server keeps the connection open (Keep-Alive): read headers, then Content-Length
                        data = b''
                        while b'\r\n\r\n' not in data:
                            d = c.recv(65536)
                            if not d:
                                break
                            data += d
                        head, _, data = data.partition(b'\r\n\r\n')
                        size = int([l.split(b':')[1] for l in head.split(b'\r\n')
                                    if l.lower().startswith(b'content-length')][0])
                        while len(data) < size:
                            d = c.recv(1 << 20)
                            if not d:
                                break
                            data += d
                        if len(data) < 1000:
                            raise Exception('reply only %d bytes' % len(data))
                        return '%s, %s, sent the app (%d bytes) in %.1f s' % (
                            c.version(), c.cipher()[0], len(data), time.time() - t0)
        return go

    step('TLS handshake, AES-CBC', handshake('AES128-SHA:@SECLEVEL=0'))
    step('TLS handshake, AES-GCM', handshake('AES128-GCM-SHA256:@SECLEVEL=0'))

    step('camera list', lambda: '%s; ILCE-6000 -> %s; ILCE-7M2 -> %s' % (
        supported_line(), camera_note('ILCE-6000', apk)[0], camera_note('ILCE-7M2', apk)[0]))

    def usb():
        with _driver() as d:
            return '%d Sony camera(s) connected' % len(_scan(d))
    step('USB drivers', usb)

    def window():
        import tkinter
        return 'Tk %s' % tkinter.TkVersion
    step('window toolkit', window)

    lines.append('RESULT %s' % ('PASS' if ok else 'FAIL'))
    with open(report_path, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    return 0 if ok else 1


# ---------------------------------------------------------------- window

def gui():
    import tkinter as tk
    import tkinter.font as tkfont
    from tkinter import filedialog, ttk

    BG, PANEL, FG, DIM, AMBER, GREEN, RED = '#16120f', '#221c17', '#f3ece4', '#a89a8c', '#f2b230', '#7fd18b', '#ff7a6b'

    root = tk.Tk()
    root.title(APP_NAME)
    root.configure(bg=BG)
    root.minsize(560, 520)
    try:
        root.iconphoto(True, tk.PhotoImage(file=os.path.join(BASE, 'icon.png')))
    except Exception:
        pass

    families = set(tkfont.families())
    family = next((f for f in ('Segoe UI', 'Helvetica Neue', 'Helvetica', 'Noto Sans', 'DejaVu Sans') if f in families), None)
    big = 20 if sys.platform == 'darwin' else 16
    base = 13 if sys.platform == 'darwin' else 10
    F = lambda size, weight='normal': (family, size, weight) if family else ('TkDefaultFont', size, weight)

    style = ttk.Style(root)
    style.theme_use('clam')
    style.configure('M.Horizontal.TProgressbar', troughcolor=PANEL, background=AMBER, bordercolor=PANEL,
                    lightcolor=AMBER, darkcolor=AMBER, thickness=10)

    wrap = tk.Frame(root, bg=BG, padx=24, pady=20)
    wrap.pack(fill='both', expand=True)

    head = tk.Frame(wrap, bg=BG)
    head.pack(fill='x')
    try:
        logo = tk.PhotoImage(file=os.path.join(BASE, 'icon-64.png'))
        tk.Label(head, image=logo, bg=BG).pack(side='left', padx=(0, 14))
        root._logo = logo
    except Exception:
        pass
    titles = tk.Frame(head, bg=BG)
    titles.pack(side='left', fill='x')
    tk.Label(titles, text='Install M-Film on your Sony camera', font=F(big, 'bold'), fg=FG, bg=BG, anchor='w').pack(fill='x')
    apk_label = tk.Label(titles, text='', font=F(base), fg=DIM, bg=BG, anchor='w', justify='left')
    apk_label.pack(fill='x')
    tk.Label(titles, text=supported_line(), font=F(base), fg=DIM, bg=BG, anchor='w', justify='left').pack(fill='x')

    steps = tk.Frame(wrap, bg=PANEL, padx=16, pady=12)
    steps.pack(fill='x', pady=(18, 14))
    for n, t in enumerate((
            'On the camera: MENU › Setup › USB Connection › MTP',
            'Connect the camera to this computer with a USB cable.',
            'Wait. The installer finds the camera and installs M-Film by itself (about a minute).')):
        row = tk.Frame(steps, bg=PANEL)
        row.pack(fill='x', pady=3)
        tk.Label(row, text=str(n + 1), font=F(base, 'bold'), fg=BG, bg=AMBER, width=2).pack(side='left')
        tk.Label(row, text=t, font=F(base), fg=FG, bg=PANEL, anchor='w', justify='left',
                 wraplength=460).pack(side='left', fill='x', padx=10)

    status = tk.Label(wrap, text='', font=F(base + 2, 'bold'), fg=AMBER, bg=BG, anchor='w', justify='left',
                      wraplength=500)
    status.pack(fill='x')
    bar = ttk.Progressbar(wrap, style='M.Horizontal.TProgressbar', mode='indeterminate', length=500)
    bar.pack(fill='x', pady=(8, 12))

    buttons = tk.Frame(wrap, bg=BG)
    buttons.pack(fill='x')

    logbox = tk.Text(wrap, height=8, width=60, bg=PANEL, fg=DIM, insertbackground=FG, relief='flat',
                     font=('Menlo', base - 1) if sys.platform == 'darwin' else ('Consolas', base - 1),
                     wrap='word', padx=8, pady=6, highlightthickness=0, bd=0)
    logbox.pack(fill='both', expand=True, pady=(12, 0))

    camera_line = tk.Label(wrap, text='', font=F(base), fg=DIM, bg=BG, anchor='w', justify='left', wraplength=500)
    camera_line.pack(fill='x', before=status)

    state = {'apk': None, 'stop': threading.Event(), 'thread': None, 'allow': threading.Event()}

    def show_apk():
        a = state['apk']
        if a is None:
            apk_label.config(text='No M-Film app file (mfilm-sony-*.apk) found. Press "Choose APK…".', fg=RED)
        else:
            where = {'built-in': 'built in', 'next to the program': 'file next to the installer',
                     'picked': 'chosen file'}[a.source]
            apk_label.config(text='Will install %s  (%s)' % (a.label, where), fg=DIM)

    def set_status(kind, text, percent):
        color = {'done': GREEN, 'fail': RED, 'noapps': RED, 'old': RED}.get(kind, AMBER)
        if kind == 'ask':
            anyway.pack(side='left', padx=(0, 8), after=retry)
        else:
            anyway.pack_forget()
        status.config(text=text, fg=color)
        if percent is None:
            if str(bar.cget('mode')) != 'indeterminate':
                bar.config(mode='indeterminate')
            bar.start(12)
        else:
            bar.stop()
            bar.config(mode='determinate', maximum=100, value=percent)

    def worker(apk, stop):
        try:
            ok = run(apk, stop, state['allow'])
            if not ok and not stop.is_set():
                _log_queue.put(('end', False))
            elif ok:
                _log_queue.put(('end', True))
        except Exception:
            traceback.print_exc()
            _say('fail', percent=0)
            _log_queue.put(('end', False))

    def start():
        if state['thread'] and state['thread'].is_alive():
            return
        if state['apk'] is None:
            set_status('fail', 'There is no app file to install.', 0)
            return
        retry.config(state='disabled')
        state['stop'] = threading.Event()
        state['allow'] = threading.Event()
        camera_line.config(text='')
        _say('search')
        t = threading.Thread(target=worker, args=(state['apk'], state['stop']), daemon=True)
        state['thread'] = t
        t.start()

    def pick():
        path = filedialog.askopenfilename(title='Choose the M-Film app file (.apk)', filetypes=[('Android app', '*.apk')])
        if not path:
            return
        a = _read_apk(path, 'picked')
        if a is None or a.package != PACKAGE:
            set_status('fail', 'That file isn\'t the M-Film Sony app.', 0)
            return
        state['apk'] = a
        show_apk()
        if not (state['thread'] and state['thread'].is_alive()):
            start()

    def copy_log():
        root.clipboard_clear()
        root.clipboard_append(logbox.get('1.0', 'end'))

    def mkbtn(text, cmd, primary=False):
        # A Label, not a Button: macOS draws tk.Button in its own colours and ignores ours
        fg, bg = (BG, AMBER) if primary else (FG, PANEL)
        b = tk.Label(buttons, text=text, font=F(base, 'bold' if primary else 'normal'), fg=fg, bg=bg,
                     disabledforeground='#6b5a3a' if primary else DIM, padx=14, pady=6, cursor='hand2')
        b.bind('<Button-1>', lambda e: None if str(b.cget('state')) == 'disabled' else cmd())
        b.pack(side='left', padx=(0, 8))
        return b

    retry = mkbtn('Try again', start, primary=True)
    anyway = mkbtn('Install anyway', lambda: state['allow'].set(), primary=True)
    anyway.pack_forget()
    mkbtn('Choose APK…', pick)
    mkbtn('Copy log', copy_log)

    def pump():
        try:
            while True:
                kind, payload = _log_queue.get_nowait()
                if kind == 'log':
                    logbox.insert('end', payload)
                    logbox.see('end')
                elif kind == 'status':
                    set_status(*payload)
                elif kind == 'camera':
                    ckind, note = payload
                    if ckind in ('tested', 'untested'):
                        camera_line.config(text=note, fg=GREEN if ckind == 'tested' else AMBER)
                    else:
                        camera_line.config(text='')
                elif kind == 'end':
                    retry.config(state='normal')
                    if payload is False and "didn't finish" not in status.cget('text') \
                            and status.cget('fg') != RED:
                        set_status('fail', MSG['fail'], 0)
        except queue.Empty:
            pass
        root.after(80, pump)

    def on_close():
        state['stop'].set()
        root.destroy()

    root.protocol('WM_DELETE_WINDOW', on_close)
    state['apk'] = best_apk(find_apks())
    show_apk()
    pump()
    root.after(300, start)
    root.mainloop()


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == '--selftest':
        sys.exit(selftest(sys.argv[2]))
    gui()


if __name__ == '__main__':
    main()
