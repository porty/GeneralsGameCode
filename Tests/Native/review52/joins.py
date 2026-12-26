"""joins.py PACKETS.json: the join messages of a run (f52_lan.py's dump), their markers and tails."""
import json, sys
sys.path.insert(0, '/home/shorty/.t3/worktrees/GeneralsGameCode/t3-81dcb0e9-5da98558cf23f6dc/Tests/Native')
import lan_wire
P = json.load(open(sys.argv[1]))
lob = [(s, t, bytes.fromhex(h)) for s, t, port, h in P if h and port == lan_wire.LOBBY_PORT]
print(len(P), 'packets,', len(lob), 'lobby')
last = {}
for s, t, d in lob:
    m = lan_wire.read_lan_message(d)
    if not m: continue
    if m['type'] in ('REQUEST_JOIN', 'JOIN_ACCEPT', 'JOIN_DENY'):
        mk = d[lan_wire.MARKER_AT:lan_wire.MARKER_AT + lan_wire.MARKER_SIZE]
        print(s, '->', t, m['type'], {k: (hex(v) if isinstance(v, int) else v) for k, v in m.items() if k in ('exeCRC', 'iniCRC', 'reason', 'slot')},
              'marker', lan_wire.read_marker(d), '| nonzero bytes past 80:', sum(1 for x in d[80:] if x))
        print('   bytes 429..449:', mk.hex())
        if 'full' in sys.argv:
            print('   80..471:', d[80:].hex())
    elif m['type'] == 'CHAT' and m['chatType'] == 2:
        print(s, '->', t, 'CHAT system:', m['message'])
