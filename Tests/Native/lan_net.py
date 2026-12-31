"""A private network for several native clients on one machine (batch 49).

enter() starts this program again inside its own user, network, mount, host
name and process namespaces (unshare(1), unprivileged): a kernel network with
no way out, a bridge between the machines a test makes (Net.host), each a
network namespace of its own with its own interface(s), address(es) and host
name. Nothing of it reaches the host's network, nor its name service
(/etc/nsswitch.conf, hosts and resolv.conf are covered, the resolver's
sockets hidden): a broadcast goes to the bridge, a look-up to a file.

Client runs the native W3D engine's test driver in one of the machines and
talks to it over a socket pair (Headless/w3d_lan.cpp). retail.sh checks the
install and the driver isolates the file system as in the other retail tests;
RTS_HEADLESS_NETWORK=private makes it keep this network namespace, which it
accepts only when it is a private one.

Where the machine allows no such namespaces, skip() ends the test with 77.
"""
import ctypes
import json
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
CLONE_NEWNET = 0x40000000
CLONE_NEWUTS = 0x04000000
_libc = ctypes.CDLL(None, use_errno=True)


def skip(why):
    print('lan: SKIP: ' + why, flush=True)
    sys.exit(77)


def _call(name, *args):
    if getattr(_libc, name)(*args) != 0:
        e = ctypes.get_errno()
        raise OSError(e, '%s: %s' % (name, os.strerror(e)))


def _drop_capabilities():
    """The ambient capabilities unshare --keep-caps left, gone: bwrap refuses to run with them."""
    PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL = 47, 4
    _libc.prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0)


INNER = 'RTS_LAN_INNER'


def enter():
    """Returns inside the namespaces; outside, replaces this process."""
    if os.environ.get(INNER) == str(os.getppid()) or os.environ.get(INNER) == '1':
        _cover_names()
        return
    if not sys.platform.startswith('linux'):
        skip('network namespaces are Linux only')
    for tool in ('unshare', 'ip', 'mount', 'bwrap'):
        if not shutil.which(tool):
            skip('no %s' % tool)
    unshare = ['unshare', '--user', '--map-current-user', '--keep-caps', '--net', '--uts', '--mount', '--pid', '--fork',
               '--kill-child', '--mount-proc']
    probe = ('ip link set lo up && ip link add name br0 type bridge && ip link add name v0 type veth peer name v1 && '
             'ip link set v0 master br0 && mount -t tmpfs none /mnt')
    p = subprocess.run(unshare + ['sh', '-c', probe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if p.returncode != 0:
        skip('no private network namespace here (%s)' % p.stdout.strip().replace('\n', '; '))
    env = dict(os.environ)
    env[INNER] = '1'
    sys.stdout.flush()
    os.execvpe('unshare', unshare + [sys.executable, '-I'] + [os.path.abspath(sys.argv[0])] + sys.argv[1:], env)


def _cover_names():
    """Names come from a file: no query leaves through the host's resolver."""
    base = '/mnt'
    subprocess.run(['mount', '-t', 'tmpfs', 'none', base], check=True)
    files = {'nsswitch.conf': 'passwd: files\ngroup: files\nhosts: files\n', 'resolv.conf': '',
             'hosts': '127.0.0.1 localhost\n127.0.1.1 alpha bravo charlie delta echo foxtrot golf hotel\n'}
    for name, text in files.items():
        with open(os.path.join(base, name), 'w') as f:
            f.write(text)
        target = '/etc/' + name
        if os.path.exists(target):
            subprocess.run(['mount', '--bind', os.path.join(base, name), os.path.realpath(target)], check=True)
    for d in ('/run/systemd/resolve', '/run/nscd', '/run/avahi-daemon'):
        if os.path.isdir(d):
            subprocess.run(['mount', '-t', 'tmpfs', 'none', d], check=True)
    # (gai's and nss-resolve's other way: the varlink and D-Bus sockets.)
    with open('/proc/net/dev') as f:
        devices = [line.split(':')[0].strip() for line in f.readlines()[2:]]
    if devices != ['lo']:
        print('lan: FAIL: the network namespace is not new (%s)' % devices)
        sys.exit(1)


def ip(*args, fd=None):
    run(['ip'] + list(args), fd)


def run(args, fd=None, check=True):
    """ARGS run in the network namespace FD (the hub's own without)."""
    pre = (lambda: _call('setns', fd, CLONE_NEWNET)) if fd is not None else None
    p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, preexec_fn=pre, pass_fds=[fd] if fd is not None else [])
    if check and p.returncode != 0:
        raise RuntimeError('%s: %s' % (' '.join(args), p.stdout.strip()))
    return p.stdout


class Host:
    """A machine: a network namespace, its interfaces on the bridges."""

    def __init__(self, net, name):
        self.net, self.name, self.links = net, name, []
        r, w = os.pipe()
        go_r, go_w = os.pipe()
        pid = os.fork()
        if pid == 0:
            try:
                _call('unshare', CLONE_NEWNET)
                os.write(w, b'1')
                os.read(go_r, 1)
            finally:
                os._exit(0)
        os.read(r, 1)
        self.fd = os.open('/proc/%d/ns/net' % pid, os.O_RDONLY)
        os.write(go_w, b'1')
        os.waitpid(pid, 0)
        for fd in (r, w, go_r, go_w):
            os.close(fd)
        ip('link', 'set', 'lo', 'up', fd=self.fd)

    def link(self, address, bridge='lan0', name=None):
        """An interface on BRIDGE with ADDRESS ("10.77.0.1/24"); its name."""
        name = name or 'eth%d' % len(self.links)
        outside = '%s-%s' % (self.name[:8], name)
        ip('link', 'add', outside, 'type', 'veth', 'peer', 'name', name, 'netns', '/proc/%d/fd/%d' % (os.getpid(), self.fd))
        ip('link', 'set', outside, 'master', bridge, 'up')
        if address:
            ip('addr', 'add', address, 'broadcast', '+', 'dev', name, fd=self.fd)
        ip('link', 'set', name, 'up', fd=self.fd)
        self.links.append((outside, name))
        return name

    def netem(self, *args, index=0):
        """tc netem ARGS on both directions of the link INDEX; none: removed."""
        outside, name = self.links[index]
        for dev, fd in ((outside, None), (name, self.fd)):
            run(['tc', 'qdisc', 'del', 'dev', dev, 'root'], fd, check=False)
            if args:
                run(['tc', 'qdisc', 'add', 'dev', dev, 'root', 'netem'] + list(args), fd)

    def route(self, via, to='default'):
        ip('route', 'add', to, 'via', via, fd=self.fd)

    def forward(self):
        """A router between its links."""
        run(['sh', '-c', 'echo 1 > /proc/sys/net/ipv4/ip_forward'], self.fd)

    def readdress(self, old, new, index=0):
        """The link INDEX given the address NEW in place of OLD, as by a new lease."""
        name = self.links[index][1]
        ip('addr', 'del', old, 'dev', name, fd=self.fd)
        ip('addr', 'add', new, 'broadcast', '+', 'dev', name, fd=self.fd)

    def udp(self, address, port):
        """A datagram socket of this machine's, bound to ADDRESS (for nobody else: no SO_REUSEADDR)."""
        made = []

        def make():     # (a thread of its own: a network namespace is a thread's)
            try:
                _call('setns', self.fd, CLONE_NEWNET)
                s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                s.bind((address, port))
                made.append(s)
            except OSError as error:
                made.append(error)
        t = threading.Thread(target=make)
        t.start()
        t.join()
        if isinstance(made[0], OSError):
            raise made[0]
        return made[0]

    def cable(self, plugged, index=0):
        ip('link', 'set', self.links[index][0], 'up' if plugged else 'down')


class Net:
    def __init__(self):
        ip('link', 'set', 'lo', 'up')
        self.bridges = []
        self.bridge('lan0')

    def bridge(self, name):
        ip('link', 'add', 'name', name, 'type', 'bridge', 'forward_delay', '0', 'mcast_snooping', '0')
        ip('link', 'set', name, 'up')
        self.bridges.append(name)
        return name

    def host(self, name, *addresses):
        h = Host(self, name)
        for a in addresses:
            h.link(a)
        return h


class LanError(Exception):
    pass


class Client:
    """A native client on HOST, driven over its socket (Headless/w3d_lan.cpp)."""

    def __init__(self, host, game, exe, root, label=None, env=None, frames=30, user_data=None, args=()):
        self.host, self.game, self.label = host, game, label or host.name
        self.out = os.path.join(root, self.label)
        os.makedirs(self.out, exist_ok=True)
        self.log = os.path.join(self.out, 'client.log')
        self.seen = []
        mine, theirs = socket.socketpair()
        e = dict(os.environ)
        e.pop(INNER, None)
        e.update(RTS_W3D_LAN=str(theirs.fileno()), RTS_HEADLESS_NETWORK='private')
        e.setdefault('LP_NUM_THREADS', '2')
        if user_data:
            e['RTS_W3D_USER_DATA'] = user_data
        e.update(env or {})

        def enter_host():
            _call('setns', host.fd, CLONE_NEWNET)
            _call('unshare', CLONE_NEWUTS)
            name = host.name.encode()
            _call('sethostname', name, len(name))
            _drop_capabilities()

        with open(self.log, 'wb') as log:
            self.process = subprocess.Popen(
                ['sh', os.path.join(HERE, 'retail.sh'), game, exe, self.out, 'init', '--frames', str(frames)] + list(args),
                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, env=e, preexec_fn=enter_host,
                pass_fds=[theirs.fileno(), host.fd])
        theirs.close()
        self.socket, self.buffer = mine, b''

    def line(self, seconds):
        until = time.monotonic() + seconds
        while b'\n' not in self.buffer:
            left = until - time.monotonic()
            if left <= 0:
                raise LanError('%s: no answer in %g s' % (self.label, seconds))
            self.socket.settimeout(left)
            try:
                data = self.socket.recv(65536)
            except socket.timeout:
                continue
            except OSError as error:
                raise LanError('%s: %s' % (self.label, error))
            if not data:
                raise LanError('%s: the client is gone (%s)' % (self.label, self.tail()))
            self.buffer += data
        line, self.buffer = self.buffer.split(b'\n', 1)
        return line.decode('utf-8', 'replace')

    def tail(self):
        try:
            self.process.wait(20)
        except subprocess.TimeoutExpired:
            pass
        with open(self.log, 'rb') as f:
            lines = f.read().decode('utf-8', 'replace').splitlines()
        return 'exit %s; its last lines: %s' % (self.process.returncode, ' | '.join(lines[-6:]))

    def complaints(self):
        with open(self.log, 'rb') as f:
            lines = f.read().decode('utf-8', 'replace').splitlines()
        return [line for line in lines if any(w in line for w in ('engine: crash', 'engine: FAIL', 'runtime error', 'AddressSanitizer', 'LeakSanitizer', 'ThreadSanitizer'))]

    def ready(self, seconds=300):
        line = self.line(seconds * SCALE)
        if line != 'ready':
            raise LanError('%s: said %r' % (self.label, line))

    def start(self, *words):
        self.socket.sendall(('\t'.join(str(w) for w in words) + '\n').encode())

    def finish(self, seconds=180):
        line = self.line(seconds * SCALE)
        if line.startswith('ok '):
            return json.loads(line[3:])
        raise LanError('%s: %s' % (self.label, line[4:] if line.startswith('err ') else line))

    def do(self, *words, seconds=180):
        self.start(*words)
        return self.finish(seconds)

    def state(self):
        return self.do('state')

    def window(self, name):
        return self.do('window', name)

    def click(self, name, seconds=60):
        return self.do('click', name, seconds, seconds=seconds + 60)

    def messages(self):
        new = self.do('messages')
        self.seen += new
        return new

    def where(self):
        return self.do('where')

    def done(self, seconds=180):
        """The client ends by itself; its exit status."""
        try:
            self.do('done')
        except LanError:
            pass
        return self.wait(seconds)

    def wait(self, seconds=180):
        self.socket.close()
        try:
            return self.process.wait(seconds * SCALE)
        except subprocess.TimeoutExpired:
            self.kill()
            return None

    def kill(self):
        """The client (its whole session: only what this Client started) ended at once."""
        if self.process.poll() is None:
            for pid in descendants(self.process.pid):
                try:
                    os.kill(pid, signal.SIGKILL)
                except OSError:
                    pass
            self.process.kill()
            self.process.wait()

    def run_dir(self):
        runs = sorted((d for d in os.listdir(self.out) if d.startswith('run-')), key=lambda d: os.stat(os.path.join(self.out, d)).st_mtime)
        return os.path.join(self.out, runs[-1]) if runs else None

    def crcs(self, game):
        """{frame: CRC} of the process's GAME-th network game."""
        path = os.path.join(self.run_dir(), 'lan_crc_%d.txt' % game)
        with open(path) as f:
            return {int(a): b for a, b in (line.split() for line in f if line.endswith('\n'))}


def install(game):
    """The retail install, as retail.sh finds it."""
    steam = os.path.join(os.environ.get('RTS_HEADLESS_REAL_HOME') or os.path.expanduser('~'), '.local/share/Steam/steamapps/common')
    if sys.platform == 'darwin':
        steam = os.path.expanduser('~/Games')   # (as retail_guard.sh)
    if game == 'zh':
        return os.environ.get('RTS_RETAIL_ZH_DIR') or os.path.join(steam, 'Command & Conquer Generals - Zero Hour')
    return os.environ.get('RTS_RETAIL_GENERALS_DIR') or os.path.join(steam, 'Command and Conquer Generals')


def big_file(directory, name):
    """The bytes of NAME (any case) from the first .big below DIRECTORY that has it."""
    want = name.lower().encode('latin-1')
    for base, _, files in sorted(os.walk(directory)):
        for leaf in sorted(files):
            if not leaf.lower().endswith('.big'):
                continue
            with open(os.path.join(base, leaf), 'rb') as f:
                head = f.read(16)
                if head[:3] != b'BIG':
                    continue
                count, first = struct.unpack('>II', head[8:16])
                table, at = f.read(first), 0
                for _ in range(count):
                    offset, size = struct.unpack_from('>II', table, at)
                    end = table.index(b'\0', at + 8)
                    if table[at + 8:end].lower() == want:
                        f.seek(offset)
                        return f.read(size)
                    at = end + 1
    raise LanError('no %s in %s' % (name, directory))


def descendants(pid):
    """PID's descendants, deepest last (a process namespace of this test's own)."""
    children = {}
    for p in os.listdir('/proc'):
        if p.isdigit():
            try:
                with open('/proc/%s/stat' % p) as f:
                    parent = int(f.read().rsplit(')', 1)[1].split()[1])
            except (OSError, IndexError):
                continue
            children.setdefault(parent, []).append(int(p))
    out, todo = [], [pid]
    while todo:
        for c in children.get(todo.pop(0), []):
            out.append(c)
            todo.append(c)
    return out


SCALE = max(1.0, float(os.environ.get('RTS_W3D_TEST_TIME_SCALE') or 1))


def until(what, condition, seconds=60, every=0.1):
    """CONDITION's value once true; LanError after SECONDS."""
    end = time.monotonic() + seconds * SCALE
    while True:
        value = condition()
        if value:
            return value
        if time.monotonic() > end:
            raise LanError('%s: not within %g s' % (what, seconds))
        time.sleep(every)
