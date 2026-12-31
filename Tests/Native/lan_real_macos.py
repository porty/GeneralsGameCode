"""The macOS side of a LAN game between real machines: one driven native W3D
client (Headless/w3d_lan.cpp) on this Mac's own network.

start_client_macos() is what lan_net.Client's constructor does on Linux,
without namespaces: macOS has none. The client is held by macos_sandbox.sh
(files written only below ROOT; the network open, or this Mac only), its
window is a hidden one of the Cocoa driver (macos_test_windows.h: no Dock
icon, no focus taken), and the driver keeps the user's folder in its run
directory, so the owner's saves are neither read nor written.

    lan_real_macos.py check zh|generals EXE ROOT ADDRESS

starts one client on ADDRESS with the network closed (this Mac's own addresses
only: the lobby's broadcasts are refused before they are sent), goes to the LAN
lobby, and checks its sockets, its address and its clean end; then that a second
one, killed, leaves no process.
"""
import os
import signal
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


class _Client(subprocess.Popen):
    """kill() ends all that was started for the client, not the outermost process alone: its process group (nothing
    below it makes another)."""

    def kill(self):
        if self.poll() is None:     # (not yet waited for: the number is still this group's)
            try:
                os.killpg(self.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass


def start_client_macos(game, exe, root, user_data, fd, log, network=True, env=None, frames=30):
    """The client as a Popen whose kill() ends it and all that was started for it.

    GAME      'zh' or 'generals'; the install is ~/Games' (retail_guard.sh), or RTS_RETAIL_ZH_DIR's / RTS_RETAIL_GENERALS_DIR's
    EXE       native_w3d_engine or native_w3d_engine_generals
    ROOT      the only folder written to; made if missing. The run directory is ROOT/run-XXXXXX
    USER_DATA a folder copied as the user's data before the run, or None. Its Options.ini has to hold
              "IPAddress = A.B.C.D": without it the game takes the lowest address, which may be a VPN's
    FD        the client's end of a socket pair (commands and answers); the caller closes its copy afterwards
    LOG       the client's output: an open file
    NETWORK   False: this Mac's own addresses only (a dry run)
    ENV       further variables
    """
    if sys.platform != 'darwin':
        raise OSError('start_client_macos: macOS only')
    root = os.path.abspath(root)
    tmp = os.path.join(root, 'tmp')
    os.makedirs(tmp, exist_ok=True)
    # (Of the caller's RTS_* only where the installs are: the rest are other tests' switches.)
    e = {k: v for k, v in os.environ.items() if not k.startswith('RTS_') or k in ('RTS_RETAIL_ZH_DIR', 'RTS_RETAIL_GENERALS_DIR')}
    # (No font folder is configured here: the bitmap font, as d3d8_shim.cmake's tests. No sound: a null device.)
    e.update(TMPDIR=tmp, RTS_W3D_LAN=str(fd), RTS_NATIVE_FONT='bitmap', ALSOFT_DRIVERS='null')
    if user_data:
        e['RTS_W3D_USER_DATA'] = os.path.abspath(user_data)
    e.update(env or {})
    # caffeinate: the Mac does not fall asleep in the match while nobody is at it (the display may).
    command = ['/usr/bin/caffeinate', '-i', '/bin/sh', os.path.join(HERE, 'tools', 'macos_sandbox.sh')]
    if network:
        command.append('--network')
    command += [root, '/bin/sh', os.path.join(HERE, 'retail.sh'), game, os.path.abspath(exe), root, 'init', '--frames', str(frames)]
    return _Client(command, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, env=e, cwd=root,
                   pass_fds=[fd], start_new_session=True)


def user_data_with_address(folder, address):
    """FOLDER made as a USER_DATA that has the game use ADDRESS for its LAN games."""
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, 'Options.ini'), 'w', newline='') as f:
        f.write('IPAddress = %s\r\n' % address)
    return folder


def _check(game, exe, root, address):
    import socket
    import tempfile
    sys.path.insert(0, HERE)
    import lan_test

    class Mac(lan_test.Player):
        def __init__(self, out):
            self.label = self.name = 'mac'
            self.game, self.out, self.log = game, out, os.path.join(out, 'client.log')
            self.seen, self.buffer = [], b''
            self.socket, theirs = socket.socketpair()
            data = user_data_with_address(os.path.join(out, 'user'), address)
            with open(self.log, 'wb') as log:
                self.process = start_client_macos(game, exe, out, data, theirs.fileno(), log, network=False)
            theirs.close()

        def kill(self):
            self.process.kill()
            self.process.wait()

    os.makedirs(root, exist_ok=True)
    out = tempfile.mkdtemp(prefix='mac-', dir=root)
    print('lan: %s in %s' % (game, out), flush=True)
    p = Mac(out)
    try:
        lan_test.Client.ready(p)
        p.to_lobby('mac')
        lan_test.check(lan_test.soon(lambda: p.players_seen() == ['mac']), 'the lobby holds the client itself (%s)' % p.players_seen())
        pid = p.where()['pid']
        found = subprocess.run(['/usr/sbin/lsof', '-nP', '-a', '-p', str(pid), '-iUDP', '-Fn'], stdout=subprocess.PIPE, text=True).stdout
        names = sorted(line[1:] for line in found.splitlines() if line.startswith('n'))
        lan_test.check('%s:8086' % address in names, "the lobby's socket is on %s (%s)" % (address, names))
        lan_test.check('*:8086' in names, 'and there is one for the broadcasts')
        p.host_game()
        lan_test.check(p.setup()['slots'][0]['ip'] == int.from_bytes(socket.inet_aton(address), 'big'), 'a game made there has that address')
        lan_test.note('the CRCs: %s' % p.do('buildcrcs'))
        p.do('shot', 'setup')
        p.back(lan_test.GAME)
        p.at('Menus/LanLobbyMenu.wnd')
        status = p.done()
        lan_test.check(status == 0, 'it ends cleanly (%s)' % (status if status == 0 else p.tail()))
        p = Mac(tempfile.mkdtemp(prefix='killed-', dir=out))
        lan_test.Client.ready(p)
        def group():
            return subprocess.run(['/usr/bin/pgrep', '-g', str(p.process.pid)], stdout=subprocess.PIPE, text=True).stdout.split()
        before = group()
        p.kill()
        lan_test.check(len(before) > 1 and lan_test.soon(lambda: not group(), 5), 'killed, it leaves none of its %d processes' % len(before))
    except lan_test.LanError as error:
        lan_test.check(False, str(error))
    finally:
        p.kill()
    print('lan: %s' % ('PASS' if lan_test.failures == 0 else 'FAILED'), flush=True)
    return 1 if lan_test.failures else 0


if __name__ == '__main__':
    if len(sys.argv) != 6 or sys.argv[1] != 'check':
        print(__doc__)
        sys.exit(2)
    sys.exit(_check(*sys.argv[2:]))
