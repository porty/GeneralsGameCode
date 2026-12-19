"""A Windows build of the game (VC6 or MinGW) in a machine of a LAN test: under
Wine, on an Xvfb of its own without a screen, sound or the host's network, its
mouse and keyboard driven by XTEST (batch 49; lan_test.py's scenario
"windows" uses it). The menus are the ones the native client has, so the
places to click are the native client's windows'.

Run by itself it is the far end: "lan_windows.py drive DISPLAY", commands on
stdin ("move X Y", "click X Y", "key NAME", "type TEXT", "shot FILE"), each
answered by a line.
"""
import ctypes
import os
import shutil
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))


# ------------------------------------------------------------- the far end

def drive(display):
    x11, xtst = ctypes.CDLL('libX11.so.6'), ctypes.CDLL('libXtst.so.6')
    x11.XOpenDisplay.restype = ctypes.c_void_p
    x11.XStringToKeysym.restype = ctypes.c_ulong
    x11.XDefaultRootWindow.restype = ctypes.c_ulong
    x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    x11.XKeysymToKeycode.restype = ctypes.c_ubyte
    x11.XFlush.argtypes = x11.XSync.argtypes = [ctypes.c_void_p]
    xtst.XTestFakeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
    xtst.XTestFakeButtonEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
    xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
    d = None
    for _ in range(100):
        d = x11.XOpenDisplay(display.encode())
        if d:
            break
        time.sleep(0.1)
    if not d:
        print('err no display', flush=True)
        return 1
    print('ready', flush=True)

    def key(name, shift=False):
        code = x11.XKeysymToKeycode(d, x11.XStringToKeysym(name.encode()))
        s = x11.XKeysymToKeycode(d, x11.XStringToKeysym(b'Shift_L'))
        if not code:
            return False
        if shift:
            xtst.XTestFakeKeyEvent(d, s, 1, 0)
        xtst.XTestFakeKeyEvent(d, code, 1, 0)
        x11.XFlush(d)
        time.sleep(0.08)
        xtst.XTestFakeKeyEvent(d, code, 0, 0)
        if shift:
            xtst.XTestFakeKeyEvent(d, s, 0, 0)
        x11.XFlush(d)
        time.sleep(0.08)
        return True

    names = {' ': 'space', '.': 'period', ',': 'comma', '-': 'minus', '/': 'slash'}
    for line in sys.stdin:
        word, _, rest = line.rstrip('\n').partition(' ')
        ok = True
        if word in ('move', 'click', 'right'):
            x, y = (int(v) for v in rest.split())
            xtst.XTestFakeMotionEvent(d, -1, x, y, 0)
            x11.XFlush(d)
            if word != 'move':
                time.sleep(0.3)
                button = 3 if word == 'right' else 1
                xtst.XTestFakeButtonEvent(d, button, 1, 0)
                x11.XFlush(d)
                time.sleep(0.12)
                xtst.XTestFakeButtonEvent(d, button, 0, 0)
                x11.XFlush(d)
        elif word == 'key':
            ok = key(rest)
        elif word == 'type':
            for c in rest:
                ok = key(names.get(c, c.lower()), shift=c.isupper()) and ok
        elif word == 'shot':
            ok = subprocess.run(['import', '-display', display, '-window', 'root', rest]).returncode == 0
        else:
            ok = False
        print('ok' if ok else 'err', flush=True)
    return 0


# ------------------------------------------------------------ the near end

INSTALLED = {'zh': ('generalszh.exe', 'Command and Conquer Generals Zero Hour Data'),
             'generals': ('generalsv.exe', 'Command and Conquer Generals Data')}


OFFSET = (22, 59)   # the client area of the 800 x 600 window, centred on the 840 x 660 screen


class WindowsClient:
    """EXE under Wine on HOST (lan_net.Host); everything it writes goes below ROOT."""

    def __init__(self, host, game, exe, root, data, label=None, options='', args=(), prefix=None, env=None):
        from lan_net import CLONE_NEWNET, CLONE_NEWUTS, _call, _drop_capabilities
        self.label = label or host.name
        self.run = run = os.path.join(root, self.label)
        self.name = self.label
        home = os.path.join(run, 'home')
        for d in ('home/runtime', 'tmp', 'game', 'shots'):
            os.makedirs(os.path.join(run, d), exist_ok=True)
        os.chmod(os.path.join(home, 'runtime'), 0o700)
        if prefix:      # (a prepared prefix: wineboot takes half a minute)
            subprocess.run(['cp', '-a', '--reflink=auto', prefix, os.path.join(run, 'prefix')], check=True)
        leaf, user = INSTALLED[game]
        for f in os.listdir(data):
            if f.lower() != leaf:
                os.symlink(os.path.join(data, f), os.path.join(run, 'game', f))
        shutil.copy(exe, os.path.join(run, 'game', leaf))
        for f in os.listdir(os.path.dirname(exe)):
            if f.lower().endswith('.dll'):
                target = os.path.join(run, 'game', f)
                if os.path.lexists(target):
                    os.remove(target)
                shutil.copy(os.path.join(os.path.dirname(exe), f), target)
        with open(os.path.join(run, 'Options.ini'), 'w') as f:
            f.write('Resolution = 800 600\r\nStaticGameLOD = Low\r\nIdealStaticGameLOD = Low\r\nMusicVolume = 0\r\nSFXVolume = 0\r\n' + options)
        script = os.path.join(run, 'run.sh')
        with open(script, 'w') as f:
            f.write('''#!/bin/sh
cd "$RUN" || exit 2
exec 3<&0
mkdir -m 1777 /tmp/.X11-unix
Xvfb :7 -screen 0 840x660x24 -nolisten tcp -noreset > xvfb.log 2>&1 &
python3 -I "$HERE/lan_windows.py" drive :7 <&3 &
driver=$!
for i in $(seq 100); do [ -S /tmp/.X11-unix/X7 ] && break; sleep 0.1; done
if [ ! -f prefix/ready ]; then
  wineboot -i && wine reg add 'HKCU\\Software\\Wine\\Drivers' /v Audio /d '' /f && wineserver -w && touch prefix/ready
fi > wineboot.log 2>&1
user="prefix/drive_c/users/$USER"
docs="$user/Documents"; [ -L "$docs" ] && { rm "$docs"; mkdir "$docs"; }
mkdir -p "$docs/%s" && cp Options.ini "$docs/%s/"
[ -d user-data ] && cp -r user-data/. "$docs/%s/"
cd game && wine %s "$@" > ../game.log 2>&1
echo "exit $?" > ../exit
wineserver -k
''' % (user, user, user, leaf))

        def enter_host():
            _call('setns', host.fd, CLONE_NEWNET)
            _call('unshare', CLONE_NEWUTS)
            name = host.name.encode()
            _call('sethostname', name, len(name))
            _drop_capabilities()

        self.user_data = os.path.join(run, 'prefix/drive_c/users', os.environ.get('USER') or 'user', 'Documents', user)
        e = dict(PATH='/usr/bin:/bin', USER=os.environ.get('USER') or 'user', LANG='C.UTF-8', HOME=home, XDG_RUNTIME_DIR=os.path.join(home, 'runtime'),
                 TMPDIR='/tmp', WINEPREFIX=os.path.join(run, 'prefix'), WINEDEBUG=os.environ.get('RTS_LAN_WINEDEBUG', '-all'), DISPLAY=':7', RUN=run, HERE=HERE,
                 WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree=;mshtml=', LIBGL_ALWAYS_SOFTWARE='1', __GLX_VENDOR_LIBRARY_NAME='mesa',
                 __EGL_VENDOR_LIBRARY_FILENAMES='/usr/share/glvnd/egl_vendor.d/50_mesa.json', GALLIUM_DRIVER='llvmpipe', LP_NUM_THREADS='3')
        e.update(env or {})
        with open(os.path.join(run, 'driver.log'), 'wb') as log:
            self.process = subprocess.Popen(
                ['bwrap', '--ro-bind', '/', '/', '--dev', '/dev', '--proc', '/proc', '--tmpfs', '/tmp', '--bind', run, run, '--unshare-pid',
                 '--die-with-parent', '--new-session', '--', 'sh', script] + list(args),
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log, env=e, preexec_fn=enter_host, pass_fds=[host.fd], text=True)
        line = self.process.stdout.readline().strip()
        if line != 'ready':
            raise RuntimeError('%s: the display driver said %r' % (self.label, line))

    def do(self, *words):
        self.process.stdin.write(' '.join(str(w) for w in words) + '\n')
        self.process.stdin.flush()
        line = self.process.stdout.readline().strip()
        if line != 'ok':
            raise RuntimeError('%s: %s: %r' % (self.label, words, line))

    def click(self, x, y, word='click'):
        """At X, Y of the game's own 800 x 600."""
        self.do(word, x + OFFSET[0], y + OFFSET[1])

    def shot(self, name):
        path = os.path.join(self.run, 'shots', name + '.png')
        self.do('shot', path)
        return path

    def over(self):
        return os.path.exists(os.path.join(self.run, 'exit'))

    def kill(self):
        from lan_net import descendants
        if self.process.poll() is None:
            for pid in descendants(self.process.pid):
                try:
                    os.kill(pid, 9)
                except OSError:
                    pass
            self.process.kill()
            self.process.wait()


if __name__ == '__main__' and len(sys.argv) == 3 and sys.argv[1] == 'drive':
    sys.exit(drive(sys.argv[2]))
