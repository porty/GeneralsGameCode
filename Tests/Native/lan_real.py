"""One machine's half of a LAN game between two real machines (docs/lan-mac-linux-test.md):

    lan_real.py zh|generals EXE ROOT linux|macos ADDRESS PHASES [KEY=VALUE ...]

EXE is native_w3d_engine[_generals], ADDRESS this machine's own on the local
network. The same command runs on the other machine with the other side's name,
the same PHASES and options, within wait= seconds (default 1800) of this one.
Each side drives one client through the game's own menus (Headless/w3d_lan.cpp,
lan_test.py's Player), hidden and silent, its files only below ROOT. The two
sides know of each other only what the game shows: the names in the lobby, chat
lines ("@TAG", repeated until the other's is read), the game list, the slots.

PHASES, separated by commas, in the lobby, one after another:
    lobby            each sees the other; a chat line each way
    match-SIDE       SIDE hosts; both players' bots build and fight until logic
                     frame frames= (18000: 10 minutes), then the guest leaves
                     by the menu (leave=host: the host)
    ai-SIDE          the same with a computer player on each side's team
                     (aiframes=, aimap=, ai=2..4: easy to brutal). The bots alone
                     spend all their money on sites they never finish: here they
                     give an order each botevery=60 logic frames, and the
                     computer players fight
    regame-SIDE      the guest leaves the setup screen, SIDE closes its game and
                     opens another at once, the guest joins that one; both leave
    map-SIDE         SIDE hosts a user map the other lacks (mapframes=1500)
Each match leaves ROOT/keep/GAME-PHASE-OWNSIDE.rep and .crc (the CRC of each
logic frame), pictures and the client's log. matchmap=NAME: the map of the
matches (Tournament Desert, and Winter Wolf when the Linux side hosts).

    lan_real.py rehearse zh|generals EXE ROOT PHASES [KEY=VALUE ...]

plays both halves here, in lan_net.py's private network (Linux).

    lan_real.py listen SECONDS

prints who sends to UDP port 8086 here and to which address (no client may run
on this machine then).

    lan_real.py compare KEEP

compares the two sides' .crc files and recordings in the folder KEEP.

    lan_real.py replays BIN KEEP ROOT

plays each recording in KEEP without a window (BIN: the folder with
native_headless_engine and native_headless_engine_generals), two at a time,
and compares the CRC after every logic frame with what both sides had live.

Traffic: UDP 8086 (broadcasts, and to the other) and 8088 (to the other).
Exit: 0, 1 (a check failed).
"""
import glob
import os
import shutil
import socket
import subprocess
import sys
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lan_test  # noqa: E402
from lan_net import LanError, big_file, install, until  # noqa: E402
from lan_test import GAME, HUMAN, LOBBY, Player, below, check, note, soon, tga, unpacked  # noqa: E402

NAMES = {'linux': 'LinuxBox', 'macos': 'MacBook'}
SCORE = 'ScoreScreen.wnd:'
MAPS = 'LanMapSelectMenu.wnd:'
MESSAGE_OK = 'MessageBox.wnd:ButtonOk'


def start_client_linux(game, exe, root, user_data, fd, log):
    """The engine with the whole file system read-only but ROOT, in this machine's network, no display and no
    sound server in reach (/run/user covered)."""
    env = {k: v for k, v in os.environ.items() if not k.startswith('RTS_') and k not in ('DISPLAY', 'WAYLAND_DISPLAY', 'PULSE_SERVER')}
    env.update(RTS_W3D_LAN=str(fd), RTS_W3D_USER_DATA=user_data, RTS_HEADLESS_ISOLATION='off', ALSOFT_DRIVERS='null', SDL_AUDIO_DRIVER='dummy')
    env.setdefault('LP_NUM_THREADS', '4')
    args = ['bwrap', '--ro-bind', '/', '/', '--dev', '/dev', '--proc', '/proc', '--tmpfs', '/run/user', '--tmpfs', '/tmp',
            '--bind', root, root, '--die-with-parent', '--', exe, '--data', install(game), '--root', root, '--frames', '30',
            '--asset-baseline', os.path.join(HERE, 'retail_asset_errors_%s.txt' % game)]
    return subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, env=env, pass_fds=[fd])


class Me(Player):
    """This machine's client and its player."""

    def __init__(self, game, exe, root, side, user_data):
        self.host, self.game, self.label, self.name = None, game, side, NAMES[side]
        self.out = os.path.join(root, side)
        os.makedirs(self.out, exist_ok=True)
        self.log = os.path.join(self.out, 'client.log')
        self.seen, self.buffer, self.told = [], b'', []
        mine, theirs = socket.socketpair()
        os.set_inheritable(theirs.fileno(), True)
        if sys.platform == 'darwin':
            from lan_real_macos import start_client_macos as start_client
        else:
            start_client = start_client_linux
        with open(self.log, 'wb') as log:
            self.process = start_client(game, exe, self.out, user_data, theirs.fileno(), log)
        theirs.close()
        self.socket = mine

    def ready(self, seconds=600):
        super(Player, self).ready(seconds)
        for text, count in lan_test.ALLOWED[''] + lan_test.ALLOWED['transfer']:
            self.do('allow', text, count)

    def kill(self):
        """What this script started: the client's process group's leader and what it tells of itself."""
        if self.process.poll() is None:
            self.process.kill()     # (bwrap --die-with-parent, and the engine ends when its socket closes)
            self.process.wait()

    def pick_map(self, players, name='', user=False):
        """The host's map: the first listed for PLAYERS at least whose name or path holds NAME. (Not Player's: the menu
        opens on the list the game's present map is in, which here is a user map, the first in the map cache.)"""
        self.click(GAME + 'ButtonSelectMap')
        until('the map list', lambda: self.window(MAPS + 'ListboxMap')['shown'], 30)
        self.click(MAPS + ('RadioButtonUserMaps' if user else 'RadioButtonSystemMaps'))
        self.do('frames', 10)
        names = {m['name'] for m in self.do('maps') if m['players'] >= players and m['multi'] and m['official'] != user
                 and name.lower() in (m['path'] + m['name']).lower()}
        rows = [i for i, r in enumerate(self.rows(MAPS + 'ListboxMap')) if any(n and n in ' '.join(r) for n in names)]
        if not rows:
            raise LanError('no map for %d players: %s in %s' % (players, name or 'any', self.rows(MAPS + 'ListboxMap')))
        self.do('row', MAPS + 'ListboxMap', rows[0])
        self.click(MAPS + 'ButtonOK')
        until('the host picks a map', lambda: name.lower() in self.setup()['map'].lower(), 15)

    def chat_new(self):
        """The chat lines not told yet, into the log."""
        lines = self.chat_seen()
        for line in lines:
            if line not in self.told and '@' not in line:
                self.told.append(line)
                note('%s reads: %s' % (self.label, line))
        return lines


class Half:
    def __init__(self, game, exe, root, side, address, options):
        self.game, self.side, self.options = game, side, options
        self.other_side = 'macos' if side == 'linux' else 'linux'
        self.root = root
        self.keep = os.path.join(root, 'keep')
        os.makedirs(self.keep, exist_ok=True)
        user = os.path.join(root, 'user-' + side)
        shutil.rmtree(user, ignore_errors=True)
        os.makedirs(user)
        with open(os.path.join(user, 'Options.ini'), 'w') as f:
            f.write('IPAddress = %s\r\n' % address)
        for name, data in map_files(game, side).items():
            path = os.path.join(user, 'Maps', map_leaf(side), name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as f:
                f.write(data)
        self.address = address
        self.other = NAMES[self.other_side]
        self.games = 0
        self.wait = float(options.get('wait', 1800))
        self.me = Me(game, exe, root, side, user)

    def option(self, name, otherwise):
        value = self.options.get(name)
        return type(otherwise)(value) if value is not None else otherwise

    # ---- in step with the other side, through the lobby's chat
    def meet(self, tag, seconds=None):
        """Both are in the lobby and at TAG: a line of the lobby's chat each, said again until the other's is read."""
        me, mark = self.me, '@%s-%s' % (tag, self.game)
        end = time.monotonic() + (seconds or self.wait)
        said = 0.0
        while True:
            if any(mark in line and self.other in line for line in me.chat_seen()):
                break
            if time.monotonic() > end:
                raise LanError('%s: the other side never came to %s; the lobby shows %s, the chat %s' % (self.side, tag, me.players_seen(), me.chat_seen()[-4:]))
            if time.monotonic() - said > 4:
                me.chat(mark)
                said = time.monotonic()
            time.sleep(0.5)
        for _ in range(3):      # (it may not have read mine yet, and one can be lost)
            me.chat(mark)
            time.sleep(1)
        note('%s: both are at %s' % (self.side, tag))

    def screen(self, name):
        """A picture of the client, among what is kept."""
        self.me.do('shot', name)
        for path in glob.glob(os.path.join(glob.escape(self.me.run_dir()), '**', name + '.png'), recursive=True):
            shutil.copy(path, os.path.join(self.keep, '%s-%s-%s.png' % (self.game, name, self.side)))

    # ---- phases
    def lobby(self, _):
        me = self.me
        start = time.monotonic()
        until('%s sees %s in the lobby' % (self.side, self.other), lambda: self.other in me.players_seen(), self.wait, 0.5)
        note('%s sees %s after %.1f s in the lobby' % (self.side, me.players_seen(), time.monotonic() - start))
        self.meet('lobby')
        line = 'Hello from %s, é Привет' % self.side
        me.chat(line)
        want = 'Hello from %s, é Привет' % self.other_side
        check(soon(lambda: any(want in x and self.other in x for x in me.chat_seen()), 30), '%s reads the chat line of %s, whole (%s)' % (
            self.side, self.other, [x for x in me.chat_seen() if 'Hello' in x]))
        self.screen('lobby')
        time.sleep(5)

    def join_game(self):
        """The other's game joined, whatever refuses it on the way noted."""
        me = self.me
        def listed():
            return [i for i, n in enumerate(me.games_seen()) if n.startswith(self.other)]
        end = time.monotonic() + 300
        while True:
            rows = until('%s sees the game of %s' % (self.side, self.other), listed, max(1, end - time.monotonic()), 0.3)
            try:
                me.do('row', LOBBY + 'ListboxGames', rows[0])
                me.click(LOBBY + 'ButtonJoin')
            except LanError as error:
                note('%s: %s' % (self.side, error))
            def outcome():
                s = me.state()
                if s['box']:
                    return s['box']
                return 'in' if s['settled'] and s['top'].lower() == 'menus/langameoptionsmenu.wnd' else None
            try:
                got = until('an answer to the join', outcome, 15, 0.2)
            except LanError:
                got = 'no answer'
            if got == 'in':
                return
            note('%s: the join: %r' % (self.side, got))
            if got != 'no answer':
                me.click(MESSAGE_OK)
            if time.monotonic() > end:
                raise LanError('%s: cannot join (%r)' % (self.side, got))

    def set_up(self, host, tag, map_name='', user=False, ai=False):
        """Both in the game HOST hosts, its settings made; the "different build" lines."""
        me, hosting = self.me, host == self.side
        self.meet(tag)
        if hosting:
            me.host_game()
            if ai or map_name:
                me.pick_map(4 if ai else 2, map_name, user=user)
                note('%s: the map is %s' % (self.side, me.setup()['map']))
            if me.window(GAME + 'ComboBoxStartingCash')['exists']:
                me.pick('ComboBoxStartingCash', 50000)
            until('%s joins' % self.other, lambda: me.slot(1)['state'] == HUMAN and me.slot(1)['name'] == self.other, 300, 0.3)
        else:
            self.join_game()
        # (The host says it to all in the game, so it names the guest on both sides.)
        guest = self.other_side if hosting else self.side
        warning = '%s is running a different build (%s)' % (NAMES[guest], {'macos': 'macOS', 'linux': 'Linux'}[guest])
        got = soon(lambda: any(warning in line for line in me.chat_seen()), 20)
        check(got or self.options.get('samebuild'), '%s, %s, is told: "%s ..." (%s)' % (self.side, 'the host' if hosting else 'the guest', warning, me.chat_seen()[-4:]))
        mine = 0 if hosting else 1
        faction = self.option('%sfaction' % self.side, 1 if hosting else 3)
        me.pick('ComboBoxPlayerTemplate%d' % mine, me.window(GAME + 'ComboBoxPlayerTemplate%d' % mine)['data'][faction])
        if ai:
            me.pick('ComboBoxTeam%d' % mine, mine)
            if hosting:
                for i in (2, 3):
                    me.pick('ComboBoxPlayer%d' % i, self.option('ai', lan_test.MEDIUM))
                    me.pick('ComboBoxTeam%d' % i, i - 2)
        # Whoever is done says so; the guest accepts once the host has nothing left to change.
        def seen(mark):
            return any(mark in x and self.other in x for x in me.chat_seen())
        if hosting:
            until('the guest has chosen', lambda: seen('@chosen'), 120, 0.5)
            me.chat('@set')
        else:
            me.chat('@chosen')
            until('the host has chosen', lambda: seen('@set'), 120, 0.5)
        me.chat_new()
        self.screen(tag + '-setup')

    def start(self, host):
        me = self.me
        if host != self.side:
            me.click(GAME + 'ButtonStart')
        games = me.state()['games']
        if host == self.side:
            until('the guest accepts', lambda: me.slot(1)['accepted'], 60)
            me.chat_new()
            me.click(GAME + 'ButtonStart')
        until('%s plays' % self.side, lambda: me.state()['games'] > games, 300, 0.5)
        self.games += 1
        me.do('delay', 5)
        note('%s: the match begins (%s)' % (self.side, [(p['name'], p['side']) for p in me.do('players')]))

    def play(self, tag, frames, leaves, every=10):
        """The bot gives an order each EVERY logic frames. To logic frame FRAMES, a line in the log every 30 s, one chat line each; then LEAVES leaves by the menu."""
        me = self.me
        me.do('bot', {'linux': 11, 'macos': 12}[self.side] + 100 * self.games, every)
        chatted, told, pictured, last, since = False, 0.0, 0, 0, time.monotonic()
        stalled = 0.0
        while True:
            s = me.state()
            if s['mismatch'] or s['lastGame']['mismatch']:
                note('%s: MISMATCH seen by logic frame %d' % (self.side, s['frame']))
                break
            if not s['netGame'] or s.get('victory') or s.get('defeat'):
                note('%s: the match is decided by logic frame %d: %s' % (self.side, s['frame'] or last, s['lastGame']))
                break
            if s['frame'] != last:
                last, since = s['frame'], time.monotonic()
            elif time.monotonic() - since > 2:
                stalled = max(stalled, time.monotonic() - since)
                if s['disconnect']:
                    note('%s: the disconnect screen at frame %d' % (self.side, last))
                if time.monotonic() - since > 240:
                    raise LanError('%s: the match stands still at frame %d: %s' % (self.side, last, s['net']))
            if last > 300 and not chatted:
                chatted = True
                me.say('Good luck from %s é' % self.side)
            if time.monotonic() - told > 30:
                told = time.monotonic()
                note('%s: frame %d, %s' % (self.side, last, {k: s['net'][k] for k in ('runAhead', 'fps', 'router', 'inPackets', 'outPackets', 'inBytes', 'outBytes')}))
                note('%s: %s' % (self.side, [(p['name'], p['money'], p['objects'], p['structures']) for p in me.do('players')]))
                me.messages()
            if last // 6000 > pictured:
                pictured = last // 6000
                self.screen('%s-%d' % (tag, last))
            if last >= frames:
                break
            time.sleep(0.5)
        me.messages()
        note('%s: messages in the match: %s' % (self.side, me.seen))
        want = 'Good luck from %s é' % self.other_side
        check(any(want in m for m in me.seen), '%s reads the chat of %s in the match' % (self.side, self.other))
        me.seen = []
        self.screen(tag + '-end')
        note('%s: the bot: %s' % (self.side, me.do('bot', 0)))
        s = me.state()
        if leaves == self.side and s['netGame'] and not (s.get('victory') or s.get('defeat')):
            note('%s leaves by the menu at frame %d' % (self.side, s['frame']))
            me.leave_match()
        elif s['netGame'] and leaves != self.side:
            # The other's leaving wins the match; without it (a mismatch) this side leaves too.
            if soon(lambda: me.state().get('victory') or not me.state()['netGame'], 90):
                note('%s: %s' % (self.side, 'victory' if me.state()['lastGame']['victory'] else me.short()))
            else:
                me.leave_match()
        try:
            me.at('Menus/ScoreScreen.wnd', 120)
        except LanError:
            me.leave_match()
            me.at('Menus/ScoreScreen.wnd', 120)
        end = me.state()['lastGame']
        me.messages()
        note('%s: the end: %s, messages %s, longest standstill %.1f s' % (self.side, end, me.seen, stalled))
        check(not end['mismatch'], '%s saw no CRC mismatch' % self.side)
        self.screen(tag + '-score')
        self.save(tag)
        me.click(SCORE + 'ButtonOk')
        me.at('Menus/LanLobbyMenu.wnd')

    def save(self, tag):
        """The recording and the CRC of each frame, before the next match overwrites them."""
        base = os.path.join(self.keep, '%s-%s-%s' % (self.game, tag, self.side))
        reps = glob.glob(os.path.join(glob.escape(self.me.where()['user']), 'Replays', '00000000.rep'))
        if check(len(reps) == 1, '%s has a recording of the match' % self.side):
            shutil.copy(reps[0], base + '.rep')
        crcs = self.me.crcs(self.me.state()['games'])
        with open(base + '.crc', 'w') as f:
            f.writelines('%d %s\n' % item for item in sorted(crcs.items()))
        note('%s: %d logic frames, to %d; kept as %s' % (self.side, len(crcs), max(crcs), os.path.basename(base)))

    def match(self, host):
        tag = 'match-' + host
        self.set_up(host, tag, map_name=self.option('matchmap', {'macos': 'tournament desert', 'linux': 'winter wolf'}[host]))
        self.start(host)
        guest = 'macos' if host == 'linux' else 'linux'
        self.play(tag, self.option('frames', 18000), host if self.options.get('leave') == 'host' else guest)

    def ai(self, host):
        tag = 'ai-' + host
        if host == self.side:
            note('%s: official maps for four: %s' % (self.side, sorted(m['path'].split('/')[-1] for m in self.me.do('maps') if m['official'] and m['multi'] and m['players'] == 4)))
        self.set_up(host, tag, map_name=self.option('aimap', {'macos': 'tournament tundra', 'linux': 'lone eagle'}[host]), ai=True)
        self.start(host)
        self.play(tag, self.option('aiframes', 18000), 'macos' if host == 'linux' else 'linux', self.option('botevery', 60))

    def regame(self, host):
        me, hosting = self.me, host == self.side
        self.meet('regame-' + host)
        if hosting:
            me.host_game()
            until('%s joins' % self.other, lambda: me.slot(1)['name'] == self.other, 300, 0.1)
            until('%s leaves' % self.other, lambda: me.slot(1)['name'] != self.other, 120, 0.1)
            me.back(GAME)
            me.at('Menus/LanLobbyMenu.wnd')
            me.host_game()
            ok = soon(lambda: me.slot(1)['name'] == self.other, 120)
            check(ok, "the guest is in the host's next game (%s)" % [s['name'] for s in me.setup()['slots'][:2]])
            until('%s leaves' % self.other, lambda: me.slot(1)['name'] != self.other, 120)
            me.back(GAME)
        else:
            self.join_game()
            time.sleep(3)
            me.back(GAME)
            me.at('Menus/LanLobbyMenu.wnd')
            time.sleep(self.option('regamewait', 1.0))
            self.join_game()
            check(soon(lambda: me.setup() and [s['name'] for s in me.setup()['slots'][:2]] == [self.other, me.name], 30), "the guest is in the host's next game")
            time.sleep(5)
            me.back(GAME)
        me.at('Menus/LanLobbyMenu.wnd')

    def map(self, host):
        me, tag = self.me, 'map-' + host
        leaf = map_leaf(host)
        had = below(me.where()['user'])
        self.set_up(host, tag, map_name=leaf, user=True)
        lacks = [not s['hasMap'] for s in me.setup()['slots'][:2]]
        check(lacks == [False, True], '%s knows that the guest lacks the map %s (%s)' % (self.side, leaf, lacks))
        self.start(host)
        if host != self.side:
            new = {k: v for k, v in below(me.where()['user']).items() if had.get(k) != v}
            for name, data in map_files(self.game, host).items():
                got = new.get(('maps/%s/%s' % (leaf, name)).lower())
                check(got == data, '%s has %s (%d bytes) as the host has it' % (self.side, name, len(data)))
            for path in (os.path.join(me.where()['user'], 'Maps', leaf),):
                if os.path.isdir(path):
                    shutil.copytree(path, os.path.join(self.keep, 'maps-received', leaf), dirs_exist_ok=True)
        self.play(tag, self.option('mapframes', 1500), 'macos' if host == 'linux' else 'linux')

    def run(self, phases):
        me = self.me
        me.ready()
        note('%s: the client is at the main menu, address %s' % (self.side, self.address))
        me.to_lobby(me.name)
        lan_ip = me.state()['lan']
        note('%s: in the lobby as %s' % (self.side, lan_ip['name']))
        for phase in phases:
            kind, _, host = phase.partition('-')
            note('%s: ---- %s' % (self.side, phase))
            try:
                {'lobby': self.lobby, 'match': self.match, 'ai': self.ai, 'regame': self.regame, 'map': self.map}[kind](host)
            except LanError as error:
                traceback.print_exc()
                check(False, '%s: %s: %s' % (self.side, phase, error))
                self.screen(phase + '-failure')
                note('%s: %s' % (self.side, me.short()))
                self.to_the_lobby()
        me.back()
        me.at('Menus/MainMenu.wnd')
        status = me.done()
        check(status == 0, '%s ends cleanly (%s)' % (self.side, status if status == 0 else me.tail()))
        bad = me.complaints()
        check(not bad, "%s's log has no crash%s" % (self.side, ': ' + ' | '.join(bad[:4]) if bad else ''))

    def to_the_lobby(self):
        """Back to the lobby from wherever a failed phase ended."""
        me = self.me
        for _ in range(6):
            s = me.state()
            top = s['top'].lower()
            if s['box']:
                me.click(MESSAGE_OK)
            elif s['netGame']:
                self.save('failed-%d' % self.games)
                me.leave_match()
                me.at('Menus/ScoreScreen.wnd', 120)
            elif 'scorescreen' in top:
                me.click(SCORE + 'ButtonOk')
            elif 'langameoptions' in top:
                if me.window(MAPS + 'ButtonBack')['enabled']:
                    me.click(MAPS + 'ButtonBack')
                me.back(GAME)
            elif 'lanlobby' in top:
                return
            time.sleep(3)


def map_leaf(side):
    return 'LAN Map of %s' % side


def map_files(game, side):
    """SIDE's user map and all that goes with it, the same bytes on both machines (the installs are equal)."""
    data = unpacked(big_file(install(game), 'maps\\Tournament Desert\\Tournament Desert.map'))
    label = {'linux': b'MAP:LanTestLinux', 'macos': b'MAP:LanTestMacOS'}[side]
    assert b'MAP:TourneyArena' in data
    leaf = map_leaf(side)
    return {
        leaf + '.map': data.replace(b'MAP:TourneyArena', label),
        leaf + '.tga': tga(128, 128),
        'map.ini': b'Object AmericaCommandCenter\r\n  BuildCost = %d\r\n  VisionRange = 321.0\r\nEnd\r\n' % {'linux': 777, 'macos': 888}[side],
        'map.str': label + b'\r\n"The LAN test of %s"\r\nEND\r\n' % side.encode(),
        'readme.txt': b'Read me.\r\n' * 500,
    }


def rehearse(game, exe, root, phases, options):
    """Both halves here, each in a machine (network namespace) of a private network."""
    from lan_net import CLONE_NEWNET, Net, _call, _drop_capabilities, enter
    enter()
    os.makedirs(root, exist_ok=True)
    net, halves = Net(), []
    for i, side in enumerate(('linux', 'macos')):
        host = net.host(side, '10.77.0.%d/24' % (i + 1))
        def inside(fd=host.fd):
            _call('setns', fd, CLONE_NEWNET)
            _drop_capabilities()
        halves.append(subprocess.Popen([sys.executable, '-I', os.path.abspath(__file__), game, exe, root, side, '10.77.0.%d' % (i + 1), phases,
                                        'samebuild=1'] + options, preexec_fn=inside, pass_fds=[host.fd]))
    return 1 if any([p.wait() for p in halves]) else 0


def listen(seconds):
    """Each kind of datagram to port 8086: from, to (the address in its header), size, how many."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.IPPROTO_IP, getattr(socket, 'IP_PKTINFO', 8), 1)    # (Linux: 8)
    s.bind(('0.0.0.0', 8086))
    seen, end = {}, time.monotonic() + seconds
    while time.monotonic() < end:
        s.settimeout(max(0.01, end - time.monotonic()))
        try:
            data, control, _, source = s.recvmsg(2048, 256)
        except socket.timeout:
            break
        to = [socket.inet_ntoa(c[2][8:12]) for c in control if c[0] == socket.IPPROTO_IP]
        kind = (source[0], source[1], ' '.join(to), len(data))
        if kind not in seen:
            print('listen: from %s:%d to %s, %d bytes' % kind, flush=True)
        seen[kind] = seen.get(kind, 0) + 1
    for kind, count in sorted(seen.items()):
        print('listen: %d x from %s:%d to %s, %d bytes' % ((count,) + kind))
    return 0 if seen else 1


def compare(keep):
    """The CRC of each logic frame and the commands recorded, side against side."""
    bad = 0
    for mine in sorted(glob.glob(os.path.join(glob.escape(keep), '*-linux.crc'))):
        tag, tables, tapes = os.path.basename(mine)[:-len('-linux.crc')], [], []
        for side in ('linux', 'macos'):
            base = os.path.join(keep, '%s-%s' % (tag, side))
            if not os.path.exists(base + '.crc'):
                print('compare: %s: no .crc of %s' % (tag, side))
                break
            with open(base + '.crc') as f:
                tables.append(dict(line.split() for line in f))
            with open(base + '.rep', 'rb') as f:
                tapes.append(f.read()[512:-13])     # (without the header and the last, local command)
        else:
            both = sorted(set(tables[0]) & set(tables[1]), key=int)
            wrong = [f for f in both if tables[0][f] != tables[1][f]]
            common = min(map(len, tapes))
            head = next((i for i in range(common) if tapes[0][i] != tapes[1][i]), common)
            print('compare: %s: %d logic frames in common (to %s; linux %d, macos %d): %s; the recordings %s' % (
                tag, len(both), both[-1] if both else '-', len(tables[0]), len(tables[1]),
                'all CRCs equal' if both and not wrong else '%d DIFFER, the first at frame %s' % (len(wrong), wrong[:1]),
                'are the same commands (%d bytes)' % common if tapes[0] == tapes[1] else 'have %d of %s bytes in common from the start' % (head, [len(t) for t in tapes])))
            bad += bool(wrong) or not both
    return 1 if bad else 0


def replay_one(bins, keep, root, rep):
    """One line about the playback of the recording REP; whether it is as it should be."""
    name = os.path.basename(rep)[:-4]
    game, tag, side = name.split('-', 1)[0], name.split('-', 1)[1].rpartition('-')[0], name.rpartition('-')[2]
    out = os.path.join(root, name)
    maps = os.path.join(out, 'maps')
    shutil.rmtree(out, ignore_errors=True)
    args = []
    if tag.startswith('map-'):
        host = tag[4:]
        for leaf, data in map_files(game, host).items():
            os.makedirs(os.path.join(maps, map_leaf(host)), exist_ok=True)
            with open(os.path.join(maps, map_leaf(host), leaf), 'wb') as f:
                f.write(data)
        args = ['--maps', maps]
    exe = os.path.join(bins, 'native_headless_engine' + ('_generals' if game == 'generals' else ''))
    os.makedirs(out, exist_ok=True)
    p = subprocess.run(['sh', os.path.join(HERE, 'retail.sh'), game, exe, out, 'replay-file', rep] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       stdin=subprocess.DEVNULL, env=dict(os.environ, RTS_REPLAY_CRC_EVERY_FRAME='1'))
    lines = p.stdout.decode('utf-8', 'replace').splitlines()
    # (The playback names a frame from 0, the match's list from 1.)
    played = {str(int(x.split()[2]) + 1): x.split()[3][2:] for x in lines if x.startswith('crc-every: frame ')}
    said = [x for x in lines if x.startswith('replay: played')] or lines[-1:]
    against, good = [], 'no CRC mismatch' in ' '.join(said)
    for live in ('linux', 'macos'):
        with open(os.path.join(keep, '%s-%s-%s.crc' % (game, tag, live))) as f:
            table = dict(x.split() for x in f)
        both = sorted(set(table) & set(played), key=int)
        wrong = [f for f in both if table[f] != played[f]]
        against.append('%s live %d of %d%s' % (live, len(both) - len(wrong), len(both), ', first off at %s' % wrong[0] if wrong else ''))
        good = good and bool(both) and not wrong
    return good, '%s %s: exit %d, %s; equal frames: %s' % ('ok  ' if good else 'FAIL', name, p.returncode, ' '.join(said), '; '.join(against))


def replays(bins, keep, root):
    from concurrent.futures import ThreadPoolExecutor
    bins, keep, root = (os.path.realpath(p) for p in (bins, keep, root))
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(lambda rep: replay_one(bins, keep, root, rep), sorted(glob.glob(os.path.join(glob.escape(keep), '*.rep')))))
    for _, line in results:
        print('replays: ' + line)
    return 0 if results and all(good for good, _ in results) else 1


def main():
    if len(sys.argv) == 5 and sys.argv[1] == 'replays':
        return replays(*sys.argv[2:])
    if len(sys.argv) == 3 and sys.argv[1] == 'listen':
        return listen(float(sys.argv[2]))
    if len(sys.argv) == 3 and sys.argv[1] == 'compare':
        return compare(sys.argv[2])
    if len(sys.argv) >= 6 and sys.argv[1] == 'rehearse':
        return rehearse(sys.argv[2], os.path.abspath(sys.argv[3]), os.path.abspath(sys.argv[4]), sys.argv[5], sys.argv[6:])
    if len(sys.argv) < 7 or sys.argv[4] not in NAMES:
        print(__doc__)
        return 2
    game, exe, root, side, address, phases = sys.argv[1:7]
    options = dict(a.split('=', 1) for a in sys.argv[7:])
    root = os.path.realpath(root)
    os.makedirs(root, exist_ok=True)
    half = Half(game, os.path.abspath(exe), root, side, address, options)
    try:
        half.run(phases.split(','))
    except Exception as error:   # noqa: BLE001
        traceback.print_exc()
        check(False, '%s: %s: %s' % (side, type(error).__name__, error))
    finally:
        half.me.kill()
        for copy in glob.glob(os.path.join(glob.escape(half.me.out), 'run-*', 'install')):
            shutil.rmtree(copy, ignore_errors=True)
        shutil.copy(half.me.log, os.path.join(half.keep, '%s-%s-client.log' % (game, side)))
    print('lan_real: %s: %s' % (side, 'PASS' if lan_test.failures == 0 else 'FAILED: %d check(s)' % lan_test.failures), flush=True)
    return 1 if lan_test.failures else 0


if __name__ == '__main__':
    sys.exit(main())
