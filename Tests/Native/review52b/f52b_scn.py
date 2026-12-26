"""Review scenarios for batch 52b (review fixes of the cross-platform LAN joins), added to lan_test.py's.

  stale       a warning from a join that did not end in a slot, or whose guest left, must not name a later guest
  late        a guest that joins after the warning was sent hears it again
  fill        many requests that pass the CRC rule and get no slot; then who is told of whom, slot by slot
  echo        a host without a marker that sends this client's request marker back
  dupdeny     a refusal that arrives twice at once; the host lets in the last pair asked
  dupdeny_late  the first refusal again 0.6 s after the next request went out, a host that answers after 1 s:
              accept=N (the index of the pair the host lets in; default the last)
  start       the game starts within the warning's delay (join=late: a join during the countdown's last second)
  leak        nothing but zeros past the fields of what the native client sends, no canary, no address
"""
import json
import os
import socket
import struct
import time

import lan_wire

US, US_IP = '10.77.0.1', 0x0A4D0001
WARN = 'is running a'


def add(L):
    check, note, soon, until, ip = L.check, L.note, L.soon, L.until, L.ip
    LOBBY, GAME = L.LOBBY, L.GAME

    def hosting(test, players=4, **more):
        air = lan_wire.Wire()
        a, = test.start(['alpha'], **more)
        crcs = a.do('buildcrcs')
        a.to_lobby('Алфа')
        a.host_game()
        if players != 2:
            a.pick_map(players)
            time.sleep(1)
        for i in range(120):
            ip('neigh', 'replace', '10.77.0.%d' % (20 + i), 'lladdr', '02:00:00:00:00:01', 'dev', a.host.links[0][1], fd=a.host.fd)

        def heard(kind, source=US):
            return [(m, p[3]) for m, p in ((lan_wire.read_lan_message(p[3]), p) for p in air.packets(source, lan_wire.LOBBY_PORT)) if m and m['type'] == kind]

        def answers_to(want):   # (in the order heard)
            every = (lan_wire.read_lan_message(p[3]) for p in air.packets(US, lan_wire.LOBBY_PORT))
            return [m for m in every if m and m['type'] in ('JOIN_ACCEPT', 'JOIN_DENY') and m['playerIP'] == want]

        def ask(them, name, exe, ini=None, mark=None, wait=10):
            request = lan_wire.lan_message('REQUEST_JOIN', name=name, gameIP=US_IP, exeCRC=exe, iniCRC=crcs['ini'] if ini is None else ini)
            if mark is not None:
                request = lan_wire.marked(request, mark)
            want = struct.unpack('>I', socket.inet_aton(them))[0]
            before = len(answers_to(want))
            air.send(request, US, them, lan_wire.LOBBY_PORT)
            if not wait:
                return None
            soon(lambda: len(answers_to(want)) > before, wait)
            got = answers_to(want)[before:]
            return got[0] if got else None

        def leave(them, name):
            air.send(lan_wire.lan_message('REQUEST_GAME_LEAVE', name=name, game=a.setup()['name']), US, them, lan_wire.LOBBY_PORT)
            return soon(lambda: not any(s['name'] == name for s in a.setup()['slots']), 5)

        def system_lines(since=0):
            return [m['message'] for m, r in heard('CHAT')[since:] if m['chatType'] == 2]
        return air, a, crcs, heard, ask, leave, system_lines

    def stale(test):
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
        them = '10.77.0.20'
        got = ask(them, 'Алфа', windows[0])
        check(got and got['type'] == 'JOIN_DENY' and got['reason'] == 3, 'A: the Windows CRC with a taken name is refused for the name (%s)' % got)
        got = ask(them, 'same', crcs['exe'])
        check(got and got['type'] == 'JOIN_ACCEPT', 'A: the same build from that address is let in (%s)' % got)
        time.sleep(5)
        lines = [line for line in a.chat_seen() if WARN in line]
        note('A: warnings shown %s; system lines sent %s' % (lines, system_lines()))
        check(not lines and not system_lines(), 'A: no warning about a guest of the host\'s own build')
        leave(them, 'same')
        them = '10.77.0.21'
        n = len(system_lines())
        got = ask(them, 'wcd', windows[0])
        check(got and got['type'] == 'JOIN_ACCEPT', 'B: the Windows build is let in')
        leave(them, 'wcd')
        got = ask(them, 'same2', crcs['exe'])
        check(got and got['type'] == 'JOIN_ACCEPT', 'B: then the same build from that address (%s)' % got)
        time.sleep(5)
        lines = system_lines(n)
        note('B: system lines sent %s' % lines)
        check(not lines, 'B: no warning at all (the Windows guest left within the delay)')
        leave(them, 'same2')
        # B2: the same, but the guest that takes the place is another Windows build under the first one's name
        them = '10.77.0.23'
        n = len(system_lines())
        ask(them, 'wx', windows[0])
        leave(them, 'wx')
        got = ask(them, 'wx', windows[1])
        time.sleep(5)
        lines = system_lines(n)
        note('B2: system lines sent %s' % lines)
        check(len(lines) == 1 and 'Steam' in lines[0], 'B2: the one in the slot is named with its own build (%s)' % lines)
        leave(them, 'wx')
        # B3: a Windows guest refused as a duplicate while its first join holds the slot (the request sent twice)
        them = '10.77.0.24'
        n = len(system_lines())
        ask(them, 'twice', windows[0])
        got = ask(them, 'twice', windows[0])
        check(got and got['type'] == 'JOIN_DENY' and got['reason'] == 3, 'B3: the second request of a guest already in is refused for the name (%s)' % got)
        time.sleep(5)
        lines = system_lines(n)
        check(len(lines) == 1 and 'twice' in lines[0], 'B3: it is still named, once (%s)' % lines)
        leave(them, 'twice')
        them = '10.77.0.22'
        n = len(system_lines())
        got = ask(them, 'same3', crcs['exe'])
        time.sleep(4)
        check(got and got['type'] == 'JOIN_ACCEPT' and not system_lines(n), 'C (control): the same build alone gets no warning (%s)' % system_lines(n))
        air.close()

    def late(test):
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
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
        check(any('wcd' in line for line in after), 'the later guest is told of the Windows guest already there')
        check(len(after) == 2 and any('nat2' in line and 'Linux' in line for line in after), 'and the game of the later guest, once each (%s)' % after)
        air.close()

    def fill(test):
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows, exe, ini = crcs['windows'], crcs['exe'], crcs['ini']
        generals = test.game == 'generals'
        # 60 requests that pass the CRC rule and get no slot (the host's name), from 60 addresses, at once
        for i in range(60):
            ask('10.77.0.%d' % (40 + i), 'Алфа', windows[i % 4], wait=0)
        time.sleep(3)
        denied = [m for m, r in heard('JOIN_DENY')]
        note('%d refusals heard for 60 requests under the host\'s name (the inbox holds a few at a time)' % len(denied))
        time.sleep(3)
        check(not system_lines(), 'nothing is told after them (%s)' % system_lines())
        n = len(system_lines())
        got = ask('10.77.0.20', 'wreal', windows[0])
        check(got and got['type'] == 'JOIN_ACCEPT', 'a Windows guest is then let in (%s)' % got)
        check(soon(lambda: len(system_lines(n)) == 1, 8) and 'wreal' in system_lines(n)[0], 'and named (%s)' % system_lines(n))
        ask('10.77.0.21', 'wsteam', windows[1])
        n = len(system_lines())
        ask('10.77.0.22', 'nat', 0x0BADF00D, mark=lan_wire.marker(windows[0], 0x0BADF00D, platform=2))
        time.sleep(5)
        lines = system_lines(n)
        note('full game: %s; slots %s' % (lines, [(s['name'], s['state']) for s in a.setup()['slots']]))
        check(len(lines) == 3 and 'wreal' in lines[0] and 'wsteam' in lines[1] and 'Steam' in lines[1] and 'nat ' in lines[2] and 'macOS' in lines[2],
              'three guests of three builds: each named once, in slot order')
        got = ask('10.77.0.23', 'fifth', windows[0])
        check(got and got['type'] == 'JOIN_DENY' and got['reason'] == 2, 'a full game refuses the next Windows guest (%s)' % got)
        # the middle one leaves; this build takes its slot from the first guest's address under a new name
        leave('10.77.0.21', 'wsteam')
        n = len(system_lines())
        got = ask('10.77.0.20', 'twin', exe)
        time.sleep(5)
        lines = system_lines(n)
        check(got and got['type'] == 'JOIN_ACCEPT' and len(lines) == 2 and 'wreal' in lines[0] and 'nat ' in lines[1],
              'this build in the freed slot, from the Windows guest\'s address: the other two are named, not it (%s)' % lines)
        # the host puts a computer player in the Windows guest's slot; then the slot above is freed and a guest of
        # this build joins there under the Windows guest's name, from its address
        n = len(system_lines())
        a.pick('ComboBoxPlayer1', L.EASY)
        time.sleep(4)
        note('slots after the host replaced the Windows guest: %s; told %s' % ([(s['name'], s['state']) for s in a.setup()['slots']], system_lines(n)))
        check(not system_lines(n), 'the host replaces the Windows guest by a computer player: nothing told (%s)' % system_lines(n))
        leave('10.77.0.20', 'twin')
        n = len(system_lines())
        got = ask('10.77.0.20', 'wreal', exe)
        time.sleep(5)
        lines = system_lines(n)
        check(got and got['type'] == 'JOIN_ACCEPT' and len(lines) == 1 and 'nat ' in lines[0],
              'this build under the Windows guest\'s name and address, in another slot: only the native guest is named (%s)' % lines)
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
        ini, retail = crcs['ini'], crcs['iniRetail']
        pairs = [(crcs['exe'], ini)] + [(w, n) for w in crcs['windows'] for n in ([ini, retail] if test.game == 'generals' else [ini])]
        return air, a, crcs, heard, say, deny, theirs, click_join, game, pairs

    def echo(test):
        air, a, crcs, heard, say, deny, theirs, click_join, game, pairs = guest(test)
        asked = click_join()
        request = heard('REQUEST_JOIN')[asked][1]
        mine = request[lan_wire.MARKER_AT:lan_wire.MARKER_AT + lan_wire.MARKER_SIZE]
        note('alpha\'s marker: %s' % lan_wire.read_marker(request))
        say(deny(mine))
        time.sleep(3)
        sent = [m['exeCRC'] for m, r in heard('REQUEST_JOIN')[asked:]]
        note('asked with %s' % ' '.join('%08X' % x for x in sent))
        check(len(sent) > 1, 'a refusal that echoes the guest\'s own marker is not taken for a native host\'s')
        air.close()

    def run_host(test, a, heard, say, deny, theirs, asked, pairs, accept_at, delay, extra=None, seconds=25):
        """The wire host: each request answered DELAY s after it is heard (the pair ACCEPT_AT let in); EXTRA(n, now,
        seen) may send more. Returns (requests' pairs, whether the accept went out)."""
        seen, answered, let_in = [], 0, [None]
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            requests = [(m['exeCRC'], m['iniCRC']) for m, r in heard('REQUEST_JOIN')[asked:]]
            while len(seen) < len(requests):
                seen.append(time.monotonic())
            if extra:
                extra(time.monotonic(), seen)
            while answered < len(requests) and time.monotonic() >= seen[answered] + delay:
                if requests[answered] == pairs[accept_at]:
                    say(theirs('JOIN_ACCEPT'))
                    let_in[0] = time.monotonic()
                else:
                    say(deny())
                answered += 1
            if let_in[0] and time.monotonic() > let_in[0] + 3:
                break
            if seen and time.monotonic() > seen[-1] + delay + 4 and answered == len(requests):
                break
            time.sleep(0.02)
        return [(m['exeCRC'], m['iniCRC']) for m, r in heard('REQUEST_JOIN')[asked:]], bool(let_in[0])

    def dupdeny(test):
        air, a, crcs, heard, say, deny, theirs, click_join, game, pairs = guest(test)
        accept_at = int(test.options.get('accept', len(pairs) - 1))
        asked = click_join()
        sent = [False]

        def extra(now, seen):
            if seen and not sent[0]:
                sent[0] = True
                say(deny())     # (the first refusal, and the regular one right after it: twice)
        requests, let_in = run_host(test, a, heard, say, deny, theirs, asked, pairs, accept_at, 0.0, extra)
        s = a.state()
        note('asked with %s; the host let it in: %s; alpha: top %s, box %s' % (' '.join('%08X/%08X' % p for p in requests), let_in, s['top'], s['box']))
        check(requests == pairs[:accept_at + 1], 'each pair asked once, in order')
        check(let_in and s['top'] == 'Menus/LanGameOptionsMenu.wnd' and s['box'] is None, 'alpha is in the game the host let it into (%s, %s)' % (s['top'], s['box']))
        air.close()

    def dupdeny_late(test):
        air, a, crcs, heard, say, deny, theirs, click_join, game, pairs = guest(test)
        accept_at = int(test.options.get('accept', len(pairs) - 1))
        delay, dup_after = float(test.options.get('delay', 1.0)), float(test.options.get('dup', 0.6))
        asked = click_join()
        sent = [False]

        dup_first = test.options.get('dupfirst')    # (or: so long after the first refusal went out)

        def extra(now, seen):
            # the first refusal again, DUP_AFTER s after alpha's second request (the first retry) was heard
            if dup_first is not None:
                if seen and not sent[0] and now >= seen[0] + delay + float(dup_first):
                    sent[0] = True
                    say(deny())
            elif len(seen) >= 2 and not sent[0] and now >= seen[1] + dup_after:
                sent[0] = True
                say(deny())
        requests, let_in = run_host(test, a, heard, say, deny, theirs, asked, pairs, accept_at, delay, extra, seconds=40)
        time.sleep(1)
        s = a.state()
        note('the host answers after %.1f s; the first refusal again %.1f s after the second request' % (delay, dup_after))
        note('asked with %s' % ' '.join('%08X/%08X' % p for p in requests))
        note('the host let alpha in as pair %d of %d: %s; alpha: top %s, box %s' % (accept_at, len(pairs) - 1, let_in, s['top'], s['box']))
        check(set(requests) == set(pairs[:accept_at + 1]) or accept_at == len(pairs) - 1, 'every pair up to the host\'s was asked')
        check(let_in, 'the host was asked as its build and answered JOIN_ACCEPT')
        check(s['top'] == 'Menus/LanGameOptionsMenu.wnd' and s['box'] is None,
              'REVIEW: alpha is in the game the host let it into (a FAIL: alpha shows a failure while the host holds its slot) (%s, %s)' % (s['top'], s['box']))
        air.close()

    def start(test):
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
        game = a.setup()['name']
        late_join = test.options.get('join') == 'late'
        them = '10.77.0.20'
        got = ask(them, 'same', crcs['exe']) if late_join else ask(them, 'wcd', windows[0])
        name = 'same' if late_join else 'wcd'
        check(got and got['type'] == 'JOIN_ACCEPT', 'the first guest is let in')
        t0 = time.monotonic()
        if late_join:
            time.sleep(3)
        air.send(lan_wire.lan_message('MAP_AVAILABILITY', name=name, game=game, mapCRC=0, hasMap=1), US, them, lan_wire.LOBBY_PORT)
        air.send(lan_wire.lan_message('SET_ACCEPT', name=name, game=game, accepted=1), US, them, lan_wire.LOBBY_PORT)
        soon(lambda: a.slot(1)['accepted'], 3)
        a.start('click', GAME + 'ButtonStart', 60)
        if late_join:
            # a Windows guest asks in the countdown's last second
            soon(lambda: any(m.get('seconds') == 1 for m, r in heard('GAME_START_TIMER')), 20)
            note('timers heard: %s' % [m.get('seconds') for m, r in heard('GAME_START_TIMER')])
            time.sleep(float(test.options.get('wait', 0.3)))
            t0 = time.monotonic()
            got = ask('10.77.0.21', 'wlate', windows[0], wait=3)
            note('the late Windows guest: %s' % (got and got['type']))
        soon(lambda: heard('GAME_START'), 20)
        t1 = time.monotonic()
        note('GAME_START %.1f s after the (last) join; timers %s' % (t1 - t0, [m.get('seconds') for m, r in heard('GAME_START_TIMER')]))
        check(bool(heard('GAME_START')), 'the game starts')
        time.sleep(float(test.options.get('after', 12)))
        lines = system_lines()
        note('system lines in all: %s' % lines)
        starts = [i for i, p in enumerate(air.packets(US, lan_wire.LOBBY_PORT)) if (lan_wire.read_lan_message(p[3]) or {}).get('type') == 'GAME_START']
        chats = [i for i, p in enumerate(air.packets(US, lan_wire.LOBBY_PORT)) if (lan_wire.read_lan_message(p[3]) or {}).get('type') == 'CHAT' and lan_wire.read_lan_message(p[3])['chatType'] == 2]
        check(not any(c > starts[0] for c in chats) if starts else False, 'no system line goes out after GAME_START (the table is dropped when the game starts)')
        if not late_join:
            check(any('wcd' in line for line in lines), 'the warning was sent before the start')
        air.close()

    def leak(test):
        """Everything the native client sends in a lobby, as host and as guest: past each message's fields."""
        air, a, crcs, heard, ask, leave, system_lines = hosting(test)
        windows = crcs['windows']
        game = a.setup()['name']
        ask('10.77.0.20', 'wcd', windows[0])
        ask('10.77.0.21', 'Алфа', windows[0])          # refused for the name
        ask('10.77.0.22', 'bad', windows[0], ini=1)    # refused for the CRCs
        a.chat('a line')
        air.send(lan_wire.lan_message('REQUEST_GAME_INFO', name='wcd'), US, '10.77.0.20', lan_wire.LOBBY_PORT)
        air.send(lan_wire.lan_message('REQUEST_LOCATIONS', name='wcd'), US, '10.77.0.20', lan_wire.LOBBY_PORT)
        time.sleep(4)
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
        leave('10.77.0.20', 'wcd')
        a.back(GAME)
        a.at('Menus/LanLobbyMenu.wnd')
        a.chat('a lobby line')
        time.sleep(2)
        kinds = {}
        for s_, t, d, data in air.packets(US, lan_wire.LOBBY_PORT):
            m = lan_wire.read_lan_message(data)
            if not m:
                continue
            k = kinds.setdefault(m['type'], {'n': 0, 'nonzero': 0, 'canary': 0, 'addresses': set(), 'marker': 0})
            k['n'] += 1
            keep = lan_wire.used(data)
            k['nonzero'] = max(k['nonzero'], sum(1 for i, x in enumerate(data) if x and i not in keep))
            k['marker'] += lan_wire.read_marker(data) is not None
            for pid, (exe, c) in canaries.items():
                if c in data:
                    k['canary'] += 1
            for i in range(0, len(data) - 7):
                v = struct.unpack_from('<Q', data, i)[0]
                for pid, ms in maps.items():
                    for lo, hi, name in ms:
                        if lo <= v < hi:
                            k['addresses'].add(name if name.startswith(('/', '[')) else 'anon')
        for kind, k in sorted(kinds.items()):
            note('%-20s %3d sent, up to %3d nonzero bytes past its fields, %d with a marker, canary in %d, addresses into: %s' % (
                kind, k['n'], k['nonzero'], k['marker'], k['canary'], ', '.join(sorted(os.path.basename(x) for x in k['addresses'])) or '-'))
        check(len(canaries) > 0, 'the client\'s canary was read (%d processes)' % len(canaries))
        check(not any(k['nonzero'] for k in kinds.values()), 'no lobby message has a nonzero byte past its fields')
        check(not any(k['canary'] for k in kinds.values()), 'no lobby message carries the stack canary')
        check(not any(k['addresses'] for k in kinds.values()), 'no lobby message carries an address of the process (anywhere in it)')
        air.close()

    def gstart(test):
        """A host without a marker lets alpha in and starts the game within the delay of alpha's own line."""
        air, a, crcs, heard, say, deny, theirs, click_join, game, pairs = guest(test)
        asked = click_join()
        say(theirs('JOIN_ACCEPT'))
        a.at('Menus/LanGameOptionsMenu.wnd')
        with open(lan_wire.GOLDEN) as f:
            golden = json.load(f)[test.game]
        told = [(lan_wire.read_lan_message(bytes.fromhex(h)), bytes.fromhex(h)) for h in golden['lobby']]
        say([d for m, d in told if m['type'] == 'GAME_OPTIONS' and 'Алфа'.encode() in d][0])
        time.sleep(float(test.options.get('wait', 0.3)))
        starts = [d for m, d in told if m['type'] == 'GAME_START']
        say(starts[0] if starts else lan_wire.lan_message('GAME_START', name='wina'))
        note('GAME_START sent (%s)' % ('the VC6 build\'s' if starts else 'made here'))
        time.sleep(float(test.options.get('after', 25)))
        lines = [m['message'] for m, r in heard('CHAT') if m['chatType'] == 2]
        s = a.state()
        note('alpha: top %s, box %s, lan %s' % (s['top'], s['box'], bool(s.get('lan'))))
        note('alpha\'s system lines: %s' % lines)
        check(not lines, 'alpha tells nothing once the game has started (the line was not yet due)')
        air.close()

    def natnat(test):
        """Two native clients (other=ENGINE: bravo another native build): what the join asks with, and what is told."""
        air = lan_wire.Wire()
        a, b = test.start(['alpha', 'bravo'])
        ca, cb = a.do('buildcrcs'), b.do('buildcrcs')
        note('alpha exe %08X ini %08X retail %08X; bravo exe %08X ini %08X retail %08X' % (ca['exe'], ca['ini'], ca['iniRetail'], cb['exe'], cb['ini'], cb['iniRetail']))
        a.to_lobby('Алфа')
        b.to_lobby('bravo')
        a.host_game()
        b.join('Алфа')
        time.sleep(6)

        def heard(kind, source):
            return [(m, p[3]) for m, p in ((lan_wire.read_lan_message(p[3]), p) for p in air.packets(source, lan_wire.LOBBY_PORT)) if m and m['type'] == kind]
        asks = [(m['exeCRC'], m['iniCRC'], (lan_wire.read_marker(r) or {}).get('direction')) for m, r in heard('REQUEST_JOIN', '10.77.0.2')]
        note('bravo asked with %s' % ' '.join('%08X/%08X(marker %s)' % x for x in asks))
        lines = [(s, m['message']) for s in ('10.77.0.1', '10.77.0.2') for m, r in heard('CHAT', s) if m['chatType'] == 2]
        note('system lines: %s' % lines)
        check(asks == [(cb['exe'], cb['ini'], 1)], 'one request, with bravo\'s own CRCs and a request marker')
        check(not heard('JOIN_DENY', '10.77.0.1') and len(heard('JOIN_ACCEPT', '10.77.0.1')) == 1, 'let in at once')
        if ca['exe'] == cb['exe']:
            check(not lines, 'the same build: nothing told')
        else:
            check(len(lines) == 1 and lines[0][0] == '10.77.0.1' and 'bravo' in lines[0][1] and 'Linux' in lines[0][1], 'another native build: the host tells the game once, the guest nothing')
        check(b.setup() and [s['name'] for s in b.setup()['slots'][:2]] == ['Алфа', 'bravo'], 'bravo is in the game')
        air.close()

    for f in (stale, late, fill, echo, dupdeny, dupdeny_late, start, leak, gstart, natnat):
        L.SCENARIOS[f.__name__] = f
