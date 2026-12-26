"""Review scenarios for batch 52 (cross-platform LAN joins), added to lan_test.py's by f52_lan.py.

  stale     a warning queued by a join that did not end in a slot (or whose guest left) names a later
            same-build guest of the same address
  echo      a host without a marker of its own that sends this client's marker back (a Windows stack)
  dupdeny   a refusal that arrives twice (two interfaces, a doubling network)
  start     the game starts within the warning's delay
  late      a guest that joins after the warning was sent
  unknown   what a Zero Hour / Generals native host says to the installed Steam build's CRC
"""
import json
import socket
import struct
import time

import lan_wire

US, US_IP = '10.77.0.1', 0x0A4D0001
WARN = 'is running a different build'


def add(L):
    check, note, soon, until, ip = L.check, L.note, L.soon, L.until, L.ip
    LOBBY, GAME = L.LOBBY, L.GAME

    def hosting(test, **more):
        air = lan_wire.Wire()
        a, = test.start(['alpha'], **more)
        crcs = a.do('buildcrcs')
        a.to_lobby('Алфа')
        a.host_game()
        for i in range(12):
            ip('neigh', 'replace', '10.77.0.%d' % (20 + i), 'lladdr', '02:00:00:00:00:01', 'dev', a.host.links[0][1], fd=a.host.fd)

        def heard(kind, source=US):
            return [(m, p[3]) for m, p in ((lan_wire.read_lan_message(p[3]), p) for p in air.packets(source, lan_wire.LOBBY_PORT)) if m and m['type'] == kind]

        def answers_to(want):   # (in the order heard)
            every = (lan_wire.read_lan_message(p[3]) for p in air.packets(US, lan_wire.LOBBY_PORT))
            return [m for m in every if m and m['type'] in ('JOIN_ACCEPT', 'JOIN_DENY') and m['playerIP'] == want]

        def ask(them, name, exe, ini=None, mark=None):
            request = lan_wire.lan_message('REQUEST_JOIN', name=name, gameIP=US_IP, exeCRC=exe, iniCRC=crcs['ini'] if ini is None else ini)
            if mark is not None:
                request = lan_wire.marked(request, mark)
            want = struct.unpack('>I', socket.inet_aton(them))[0]
            before = len(answers_to(want))
            air.send(request, US, them, lan_wire.LOBBY_PORT)

            def answers():
                return answers_to(want)
            soon(lambda: len(answers()) > before, 10)
            got = answers()[before:]
            return got[-1] if got else None

        def leave(them, name):
            air.send(lan_wire.lan_message('REQUEST_GAME_LEAVE', name=name, game=a.setup()['name']), US, them, lan_wire.LOBBY_PORT)

        def system_lines(since=0):
            return [m['message'] for m, r in heard('CHAT')[since:] if m['chatType'] == 2]
        return air, a, crcs, heard, ask, leave, system_lines

    def stale(test):
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
        # A: a Windows CRC under the host's own name passes the CRC rule and is refused for the name; at once the
        # host's own build asks from the same address under a free name.
        them = '10.77.0.20'
        got = ask(them, 'Алфа', windows[0])
        note('A1 (Windows CRC, the host\'s name): %s' % got)
        check(got and got['type'] == 'JOIN_DENY' and got['reason'] == 3, 'A: the Windows CRC with a taken name is refused for the name')
        got = ask(them, 'same', crcs['exe'])
        check(got and got['type'] == 'JOIN_ACCEPT', 'A: the same build from that address is let in (%s)' % got)
        time.sleep(5)
        lines = [line for line in a.chat_seen() if WARN in line]
        note('A: warnings shown %s; system lines sent %s' % (lines, system_lines()))
        check(not lines, 'A: no warning about a guest of the host\'s own build (REVIEW: a FAIL here is the stale warning)')
        leave(them, 'same')
        soon(lambda: not any(s['name'] == 'same' for s in a.setup()['slots']))
        # B: a Windows guest is let in and leaves at once; the same build joins from that address within the delay.
        them = '10.77.0.21'
        n = len(system_lines())
        got = ask(them, 'wcd', windows[0])
        check(got and got['type'] == 'JOIN_ACCEPT', 'B: the Windows build is let in')
        leave(them, 'wcd')
        soon(lambda: not any(s['name'] == 'wcd' for s in a.setup()['slots']), 3)
        got = ask(them, 'same2', crcs['exe'])
        check(got and got['type'] == 'JOIN_ACCEPT', 'B: then the same build from that address (%s)' % got)
        time.sleep(5)
        lines = system_lines(n)
        note('B: system lines sent %s' % lines)
        check(not any('same2' in line for line in lines), 'B: no warning that names the same-build guest (REVIEW: a FAIL here is the stale warning)')
        leave(them, 'same2')
        # C: the control: the same build alone, no warning.
        them = '10.77.0.22'
        n = len(system_lines())
        got = ask(them, 'same3', crcs['exe'])
        time.sleep(4)
        check(got and got['type'] == 'JOIN_ACCEPT' and not system_lines(n), 'C (control): the same build alone gets no warning (%s)' % system_lines(n))
        air.close()

    def late(test):
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
        a.pick_map(4)
        time.sleep(1)
        got = ask('10.77.0.20', 'wcd', windows[0])
        check(got and got['type'] == 'JOIN_ACCEPT', 'the Windows build is let in')
        check(soon(lambda: len(system_lines()) == 1, 8), 'one warning is sent (%s)' % system_lines())
        time.sleep(1)
        n = len(heard('CHAT'))
        got = ask('10.77.0.21', 'nat2', 0x0BADF00D, mark=lan_wire.marker(windows[0], 0x0BADF00D))
        check(got and got['type'] == 'JOIN_ACCEPT', 'another native build joins later')
        time.sleep(6)
        after = [m['message'] for m, r in heard('CHAT')[n:] if m['chatType'] == 2]
        note('system lines after the later join: %s' % after)
        check(any('wcd' in line for line in after), 'REVIEW: the later guest is told of the Windows guest already there (a FAIL: it never learns)')
        air.close()

    def start(test):
        """The host starts within the delay: is the warning sent at all?"""
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
        game = a.setup()['name']
        them = '10.77.0.20'
        got = ask(them, 'wcd', windows[0])
        check(got and got['type'] == 'JOIN_ACCEPT', 'the Windows build is let in')
        t0 = time.monotonic()
        # (the guest accepts at once, has the map; the host presses START)
        air.send(lan_wire.lan_message('MAP_AVAILABILITY', name='wcd', game=game, mapCRC=0, hasMap=1), US, them, lan_wire.LOBBY_PORT)
        air.send(lan_wire.lan_message('SET_ACCEPT', name='wcd', game=game, accepted=1), US, them, lan_wire.LOBBY_PORT)
        soon(lambda: a.slot(1)['accepted'], 3)
        a.click(GAME + 'ButtonStart')
        soon(lambda: heard('GAME_START'), 20)
        note('GAME_START %.1f s after the join; timers %d; system lines %s' % (time.monotonic() - t0, len(heard('GAME_START_TIMER')), system_lines()))
        check(bool(heard('GAME_START')), 'the game starts')
        check(any('wcd' in line for line in system_lines()), 'the warning was sent before the start')
        air.close()

    def guest(test):
        with open(lan_wire.GOLDEN) as f:
            golden = json.load(f)[test.game]
        told = [(lan_wire.read_lan_message(bytes.fromhex(h)), bytes.fromhex(h)) for h in golden['lobby']]

        def theirs(kind, **like):
            return [d for m, d in told if m['type'] == kind and all(like[k] in (m[k] or '') for k in like)][0]
        air = lan_wire.Wire()

        def heard(kind, source=US):
            return [(m, p[3]) for m, p in ((lan_wire.read_lan_message(p[3]), p) for p in air.packets(source, lan_wire.LOBBY_PORT)) if m and m['type'] == kind]
        a, = test.start(['alpha'])
        crcs = a.do('buildcrcs')
        a.to_lobby('Алфа')
        THEM = '10.77.0.9'
        game = lan_wire.read_lan_message(theirs('GAME_ANNOUNCE'))['game']

        def say(data):
            air.send(data, US, THEM, lan_wire.LOBBY_PORT)

        def deny(mark=None, reason=4):
            d = lan_wire.lan_message('JOIN_DENY', name='wina', game=game, gameIP=0x0A4D0009, playerIP=US_IP, reason=reason)
            return lan_wire.marked(d, mark) if mark else d

        def click_join():
            asked = len(heard('REQUEST_JOIN'))
            say(theirs('GAME_ANNOUNCE'))
            until('the game', a.games_seen, 30)
            for _ in range(3):
                a.do('row', LOBBY + 'ListboxGames', 0)
                a.click(LOBBY + 'ButtonJoin')
                if soon(lambda: len(heard('REQUEST_JOIN')) > asked, 3):
                    break
            return asked
        return air, a, crcs, heard, say, deny, theirs, click_join, game

    def echo(test):
        """A host that has no marker of its own, whose refusal carries THIS client's marker (its stack held the
        request it just read): is it taken for a native host, and the join given up?"""
        air, a, crcs, heard, say, deny, theirs, click_join, game = guest(test)
        asked = click_join()
        request = heard('REQUEST_JOIN')[asked][1]
        mine = request[lan_wire.MARKER_AT:lan_wire.MARKER_AT + lan_wire.MARKER_SIZE]
        note('alpha\'s marker: %s' % lan_wire.read_marker(request))
        say(deny(mine))
        time.sleep(3)
        sent = [m['exeCRC'] for m, r in heard('REQUEST_JOIN')[asked:]]
        note('asked with %s' % ' '.join('%08X' % x for x in sent))
        check(len(sent) > 1, 'REVIEW: a refusal that echoes the guest\'s own marker is not taken for a native host\'s (a FAIL: no retry, the join is given up)')
        air.close()

    def dupdeny(test):
        """The first refusal arrives twice; the host is the EA app build (lets in the third Windows CRC)."""
        air, a, crcs, heard, say, deny, theirs, click_join, game = guest(test)
        windows = crcs['windows']
        asked = click_join()
        say(deny())
        say(deny())             # (the same refusal again)
        answered = 1
        deadline = time.monotonic() + 15
        let_in = False
        while time.monotonic() < deadline:
            requests = [m for m, r in heard('REQUEST_JOIN')[asked:]]
            while answered < len(requests):
                exe = requests[answered]['exeCRC']
                if exe == windows[2]:
                    say(theirs('JOIN_ACCEPT'))
                    let_in = True
                else:
                    say(deny())
                answered += 1
            if let_in:
                break
            time.sleep(0.05)
        time.sleep(3)
        requests = [m['exeCRC'] for m, r in heard('REQUEST_JOIN')[asked:]]
        note('asked with %s; the host let it in: %s' % (' '.join('%08X' % x for x in requests), let_in))
        s = a.state()
        note('alpha: top %s, box %s' % (s['top'], s['box']))
        check(let_in, 'the host (EA app build) is asked with its CRC and lets alpha in')
        check(s['top'] == 'Menus/LanGameOptionsMenu.wnd' and s['box'] is None,
              'REVIEW: alpha is in the game the host let it into (a FAIL: alpha shows a failure, the host has a ghost) (%s, %s)' % (s['top'], s['box']))
        air.close()

    def unknown(test):
        """What a native host answers the Steam build installed on this machine (Feb 19 2025: Zero Hour says 1.5,
        Generals 1.9; its own file's CRC), with this client's INI CRC and with retail Generals 1.08's."""
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        steam_now = {'zh': 0x8F0FB815, 'generals': 0x41BDE945}[test.game]
        note('alpha: exe %08X ini %08X windows %s' % (crcs['exe'], crcs['ini'], ' '.join('%08X' % w for w in crcs['windows'])))
        got = ask('10.77.0.20', 'steam', steam_now)
        note('the installed Steam build (%08X), our INI CRC: %s' % (steam_now, got and (got['type'], got.get('reason'))))
        check(got and got['type'] == 'JOIN_ACCEPT', 'REVIEW: the Steam build of today is let in (a FAIL: refused as unknown)')
        if test.game == 'generals':
            got = ask('10.77.0.21', 'cd108', crcs['windows'][0], ini=0x772766FB)
            note('retail Generals 1.08 CD (exe %08X, INI 772766FB): %s' % (crcs['windows'][0], got and (got['type'], got.get('reason'))))
            check(got and got['type'] == 'JOIN_ACCEPT', 'REVIEW: a retail Generals 1.08 CD player is let in (a FAIL: refused for the INI CRC)')
        air.close()

    def leak(test):
        """What the native client's lobby messages carry past their fields: the stack protector's canary
        (AT_RANDOM's first 8 bytes, the lowest cleared) and addresses of the process."""
        import os
        air = lan_wire.Wire()
        a, = test.start(['alpha'])
        a.to_lobby('Алфа')
        a.host_game()
        time.sleep(3)
        canaries, maps = {}, {}
        for pid in [a.process.pid] + L.descendants(a.process.pid):
            try:
                exe = os.readlink('/proc/%d/exe' % pid)
                aux = open('/proc/%d/auxv' % pid, 'rb').read()
                at_random = dict(struct.iter_unpack('<QQ', aux)).get(25)
                with open('/proc/%d/mem' % pid, 'rb') as f:
                    f.seek(at_random)
                    r = f.read(8)
                canaries[pid] = (exe, b'\0' + r[1:])
                maps[pid] = [(int(l.split('-')[0], 16), int(l.split('-')[1].split()[0], 16), l.split()[-1]) for l in open('/proc/%d/maps' % pid)]
            except (OSError, TypeError) as e:
                note('pid %d: %s' % (pid, e))
        for pid, (exe, c) in canaries.items():
            note('pid %d %s canary %s' % (pid, os.path.basename(exe), c.hex()))
        kinds = {}
        for s_, t, d, data in air.packets(US, lan_wire.LOBBY_PORT):
            m = lan_wire.read_lan_message(data)
            if not m:
                continue
            ends = {'LOBBY_ANNOUNCE': 34, 'REQUEST_LOCATIONS': 34, 'GAME_ANNOUNCE': None, 'GAME_OPTIONS': None}.get(m['type'], 80)
            if ends is None:    # (the options text, then its tail)
                ends = (69 if m['type'] == 'GAME_ANNOUNCE' else 34) + len(m['options'] or b'') + 1
            tail = data[ends:]
            k = kinds.setdefault(m['type'], {'n': 0, 'nonzero': 0, 'canary': 0, 'addresses': set()})
            k['n'] += 1
            k['nonzero'] = max(k['nonzero'], sum(1 for x in tail if x))
            for pid, (exe, c) in canaries.items():
                if c in tail:
                    k['canary'] += 1
            for i in range(0, len(tail) - 7):
                v = struct.unpack_from('<Q', tail, i)[0]
                for pid, ms in maps.items():
                    for lo, hi, name in ms:
                        if lo <= v < hi:
                            k['addresses'].add(name if name.startswith(('/', '[')) else 'anon')
        for kind, k in kinds.items():
            note('%-18s %3d sent, up to %3d nonzero bytes past its fields, canary in %d, addresses into: %s' % (
                kind, k['n'], k['nonzero'], k['canary'], ', '.join(sorted(os.path.basename(x) for x in k['addresses'])) or '-'))
        check(not any(k['canary'] for k in kinds.values()), 'REVIEW: no lobby message carries the stack canary (a FAIL: it is broadcast)')
        check(not any(k['addresses'] for k in kinds.values()), 'REVIEW: no lobby message carries an address of the process (a FAIL: they are broadcast)')
        air.close()

    def winlobby(test):
        """The VC6 build under Wine (exe=) and the native client in one game's setup screen, host=windows|native:
        what each side's chat box shows some seconds after the join (screenshots of the Windows side), then a
        normal chat line each way, a second native... no: only these two."""
        from lan_windows import WindowsClient
        air = lan_wire.Wire()
        a = L.Player(test, test.net.host('alpha', '10.77.0.1/24'))
        w = WindowsClient(test.net.host('wina', '10.77.0.9/24'), test.game, test.options['exe'], test.root, L.install(test.game), options='IPAddress = 10.77.0.9\r\n',
                          args=['-win', '-quickstart', '-noshellmap', '-noaudio'], prefix=test.options.get('prefix'))
        test.others.append(w)
        a.ready()
        time.sleep(12)
        w.click(644, 174)       # MULTIPLAYER
        time.sleep(6)
        w.click(644, 173)       # NETWORK
        time.sleep(4)
        a.to_lobby('Алфа')
        check(soon(lambda: len(a.players_seen()) == 2, 30), 'the native lobby sees the Windows player (%s)' % a.players_seen())

        def heard(kind, source):
            return [m for m in (lan_wire.read_lan_message(p[3]) for p in air.packets(source, lan_wire.LOBBY_PORT)) if m and m['type'] == kind]
        if test.options.get('host', 'windows') == 'windows':
            w.click(139, 525)   # CREATE GAME
            check(soon(lambda: a.games_seen(), 30), 'the native client sees the Windows game (%s)' % a.games_seen())
            a.do('row', LOBBY + 'ListboxGames', 0)
            a.click(LOBBY + 'ButtonJoin')
            a.at('Menus/LanGameOptionsMenu.wnd')
            t0 = time.monotonic()
            check(soon(lambda: any(WARN in line for line in a.chat_seen()), 10), 'the native guest shows its line (%s)' % a.chat_seen()[-2:])
            note('the line %.1f s after the game screen; requests %s' % (time.monotonic() - t0, ['%08X' % m['exeCRC'] for m in heard('REQUEST_JOIN', US)]))
        else:
            a.host_game()
            time.sleep(3)
            w.click(317, 142)
            time.sleep(1)
            w.click(313, 525)   # JOIN
            check(soon(lambda: a.slot(1)['state'] == L.HUMAN, 30), 'the Windows player joins the native game')
            check(soon(lambda: any(WARN in line for line in a.chat_seen()), 10), 'the native host shows its line (%s)' % a.chat_seen()[-2:])
        time.sleep(4)
        w.shot('after_4s')
        a.chat('a normal line from the native client')
        time.sleep(3)
        w.shot('after_chat')
        note('system lines on the wire: %s' % [(m['name'], m['game'], m['message']) for m in heard('CHAT', US) if m['chatType'] == 2])
        note('the Windows side\'s game name in its messages: %s' % sorted(set(m['game'] for m in heard('GAME_ANNOUNCE', '10.77.0.9'))))
        air.close()

    def leakjoin(test):
        """The same for the join request (sent to everybody)."""
        import os
        air, a, crcs, heard, say, deny, theirs, click_join, game = guest(test)
        asked = click_join()
        time.sleep(1)
        canaries = {}
        for pid in [a.process.pid] + L.descendants(a.process.pid):
            try:
                aux = open('/proc/%d/auxv' % pid, 'rb').read()
                at_random = dict(struct.iter_unpack('<QQ', aux)).get(25)
                with open('/proc/%d/mem' % pid, 'rb') as f:
                    f.seek(at_random)
                    canaries[pid] = (os.path.basename(os.readlink('/proc/%d/exe' % pid)), b'\0' + f.read(8)[1:])
            except (OSError, TypeError) as e:
                note('pid %d: %s' % (pid, e))
        found = 0
        for m, raw in heard('REQUEST_JOIN')[asked:]:
            for pid, (exe, c) in canaries.items():
                at = [i for i in range(80, len(raw) - 7) if raw[i:i + 8] == c]
                if at:
                    found += 1
                    note('REQUEST_JOIN to %s: the canary of pid %d (%s) %s at offsets %s' % ('everybody', pid, exe, c.hex(), at))
        note('canaries: %s' % {pid: (exe, c.hex()) for pid, (exe, c) in canaries.items()})
        check(found == 0, 'REVIEW: the join request does not carry the stack canary (a FAIL: it is broadcast)')
        air.close()

    def mod(test):
        """A mod archive (-mod) that replaces SkirmishScripts.scb: the Windows build takes its exe CRC before the
        mods are loaded (the install's scripts); what does the native host compare a Windows guest's CRC with?"""
        import os
        base = L.big_file(os.environ['RTS_RETAIL_ZH_DIR' if test.game == 'zh' else 'RTS_RETAIL_GENERALS_DIR'], 'Data\\Scripts\\SkirmishScripts.scb')
        name = b'Data\\Scripts\\SkirmishScripts.scb\0'
        body = base + b'\0\0\0\0'
        first = 16 + 8 + len(name)
        os.makedirs(os.path.join(test.root, 'f52mod'), exist_ok=True)
        path = os.path.join(test.root, 'f52mod', 'ZZMod.big')
        with open(path, 'wb') as f:
            f.write(b'BIGF' + struct.pack('<I', first + len(body)) + struct.pack('>II', 1, first) + struct.pack('>II', first, len(body)) + name + body)
        plain, = test.start(['bravo'])
        usual = plain.do('buildcrcs')
        note('no mod:   exe %08X ini %08X windows %s' % (usual['exe'], usual['ini'], ' '.join('%08X' % w for w in usual['windows'])))
        plain.done()
        air, a, crcs, heard, ask, leave, system_lines = hosting(test, args=['-mod', path])
        note('with mod: exe %08X ini %08X windows %s' % (crcs['exe'], crcs['ini'], ' '.join('%08X' % w for w in crcs['windows'])))
        check(crcs['exe'] == usual['exe'] and crcs['ini'] == usual['ini'], 'the mod changes neither the exe CRC nor the INI CRC of the native client')
        check(crcs['windows'] == usual['windows'], 'REVIEW: the Windows CRCs are those of the install\'s scripts, as a Windows build with the same mod sends (a FAIL: the mod\'s scripts)')
        got = ask('10.77.0.20', 'wmod', usual['windows'][0])
        note('a Windows CD build with the same mod (%08X): %s' % (usual['windows'][0], got and (got['type'], got.get('reason'))))
        check(got and got['type'] == 'JOIN_ACCEPT', 'REVIEW: a Windows guest with the same mod is let in (a FAIL: refused)')
        air.close()

    for f in (stale, late, start, echo, dupdeny, unknown, leak, winlobby, leakjoin, mod):
        L.SCENARIOS[f.__name__] = f
