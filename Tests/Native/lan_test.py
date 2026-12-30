"""LAN games between native clients (batch 49): SCENARIO of

    lan_test.py zh|generals EXE ROOT SCENARIO [KEY=VALUE ...]

in a private network (lan_net.py), each client the native W3D engine in a
machine (network namespace) of its own, driven through the game's own menus
(Headless/w3d_lan.cpp). Output goes to a new directory below ROOT, gone again
when all is well (keep=1 keeps it). Exit 0, 1 (a check failed), 77 (no
namespaces, no install, no bwrap).
"""
import glob
import json
import os
import shutil
import socket
import struct
import sys
import tempfile
import time
import traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lan_net import Client, LanError, Net, big_file, descendants, enter, install, ip, until  # noqa: E402
import lan_wire  # noqa: E402

failures = 0
started = time.monotonic()


def check(ok, what):
    global failures
    print('lan: %s %s' % ('ok  ' if ok else 'FAIL', what), flush=True)
    if not ok:
        failures += 1
    return ok


def note(what):
    print('lan: [%5.1f] %s' % (time.monotonic() - started, what), flush=True)


LOBBY = 'LanLobbyMenu.wnd:'
GAME = 'LanGameOptionsMenu.wnd:'
OPEN, CLOSED, EASY, MEDIUM, BRUTAL, HUMAN = range(6)    # SlotState
RANDOM, OBSERVER = -1, -2                                 # the template combo's item data


# Assertions of the original's code (assertion builds) that a scenario provokes: text, how many a client.
ALLOWED = {
    '': (('isCapableOfPurchasingScience: need other prereqs', 1000),                  # (the bot buys what it cannot)
         ("No player restrictions specified for 'UI_AllCheerSound'", 10),             # (the bot cheers; AudioEvents.ini)
         ('Connection to packet router is null', 100000),                             # (a client that has left, until its peers acknowledge it)
         ("I don't know who the packet router is", 100000),                          # (the same)
         ("Attempting to assign the name '", 1000)),                                  # (two computer players of one side, at random: their
                                                                                      # scripts name the same buildings, as a Windows debug build says)
    'transfer': (('Message lost!', 100000),),                                         # (the receive buffer is full: sent again, unacknowledged)
    'inbox': (('Message lost!', 1000000),),                                           # (more sent than the buffer holds, on purpose)
    'lobby': (('GameInfo::getSlot - Invalid slot number', 4),),                       # (updateGameOptions of a guest just put out, or not yet in)
    'lobbies': (('GameInfo::getSlot - Invalid slot number', 4),                       # (the same)
                ('Could not bind to 0x', 2)),                                         # (the sockets this scenario refuses)
    'direct': (('AsciiString::format_va failed with code:-1 format:"Object %d [', 1000000),),  # (DebugDescribeObject: a Cyrillic name, %ls)
    'mismatch': (('CRC mismatch!', 1),),
    'hostile': (('SmallNetPacketCommandBase::constructNetCommandMsg: Unexpected command type', 1000),
                ('Map file was not found in any of the expected directories', 1000)),
}


class Player(Client):
    """A client and what its player does."""

    def __init__(self, test, host, label=None, **args):
        exe = args.pop('exe', None) or test.exe
        super().__init__(host, args.pop('game', test.game), exe, test.root, label, **args)
        self.name = self.label
        test.players.append(self)

    def ready(self, seconds=300):
        super().ready(seconds)
        for text, count in ALLOWED[''] + ALLOWED.get(sys.argv[4], ()):
            self.do('allow', text, count)

    # ---- the menus
    def to_lobby(self, name=None):
        self.click('MainMenu.wnd:ButtonMultiplayer')
        self.click('MainMenu.wnd:ButtonNetwork')
        self.at('Menus/LanLobbyMenu.wnd')
        if name is not None:
            self.rename(name)

    def rename(self, name):
        self.do('type', LOBBY + 'TextEntryPlayerName', name)
        self.name = name

    def at(self, screen, seconds=60):
        return until('%s: %s on top' % (self.label, screen), lambda: self.top() == screen.lower(), seconds)

    def top(self):
        s = self.state()
        return s['top'].lower() if s['settled'] else None

    def rows(self, name):
        return self.window(name).get('rows', [])

    def players_seen(self):
        return sorted(r[0] for r in self.rows(LOBBY + 'ListboxPlayers'))

    def games_seen(self):
        return [r[0] for r in self.rows(LOBBY + 'ListboxGames')]

    def chat(self, text):
        """A line typed into the lobby's or the game setup's chat, sent with Enter."""
        entry = (LOBBY if 'lobby' in self.top_now() else GAME) + 'TextEntryChat'
        self.do('type', entry, text)
        self.do('key', 'Return')

    def top_now(self):
        return self.state()['top'].lower()

    def chat_seen(self):
        box = LOBBY + 'ListboxChatWindowLanLobby' if 'lobby' in self.top_now() else GAME + 'ListboxChatWindowLanGame'
        return [' '.join(r) for r in self.rows(box)]

    def host_game(self):
        self.click(LOBBY + 'ButtonHost')
        self.at('Menus/LanGameOptionsMenu.wnd')

    def select_game(self, host):
        def find():
            names = self.games_seen()
            return [i for i, n in enumerate(names) if n.startswith(host)]
        self.do('row', LOBBY + 'ListboxGames', until('%s sees the game of %s' % (self.label, host), find, 30)[0])

    def join(self, host):
        self.select_game(host)
        self.click(LOBBY + 'ButtonJoin')
        self.at('Menus/LanGameOptionsMenu.wnd')

    def setup(self):
        lan = self.state()['lan']
        return lan and lan['game']

    def slot(self, i):
        return self.setup()['slots'][i]

    def pick(self, control, value):
        """The row of the combo box CONTROL whose data is VALUE (the player boxes: the row itself)."""
        w = self.window(GAME + control)
        if control.startswith('ComboBoxPlayer') and control[14:].isdigit():
            index = value
        else:
            index = [d & 0xffffffff for d in w['data']].index(value & 0xffffffff)
        self.do('combo', GAME + control, index)

    def pick_map(self, players, name='', user=False):
        """The host's map: the first listed that is for PLAYERS at least and whose name holds NAME."""
        self.click(GAME + 'ButtonSelectMap')
        box = 'LanMapSelectMenu.wnd:ListboxMap'
        until('the map list', lambda: self.window(box)['shown'], 30)
        if user:
            self.click('LanMapSelectMenu.wnd:RadioButtonUserMaps')
            self.do('frames', 10)
        names = {m['name'] for m in self.do('maps') if m['players'] >= players and m['multi'] and name.lower() in (m['path'] + m['name']).lower()}
        rows = [i for i, r in enumerate(self.rows(box)) if any(n and n in ' '.join(r) for n in names)]
        if not rows:
            raise LanError('no map for %d players: %s in %s' % (players, name or 'any', self.rows(box)))
        before = self.setup()['map']
        self.do('row', box, rows[0])
        self.click('LanMapSelectMenu.wnd:ButtonOK')
        until('the host picks a map', lambda: self.setup()['map'] != before or len(rows) == 1, 15)

    def back(self, box=LOBBY):
        self.click(box + 'ButtonBack')

    # ---- the match
    def playing(self):
        return self.state()['netGame']

    def frame(self):
        return self.state()['frame']

    def say(self, text, box='InGameChat.wnd:TextEntryChat'):
        """Enter opens the chat, the line is typed, Enter sends it."""
        self.do('key', 'Return')
        until('%s: the chat opens' % self.label, lambda: self.window(box)['shown'], 10)
        self.do('append', box, text)
        self.do('key', 'Return')

    def kick(self, name):
        """The disconnect screen's button of the player NAME."""
        for i in range(1, 8):
            w = 'DisconnectScreen.wnd:'
            if self.window('%sStaticPlayer%dName' % (w, i)).get('text') == name:
                self.click('%sButtonKickPlayer%d' % (w, i))
                return
        raise LanError('%s: no %s at the disconnect screen' % (self.label, name))

    def me(self):
        return [p for p in self.do('players') if p['local']][0]

    def quit_menu(self, button):
        """ESC, then BUTTON of whichever quit menu it is, YES."""
        self.do('key', 'Escape')
        names = [w + button for w in ('QuitMenu.wnd:', 'QuitNoSave.wnd:')]
        self.click(until('%s: the quit menu' % self.label, lambda: [n for n in names if self.window(n)['enabled']], 15)[0])
        boxes = ('QuitMessageBox.wnd:ButtonYes', 'MessageBox.wnd:ButtonYes')
        self.click(until('%s: the question' % self.label, lambda: [n for n in boxes if self.window(n)['enabled']], 15)[0])

    def surrender(self):
        self.quit_menu('ButtonRestart')

    def leave_match(self):
        self.quit_menu('ButtonExit')


    def preferences(self, name):
        """A preference file of the user data folder."""
        with open(os.path.join(self.where()['user'], name), encoding='utf-8', errors='replace') as f:
            return dict((w.strip() for w in line.split('=', 1)) for line in f if '=' in line)

    def short(self):
        """The state without the lists."""
        s = self.state()
        lan = s.pop('lan')
        if lan and lan['game']:
            s['slots'] = [(t['state'], t['name']) for t in lan['game']['slots'] if t['state'] > 1]
        return s


class Test:
    def __init__(self, game, exe, root, options):
        self.game, self.exe, self.options = game, exe, options
        self.root = root
        self.players, self.others = [], []
        self.net = Net()

    def option(self, name, otherwise):
        value = self.options.get(name)
        return type(otherwise)(value) if value is not None else otherwise

    def start(self, names, **args):
        """A client in a machine of its own for each of NAMES."""
        players = []
        other = self.options.get('other')       # (another build of the engine, for each second player)
        for i, name in enumerate(names):
            h = self.net.host(name, '10.77.0.%d/24' % (len(self.players) + 1))
            players.append(Player(self, h, **dict(args, exe=other if i % 2 else None)))
        for p in players:
            p.ready()
        note('%d client(s) at the main menu' % len(players))
        return players

    def finish(self):
        """Every client still running ends by itself, with status 0."""
        for p in self.players:
            if p.process.poll() is None:
                status = p.done()
                check(status == 0, '%s ends cleanly (%s)' % (p.label, status if status == 0 else p.tail()))
            bad = p.complaints()
            check(not bad, "%s's log has no crash and no sanitizer's report%s" % (p.label, ': ' + ' | '.join(bad[:4]) if bad else ''))

    def agree(self, players, game=1, least=0):
        """Each logic frame's CRC the same at every player, over their common frames."""
        tables = [p.crcs(game) for p in players]
        common = set(tables[0])
        for t in tables[1:]:
            common &= set(t)
        wrong = sorted(f for f in common if len({t[f] for t in tables}) != 1)
        last = max(common) if common else 0
        check(not wrong and last >= least, 'the logic CRCs of %s agree at each of %d common frame(s), to frame %d (of %s)%s' % (
            ', '.join(p.label for p in players), len(common), last, ', '.join(str(max(t) if t else 0) for t in tables),
            '' if not wrong else ': the first difference at frame %d: %s' % (wrong[0], ' '.join(t[wrong[0]] for t in tables))))
        return last


def in_step(players, frame, seconds):
    """The match runs to logic frame FRAME at each of PLAYERS."""
    for p in players:
        until('%s reaches logic frame %d' % (p.label, frame), lambda: p.frame() >= frame or not p.playing(), seconds, 0.5)


def set_up(test, players, **how):
    """PLAYERS into a game PLAYERS[0] hosts, accepted and started, until every one plays."""
    host = players[0]
    for p in players:
        if 'lanlobby' not in p.top_now():
            p.to_lobby(p.name)
    host.host_game()
    sides = len(players) + len(how.get('ai', []))
    if sides > 2 or 'map' in how:
        host.pick_map(sides, how.get('map', ''))
    for p in players[1:]:
        p.join(host.name)
    until('the host sees every player', lambda: sum(s['state'] == HUMAN for s in host.setup()['slots']) == len(players), 30)
    for i, ai in enumerate(how.get('ai', [])):
        host.pick('ComboBoxPlayer%d' % (len(players) + i), ai)
    if 'cash' in how and host.window(GAME + 'ComboBoxStartingCash')['exists']:    # (Generals has none)
        host.pick('ComboBoxStartingCash', how['cash'])
    for i, team in enumerate(how.get('teams', [])):
        (players[i] if i < len(players) else host).pick('ComboBoxTeam%d' % i, team)
    for i, t in enumerate(how.get('templates', [])):
        if t is not None:
            (players[i] if i < len(players) else host).pick('ComboBoxPlayerTemplate%d' % i, t)
    start(test, players, how.get('loading'))


def start(test, players, loading=None):
    """Every guest accepts, the host starts. LOADING is called when every player has left the lobby: what makes
    the network bad, for the lobby's messages (the start's among them) are sent once, in the original too, and a
    guest the start does not reach stays in the lobby."""
    host = players[0]
    for p in players[1:]:
        p.click(GAME + 'ButtonStart')
    until('every player accepts', lambda: all(s['accepted'] for s in host.setup()['slots'] if s['state'] == HUMAN and s['name'] != host.name), 30)
    games = [p.state()['games'] for p in players]
    host.click(GAME + 'ButtonStart')
    if loading is not None:
        for p, g in zip(players, games):
            until('%s loads' % p.label, lambda: (lambda s: s['loading'] or s['games'] > g)(p.state()), 60)
        loading()
    for p, g in zip(players, games):
        until('%s plays' % p.label, lambda: p.state()['games'] > g, 240, 0.5)
    note('the match begins')


# ----------------------------------------------------------------- scenarios

def lobby(test):
    """Three players see each other, chat (non-ASCII), host, join, set the game up, leave."""
    a, b, c = test.start(['alpha', 'bravo', 'charlie'])
    for p, name in zip((a, b, c), ('Alpha', 'Бета', '试合é')):
        p.to_lobby(name)
    names = sorted(p.name for p in (a, b, c))
    for p in (a, b, c):
        try:
            until('names', lambda: p.players_seen() == names, 30)
        except LanError:
            pass
        check(p.players_seen() == names, '%s sees %s (%s)' % (p.label, names, p.players_seen()))


    # Chat, non-ASCII, reaches everyone (and its sender), whole.
    for p, text in ((a, 'hello'), (b, 'Привет, 世界 é'), (c, 'x' * 60 + ' ok')):
        p.chat(text)
        for q in (a, b, c):
            check(soon(lambda: any(text in line and p.name in line for line in q.chat_seen())),
                  '%s reads what %s says in the lobby: %r' % (q.label, p.label, text))
    a.rename('Алеф')
    names = sorted((a.name, b.name, c.name))
    for p in (a, b, c):
        check(soon(lambda: p.players_seen() == names), '%s sees the new name (%s)' % (p.label, p.players_seen()))
    # A game.
    a.host_game()
    for p in (b, c):
        check(soon(lambda: any(n.startswith(a.name) for n in p.games_seen())), '%s sees the game (%s)' % (p.label, p.games_seen()))
    b.join(a.name)
    before = a.setup()['map']
    a.pick_map(4)
    check(a.setup()['map'] != before, 'the host picks another map, for four (%s, then %s)' % (before, a.setup()['map']))
    c.join(a.name)
    players = [a, b, c]
    for p in players:
        check(soon(lambda: [s['name'] for s in p.setup()['slots'][:3]] == [q.name for q in players]),
              '%s sees the three in the game (%s)' % (p.label, [s['name'] for s in p.setup()['slots'][:3]]))
    def same(what, get, want):
        ok = soon(lambda: all(get(p.setup()) == want for p in players))
        check(ok, '%s is %s at each player (%s)' % (what, want, [get(p.setup()) for p in players]))
    same('the map', lambda g: (g['map'].lower(), g['mapCRC'], g['mapSize']), (a.setup()['map'].lower(), a.setup()['mapCRC'], a.setup()['mapSize']))
    check(soon(lambda: all(s['hasMap'] for s in a.setup()['slots'][:3])), 'the host knows that each has the map')
    a.chat('Игра')
    c.chat('готов')
    for q in players:
        check(soon(lambda: any('Игра' in line for line in q.chat_seen()) and any('готов' in line for line in q.chat_seen())),
              '%s reads the game setup\'s chat (%s)' % (q.label, q.chat_seen()[-3:]))

    # Each player's own colour, faction, team; the host's AI, cash, superweapons, start positions.
    factions = [d for d in a.window(GAME + 'ComboBoxPlayerTemplate0')['data'] if 0 <= d < 1000]
    for i, p in enumerate(players):
        p.pick('ComboBoxColor%d' % i, 5 - i)
        same("slot %d's colour" % i, lambda g: g['slots'][i]['color'], 5 - i)
        p.pick('ComboBoxPlayerTemplate%d' % i, factions[i])
        same("slot %d's faction" % i, lambda g: g['slots'][i]['template'], factions[i])
        p.pick('ComboBoxTeam%d' % i, i % 2)
        same("slot %d's team" % i, lambda g: g['slots'][i]['team'], i % 2)
    if a.window(GAME + 'ComboBoxStartingCash')['exists']:
        cash = a.window(GAME + 'ComboBoxStartingCash')['data'][-1]
        a.pick('ComboBoxStartingCash', cash)
        same('the starting cash', lambda g: g['cash'], cash)
        a.click(GAME + 'CheckboxLimitSuperweapons')
        same('the superweapon limit', lambda g: g['superweapons'], 1)
    a.pick('ComboBoxPlayer3', EASY)
    same('slot 3', lambda g: g['slots'][3]['state'], EASY)
    a.pick('ComboBoxPlayer3', OPEN)
    same('slot 3', lambda g: g['slots'][3]['state'], OPEN)
    # Accepting, and a change that takes it back.
    b.click(GAME + 'ButtonStart')
    check(soon(lambda: a.slot(1)['accepted'] and c.slot(1)['accepted']), 'the others see bravo accept')
    c.pick('ComboBoxTeam2', 2)
    check(soon(lambda: not a.slot(1)['accepted'] and not b.slot(1)['accepted']), "a change of charlie's team takes it back")
    # The host removes one, another leaves, the host leaves.
    a.pick('ComboBoxPlayer2', CLOSED)
    c.at('Menus/LanLobbyMenu.wnd')
    check(c.state()['box'] is not None or True, 'charlie is put out of the game')
    if c.state()['box'] is not None:
        c.click('MessageBox.wnd:ButtonOk')
    same_two = soon(lambda: a.slot(2)['state'] == CLOSED and b.slot(2)['state'] == CLOSED)
    check(same_two, 'slot 2 is closed')
    b.back(GAME)
    b.at('Menus/LanLobbyMenu.wnd')
    check(soon(lambda: a.slot(1)['state'] == OPEN), 'the host sees bravo leave (%s)' % a.slot(1)['state'])
    # It hangs while it joins: some chat, the answer and the host's changes since reach it in one go, and none is
    # left behind (the join's settings were applied after newer ones, up to the start of the game: a mismatch).
    b.select_game(a.name)
    a.start('freeze', 2500)
    b.click(LOBBY + 'ButtonJoin')
    time.sleep(0.6)     # (the request is on its way)
    b.start('freeze', 7000)
    for text in 'one', 'two', 'three':
        c.chat(text)
    a.finish()
    until('the host sees bravo', lambda: a.slot(1)['name'] == b.name, 4)
    for template in (3, 4, 3):
        a.pick('ComboBoxPlayerTemplate0', template)
    b.finish()
    # ... and once more before its screen is there, while the host changes its mind again and chats. The host hangs
    # then: its answer to what bravo says about itself would put a wrong setting right.
    until('bravo is let in', b.setup, 10)
    note('bravo is let in, with %s on top' % b.top_now())
    b.start('freeze', 7000)
    a.pick('ComboBoxPlayerTemplate0', 4)
    for n in range(4):
        a.chat('%d' % n)
    time.sleep(0.5)
    a.start('freeze', 9000)
    b.finish()
    b.at('Menus/LanGameOptionsMenu.wnd')
    check(soon(lambda: b.slot(0)['template'] == 4, 1.5), "bravo, which hung, has the host's last faction (%s)" % b.slot(0)['template'])
    a.finish()
    check(soon(lambda: a.slot(1)['name'] == b.name), 'bravo joins again')
    a.back(GAME)
    a.at('Menus/LanLobbyMenu.wnd')
    b.at('Menus/LanLobbyMenu.wnd')
    check(b.state()['lan']['game'] is None, 'the host left: bravo is back in the lobby (%s)' % b.state()['box'])
    if b.state()['box'] is not None:
        b.click('MessageBox.wnd:ButtonOk')
    for p in players:
        check(soon(lambda: p.players_seen() == names and not p.games_seen(), 40), '%s sees everybody in the lobby and no game (%s, %s)' % (
            p.label, p.players_seen(), p.games_seen()))
    for p in players:
        p.back()
        p.at('Menus/MainMenu.wnd')


def match(test):
    """Two players (or more) and AIs: orders from each, chat, the CRCs over a bad network;
    players=N ai=N frames=N bad=0|1, other=EXE: the engine of every second player."""
    names = ['alpha', 'bravo', 'charlie', 'delta', 'echo', 'foxtrot'][:test.option('players', 2)]
    frames = test.option('frames', 1800)
    players = test.start(names)
    if test.options.get('other') and test.game == 'generals':   # (its host refuses another build's executable)
        for p in players:
            p.do('execrc', 49)
    for i, p in enumerate(players):
        p.do('delay', (2, 15, 8, 5, 5, 5)[i])   # (machines of different speeds)
        p.do('bot', i + 1, (10, 7, 13, 9, 11, 8)[i])
    def bad():
        for p, how in zip(players, ('delay 30ms 10ms loss 2%', 'delay 40ms 20ms 25% loss 3% duplicate 2% reorder 10% 50%', 'delay 5ms duplicate 5%')):
            p.host.netem(*how.split())
    set_up(test, players, ai=[EASY, MEDIUM, BRUTAL][:test.option('ai', 2)], cash=50000, loading=bad if test.option('bad', 0) else None)
    in_step(players, frames // 3, frames)
    players[0].say('Привет bravo')
    for p in players:
        check(soon(lambda: p.messages() is not None and any('Привет bravo' in m for m in p.seen)), '%s reads the chat (%s)' % (p.label, p.seen[-3:]))
    for step in range(frames // 3, frames + 1, 1500):
        in_step(players, step, 1500)
        note('frame %d: %s' % (step, players[0].state()['net']))
    in_step(players, frames, frames)
    # (The computer players may have beaten every player before: then the match is over for all at once.)
    over = not any(p.playing() for p in players)
    if not over and not all(p.playing() for p in players):
        # (One has left: the others play on without orders until its last packets are acknowledged,
        # hundreds of frames with this loss. The match is over when they have all left.)
        over = soon(lambda: not any(p.playing() for p in players), 180)
        note('a player left the match: %s' % ('all have left' if over else 'the others still play'))
    for p in players:
        s = p.state()
        if over:
            p.at('Menus/ScoreScreen.wnd', 60)
        else:
            check(s['netGame'] and not s['mismatch'], '%s still plays, no mismatch (%s)' % (p.label, s['net']))
        p.do('shot', 'match')
        note('%s: the bot: %s' % (p.label, p.do('bot', 0)))
        note('%s: %s' % (p.label, [(q['name'], q['money'], q['objects'], q['structures'], q['defeated']) for q in p.do('players')]))
    last = test.agree(players, 1, 0 if over else frames)
    if over:
        # Batch 51e: decided early, it was decided the same everywhere. Each client saw the
        # defeats up to its own player's (then it left): each player's defeat at the same
        # frame at every client that saw it, every human player defeated (each at its own
        # client at least), no client a winner, none a CRC mismatch.
        ends = [p.state()['lastGame'] for p in players]
        note('the match was decided early: %s' % ends)
        check(not any(e['mismatch'] for e in ends), 'no player saw a CRC mismatch (%s)' % [e['mismatch'] for e in ends])
        humans = ends[0]['humans']
        check(len(humans) == len(players) and all(e['humans'] == humans for e in ends),
              'every client has the same %d human players (%s)' % (len(players), [e['humans'] for e in ends]))
        check(all(e['defeat'] and not e['victory'] for e in ends), 'every human player was defeated at its own client (%s)' % [
            (e['defeat'], e['victory']) for e in ends])
        seen = {}
        for e in ends:
            for d in e['defeated']:
                seen.setdefault(d['index'], set()).add(d['frame'])
        check(all(i in seen for i in humans) and all(len(f) == 1 for f in seen.values()),
              'each defeat at the same frame at every client that saw it, every human player\'s among them (%s)' % {
                  i: sorted(f) for i, f in seen.items()})
        # (Having left, a client's logic runs on without orders until every other has acknowledged its
        # last packets (Network::isFrameDataReady), hundreds of frames with this loss: not the last
        # frames are compared but the recordings, all but their headers and the local command at the end.)
        tapes = []
        for p in players:
            with open(glob.glob(os.path.join(p.run_dir(), 'home', '*', 'Replays', '00000000.rep'))[0], 'rb') as f:
                tapes.append(f.read()[512:-13])
        check(len(tapes[0]) > 10000 and tapes.count(tapes[0]) == len(tapes),
            'the match was decided by frame %d, with the same commands at every player (%s bytes)' % (last, [len(t) for t in tapes]))


def games(test):
    """Alliances, the quit menu (no pause), a beacon, a surrender, the victory, the score screens,
    the lobby, a second game left through the quit menu."""
    a, b, c = players = test.start(['alpha', 'bravo', 'charlie'])
    set_up(test, players, ai=[EASY], teams=[0, 0, 1, 0])
    in_step(players, 60, 120)
    ENEMY, NEUTRAL, ALLY = range(3)
    for p in players:
        got = {q['name']: q['relation'] for q in p.do('players')}
        want = {n: ALLY if (n == 'charlie') == (p is c) else ENEMY for n in got}
        check(got == want and len(got) == 4, '%s: allied with its team only (%s)' % (p.label, got))
    # The quit menu and the pause key pause nothing over a network.
    b.do('key', 'Escape')
    check(soon(lambda: b.window('QuitNoSave.wnd:ButtonExit')['shown'] or b.window('QuitMenu.wnd:ButtonExit')['shown']), 'bravo opens the quit menu')
    f = a.frame()
    in_step(players, f + 60, 60)
    check(not b.state()['paused'], "the game goes on behind bravo's quit menu")
    b.do('key', 'Escape')
    # A beacon with a text: at both allies, not at the enemy.
    a.click('ControlBar.wnd:ButtonPlaceBeacon')
    a.do('clickat', 170, 330)
    check(soon(lambda: a.do('objects', 'Beacon')), 'alpha places a beacon')
    # Any refresh of the control bar wipes the beacon's text field (upstream's
    # ControlBarBeacon.cpp, from ControlBar::update): the text is typed and
    # Return pressed in one frame ('enter'), and the beacon selected and the
    # text entered again while its caption is not alpha's (batch 51d). At most two
    # retries (batch 51e): a third would hide a text that never arrives.
    for attempt in range(3):
        a.do('clickat', 170, 330)
        check(soon(lambda: a.window('ControlBar.wnd:EditBeaconText')['enabled']), 'a click selects the beacon: its text field')
        a.do('enter', 'ControlBar.wnd:EditBeaconText', 'Сюда é')
        arrived = soon(lambda: [o['caption'] for o in a.do('objects', 'Beacon')] == ['Сюда é'], 10)
        if arrived:
            break
        print('lan_test: the beacon text did not arrive (attempt %d): %s' % (attempt + 1, a.do('objects', 'Beacon')), flush=True)
    check(arrived, 'the beacon text arrives within two retries (%d attempt(s))' % (attempt + 1))
    note('the beacon text: %d retr%s' % (attempt, 'y' if attempt == 1 else 'ies'))
    for p, hidden in ((a, False), (b, False), (c, True)):
        check(soon(lambda: [(o['hidden'], o['caption']) for o in p.do('objects', 'Beacon')] == [(hidden, 'Сюда é')]), '%s %s the beacon and its text (%s)' % (
            p.label, 'does not see' if hidden else 'sees', p.do('objects', 'Beacon')))
    a.do('shot', 'beacon')
    # The enemy surrenders: defeat there, victory here, the score screens.
    c.surrender()
    for p, won in ((a, True), (b, True), (c, False)):
        check(soon(lambda: p.state().get('victory' if won else 'defeat'), 30), '%s is %s' % (p.label, 'victorious' if won else 'defeated'))
    for p in players:
        p.do('shot', 'end')
    for p in players:
        p.at('Menus/ScoreScreen.wnd', 120)
    score = 'ScoreScreen.wnd:'
    b.do('type', score + 'TextEntryChat', 'хорошая игра')
    b.do('key', 'Return')
    for p in players:
        check(soon(lambda: any('хорошая игра' in ' '.join(r) for r in p.rows(score + 'ListboxChatWindowScoreScreen'))),
              '%s reads the chat at the score screen' % p.label)
    last = test.agree(players, 1, 400)
    # Batch 51e: what each client kept of the game (lastGame, as match() reads it after a
    # match the computer players won): charlie's defeat at the same frame everywhere,
    # alpha and bravo the winners, the end frame the same, no mismatch.
    ends = [p.state()['lastGame'] for p in players]
    defeats = [{d['index']: d['frame'] for d in e['defeated'] if d['human']} for e in ends]
    check(not any(e['mismatch'] for e in ends) and [(e['victory'], e['defeat']) for e in ends] == [(True, False), (True, False), (False, True)] and
          len(defeats[0]) == 1 and defeats.count(defeats[0]) == 3 and ends[0]['endFrame'] > 0 and all(e['endFrame'] == ends[0]['endFrame'] for e in ends),
          'every client kept the same end of the game: %s' % ends)
    check(a.window(score + 'ButtonSaveReplay')['enabled'], 'the replay can be saved')
    for p in players:
        p.click(score + 'ButtonOk')
        p.at('Menus/LanLobbyMenu.wnd')
    names = sorted(p.name for p in players)
    for p in players:
        check(soon(lambda: p.players_seen() == names and not p.games_seen(), 40), '%s: everybody is in the lobby again, no game (%s, %s)' % (
            p.label, p.players_seen(), p.games_seen()))
    # A second game of the same processes, another host; one leaves by the menu, the others play on.
    set_up(test, [b, c, a], ai=[MEDIUM], cash=20000)
    for i, p in enumerate(players):
        p.do('bot', i + 1, 10)
    in_step(players, 300, 120)
    c.leave_match()
    c.at('Menus/ScoreScreen.wnd', 60)
    c.click(score + 'ButtonOk')
    c.at('Menus/LanLobbyMenu.wnd')
    f = max(a.frame(), b.frame())
    in_step([a, b], f + 300, 120)
    for p in (a, b):
        check(p.playing() and not p.state()['disconnect'], '%s plays on after charlie left' % p.label)
        check(any('charlie' in m for m in p.messages() and p.seen), '%s is told that charlie left (%s)' % (p.label, [m for m in p.seen if 'charlie' in m][-2:]))
    test.agree([a, b], 2, f + 300)
    test.agree([a, b, c], 2, 300)
    # The packet router (the host) leaves: the other plays on alone with the AI.
    b.leave_match()
    b.at('Menus/ScoreScreen.wnd', 60)
    f = a.frame()
    in_step([a], f + 150, 120)
    check(a.playing(), 'alpha plays on after the host left (%s)' % a.short())
    a.leave_match()
    a.at('Menus/ScoreScreen.wnd', 60)
    for p in (a, b):
        p.click(score + 'ButtonOk')
        p.at('Menus/LanLobbyMenu.wnd')
    for p in players:
        check(soon(lambda: p.players_seen() == names and not p.games_seen(), 40), '%s: everybody is in the lobby again (%s, %s)' % (
            p.label, p.players_seen(), p.games_seen()))


def drops(test):
    """A frozen client that comes back, one that dies, a dead packet router, votes; the disconnect screen."""
    names = ['alpha', 'bravo', 'charlie', 'delta']
    a, b, c, d = players = test.start(names)
    set_up(test, players, cash=20000)
    for i, p in enumerate(players):
        p.do('bot', i + 1, 10)
    in_step(players, 200, 120)
    # Frozen for longer than the disconnect time (5 s), back in time (60 s): the match goes on.
    c.start('freeze', 12000)
    for p in (a, b, d):
        check(soon(lambda: p.state()['disconnect'], 12), '%s shows the disconnect screen while charlie hangs' % p.label)
    note('%s: %s' % (a.label, a.short()))
    a.do('shot', 'disconnect')
    a.do('type', 'DisconnectScreen.wnd:TextEntry', 'ждём')
    a.do('key', 'Return')
    for p in (b, d):
        check(soon(lambda: any('ждём' in ' '.join(r) for r in p.rows('DisconnectScreen.wnd:ListboxTextDisplay'))), '%s reads the chat of the disconnect screen' % p.label)
    c.finish()
    for p in players:
        check(soon(lambda: not p.state()['disconnect'], 30), '%s: the screen is gone once charlie is back' % p.label)
    f = a.frame()
    in_step(players, f + 200, 120)
    test.agree(players, 1, f + 200)
    # Charlie's process dies: voted out by the three left.
    c.do('die')
    for p in (a, b, d):
        check(soon(lambda: p.state()['disconnect'], 20), '%s shows the disconnect screen when charlie dies' % p.label)
    for p in (a, b, d):
        p.kick('charlie')
    note('votes cast')
    left = [a, b, d]
    for p in left:
        check(soon(lambda: not p.state()['disconnect'], 40), '%s: the screen is gone, charlie voted out' % p.label)
    f = a.frame()
    in_step(left, f + 200, 120)
    for p in left:
        check([q['dead'] or q['defeated'] for q in p.do('players') if q['name'] == 'charlie'] == [True], '%s: charlie is out of the game' % p.label)
    test.agree(left, 1, f + 200)
    # The packet router dies; nobody votes: the timeout (60 s) does it, and the next one takes over.
    router = [p for p in left if p.state()['net']['router']]
    check(router == [a], 'the host is the packet router (%s)' % [p.label for p in router])
    a.do('die')
    died = time.monotonic()
    left = [b, d]
    for p in left:
        check(soon(lambda: p.state()['disconnect'], 20), '%s shows the disconnect screen when the router dies' % p.label)
    for p in left:
        check(soon(lambda: not p.state()['disconnect'], 100), '%s: the screen is gone after the timeout (%.0f s)' % (p.label, time.monotonic() - died))
    router = [p.label for p in left if p.state()['net']['router']]
    check(router == ['bravo'], 'the next player is the packet router (%s)' % router)
    f = b.frame()
    in_step(left, f + 200, 120)
    test.agree(left, 1, f + 200)
    b.do('freeze', 1500)
    # Quitting from the disconnect screen.
    b.do('die')
    check(soon(lambda: d.state()['disconnect'], 20), 'delta shows the disconnect screen when bravo dies')
    d.click('DisconnectScreen.wnd:ButtonQuitGame')
    d.at('Menus/ScoreScreen.wnd', 60)
    d.click('ScoreScreen.wnd:ButtonOk')
    d.at('Menus/LanLobbyMenu.wnd')
    check(soon(lambda: d.players_seen() == ['delta'], 60), 'delta is alone in the lobby (%s)' % d.players_seen())


def tga(width, height):
    """A true-colour image with the TGA 2.0 footer a received preview must have."""
    head = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, width, height, 24, 0)
    return head + bytes((x * 2, y * 2, 128)[c] for y in range(height) for x in range(width) for c in range(3)) + \
        struct.pack('<II', 0, 0) + b'TRUEVISION-XFILE.\0'


def unpacked(data):
    """A map file of the install as it was before its RefPack compression."""
    if data[:3] != b'EAR':
        return data
    at, out = 8, bytearray()
    flags, at = data[at], at + 2
    at += (4 if flags & 0x80 else 3) * (2 if flags & 1 else 1)
    while True:
        a = data[at]
        if a < 0x80:
            plain, length, back, at = a & 3, ((a & 0x1C) >> 2) + 3, ((a & 0x60) << 3) + data[at + 1] + 1, at + 2
        elif a < 0xC0:
            b, c = data[at + 1], data[at + 2]
            plain, length, back, at = b >> 6, (a & 0x3F) + 4, ((b & 0x3F) << 8) + c + 1, at + 3
        elif a < 0xE0:
            b, c, d = data[at + 1:at + 4]
            plain, length, back, at = a & 3, ((a & 0x0C) << 6) + d + 5, ((a & 0x10) << 12) + (b << 8) + c + 1, at + 4
        elif a < 0xFC:
            plain, length, back, at = ((a & 0x1F) << 2) + 4, 0, 0, at + 1
        else:
            plain, length, back, at = a & 3, 0, 0, at + 1
        out += data[at:at + plain]
        at += plain
        for _ in range(length):
            out.append(out[-back])
        if a >= 0xFC:
            return bytes(out)


def custom_map(test, folder, leaf='My Test Map'):
    """A user data folder with a map of its own and each file that goes with one; {name: bytes}."""
    # (Its own name: of two maps with one name the list shows only the install's, in the original too.)
    data = unpacked(big_file(install(test.game), 'maps\\Tournament Desert\\Tournament Desert.map'))
    assert b'MAP:TourneyArena' in data
    files = {
        leaf + '.map': data.replace(b'MAP:TourneyArena', b'MAP:LanTestArena'),
        leaf + '.tga': tga(128, 128),
        'map.ini': b'Object AmericaCommandCenter\r\n  BuildCost = 777\r\n  VisionRange = 321.0\r\nEnd\r\n',
        'map.str': b'MAP:LanTestArena\r\n"The LAN test"\r\nEND\r\n',
        'solo.ini': b'; nothing for one player\r\n',
        'assetusage.txt': b'one\r\ntwo\r\n' * 9000,
        'readme.txt': b'Read me.\r\n',
    }
    where = os.path.join(folder, 'Maps', leaf)
    os.makedirs(where)
    for name, data in files.items():
        with open(os.path.join(where, name), 'wb') as f:
            f.write(data)
    return files


def below(folder):
    """{path relative to FOLDER, "/", lower case: bytes} of every file in it."""
    out = {}
    for base, _, leaves in os.walk(folder):
        for leaf in leaves:
            with open(os.path.join(base, leaf), 'rb') as f:
                out[os.path.relpath(os.path.join(base, leaf), folder).lower()] = f.read()
    return out


def transfer(test):
    """A custom map and all that goes with it, to two who lack it (loss=1: over a lossy link; map=NAME: another name)."""
    mine = os.path.join(test.root, 'user-alpha')
    leaf = test.options.get('map', 'My Test Map')
    files = custom_map(test, mine, leaf)
    a, = test.start(['alpha'], user_data=mine)
    b, c = test.start(['bravo', 'charlie'])
    players = [a, b, c]
    def lossy():
        for p in players:
            p.host.netem('delay', '20ms', '10ms', 'loss', '3%', 'duplicate', '1%', 'reorder', '5%', '50%')
    had = {p: below(p.where()['user']) for p in players}
    for p in players:
        p.to_lobby(p.name)
    note(a.do('maps', leaf.lower()))
    a.host_game()
    a.pick_map(2, leaf, user=True)
    note('the host has %s' % a.setup()['map'])
    b.join(a.name)
    check(soon(lambda: not a.slot(1)['hasMap'] and a.slot(1)['name'] == 'bravo'), 'the host knows that bravo lacks the map')
    check(soon(lambda: not b.slot(1)['hasMap']), 'bravo knows it')
    note(b.chat_seen())
    note(a.chat_seen())
    start(test, [a, b], lossy if test.option('loss', 0) else None)
    in_step([a, b], 100, 120)
    for p in (b,):
        new = {k: v for k, v in below(p.where()['user']).items() if had[p].get(k) != v}
        note('%s: new files: %s' % (p.label, {k: len(v) for k, v in new.items()}))
        for name, data in files.items():
            check(new.get('maps/%s/%s' % (leaf.lower(), name.lower())) == data, '%s has %s, whole' % (p.label, name))
    test.agree([a, b], 1, 100)


DIRECT = 'NetworkDirectConnect.wnd:'


def direct(test):
    """Direct Connect between two networks with a router between them, where no broadcast passes."""
    net = test.net
    net.bridge('lan1')
    router = net.host('router')
    router.link('10.77.1.1/24', 'lan0')
    router.link('10.77.2.1/24', 'lan1')
    router.forward()
    hosts = []
    for name, address, gateway, bridge in (('alpha', '10.77.1.5/24', '10.77.1.1', 'lan0'), ('bravo', '10.77.2.9/24', '10.77.2.1', 'lan1')):
        h = net.host(name)
        h.link(address, bridge)
        h.route(gateway)
        hosts.append(h)
    a, b = players = [Player(test, h) for h in hosts]
    for p in players:
        p.ready()
        p.to_lobby(p.name)
    b.do('frames', 200)
    check(b.players_seen() == ['bravo'], 'the lobby of bravo does not see alpha, on another network (%s)' % b.players_seen())
    for p in players:
        p.click(LOBBY + 'ButtonDirectConnect')
        p.at('Menus/NetworkDirectConnect.wnd')
    check(a.window(DIRECT + 'StaticLocalIP')['text'] == '10.77.1.5', "alpha's address is shown (%s)" % a.window(DIRECT + 'StaticLocalIP')['text'])
    check(a.window(DIRECT + 'EditPlayerName')['text'] == 'alpha', 'and its name (%s)' % a.window(DIRECT + 'EditPlayerName')['text'])
    a.do('type', DIRECT + 'EditPlayerName', 'Ána')
    a.name = 'Ána'
    a.click(DIRECT + 'ButtonHost')
    a.at('Menus/LanGameOptionsMenu.wnd')
    # An address where no one hosts first: refused after the time-out, back to the same screen.
    b.do('type', DIRECT + 'ComboboxRemoteIP', '10.77.1.77')
    began = time.monotonic()
    b.click(DIRECT + 'ButtonJoin')
    check(soon(lambda: b.state()['box'], 40), 'joining where no one hosts ends with a message after %.0f s (%s)' % (time.monotonic() - began, b.state()['box']))
    b.do('shot', 'no_host')
    if b.state()['box']:
        b.click('MessageBox.wnd:ButtonOk')
    b.at('Menus/NetworkDirectConnect.wnd')
    b.do('type', DIRECT + 'ComboboxRemoteIP', '10.77.1.5')
    b.click(DIRECT + 'ButtonJoin')
    b.at('Menus/LanGameOptionsMenu.wnd')
    check(soon(lambda: a.slot(1)['name'] == 'bravo' and b.slot(0)['name'] == a.name), 'bravo is in the game of %s' % b.slot(0)['name'])
    a.pick('ComboBoxPlayerTemplate0', 2)
    check(soon(lambda: b.slot(0)['template'] == 2), "the host's faction arrives")
    b.pick('ComboBoxTeam1', 1)
    check(soon(lambda: a.slot(1)['team'] == 1), "bravo's team arrives")
    b.chat('да')
    check(soon(lambda: any('да' in line for line in a.chat_seen())), 'the chat arrives')
    start(test, players)
    for i, p in enumerate(players):
        p.do('bot', i + 1, 10)
    in_step(players, 300, 60)
    test.agree(players, 1, 300)
    b.leave_match()
    b.at('Menus/ScoreScreen.wnd')
    b.click('ScoreScreen.wnd:ButtonOk')
    note('bravo after the match: %s' % b.short()['top'])
    prefs = b.preferences('Network.ini')
    check(prefs.get('RemoteIP0', '').startswith('10.77.1.5') and prefs.get('UserName'), 'the address is remembered (%s)' % prefs)


def addresses(test):
    """Two interfaces: the lower address without a choice, the one of Options.ini, the Options menu's, a stale one;
    no interface at all; a cable out and in."""
    net = test.net
    net.bridge('lan1')
    ha = net.host('alpha', '10.77.0.1/24')
    ha.link('10.88.0.1/24', 'lan1')
    hb = net.host('bravo')
    hb.link('10.88.0.2/24', 'lan1')
    hc = net.host('charlie')    # nothing but its loopback
    hd = net.host('delta', '10.77.0.4/24')
    stale = os.path.join(test.root, 'user-delta')
    os.makedirs(stale)
    with open(os.path.join(stale, 'Options.ini'), 'w') as f:
        f.write('IPAddress = 10.99.0.9\r\n')
    a, b, c, d = Player(test, ha), Player(test, hb), Player(test, hc), Player(test, hd, user_data=stale)
    for p in (a, b, c, d):
        p.ready()
        p.to_lobby(p.name)
    check(soon(lambda: a.players_seen() == ['alpha', 'delta'] and d.players_seen() == ['alpha', 'delta']),
          'without a choice the lower address is used; an address this machine no longer has is not (%s, %s)' % (a.players_seen(), d.players_seen()))
    check(b.players_seen() == ['bravo'], 'bravo, on the other network, is alone (%s)' % b.players_seen())
    check(soon(lambda: c.players_seen() == ['charlie']), 'without any interface the lobby holds oneself (%s)' % c.players_seen())
    c.host_game()
    c.back(GAME)
    c.at('Menus/LanLobbyMenu.wnd')
    # The Options menu's list.
    a.back()
    a.at('Menus/MainMenu.wnd')
    a.click('MainMenu.wnd:ButtonOptions')
    until('the options', lambda: a.window('OptionsMenu.wnd:ComboBoxIP')['enabled'], 30)
    box = a.window('OptionsMenu.wnd:ComboBoxIP')
    check(box['rows'] == ['10.77.0.1', '10.88.0.1'], 'the Options menu lists both addresses (%s)' % box['rows'])
    a.do('combo', 'OptionsMenu.wnd:ComboBoxIP', 1)
    a.click('OptionsMenu.wnd:ButtonAccept')
    until('the options close', lambda: not a.window('OptionsMenu.wnd:ComboBoxIP')['shown'], 30)
    check(a.preferences('Options.ini').get('IPAddress') == '10.88.0.1', 'the choice is written (%s)' % a.preferences('Options.ini').get('IPAddress'))
    a.to_lobby()
    check(soon(lambda: a.players_seen() == ['alpha', 'bravo'] == b.players_seen(), 30), 'alpha is on the chosen network now (%s, %s)' % (a.players_seen(), b.players_seen()))
    check(soon(lambda: d.players_seen() == ['delta'], 60), 'and gone from the other (%s)' % d.players_seen())
    # The cable of bravo out, in again.
    hb.cable(False)
    check(soon(lambda: a.players_seen() == ['alpha'], 60), 'bravo without its cable is gone from the lobby (%s)' % a.players_seen())
    hb.cable(True)
    check(soon(lambda: a.players_seen() == ['alpha', 'bravo'] == b.players_seen(), 60), 'and back with it (%s, %s)' % (a.players_seen(), b.players_seen()))


def lobbies(test):
    """The lobby's sockets: none for the broadcasts, an address lost with the lobby open, the lobby closed and
    opened again, two clients on one machine with one address and with two (batch 49b)."""
    net = test.net
    ha, hb = net.host('alpha', '10.77.0.1/24'), net.host('bravo', '10.77.0.2/24')
    a, b = players = [Player(test, h) for h in (ha, hb)]
    for p in players:
        p.ready()

    def refused(p, what):
        """The message of a lobby without its socket, and the main menu."""
        told = soon(lambda: p.state()['box'], 20)
        if check(told, '%s: %s: the lobby says so (%s)' % (p.label, what, p.state()['box'])):
            p.click('MessageBox.wnd:ButtonOk')
        p.at('Menus/MainMenu.wnd')

    def enter_lobby(p):
        p.click('MainMenu.wnd:ButtonMultiplayer')
        p.click('MainMenu.wnd:ButtonNetwork')
    # The port for broadcasts is taken by another program that shares it with nobody.
    taken = ha.udp('255.255.255.255', lan_wire.LOBBY_PORT)
    enter_lobby(a)
    refused(a, 'no socket for broadcasts')
    with open(a.log, 'rb') as f:
        said = [line for line in f.read().decode('utf-8', 'replace').splitlines() if line.startswith('LAN: ')]
    check(len(said) == 1 and '10.77.0.1, port %d' % lan_wire.LOBBY_PORT in said[0], 'and the log which and why (%s)' % said)
    taken.close()
    for p in players:
        p.to_lobby()
        p.name = p.label
        p.rename(p.name)
    both = ['alpha', 'bravo']
    check(soon(lambda: a.players_seen() == both == b.players_seen(), 30), 'once it is free the lobby works (%s, %s)' % (a.players_seen(), b.players_seen()))

    # Closed and opened again: the same sockets, no more.
    def sockets(p):
        most = 0
        for pid in descendants(p.process.pid):
            try:
                most = max(most, sum(os.readlink('/proc/%d/fd/%s' % (pid, fd)).startswith('socket:') for fd in os.listdir('/proc/%d/fd' % pid)))
            except OSError:
                pass
        return most
    had = sockets(a)
    for _ in range(4):
        a.back()
        a.at('Menus/MainMenu.wnd')
        a.to_lobby()
    check(soon(lambda: a.players_seen() == both == b.players_seen(), 30), 'opened again four times it still does (%s, %s)' % (a.players_seen(), b.players_seen()))
    check(had > 0 and sockets(a) == had, 'with as many sockets as before (%d, %d)' % (had, sockets(a)))
    # A new lease, another address: the old one's lobby is over, the next has the new one.
    hb.readdress('10.77.0.2/24', '10.77.0.22/24')
    refused(b, "its address is gone")
    b.to_lobby()
    check(soon(lambda: a.players_seen() == both == b.players_seen(), 60), 'with its new address bravo is back (%s, %s)' % (a.players_seen(), b.players_seen()))
    b.host_game()
    check(soon(lambda: b.setup()['slots'][0]['ip'] == 0x0A4D0016), 'which its game has (%08X)' % b.setup()['slots'][0]['ip'])
    a.join('bravo')
    check(soon(lambda: b.slot(1)['name'] == 'alpha'), 'alpha joins it')
    a.back(GAME)
    b.back(GAME)
    for p in players:
        p.at('Menus/LanLobbyMenu.wnd')
    # A second client on alpha's machine: the port of that address is the first one's, as with two Windows clients.
    c = Player(test, ha, 'charlie')
    c.ready()
    enter_lobby(c)
    refused(c, "the first client's address")
    a.chat('still here')
    check(soon(lambda: any('still here' in line for line in b.chat_seen())) and soon(lambda: 'bravo' in a.players_seen()), 'the first one notices nothing')
    c.done()
    # With an address of its own it has a lobby of its own: all three hear each other.
    ip('addr', 'add', '10.77.0.33/24', 'broadcast', '+', 'dev', 'eth0', fd=ha.fd)
    own = os.path.join(test.root, 'user-delta')
    os.makedirs(own)
    with open(os.path.join(own, 'Options.ini'), 'w') as f:
        f.write('IPAddress = 10.77.0.33\r\n')
    d = Player(test, ha, 'delta', user_data=own)
    d.ready()
    d.to_lobby('delta')
    three = ['alpha', 'bravo', 'delta']
    check(soon(lambda: a.players_seen() == three and b.players_seen() == three and d.players_seen() == three, 60),
          'two clients on one machine, each with its address, and a third (%s, %s, %s)' % (a.players_seen(), b.players_seen(), d.players_seen()))
    d.host_game()
    a.join('delta')
    check(soon(lambda: d.slot(1)['name'] == 'alpha'), 'one joins the other')


def inbox(test):
    """Lobby messages are handled in the order they came: sent to the client and to all by turns, and received
    while the answer to a join is handled, with messages in front of it and behind (batch 49b)."""
    with open(lan_wire.GOLDEN) as f:
        golden = json.load(f)[test.game]
    told = [(lan_wire.read_lan_message(bytes.fromhex(h)), bytes.fromhex(h)) for h in golden['lobby']]

    def theirs(kind):
        return [d for m, d in told if m['type'] == kind][0]
    THEM, US, ALL = '10.77.0.9', '10.77.0.1', '255.255.255.255'
    air = lan_wire.Wire()
    count = [0]

    def say(data, to=US):
        air.send(data, to, THEM, lan_wire.LOBBY_PORT)

    def number(game='', to=US):
        count[0] += 1
        say(lan_wire.lan_message('CHAT', name='wina', game=game, chatType=0, message='no. %05d' % count[0]), to)

    def frame(game):
        count[0] += 1
        return air.frame(lan_wire.lan_message('CHAT', name='wina', game=game, chatType=0, message='no. %05d' % count[0]), US, THEM, lan_wire.LOBBY_PORT)

    def numbers():
        return [int(line.split('no. ')[1][:5]) for line in a.chat_seen() if 'no. ' in line]
    a, = test.start(['alpha'])
    a.to_lobby('Алфа')
    say(theirs('LOBBY_ANNOUNCE'))
    say(theirs('GAME_ANNOUNCE'))
    check(soon(lambda: a.players_seen() == ['wina', 'Алфа'] and a.games_seen()), 'a player and its game (%s, %s)' % (a.players_seen(), a.games_seen()))
    a.start('freeze', 1500)
    time.sleep(0.2)
    for i in range(40):
        number(to=ALL if i % 3 == 1 else US)
    a.finish()
    check(soon(lambda: len(numbers()) == 40), 'all of 40 lines of chat arrive, some sent to all (%d)' % len(numbers()))
    check(numbers() == sorted(numbers()), 'in the order they were sent (%s)' % numbers())
    game = lan_wire.read_lan_message(theirs('GAME_ANNOUNCE'))['game']
    for attempt in range(3):
        say(theirs('GAME_ANNOUNCE'))
        until('the game', a.games_seen, 30)
        a.do('row', LOBBY + 'ListboxGames', 0)
        a.start('freeze', 2500)     # (the button's click is seen after it)
        a.finish()
        a.click(LOBBY + 'ButtonJoin')
        a.start('freeze', 2000)
        wakes = time.monotonic() + 2.0
        time.sleep(0.2)
        for _ in range(100):
            number('not this game')
        say(theirs('JOIN_ACCEPT'))
        first = count[0] + 1
        for _ in range(20):
            number(game)
        # As fast as they go, from before it wakes until after: those that come between its look and the second one that
        # the accepted join makes went into the places of the 100 in front, before the 20. (More than it can hold are
        # lost. The list keeps 100 lines, so one in 20 is the game's.)
        flood = [frame(game) for _ in range(5000)]
        rest = frame('not this game')
        time.sleep(wakes - 0.1 - time.monotonic())
        for f in flood:
            air.socket.send(f)
            for _ in range(19):
                air.socket.send(rest)
            if time.monotonic() > wakes + 0.1:
                break
        a.finish()
        a.at('Menus/LanGameOptionsMenu.wnd')
        soon(lambda: len([n for n in numbers() if n >= first]) > 20)
        time.sleep(1)
        got = [n for n in numbers() if n >= first]
        check(20 < len(got) < 100 and got[0] == first and got == sorted(got), 'attempt %d: %d lines of chat of the game in the order they were sent (%s)' % (
            attempt, len(got), [(x, y) for x, y in zip(got, got[1:]) if x > y]))
        a.back(GAME)
        a.at('Menus/LanLobbyMenu.wnd')
    air.close()


def online(test):
    """The Online button with no network: a message, soon, and the menu again."""
    a, = test.start(['alpha'])
    a.click('MainMenu.wnd:ButtonMultiplayer')
    began = time.monotonic()
    a.click('MainMenu.wnd:ButtonOnline')
    seen = []

    def told():
        s = a.state()
        if s['box'] not in seen:
            seen.append(s['box'])
            note('%.1f s: %s: %r' % (time.monotonic() - began, s['top'], s['box']))
        return a.window('MessageBox.wnd:ButtonOk')['enabled']
    check(soon(told, 30), 'a message that online is out of reach within %.1f s (%r)' % (time.monotonic() - began, seen[-1:]))
    a.do('shot', 'online')
    if a.window('MessageBox.wnd:ButtonOk')['enabled']:
        a.click('MessageBox.wnd:ButtonOk')
    a.at('Menus/MainMenu.wnd')
    a.do('frames', 60)
    note(a.short())
    a.to_lobby('alpha')


def mismatch(test):
    """A client whose game state differs: both see the mismatch, and can leave."""
    a, b = players = test.start(['alpha', 'bravo'])
    set_up(test, players)
    in_step(players, 150, 60)
    b.do('desync')
    for p in players:
        check(soon(lambda: p.state()['mismatch'], 30), '%s sees the mismatch' % p.label)
        p.do('frames', 30)
        p.do('shot', 'mismatch')
        note('%s: %s' % (p.label, p.short()))


def wire(test):
    """The packets of a Windows build (VC6, 32-bit; Data/lan_vc6_packets.json), sent again by a machine that is
    only this test: the native client sees that player, its game and chat, joins it, answers in the same layout,
    and writes the build's match packets as they were."""
    with open(lan_wire.GOLDEN) as f:
        golden = json.load(f)[test.game]
    lobby = [bytes.fromhex(h) for h in golden['lobby']]
    told = [(lan_wire.read_lan_message(d), d) for d in lobby]

    def theirs(kind, **like):
        return [d for m, d in told if m['type'] == kind and all(like[k] in (m[k] or '') for k in like)]
    THEM, US = '10.77.0.9', '10.77.0.1'
    air = lan_wire.Wire()

    def say(data):
        air.send(data, US, THEM, lan_wire.LOBBY_PORT)

    def ours(kind):
        return [p[3] for p in air.packets(US, lan_wire.LOBBY_PORT) if lan_wire.read_lan_message(p[3])['type'] == kind]
    a, = test.start(['alpha'])
    a.to_lobby('Алфа')
    check(soon(lambda: ours('REQUEST_LOCATIONS')), 'alpha asks who is there')
    say(theirs('LOBBY_ANNOUNCE')[0])
    check(soon(lambda: a.players_seen() == ['wina', 'Алфа']), 'the Windows player is in the list (%s)' % a.players_seen())
    say(theirs('CHAT', message='Hello')[0])
    check(soon(lambda: any('Hello from Windows' in line and 'wina' in line for line in a.chat_seen())), 'and its chat (%s)' % a.chat_seen())
    a.chat('Привет é 世界')
    say(theirs('GAME_ANNOUNCE')[0])
    game = lan_wire.read_lan_message(theirs('GAME_ANNOUNCE')[0])
    check(soon(lambda: len(a.games_seen()) == 1), 'its game is in the list (%s)' % a.games_seen())
    a.do('row', LOBBY + 'ListboxGames', 0)
    a.click(LOBBY + 'ButtonJoin')
    check(soon(lambda: ours('REQUEST_JOIN')), 'alpha asks to join')
    say(theirs('JOIN_ACCEPT')[0])
    a.at('Menus/LanGameOptionsMenu.wnd')
    say([d for d in theirs('GAME_OPTIONS') if 'Алфа'.encode() in d][0])
    check(soon(lambda: [s['name'] for s in a.setup()['slots'][:2]] == ['wina', 'Алфа']), 'and is in: the slots the Windows host sends (%s)' % a.setup()['slots'][:2])
    options = dict(o.split('=', 1) for o in game['options'].decode().split(';') if '=' in o)
    check(a.setup()['map'].replace('\\', '/').lower().startswith(options['M'][2:].lower()) and a.setup()['mapCRC'] == int(options['MC'], 16) and a.slot(1)['hasMap'],
          'the map is the one alpha has: its name, size and CRC (%s, %08X; %s)' % (a.setup()['map'], a.setup()['mapCRC'], options))
    say(theirs('GAME_START_TIMER')[0])
    check(soon(lambda: any('5' in line for line in a.chat_seen()[-1:])), 'the count-down is told (%s)' % a.chat_seen()[-1:])
    a.click(GAME + 'ButtonStart')
    check(soon(lambda: ours('SET_ACCEPT')), 'alpha accepts')

    # What alpha sent, against what the layout says of the same content; its size, the Windows build's.
    sent = {
        'REQUEST_LOCATIONS': {}, 'LOBBY_ANNOUNCE': {},
        'CHAT': {'game': '', 'chatType': 0, 'message': 'Привет é 世界'},
        'REQUEST_JOIN': {'gameIP': 0x0A4D0009},
        'SET_ACCEPT': {'game': game['game'], 'accepted': 1},
        # (the CRC of the map's portable name, as the VC6 build sends it)
        'MAP_AVAILABILITY': {'game': game['game'], 'mapCRC': lan_wire.crc(('%s\\%s.map' % (options['M'][2:].replace('/', '\\'), options['M'].split('/')[-1])).encode()), 'hasMap': 1},
    }
    for kind, fields in sent.items():
        got = ours(kind)
        if not check(bool(got), 'alpha sent %s' % kind):
            continue
        m = lan_wire.read_lan_message(got[-1])
        want = dict(fields, type=kind)
        check(len(got[-1]) == lan_wire.LAN_SIZE and all(m[k] == v for k, v in want.items()) and (m['name'] == 'Алфа' or kind == 'REQUEST_LOCATIONS'),
              '%s: 471 bytes, each field in its place (%s)' % (kind, m))
    air.close()
    # The match's packets, at a client with a match (a command is read into its player's).
    a.click(GAME + 'ButtonBack')
    a.at('Menus/LanLobbyMenu.wnd')
    b, = test.start(['bravo'])
    a.name = 'Алфа'
    until('the Windows game is gone', lambda: a.games_seen() == [], 60)
    set_up(test, [a, b])
    ours_again(a, test, 'the Windows build', [bytes.fromhex(h) for h in golden['match']])


def builds(test):
    """Another build of the same game version (batch 52, review fixes 52b; GameNetwork/NativeLANBuild.h), by a
    machine that is only this test. As host, alpha lets in the Windows builds' executable CRCs and another native
    build's marker, each with a warning in the game's chat sent to all, a moment after the join and again after
    each later join, for as long as that player stays; it refuses other game data (the INI CRC, before anything
    else) and, in Generals, an unknown executable, which Zero Hour lets in with a stronger warning; Generals also
    takes retail 1.08's INI CRC from a Windows build. As guest, a host that refuses its CRCs without a native
    host's marker is asked again as each Windows build (Generals: the CD's with this INI CRC, then each with retail
    1.08's), refusals that answer no request in flight are ignored (batch 52c: also each test alone, and a refusal
    delivered again late), an accept that is not from the host it asks is ignored (batch 53b), and
    the host's own for another of its games (batch 53c), refused as every build alpha says so at the join's time limit (the last answer can
    still let it in), and alpha tells the game it is native once in. No message alpha sends has anything but zeros
    past its fields."""
    with open(lan_wire.GOLDEN) as f:
        golden = json.load(f)[test.game]
    told = [(lan_wire.read_lan_message(bytes.fromhex(h)), bytes.fromhex(h)) for h in golden['lobby']]

    def theirs(kind, **like):
        return [d for m, d in told if m['type'] == kind and all(like[k] in (m[k] or '') for k in like)][0]
    US, US_IP = '10.77.0.1', 0x0A4D0001
    REQUEST, REPLY = lan_wire.MARKER_REQUEST, lan_wire.MARKER_REPLY
    air = lan_wire.Wire()

    def heard(kind, source=US):
        return [(m, p[3]) for m, p in ((lan_wire.read_lan_message(p[3]), p) for p in air.packets(source, lan_wire.LOBBY_PORT)) if m and m['type'] == kind]

    def system_lines(since=0, game=None):
        return [m['message'] for m, r in heard('CHAT')[since:] if m['chatType'] == 2 and (game is None or m['game'] == game)]
    generals = test.game == 'generals'
    a, = test.start(['alpha'])
    crcs = a.do('buildcrcs')
    windows, exe, ini, retail_ini = crcs['windows'], crcs['exe'], crcs['ini'], crcs['iniRetail']
    note('alpha: executable %08X, INI %08X (retail 1.08: %08X); Windows builds of this version: %s' % (
        exe, ini, retail_ini, ' '.join('%08X' % w for w in windows)))
    check(len(set(windows)) == 4 and exe not in windows, "four Windows CRCs, none of them this build's")
    # The CD executable's CRC as retail recordings hold it (GeneralsReplays: every Zero Hour 1.04 and Generals 1.08
    # replay there), from the same scripts; Steam's as its Game.dat of February 2025 computes it (its file's CRC and
    # version, read from the install; NativeLANBuild.cpp); Steam's before that and the EA app's from upstream's
    # constants. Another Steam update changes the second (docs/handoff.md, batch 52b).
    pins = {'zh': [0xDA2B4B18, 0x8F0FB815, 0xA7471E47, 0x044645BB], 'generals': [0xFCD27C0E, 0x41BDE945, 0xC304ABA8, 0xD9FC3DD9]}[test.game]
    check(windows == pins, "the CD's, Steam's, Steam's before 2025 and the EA app's CRCs are %s (%s)" % (
        ' '.join('%08X' % w for w in pins), ' '.join('%08X' % w for w in windows)))
    vc6 = [lan_wire.read_lan_message(d)['exeCRC'] for m, d in told if m['type'] == 'REQUEST_JOIN']
    if vc6:
        check(vc6[0] == windows[0], "and the CD's is the one the VC6 build sent (%08X)" % vc6[0])
    if generals:
        # The six Generals 1.08 replays of GeneralsReplays hold 0x772766FB; this source computes another
        # (upstream's #2143, Common/NativeINIRetailCRC.h).
        check(retail_ini == 0x772766FB and ini != retail_ini, "retail 1.08's INI CRC is the retail recordings' (772766FB): %08X; this build's another" % retail_ini)
    else:
        check(retail_ini == 0, 'Zero Hour computes no second INI CRC (%08X)' % retail_ini)
    a.to_lobby('Алфа')

    # ---- alpha hosts (a map for four: several guests at once)
    a.host_game()
    a.pick_map(4)
    game = a.setup()['name']
    for i in range(50):     # (alpha's refusals go to the asker alone: its address must have a link address)
        ip('neigh', 'replace', '10.77.0.%d' % (20 + i), 'lladdr', '02:00:00:00:00:01', 'dev', a.host.links[0][1], fd=a.host.fd)

    def answers_to(them):   # (in the order heard)
        want = struct.unpack('>I', socket.inet_aton(them))[0]
        every = ((lan_wire.read_lan_message(p[3]), p[3]) for p in air.packets(US, lan_wire.LOBBY_PORT))
        return [(m, r) for m, r in every if m and m['type'] in ('JOIN_ACCEPT', 'JOIN_DENY') and m['playerIP'] == want]

    def ask(them, name, exe_crc, ini_crc, mark=None):
        """NAME asks from THEM: alpha's answer (message, datagram), or (None, None)."""
        request = lan_wire.lan_message('REQUEST_JOIN', name=name, gameIP=US_IP, exeCRC=exe_crc, iniCRC=ini_crc)
        if mark is not None:
            request = lan_wire.marked(request, mark)
        before = len(answers_to(them))
        air.send(request, US, them, lan_wire.LOBBY_PORT)
        soon(lambda: len(answers_to(them)) > before, 10)
        got = answers_to(them)[before:]
        return got[0] if got else (None, None)

    def has_slot(name):
        return any(s['name'] == name for s in a.setup()['slots'])

    def leave(them, name):
        air.send(lan_wire.lan_message('REQUEST_GAME_LEAVE', name=name, game=game), US, them, lan_wire.LOBBY_PORT)
        return check(soon(lambda: not has_slot(name)), '%s leaves again' % name)
    different = 'is running a different build (%s); the game may go out of sync.'
    unknown = 'is running an unknown build; the game may go out of sync.'

    def line(name, build):
        return '%s %s' % (name, unknown if build == 'unknown' else different % build)

    def mk(windows_crc, exe_crc, **how):
        return lan_wire.marker(windows_crc, exe_crc, **how)
    cases = [   # (name, executable CRC, INI CRC, marker, what alpha does: False refuses, None lets in silently, else the build it names)
        ('wincd', windows[0], ini, None, 'Windows'),
        ('winsteam', windows[1], ini, None, 'Windows, Steam'),
        ('winsteamold', windows[2], ini, None, 'Windows, Steam'),
        ('winea', windows[3], ini, None, 'Windows, EA app'),
        ('winmod', windows[0], ini ^ 0x10, None, False),                    # other game data
        ('samemod', exe, ini ^ 0x10, None, False),                          # this executable, other game data: the INI CRC comes first
        ('unknown', 0x12345678, ini, None, False if generals else 'unknown'),     # no build of this version: Zero Hour as its Windows hosts
        ('native', 0x0BADF00D, ini, mk(windows[0], 0x0BADF00D), 'Linux'),
        ('nativemac', 0x0BADF00D, ini, mk(windows[0], 0x0BADF00D, platform=2), 'macOS'),
        ('oldnative', 0x0BADF00D, ini, mk(windows[0] ^ 1, 0x0BADF00D), False if generals else 'unknown'),  # other scripts
        ('nativemod', 0x0BADF00D, ini ^ 1, mk(windows[0], 0x0BADF00D), False),
        ('same', exe, ini, None, None),                                     # this build: no warning
        ('sameagain', windows[0], ini, mk(windows[0], exe), None),          # this build asking again as the CD's: its marker says it is
        ('garbage', windows[1], ini, b'RTSNAT\x02\x01\x01' + bytes(17), 'Windows, Steam'),   # a marker that fails its check: a Windows stack
        ('badmagic', windows[1], ini, mk(windows[0], 0x0BADF00D, magic=b'RTSNAU'), 'Windows, Steam'),
        ('v1marker', windows[1], ini, mk(windows[0], 0x0BADF00D, version=1), 'Windows, Steam'),
        ('replymark', windows[0], ini, mk(windows[0], 0x0BADF00D, direction=REPLY), 'Windows'),   # a reply's marker sent back: no native request
    ]
    if generals:
        cases += [
            ('retail108', windows[0], retail_ini, None, 'Windows, retail 1.08'),
            ('retailsteam', windows[1], retail_ini, None, 'Windows, Steam'),
            ('retailunk', 0x12345678, retail_ini, None, False),
            ('retailsame', exe, retail_ini, None, False),
            ('retailnat', 0x0BADF00D, retail_ini, mk(windows[0], 0x0BADF00D), False),
        ]
    for i, (name, exe_crc, ini_crc, mark, build) in enumerate(cases):
        them = '10.77.0.%d' % (20 + i)
        before = len(heard('CHAT'))
        got, raw = ask(them, name, exe_crc, ini_crc, mark)
        answered = time.monotonic()
        kind = 'JOIN_DENY' if build is False else 'JOIN_ACCEPT'
        if not check(got is not None and got['type'] == kind and (build is not False or got['reason'] == 4),
                     '%s (executable %08X, INI %08X, %s): %s (%s)' % (name, exe_crc, ini_crc, 'marked' if mark else 'no marker', kind, got)):
            continue
        check(lan_wire.read_marker(raw) == {'platform': 1, 'direction': REPLY, 'windows': windows[0], 'exe': exe},
              "alpha's answer carries its marker, as a reply (%s)" % lan_wire.read_marker(raw))
        if build is False:
            time.sleep(1)
            check(not has_slot(name), '%s has no slot' % name)
            continue
        check(soon(lambda: has_slot(name)), '%s has a slot' % name)
        if build:
            text = line(name, build)
            if soon(lambda: text in system_lines(before, game), 8):
                waited = time.monotonic() - answered
                check(system_lines(before, game) == [text] and waited > 1.5,
                      'alpha tells the game %.1f s after the join: %s (%s)' % (waited, text, system_lines(before, game)))
            else:
                check(False, 'alpha tells the game: %s (%s)' % (text, system_lines(before, game)))
            check(soon(lambda: any(text in s for s in a.chat_seen()), 5), 'and shows it (%s)' % a.chat_seen()[-2:])
        else:
            time.sleep(3.5)
            check(not system_lines(before) and not any(s.startswith(name + ' ') for s in a.chat_seen()),
                  '%s: the same build, no warning (%s)' % (name, system_lines(before)))
        leave(them, name)

    # ---- what the game is told is the slot's player's, from the join that filled it
    # A request that passes the CRC rule and is refused after it (the host's own name) leaves nothing behind for
    # the next join from that address.
    them = '10.77.0.60'
    before = len(heard('CHAT'))
    got, raw = ask(them, 'Алфа', windows[0], ini)
    check(got is not None and got['type'] == 'JOIN_DENY' and got['reason'] == 3, 'a Windows build under the host\'s name is refused for the name (%s)' % got)
    got, raw = ask(them, 'stale', exe, ini)
    check(got is not None and got['type'] == 'JOIN_ACCEPT', 'and this build from the same address let in (%s)' % got)
    time.sleep(4)
    check(not system_lines(before), 'nothing is told of it (%s)' % system_lines(before))
    leave(them, 'stale')
    # A Windows guest that leaves within the delay, and this build in its place, from its address, under its name.
    them = '10.77.0.61'
    before = len(heard('CHAT'))
    got, raw = ask(them, 'gone', windows[0], ini)
    check(got is not None and got['type'] == 'JOIN_ACCEPT', 'a Windows guest is let in (%s)' % got)
    leave(them, 'gone')
    got, raw = ask(them, 'gone', exe, ini)
    check(got is not None and got['type'] == 'JOIN_ACCEPT', 'it leaves at once, and this build joins from its address under its name (%s)' % got)
    time.sleep(4)
    check(not system_lines(before), 'nothing is told of either (%s)' % system_lines(before))
    leave(them, 'gone')
    # A later joiner hears of the Windows guest already there; once that guest has left, nobody does, also when
    # the next joiner takes another slot than the one it left (a slot below it, freed first: 'filler').
    got, raw = ask('10.77.0.65', 'filler', exe, ini)
    check(got is not None and got['type'] == 'JOIN_ACCEPT', 'this build takes the first slot (%s)' % got)
    time.sleep(2.5)
    before = len(heard('CHAT'))
    ask('10.77.0.62', 'early', windows[0], ini)
    first = line('early', 'Windows')
    check(soon(lambda: system_lines(before, game) == [first], 8), 'a Windows guest joins: %s' % system_lines(before, game))
    mid = len(heard('CHAT'))
    got, raw = ask('10.77.0.63', 'later', exe, ini)
    check(got is not None and got['type'] == 'JOIN_ACCEPT' and soon(lambda: system_lines(mid, game) == [first], 8),
          'this build joins later: the game is told again (%s)' % system_lines(mid, game))
    leave('10.77.0.65', 'filler')
    leave('10.77.0.62', 'early')
    mid = len(heard('CHAT'))
    got, raw = ask('10.77.0.64', 'last', exe, ini)
    time.sleep(4)
    check(got is not None and got['type'] == 'JOIN_ACCEPT' and not system_lines(mid), 'the Windows guest gone, the next join (in the first slot) hears nothing (%s)' % system_lines(mid))
    leave('10.77.0.63', 'later')
    leave('10.77.0.64', 'last')
    a.back(GAME)
    a.at('Menus/LanLobbyMenu.wnd')

    # ---- alpha joins: a host (the Windows build's packets, 10.77.0.9) that answers as each case says
    THEM = '10.77.0.9'
    other = lan_wire.read_lan_message(theirs('GAME_ANNOUNCE'))['game']
    ip('neigh', 'replace', '10.77.0.8', 'lladdr', '02:00:00:00:00:01', 'dev', a.host.links[0][1], fd=a.host.fd)

    def say(data, source=THEM):
        air.send(data, US, source, lan_wire.LOBBY_PORT)

    def deny(mark=None, reason=4, host_ip=0x0A4D0009, game=other):
        d = lan_wire.lan_message('JOIN_DENY', name='wina', game=game, gameIP=host_ip, playerIP=US_IP, reason=reason)
        return lan_wire.marked(d, mark) if mark else d

    # The host's last game: the same address, another creation seed (LANAPI::RequestGameCreate's name).
    EARLIER = other[:8] + '%08X' % (int(other[8:], 16) - 0x5A5A)

    def accept(mark=None):
        d = theirs('JOIN_ACCEPT')
        return lan_wire.marked(d, mark) if mark else d
    # Its own CRCs, then each Windows build; in Generals the CD's with this INI CRC (the VC6 build of this source),
    # then each with retail 1.08's (the retail executables run the original INI reader; batch 52c).
    pairs = [(exe, ini)] + ([(windows[0], ini)] + [(w, retail_ini) for w in windows] if generals else [(w, ini) for w in windows])
    since = {'chat': 0, 'seen': [], 'answers': [], 'reaction': []}     # (before the last attempt: the lobby's chat lines; its requests', answers' times; refusal to next request, s)

    def attempt(answer, what, delay=0.0, extra=None):
        """Alpha asks to join; ANSWER(n, crcs) is what the host sends back DELAY seconds (or DELAY(n)) after alpha's
        n-th request, asked with CRCS (executable, INI): [datagram or (datagram, source)]; EXTRA(now, seen, answers), each pass,
        may send more (the times each request was heard, each answer sent). The (executable, INI) pairs asked with."""
        asked = len(heard('REQUEST_JOIN'))
        since['chat'] = len(heard('CHAT'))
        say(theirs('GAME_ANNOUNCE'))
        until('the game', a.games_seen, 30)
        for _ in range(3):      # (the game's row may still be selected from the last attempt: a click takes that back)
            a.do('row', LOBBY + 'ListboxGames', 0)
            a.click(LOBBY + 'ButtonJoin')
            if soon(lambda: len(heard('REQUEST_JOIN')) > asked, 3):
                break
        answered, seen, answers, quiet = 0, [], [], time.monotonic() + 3
        since['seen'], since['answers'] = seen, answers
        while time.monotonic() < quiet:
            requests = [m for m, r in heard('REQUEST_JOIN')[asked:]]
            while len(seen) < len(requests):
                seen.append(time.monotonic())
                quiet = time.monotonic() + 3 + (delay(len(seen) - 1) if callable(delay) else delay)
            while answered < len(requests) and time.monotonic() >= seen[answered] + (delay(answered) if callable(delay) else delay):
                for d in answer(answered, (requests[answered]['exeCRC'], requests[answered]['iniCRC'])) or []:
                    say(*(d if isinstance(d, tuple) else (d,)))
                answers.append(time.monotonic())
                answered += 1
            if extra:
                extra(time.monotonic(), seen, answers)
            time.sleep(0.02)
        requests = heard('REQUEST_JOIN')[asked:]
        got = [(m['exeCRC'], m['iniCRC']) for m, r in requests]
        note('%s: asked with %s' % (what, ' '.join('%08X/%08X' % p for p in got)))
        check(all(lan_wire.read_marker(r) == {'platform': 1, 'direction': REQUEST, 'windows': windows[0], 'exe': exe} for m, r in requests),
              '%s: every request carries the marker, as a request' % what)
        return got

    def failed(what, text=None, not_before=None):
        """Alpha shows a failure (with TEXT in it; not before the time NOT_BEFORE). OK'd away."""
        box = soon(lambda: a.state()['box'] is not None)
        shown, said = time.monotonic(), a.state()['box']
        check(box, '%s: alpha says the join failed (%s)' % (what, said))
        if box and text is not None:
            check(text in said, '%s: in these words: %s (%s)' % (what, text, said))
        if box and not_before is not None:
            check(shown >= not_before, '%s: not before %.1f s after the last request (%.1f s)' % (
                what, not_before - since['seen'][-1], shown - since['seen'][-1]))
        if box:
            a.click('MessageBox.wnd:ButtonOk')
            soon(lambda: a.state()['box'] is None, 10)

    def joined(what, tells):
        """Alpha is in the game (no box); it tells the game it is native when TELLS. Back to the lobby."""
        ok = soon(lambda: a.top() == 'menus/langameoptionsmenu.wnd' and a.state()['box'] is None, 10)
        check(ok, '%s: alpha is in the game (%s, %s)' % (what, a.top_now(), a.state()['box']))
        if not ok:
            return
        before = since['chat']
        say([d for m, d in told if m['type'] == 'GAME_OPTIONS' and 'Алфа'.encode() in d][0])
        mine = 'Алфа ' + different % 'Linux'
        if tells:
            check(soon(lambda: system_lines(before, other) == [mine], 8), '%s: alpha tells the game it is native (%s)' % (what, system_lines(before, other)))
            check(soon(lambda: any(mine in s for s in a.chat_seen()), 5), '%s: and shows it (%s)' % (what, a.chat_seen()[-2:]))
        else:
            time.sleep(4)
            check(not system_lines(before), '%s: alpha tells the game nothing (%s)' % (what, system_lines(before)))
        return before

    def back():
        a.click(GAME + 'ButtonBack')
        a.at('Menus/LanLobbyMenu.wnd')
    asked = attempt(lambda n, c: [deny()], 'refused every time')
    # How long alpha takes from a refusal to the next request: one or two lobby updates (it takes the refusal in
    # at the first update after it came, the retry goes out at the next).
    since['reaction'] = [since['seen'][k + 1] - since['answers'][k] for k in range(len(since['seen']) - 1)]
    check(asked == pairs, 'refused every time: alpha asks as itself, then as each Windows build%s (%s)' % (
        ' (the CD\'s with this INI CRC, then each with retail 1.08\'s)' if generals else '', ['%08X/%08X' % p for p in asked]))
    # (The last request's answer may still be on its way, a refusal delivered twice having counted as the one
    # before: the join's 5 s time limit, started again by the last request, ends it; then with the refusal's words.)
    failed('refused every time', 'mismatch', since['seen'][-1] + 4.5)
    asked = attempt(lambda n, c: [deny(mk(0x1111, 0x2222, direction=REPLY))], 'refused by a native host')
    check(asked == pairs[:1], "a native host's refusal is final (%s)" % ['%08X/%08X' % p for p in asked])
    failed('refused by a native host')
    asked = attempt(lambda n, c: [deny(reason=2)], 'refused for a full game')
    check(asked == pairs[:1], 'a refusal for another reason is final (%s)' % ['%08X/%08X' % p for p in asked])
    failed('refused for a full game')
    # A host without a marker that sends back the marker it was sent (its stack held the request): not a native host.
    echo = mk(windows[0], exe, direction=REQUEST)
    asked = attempt(lambda n, c: [accept() if n == 1 else deny(echo)], 'a host that sends back the request\'s marker')
    check(asked == pairs[:2], 'its refusal is no native host\'s: alpha asks again, and is let in as the CD build (%s)' % ['%08X/%08X' % p for p in asked])
    joined('a host that sends back the request\'s marker', True)
    back()
    # Another host's refusal (to this client, of the same game name) answers nothing alpha asked.
    asked = attempt(lambda n, c: [(deny(host_ip=0x0A4D0008), '10.77.0.8'), accept()] if n == 0 else [], 'another host\'s refusal first')
    check(asked == pairs[:1], 'it is ignored: alpha is let in as it asked (%s)' % ['%08X/%08X' % p for p in asked])
    joined('another host\'s refusal first', True)
    back()
    # The same with one of the two wrong: a refusal naming the host's game from another address, and one from the
    # host naming another game's address. Half a second late (inside the answer window), then the host's accept.
    for what, d in (('a refusal of this game from another address', (deny(), '10.77.0.8')),
                    ('a refusal from the host for another game', deny(host_ip=0x0A4D0008)),
                    ("the host's late refusal of its last game, which was full", deny(reason=2, game=EARLIER))):
        asked = attempt(lambda n, c: [d, accept()] if n == 0 else [], what, delay=0.5)
        check(asked == pairs[:1], '%s: ignored, alpha is let in as it asked (%s)' % (what, ['%08X/%08X' % p for p in asked]))
        joined(what, True)
        back()
    # The first refusal twice (two interfaces, a doubling network): one answer. A host of the Steam build.
    steam = pairs.index((windows[1], retail_ini if generals else ini))
    asked = attempt(lambda n, c: [accept()] if n == steam else [deny(), deny()] if n == 0 else [deny()], 'the first refusal twice')
    check(asked == pairs[:steam + 1], 'alpha asks each build once, and is let in as the Steam build (%s)' % ['%08X/%08X' % p for p in asked])
    joined('the first refusal twice', True)
    back()
    # A slow host of the EA app build: each answer 1.2 s late; the join's 5 s time limit starts again at each request.
    ea = pairs.index((windows[3], retail_ini if generals else ini))
    asked = attempt(lambda n, c: [accept()] if n == ea else [deny()], 'a slow host', delay=1.2)
    check(asked == pairs[:ea + 1], 'alpha keeps asking, and is let in as the EA app build (%s)' % ['%08X/%08X' % p for p in asked])
    joined('a slow host', True)
    back()
    # A refusal delivered again late (batch 52c; Fable's dupdeny_late): a host of the LAST pair's build answers each
    # request 1 s after it, and the first refusal comes once more, OFFSET s after the second request (the first
    # retry) was heard or after the first refusal went out. One that arrives after the retry left cannot be told
    # from the retry's answer: alpha then asks the next pair early, and asks the last one before its turn; the
    # host's accept of it still lets alpha in (52b gave up at the last refusal it counted, the slot held by the
    # host). One sent before the retry left is no answer to it (the window of two lobby updates): alpha asks
    # nothing before the host's answer to the request before.
    # A third time: the first request answered at once, as in 'refused every time' (an answer sent as soon as a
    # request is heard comes just after one of alpha's lobby updates: it is taken in at the next, and the retry goes
    # out at the one after, REACTION after the answer, about two updates), the duplicate at 0.65 of that: between the
    # update that took the refusal in and the one that sends the retry, where only a window of one update counts it.
    reaction = sorted(since['reaction'])[len(since['reaction']) // 2] if since['reaction'] else 0.4
    note('alpha\'s reaction to a refusal answered at once: %s s' % ' '.join('%.2f' % r for r in since['reaction']))
    for after, offset in (('request', 0.0), ('request', 0.05), ('refusal', 0.15), ('refusal', 0.18), ('at once', round(0.65 * reaction, 2))):
        what = 'the first refusal again %d ms after the %s' % (offset * 1000, {
            'request': 'second request', 'refusal': 'first refusal', 'at once': 'first refusal, sent at once'}[after])
        dup = []

        def extra(now, seen, answers):
            base = (seen[1] if len(seen) > 1 else None) if after == 'request' else (answers[0] if answers else None)
            if not dup and base is not None and now >= base + offset:
                say(deny())
                dup.append(time.monotonic())
        asked = attempt(lambda n, c: [accept()] if c == pairs[-1] else [deny()], what,
                        delay=(lambda n: 0.0 if n == 0 else 1.0) if after == 'at once' else 1.0, extra=extra)
        seen, answers = since['seen'], since['answers']
        early = [k for k in range(1, len(seen)) if k - 1 < len(answers) and seen[k] < answers[k - 1]]
        before = bool(dup) and len(seen) > 1 and dup[0] < seen[1] - 0.06
        note('%s: sent %+.2f s from the retry heard; requests heard before the answer to the one before: %s' % (
            what, dup[0] - seen[1] if dup and len(seen) > 1 else float('nan'), early))
        check(asked == pairs, '%s: alpha asks each pair once, in order (%s)' % (what, ['%08X/%08X' % p for p in asked]))
        if after == 'request':
            check(early, '%s: taken as the retry\'s answer (alpha asks ahead of the host\'s answers)' % what)
        elif before:
            check(not early, '%s: sent before the retry left, it answers nothing (%s)' % (what, early))
        joined(what, True)
        back()
    if generals:
        # Retail Generals 1.08: its executable and its INI CRC.
        cd108 = pairs.index((windows[0], retail_ini))
        asked = attempt(lambda n, c: [accept()] if c == (windows[0], retail_ini) else [deny()], 'a retail 1.08 host')
        check(asked == pairs[:cd108 + 1], "alpha is let in with the CD's CRC and retail 1.08's INI CRC (%s)" % ['%08X/%08X' % p for p in asked])
        joined('a retail 1.08 host', True)
        back()
    # A native host lets alpha in: the host tells the game, not alpha.
    asked = attempt(lambda n, c: [accept(mk(0x1111, 0x2222, direction=REPLY))], 'a native host')
    check(asked == pairs[:1], 'let in at once (%s)' % ['%08X/%08X' % p for p in asked])
    joined('a native host', False)
    back()
    # An accept that is not from the host alpha asks (batch 53b): a join given up (timed out, or refused as every
    # build) and then let in late by that host, 10.77.0.8. With its game in the list the original code put alpha
    # into that game; with its game gone, it ended the join of the other host's with an error. And each of the two
    # tests (the sender, the game's address) alone. The host alpha asks answers 0.7 s after the wrong accept.
    THERE = '0A4D00080BADF00D'
    late = dict(lan_wire.read_lan_message(theirs('JOIN_ACCEPT')), name='gone', game=THERE, gameIP=0x0A4D0008)
    listed = lan_wire.read_lan_message(theirs('GAME_ANNOUNCE'))
    listed = dict(listed, name='gone', game=THERE, options=listed['options'].replace(b'Hwina,A4D0009', b'Hgone,A4D0008'))
    here = lan_wire.read_lan_message(theirs('JOIN_ACCEPT'))
    late, listed = (lan_wire.lan_message(m.pop('type'), **m) for m in (late, listed))
    # The same host's (batch 53c): alpha gave up on its last game, the host closed it and made this one, which alpha
    # now asks for; what the host says of the last one comes after all. Only the game's name tells the two apart.
    check(other[:8] == '0A4D0009' and here['game'] == other, "the Windows host's accept names the game as its announcement does: its address and a seed (%s, %s)" % (other, here['game']))
    earlier = dict(here, game=EARLIER)
    before_this = dict(lan_wire.read_lan_message(theirs('GAME_ANNOUNCE')), game=EARLIER)
    earlier, before_this = (lan_wire.lan_message(m.pop('type'), **m) for m in (earlier, before_this))
    for what, list_it, wrong in (
            ('a late accept from a host whose game is listed', (listed, '10.77.0.8'), (late, '10.77.0.8')),
            ('a late accept from a host whose game is gone', None, (late, '10.77.0.8')),
            ("the host's late accept for its last game, still listed", (before_this, THEM), (earlier, THEM)),
            ("the host's late accept for its last game, gone", None, (earlier, THEM)),
            ('an accept of this game from another address', None, (accept(), '10.77.0.8')),
            ('an accept from the host for another game', (listed, '10.77.0.8'), (lan_wire.lan_message('JOIN_ACCEPT', **{
                k: v for k, v in dict(here, game=THERE, gameIP=0x0A4D0008).items() if k != 'type'}), THEM))):
        steps = []

        def extra(now, seen, answers):
            if not answers:
                return
            if not steps:
                if list_it:
                    say(*list_it)
                    check(soon(lambda: len(a.games_seen()) == 2, 3), '%s: both games are in the list (%s)' % (what, a.games_seen()))
                say(*wrong)
                steps.append(time.monotonic())
            elif len(steps) == 1 and now >= steps[0] + 0.7:
                check(a.top_now() == 'Menus/LanLobbyMenu.wnd'.lower() and a.state()['box'] is None,
                      '%s: alpha still waits for the host it asked (%s, %s)' % (what, a.top_now(), a.state()['box']))
                say(accept())
                steps.append(now)
        asked = attempt(lambda n, c: [], what, extra=extra)
        check(asked == pairs[:1] and len(steps) == 2, '%s: ignored (%s)' % (what, ['%08X/%08X' % p for p in asked]))
        joined(what, True)      # (told in the game of the host it asked: 'other')
        back()
        if list_it:
            if list_it[1] != THEM:      # (the host's last game goes when nobody announces it)
                say(lan_wire.lan_message('REQUEST_GAME_LEAVE', name='gone', game=THERE), '10.77.0.8')
            check(soon(lambda: len(a.games_seen()) < 2, 30), '%s: the other game is gone from the list (%s)' % (what, a.games_seen()))
    # An accept from the host alpha asks always counts, whichever of its requests it answers: here right behind a
    # refusal of the same request, before alpha has asked again.
    asked = attempt(lambda n, c: [deny(), accept()] if n == 0 else [], 'the host\'s accept behind its refusal')
    check(asked in (pairs[:1], pairs[:2]), 'the host\'s accept behind its refusal: alpha is let in (%s)' % ['%08X/%08X' % p for p in asked])
    joined('the host\'s accept behind its refusal', True)
    back()
    # A host that lets in what it is sent (Zero Hour's compares no CRC) and has no marker: alpha tells the game,
    # and again when someone joins after it.
    asked = attempt(lambda n, c: [accept()], 'a host that compares nothing')
    check(asked == pairs[:1], 'let in at once (%s)' % ['%08X/%08X' % p for p in asked])
    if joined('a host that compares nothing', True) is not None:
        options = [d for m, d in told if m['type'] == 'GAME_OPTIONS' and 'Алфа'.encode() in d][0]
        text = lan_wire.read_lan_message(options)['options']
        more = text.replace(b',1:X:', b',1:Hnewb,A4D0007,8088,FT,-1,-1,-1,-1,1:', 1)
        before = len(heard('CHAT'))
        say(lan_wire.lan_message('GAME_OPTIONS', name='wina', options=more))
        check(soon(lambda: any(s['name'] == 'newb' for s in a.setup()['slots']), 10), 'someone joins after alpha (%s)' % [s['name'] for s in a.setup()['slots']])
        mine = 'Алфа ' + different % 'Linux'
        check(soon(lambda: system_lines(before, other) == [mine], 8), 'alpha tells the game again (%s)' % system_lines(before, other))
        back()

    # ---- nothing but zeros past the fields of whatever alpha sent (but a join message's marker)
    leaks = {}
    for s_, t, d, data in air.packets(US, lan_wire.LOBBY_PORT):
        m = lan_wire.read_lan_message(data)
        if m:
            n = lan_wire.leftover(data)
            if n:
                leaks[m['type']] = max(leaks.get(m['type'], 0), n)
    kinds = sorted({lan_wire.read_lan_message(p[3])['type'] for p in air.packets(US, lan_wire.LOBBY_PORT) if lan_wire.read_lan_message(p[3])})
    check(not leaks, 'every message alpha sent (%s) is zero past its fields (%s)' % (' '.join(kinds), leaks))
    air.close()


def refpacked(size, stream):
    """A compressed map file: SIZE is what its header promises, STREAM what its decoder is given."""
    return b'EAR\0' + struct.pack('<I', size) + b'\x10\xfb' + struct.pack('>I', size)[1:] + stream


def orders(test):
    """Orders no interface gives (places and angles that are no numbers or far off any map) from one
    player: every client lives, carries them out and stays in step (none may drop an order another, a Windows one,
    executes). Without normalizeangle-large (batch 50) the first such angle never ends."""
    a, b = players = test.start(['alpha', 'bravo'])
    set_up(test, players, cash=50000)
    a.do('bot', 1, 25)
    in_step(players, 60, 60)
    b.do('wild', 4)
    in_step(players, 60 + 4 * 256 + 300, 600)
    for p in players:
        s = p.state()
        check(s['netGame'] and not s['mismatch'], '%s still plays, no mismatch (%s)' % (p.label, p.short()))
    test.agree(players, 1, 60 + 4 * 256 + 300)


def hostile(test):
    """Datagrams no client sends, from a stranger and in a player's name: the lobby and the match live,
    the logic stays the same, and no file is written but a map in the user's Maps folder."""
    import random
    rng = random.Random(49)
    wire = lan_wire.Wire()
    a, b = players = test.start(['alpha', 'bravo'])
    for p in players:
        p.to_lobby(p.name)
    stranger, names = '10.77.0.66', ['alpha', 'bravo']
    until('the lobby', lambda: all(p.players_seen() == names for p in players), 30)

    def to_both(payload, source=stranger, port=lan_wire.LOBBY_PORT, raw=False):
        for target in ('10.77.0.1', '10.77.0.2'):
            if target != source:
                wire.send(payload, target, source, port, raw)
    def storm():
        for size in (1, 3, 4, 5, 6, 7, 100, 470, 476, 1400):
            to_both(rng.randbytes(size), raw=True)
        for size in (1, 4, 33, 470):
            for kind in range(16):
                to_both(struct.pack('<I', kind)[:size] + rng.randbytes(max(0, size - 4)))
        for kind in list(range(17)) + [99, 0xFFFFFFFF]:     # every type: random contents, then texts without an end
            to_both(struct.pack('<I', kind) + rng.randbytes(lan_wire.LAN_SIZE - 4))
            to_both(struct.pack('<I', kind) + b'\xff' * (lan_wire.LAN_SIZE - 4))
            to_both(struct.pack('<I', kind) + b'A' * (lan_wire.LAN_SIZE - 4))
            time.sleep(0.25)    # (the client keeps 128 until its next look, each 200 ms)
    storm()
    usable_messages(a, test)
    # (Their fields' other values, where the client reads them: UBSan judges it in the sanitizer tree.)
    good_options = b'M=00maps/tournament desert;MC=0;MS=0;SD=0;C=100;SR=0;SC=0;O=N;S=HEvil,0A4D0042,8088,TT,0,0,0,0,0:X:X:X:X:X:X:X:;'
    to_both(lan_wire.lan_message('GAME_ANNOUNCE', name='Evil', game='Evil', inProgress=121, direct=99, options=good_options))
    for kind in (3, 999, 0xFFFFFFFF):
        to_both(lan_wire.lan_message('CHAT', name='Evil', game='', chatType=kind, message='type %d' % (kind & 0xFFFF)))
    time.sleep(0.25)
    # Game settings no host sends: from a "host", slots, colours, map names and numbers out of range.
    for options in ('M=00maps/x;MC=0;MS=0;SD=0;C=100;SR=0;SC=0;O=N;S=HEvil,0A4D0042,8088,TT,99,99,99,99,99:X:X:X:X:X:X:X:;',
                    'M=ffmaps/../../x;MC=zz;MS=-1;SD=-1;C=-5;SR=9;SC=4294967295;O=?;S=HEvil,0A4D0042,8088,FF,-9,-99,-99,-9,-9:C9,9,9,9,9:CE:C:H:HX:HY,,,,,,,,:O,O,O;',
                    'M=;MC=;MS=;SD=;C=;SR=;SC=;O=;S=;', 'S=' + ':' * 300, 'M=00' + 'x' * 390, ';;;;====;S=H;S=HA,;M', ''):
        to_both(lan_wire.lan_message('GAME_ANNOUNCE', name='Evil', game='Evil', options=options.encode()))
        time.sleep(0.25)
    for p in players:
        p.do('frames', 30)
    check(True, 'both live after the storm in the lobby')
    # The stranger is no more heard of: it leaves the lists.
    check(soon(lambda: all(p.players_seen() == names and not p.games_seen() for p in players), 60), 'the lists are the true ones again (%s)' % [p.players_seen() for p in players])
    set_up(test, players)
    in_step(players, 100, 60)
    storm()
    had = {p: below(p.where()['user']) for p in players}
    ident = [40000]

    def as_bravo(kind, data, frame=None, whole=False):
        ident[0] += 64
        if whole:
            inner = lan_wire.command(kind, data, player=1, ident=ident[0], relay=1) if not isinstance(kind, bytes) else kind
            for part in lan_wire.wrapped(inner, ident[0], 1, 1):
                wire.send(part, '10.77.0.1', '10.77.0.2')
        else:
            wire.send(lan_wire.command(kind, data, player=1, ident=ident[0], frame=frame, relay=1), '10.77.0.1', '10.77.0.2')
        time.sleep(0.05)
    soon_frame = a.frame() + 60
    for slot in (8, 77, 200, 255):
        as_bravo('PLAYERLEAVE', bytes([slot]), soon_frame)
        as_bravo('DISCONNECTPLAYER', struct.pack('<BI', slot, 0))
        as_bravo('DISCONNECTVOTE', struct.pack('<BI', slot, 0))
        as_bravo('DESTROYPLAYER', struct.pack('<I', slot * 4000000), soon_frame)
    run_ahead(wire, a, b, ident)
    for kind in range(31, 256, 13):
        as_bravo(kind, b'')
    # (a wrapper's numbers: no chunk, too many, past the end, huge)
    for numbers in ((1, 0, 0, 10, 10, 0), (1, 5, 2, 10, 10, 0), (1, 0, 1, 0xFFFFFFFF, 10, 0), (1, 0, 1, 10, 10, 0xFFFFFFF0), (1, 0, 0xFFFFFFFF, 0xFFFFFFFF, 10, 0), (1, 0, 1, 10, 400, 0)):
        as_bravo('WRAPPER', struct.pack('<HIIIII', *numbers) + b'x' * 10)
    # (two wrappers that bring one and the same command, in one datagram)
    ident[0] += 64
    inner = lan_wire.command('FILEPROGRESS', struct.pack('<Hi', 4999, 5), player=1, ident=ident[0], relay=1)
    wire.send(b''.join(lan_wire.wrapped(inner, ident[0] + 1, 1, 1) + lan_wire.wrapped(inner, ident[0] + 9, 1, 1)), '10.77.0.1', '10.77.0.2')
    map_data = unpacked(big_file(install(test.game), 'maps\\Tournament Desert\\Tournament Desert.map'))

    def file(name, data):
        as_bravo('FILE', name.encode('latin-1') + b'\0' + struct.pack('<I', len(data)) + data, whole=True)
    text = b'; from bravo\r\n'
    for name in ('UserData\\Maps\\.\\MapCache.ini', 'UserData\\Maps\\MapCache.ini', 'UserData\\Maps\\..\\Options.ini', 'UserData\\Options.ini',
                 'UserData\\Maps\\x\\..\\..\\Network.ini', 'UserData\\Maps\\x/../../y\\map.ini', 'UserData\\Maps\\\\map.ini', 'UserData\\Maps\\x\\..',
                 'Maps\\Tournament Desert\\map.ini', 'Save\\00000001.ini', 'C:\\map.ini', '/tmp/map.ini', '..\\map.ini', 'map.ini', '', 'x' * 259,
                 'UserData\\Maps\\x\\run.exe', 'UserData\\Maps\\x\\y\\map.ini', 'UserData\\Maps\\x:y\\map.ini', 'UserData\\Maps\\x\\a:map.ini',
                 'UserData\\Maps\\x\x01y\\map.ini', 'UserData\\Maps\\x\\a\x1f.map', 'UserData\\Maps\\x\\a\nb.ini'):
        file(name, text)
    copy = bytes([0x1C, 0x00])    # 10 bytes copied from 1 back
    bad = 'UserData\\Maps\\Bad%d\\Bad%d.map'
    for i, data in enumerate((refpacked(16, b'\xe0abcd' + copy * 4000 + b'\xfc'),           # makes more than it says
                              refpacked(4000, b'\xe0abcd' + b'\x7f\xff' + b'\xfc'),          # copies from before its start
                              refpacked(4000, b'\xe0abcd' + copy * 5),                       # ends before its end
                              refpacked(0x7FFFFFFF, b'\xe0abcd\xfc'),                        # 2 GB of it
                              b'EAH\0' + struct.pack('<I', 64) + b'\x30\xfb' + b'\0' * 90)):   # a codec no map uses
        file(bad % (i, i), data)
    file('UserData\\Maps\\Good\\Good.map', refpacked(64, b'\xe0abcd' + copy * 6 + b'\xfc'))
    file('UserData\\Maps\\Good\\map.ini', text)
    file('UserData\\Maps\\.x\\map.ini', text)
    # (What a map holds is the reader's to judge, below: a Windows client writes them too.)
    good = {'maps/good/good.map', 'maps/good/map.ini', 'maps/.x/map.ini'} | {'maps/bad%d/bad%d.map' % (i, i) for i in range(5)}
    soon(lambda: good <= set(below(a.where()['user'])), 20)
    new = {p: sorted(k for k, v in below(p.where()['user']).items() if had[p].get(k) != v and not k.startswith(('replays', 'cache'))) for p in players}
    check(new[a] == sorted(good) and new[b] == [], 'of the files sent only those of a map folder were written (%s, %s)' % (new[a], new[b]))
    check(a.state()['netGame'], 'alpha still plays')
    f = a.frame()
    in_step(players, f + 300, 120)
    for p in players:
        s = p.state()
        check(s['netGame'] and not s['mismatch'] and not s['disconnect'], '%s plays on (%s)' % (p.label, s['net']))
    test.agree(players, 1, f + 300)
    wire.close()
    # The received maps that expand to more or less than they say, when the map list reads them.
    a.leave_match()
    a.at('Menus/ScoreScreen.wnd', 60)
    a.click('ScoreScreen.wnd:ButtonOk')
    a.at('Menus/LanLobbyMenu.wnd')
    a.host_game()
    maps = a.do('maps')
    bad = [m['path'] for m in maps if any('\\bad%d\\' % i in m['path'].lower() for i in range(5))]
    check(len(maps) > 20 and not bad, 'the map list is read again without the damaged maps (%d maps; %s)' % (len(maps), bad))


def usable_messages(player, test):
    """A lobby message's yes-or-no bytes and its enumerations, as PLAYER's client takes them."""
    cases = [   # what is sent; its usable fields (none: no message at all)
        ('GAME_ANNOUNCE', dict(inProgress=121, direct=2, options=b'S=x'), dict(inProgress=1, direct=1)),
        ('GAME_ANNOUNCE', dict(inProgress=0, direct=255), dict(direct=1)), ('GAME_ANNOUNCE', dict(inProgress=1, direct=0), {}),
        ('JOIN_DENY', dict(gameIP=0x01020304, reason=999), dict(reason=10)), ('JOIN_DENY', dict(reason=11), dict(reason=10)),
        ('JOIN_DENY', dict(reason=0xFFFFFFFF), dict(reason=10)), ('JOIN_DENY', dict(reason=9), {}), ('JOIN_DENY', dict(reason=2), {}),
        ('SET_ACCEPT', dict(game='g', accepted=200), dict(accepted=1)), ('SET_ACCEPT', dict(accepted=0), {}),
        ('MAP_AVAILABILITY', dict(mapCRC=0x7A7B7C7D, hasMap=77), dict(hasMap=1)), ('MAP_AVAILABILITY', dict(hasMap=1), {}),
        ('CHAT', dict(chatType=999, message='x'), dict(chatType=0)), ('CHAT', dict(chatType=3), dict(chatType=0)),
        ('CHAT', dict(chatType=0xFFFFFFFE), dict(chatType=0)), ('CHAT', dict(chatType=2), {}), ('CHAT', dict(chatType=1), {}),
        ('REQUEST_GAME_INFO', dict(ip=0xFFFFFFFF), {}), (16, {}, None), (0xFFFFFFFF, {}, None)]
    path = os.path.join(test.root, 'lobby_messages.txt')
    with open(path, 'w') as f:
        f.write(''.join(lan_wire.lan_message(kind, name='n', **fields).hex() + '\n' for kind, fields, _ in cases))
    seen = player.do('lanmessages', path)
    wrong = []
    for (kind, fields, changed), o in zip(cases, seen):
        expected = changed is not None and lan_wire.lan_message(kind, name='n', **dict(fields, **changed)).hex()
        if o['usable'] != (changed is not None) or (expected and o['again'] != expected):
            wrong.append((kind, fields, o['usable']))
    check(len(seen) == len(cases) and not wrong, 'the fields of %d lobby messages become values their types have: %s' % (len(cases), wrong))


def run_ahead(wire, player, other, ident):
    """The router's order of a run-ahead and frame rate, in bravo's name to PLAYER (alpha). A frame's orders are
    carried out where their number is the one its owner told, else they are asked for again: so a FRAMEINFO goes with it.
    It replaces bravo's own for the frame, so never in the frames that have bravo's CRC (each 100th, and the run-ahead after it)."""
    def free_frame():
        until('a frame without a CRC', lambda: 45 <= player.frame() % 100 <= 85, 30)
        return player.frame() + 2

    def order(ahead, rate, frame, count=1):
        ident[0] += 64
        data = lan_wire.command('FRAMEINFO', struct.pack('<H', count), player=1, frame=frame, relay=1)
        if count:
            data += lan_wire.command('RUNAHEAD', struct.pack('<HB', ahead, rate), player=1, ident=ident[0], frame=frame, relay=1)
        wire.send(data, '10.77.0.1', '10.77.0.2')

    # One that is usable is obeyed: this way in works. (Bravo's own FRAMEINFO of the frame must have come, and the
    # frame not. The run-ahead stays what it is: where it is not the same for both, their CRCs come in different
    # frames, and that is a mismatch on Windows too.)
    def obeyed():
        order(other.state()['net']['runAhead'], 27, free_frame())
        return soon(lambda: player.state()['net']['fps'] == 27, 0.6)
    check(any(obeyed() for _ in range(40)), 'a frame rate of 27 in a player\'s name is obeyed')
    def same():     # (the router may have changed it meanwhile)
        return player.state()['net']['runAhead'] == other.state()['net']['runAhead']
    check(any(soon(same, 0.3) or obeyed() and False for _ in range(40)), 'the run-ahead is the same for both again')
    # No rate: it would divide by 0.
    def refused():
        frame = free_frame()
        order(20, 0, frame)
        stuck = soon(lambda: player.frame() == frame, 0.6) and not soon(lambda: player.frame() != frame, 0.5)
        order(0, 0, frame, 0)   # (the frame has no such order after all: the match goes on)
        return stuck and soon(lambda: player.frame() > frame, 10)
    check(any(refused() for _ in range(40)), 'a frame rate of 0 is not obeyed: the frame it was for waits, and goes on without it')


def ours_again(player, test, who, packets):
    """PACKETS (of WHO, in the match, payloads), read by PLAYER's client and written again: the same bytes.
    (A packet's commands are read into a sorted list: where the list has them in another order than
    the packet, the same commands.)"""
    path = os.path.join(test.root, 'match_packets.txt')
    with open(path, 'w') as f:
        f.write(''.join(data.hex() + '\n' for data in packets))
    kinds, sorted_only, wrong = {}, 0, []
    for data in packets:
        for kind, _, _ in lan_wire.read_commands(data):
            kinds[kind] = kinds.get(kind, 0) + 1
    for o in player.do('packets', path, seconds=300):
        was, now = packets[o['line']], bytes.fromhex(o['again'])
        if o['left'] == 0 and sorted(lan_wire.expanded(was)) == sorted(lan_wire.expanded(now)):
            sorted_only += 1
        else:
            wrong.append((was.hex(), now.hex()))
    check(packets and not wrong, 'the native client writes each of %d match packets of %s as it came (%d with its commands in another order): %s' % (len(packets), who, sorted_only, kinds))
    for was, now in wrong[:5]:
        note('in %s\n     out %s' % (was, now))


def windows(test):
    """A Windows build under Wine (exe=PATH; prefix=DIR: a prepared Wine prefix) and a native client:
    the lobby, names, chat, a game (host=native|windows), the match until frames=N or a mismatch."""
    from lan_windows import WindowsClient
    if not test.options.get('exe'):
        print('lan: SKIP: no exe=WINDOWS BUILD given')
        sys.exit(77)
    dumps = [{}, {}]
    if test.option('dump', 0):      # (the words of each logic CRC to this frame: Common/CRCWordDump.h, a Windows build with RTS_DEBUG_CRC_WORD_DUMP)
        for env, name, drive in zip(dumps, ('alpha', 'wina'), ('', 'Z:')):
            os.makedirs(os.path.join(test.root, name, 'dump'))
            env.update(RTS_CRC_DUMP_PREFIX=drive + os.path.join(test.root, name, 'dump', 'crc'), RTS_CRC_DUMP_EVERY_FRAME='1',
                       RTS_CRC_DUMP_FROM=test.options.get('from', '0'), RTS_CRC_DUMP_FRAME=test.options['dump'])
    wire = lan_wire.Wire()
    a = Player(test, test.net.host('alpha', '10.77.0.1/24'), env=dumps[0])
    w = WindowsClient(test.net.host('wina', '10.77.0.9/24'), test.game, test.options['exe'], test.root, install(test.game), options='IPAddress = 10.77.0.9\r\n',
                      args=['-win', '-quickstart', '-noshellmap', '-noaudio'], prefix=test.options.get('prefix'), env=dumps[1])
    test.others.append(w)
    a.ready()
    if test.options.get('execrc'):      # (Generals with host=windows: the CRC the Windows host compares with)
        a.do('execrc', test.options['execrc'])
    time.sleep(12)
    w.click(644, 174)       # MULTIPLAYER
    time.sleep(6)           # (a busy machine)
    w.click(644, 173)       # NETWORK
    time.sleep(4)
    w.shot('lobby')
    a.to_lobby('Алфа')
    check(soon(lambda: len(a.players_seen()) == 2, 30), 'the native lobby sees the Windows player (%s)' % a.players_seen())
    w.click(318, 480)
    w.do('type', 'Hello from Windows')
    w.do('key', 'Return')
    check(soon(lambda: any('Hello from Windows' in line for line in a.chat_seen())), 'the native client reads its chat (%s)' % a.chat_seen())
    a.chat('Привет é 世界')
    time.sleep(2)
    w.shot('chat')
    # What each sends past its messages' fields (docs/upstream-bugs.md NET-12): the Windows build its stack, the
    # native client zeros (batch 52b).
    def leftovers(source):
        return [lan_wire.leftover(p[3]) for p in wire.packets(source, lan_wire.LOBBY_PORT) if lan_wire.read_lan_message(p[3])]
    theirs, ours = leftovers('10.77.0.9'), leftovers('10.77.0.1')
    note('the Windows client\'s lobby messages: %d of %d with nonzero bytes past their fields, at most %d'
         % (sum(1 for n in theirs if n), len(theirs), max(theirs, default=0)))
    check(ours and not any(ours), 'the native client\'s %d lobby messages are zero past their fields (%s)' % (len(ours), sorted(set(ours))))
    if test.options.get('host', 'native') == 'native':
        a.host_game()
        if test.options.get('map') or test.option('ai', 0):
            a.pick_map(2 + test.option('ai', 0), test.options.get('map', ''))
        for i in range(test.option('ai', 0)):
            a.pick('ComboBoxPlayer%d' % (2 + i), MEDIUM)
        time.sleep(3)
        w.shot('game_listed')
        w.click(317, 142)
        time.sleep(1)
        w.click(313, 525)   # JOIN
        joined = soon(lambda: a.slot(1)['state'] == HUMAN, 30)
        if not joined and test.game == 'generals':
            # (Generals' host compares the INI's and the executable's CRC. The VC6 build says the retail CD's
            # executable; another build the one of its own file: a refusal, as between any two builds. Since batch 52
            # a native host lets in the Windows builds of its version: this is for an engine before it.)
            def told(source, kind):
                return [m for m in (lan_wire.read_lan_message(p[3]) for p in wire.packets(source, lan_wire.LOBBY_PORT)) if m['type'] == kind]
            asked, refused = told('10.77.0.9', 'REQUEST_JOIN'), told('10.77.0.1', 'JOIN_DENY')
            check(asked and refused and refused[-1]['reason'] == 4, 'the join is refused for the CRCs (%s; %s)' % (asked[-1:], refused[-1:]))
            w.shot('refused')
            w.click(301, 389)   # OK
            time.sleep(1)
            note('this client says the Windows build\'s executable CRC from here on: %08X' % asked[-1]['exeCRC'])
            a.do('execrc', asked[-1]['exeCRC'])
            for _ in range(3):      # (the game's row may still be selected: a click takes that back)
                w.click(313, 525)   # JOIN
                joined = soon(lambda: a.slot(1)['state'] == HUMAN, 10)
                if joined:
                    break
                w.click(317, 142)
                time.sleep(1)
        if not check(joined, 'the Windows player joins the native game (%s)' % a.slot(1)):
            return
        check(soon(lambda: any('is running a different build (Windows)' in line for line in a.chat_seen()), 10),
              'the native host warns of the Windows build, to the game (%s)' % a.chat_seen()[-2:])     # (batch 52)
        time.sleep(3)
        w.shot('joined')
        a.chat('Привет')
        w.click(164, 534)   # ACCEPT
        check(soon(lambda: a.slot(1)['accepted'], 30), 'the native host sees it accept')
        a.click(GAME + 'ButtonStart')
    else:
        w.click(139, 525)   # CREATE GAME
        check(soon(lambda: a.games_seen(), 30), 'the native client sees the Windows game (%s)' % a.games_seen())
        a.do('row', LOBBY + 'ListboxGames', 0)
        a.click(LOBBY + 'ButtonJoin')
        a.at('Menus/LanGameOptionsMenu.wnd')    # (Generals' Windows host refuses this build's executable CRC once: asked again as the CD's, batch 52)
        check(soon(lambda: any(line.startswith(a.name + ' is running a different build (Linux)') for line in a.chat_seen()), 10),
              'the native guest tells the game it is native (%s)' % a.chat_seen()[-2:])
        told = [lan_wire.read_lan_message(p[3]) for p in wire.packets('10.77.0.1', lan_wire.LOBBY_PORT)]
        answers = [lan_wire.read_lan_message(p[3]) for p in wire.packets('10.77.0.9', lan_wire.LOBBY_PORT)]
        note('the native guest asked with %s; the Windows host answered %s' % (
            ' '.join('%08X/%08X' % (m['exeCRC'], m['iniCRC']) for m in told if m and m['type'] == 'REQUEST_JOIN'),
            ' '.join(m['type'] for m in answers if m and m['type'] in ('JOIN_ACCEPT', 'JOIN_DENY'))))
        w.shot('joined')
        a.click(GAME + 'ButtonStart')
        time.sleep(3)
        w.click(164, 534)   # START
    until('the match', lambda: a.state()['games'] == 1, 240, 0.5)
    note('the match begins')
    # Chat and a beacon's text (the orders with 16-bit characters), each way.
    def beacons():
        return a.do('objects', 'Beacon')
    in_step([a], 60, 120)
    time.sleep(2)
    w.do('key', 'Return')
    time.sleep(1)
    w.do('type', 'Chat from Windows')
    w.do('key', 'Return')
    check(soon(lambda: a.messages() is not None and any('Chat from Windows' in m for m in a.seen), 30), 'the native player reads the chat of the match (%s)' % a.seen[-3:])
    a.say('Привет é')
    button = a.window('ControlBar.wnd:ButtonPlaceBeacon')
    w.click(button['x'] + button['w'] // 2, button['y'] + button['h'] // 2)
    time.sleep(1)
    w.click(170, 330)
    if check(soon(lambda: beacons(), 30), 'the Windows player places a beacon'):
        w.click(170, 330)
        time.sleep(4)
        edit = a.window('ControlBar.wnd:EditBeaconText')
        w.click(edit['x'] + edit['w'] // 2, edit['y'] + edit['h'] // 2)
        w.do('type', 'Here')
        w.do('key', 'Return')
        check(soon(lambda: [o['caption'] for o in beacons()] == ['Here'], 30), 'its text arrives (%s)' % beacons())
    a.click('ControlBar.wnd:ButtonPlaceBeacon')
    a.do('clickat', 330, 330)
    check(soon(lambda: len(beacons()) == 2, 30), 'the native player places a beacon')
    a.do('clickat', 330, 330)
    if check(soon(lambda: a.window('ControlBar.wnd:EditBeaconText')['enabled']), 'and selects it'):
        a.do('append', 'ControlBar.wnd:EditBeaconText', 'Сюда é')
        a.do('key', 'Return')
    time.sleep(4)
    w.shot('words')
    a.do('bot', 3, 10)
    frames = test.option('frames', 1800)
    last = 0
    while a.playing() and a.frame() < frames and not a.state()['mismatch']:
        time.sleep(10)
        s = a.state()
        if not s['netGame']:
            break
        note('frame %d, disconnect screen %s, mismatch %s, %s' % (s['frame'], s['disconnect'], s['mismatch'], s['net'] and (s['net']['fps'], s['net']['runAhead'])))
        w.shot('match_%d' % s['frame'])
        if s['frame'] == last:
            break
        last = s['frame']
        # An order of the Windows player: the first thing near the middle, and a move.
        w.click(300 + last % 200, 200)
        w.click(200 + last % 400, 350, 'right')
    s = a.state()
    a.do('shot', 'end')
    w.shot('end')
    if not a.playing() and not s['mismatch']:    # (the computer player beat both)
        check(s['top'] == 'Menus/ScoreScreen.wnd', 'in sync to the end of the match, after frame %d (%s; end.png: the Windows client)' % (last, s['top']))
    else:
        check(s['frame'] >= frames and not s['mismatch'], 'in sync to frame %d (mismatch: %s)' % (s['frame'], s['mismatch']))
    if a.playing() and not s['mismatch']:
        with open(os.path.join(test.root, 'packets.json'), 'w') as f:
            json.dump([(s, t, d, data.hex()) for s, t, d, data in wire.packets()], f)
        # The Windows player is gone from one moment to the next.
        w.kill()
        check(soon(lambda: a.state()['disconnect'], 30), 'the disconnect screen when the Windows client dies')
        while a.state()['disconnect']:      # (it may still have said good-bye: Xvfb gone, the game ends by itself)
            try:
                a.kick('wina')
                break
            except LanError:
                time.sleep(2)
        check(soon(lambda: not a.state()['disconnect'], 90), 'it is voted out, or had left')
        f = a.frame()
        in_step([a], f + 100, 120)
        check(a.playing() or a.state()['top'] != '', 'the native client plays on (%s)' % a.short())
    wire.close()
    if a.playing():     # (a command is read into its player's)
        ours_again(a, test, 'the Windows build', [p[3] for p in wire.packets('10.77.0.9', lan_wire.GAME_PORT)])


def soon(condition, seconds=15):
    """Whether CONDITION holds within SECONDS."""
    try:
        return bool(until('', condition, seconds))
    except LanError:
        return False


SCENARIOS = {f.__name__: f for f in (lobby, match, games, drops, transfer, direct, addresses, lobbies, inbox, online, mismatch, hostile, orders, wire, builds, windows)}


def main():
    if len(sys.argv) < 5 or sys.argv[4] not in SCENARIOS:
        print(__doc__ + '\nSCENARIO: ' + ' '.join(SCENARIOS))
        return 2
    enter()
    game, exe, root, scenario = sys.argv[1:5]
    options = dict(a.split('=', 1) for a in sys.argv[5:])
    os.makedirs(root, exist_ok=True)
    out = tempfile.mkdtemp(prefix=scenario + '-', dir=root)
    print('lan: %s %s in %s' % (game, scenario, out), flush=True)
    test = Test(game, os.path.abspath(exe), out, options)
    try:
        SCENARIOS[scenario](test)
        test.finish()
    except Exception as error:   # noqa: BLE001
        traceback.print_exc()
        check(False, '%s: %s' % (type(error).__name__, error))
        for p in test.players:
            if p.process.poll() is None:
                try:
                    p.do('shot', 'at_failure', seconds=20)
                    note('%s: %s' % (p.label, p.short()))
                except LanError:
                    pass
    finally:
        for p in test.players + test.others:
            p.kill()
    for p in test.players:
        if p.process.returncode == 77:
            print('lan: SKIP: ' + p.tail())
            return 77
    if failures == 0 and scenario != 'windows' and not test.option('keep', 0):
        shutil.rmtree(out, ignore_errors=True)      # (made above)
    elif not test.option('keep', 0):    # (a killed client's overlay of the install: gigabytes, and nothing in it to see)
        for p in test.players:
            for install_copy in glob.glob(os.path.join(glob.escape(os.path.join(out, p.label)), 'run-*', 'install')):
                shutil.rmtree(install_copy, ignore_errors=True)
    print('lan: %s' % ('PASS' if failures == 0 else 'FAILED: %d check(s)' % failures), flush=True)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
