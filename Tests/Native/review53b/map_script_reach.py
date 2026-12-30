#!/usr/bin/env python3
# review53b: which teams of 17 or more units run, from one of their scripts (by name mention, transitively), a script
# that holds TEAM_LOAD_TRANSPORTS of <This Team>: the retail skirmish script files and every retail map. A static
# estimate by chunk headers found in the bytes, not a parse of every chunk. Run from the repository root.
import os, struct, sys, glob
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'map_team_scan.py')).read().replace('\nmain()\n', '\n')
ns = {}
exec(compile(src, 'scan', 'exec'), ns)
S = os.path.expanduser('~/.local/share/Steam/steamapps/common')

def analyse(label0, data):
    count, = struct.unpack_from('<I', data, 4)
    at, names, ids = 8, {}, {}
    for _ in range(count):
        n = data[at]; label = data[at+1:at+1+n].decode('latin-1'); i, = struct.unpack_from('<I', data, at+1+n); names[i] = label; ids[label] = i; at += 5+n
    start = at
    if 'Script' not in ids: return
    # every Script chunk: name and body
    scripts = {}
    for v in (1, 2, 3, 4):
        key = struct.pack('<IH', ids['Script'], v); p = data.find(key)
        while p >= 0:
            size, = struct.unpack_from('<I', data, p + 6)
            n, = struct.unpack_from('<H', data, p + 10)
            if size < len(data) - p and n < 200 and n + 2 <= size:
                name = data[p+12:p+12+n]
                if n > 0 and all(32 <= c < 127 for c in name):
                    scripts[name.decode()] = data[p+10:p+10+size]
            p = data.find(key, p + 1)
    acts = [ids[l] for l in ('ScriptAction', 'ScriptActionFalse') if l in ids]
    loaders = set()
    for name, body in scripts.items():
        for a in acts:
            for v in (1, 2, 3):
                key = struct.pack('<IH', a, v); p = body.find(key)
                while p >= 0:
                    if struct.unpack_from('<i', body, p + 10)[0] == 51 and b'<This Team>' in body[p:p+10+struct.unpack_from('<I', body, p+6)[0]]:
                        loaders.add(name)
                    p = body.find(key, p + 1)
    # call graph by name mention (length-prefixed string)
    calls = {}
    for name, body in scripts.items():
        calls[name] = set()
        for other in scripts:
            if other != name and struct.pack('<H', len(other)) + other.encode() in body[2+len(name):]:
                calls[name].add(other)
    def reaches(name, seen):
        if name in loaders: return [name]
        seen.add(name)
        for o in calls.get(name, ()):
            if o not in seen:
                r = reaches(o, seen)
                if r: return [name] + r
        return None
    teams = []
    at = start
    def team(d, placed):
        units = [(d.get('teamUnitType%d' % k), d.get('teamUnitMaxCount%d' % k, 0)) for k in range(1, 8) if d.get('teamUnitType%d' % k) and d.get('teamUnitMaxCount%d' % k, 0) > 0]
        total = sum(n for _, n in units)
        if total < 17: return
        for k, v in d.items():
            if isinstance(v, str) and v in scripts and k != 'teamProductionCondition':
                r = reaches(v, set())
                if r: print('%s: team %s (%d: %s) %s -> %s' % (label0, d.get('teamName'), total, units, k, ' -> '.join(r)))
    while at + 10 <= len(data):
        ident, version, size = struct.unpack_from('<IHI', data, at)
        if names.get(ident) == 'ScriptTeams':
            r = ns['Reader'](data, at + 10, names)
            while r.at < at + 10 + size: team(r.dict(), 0)
        if names.get(ident) == 'SidesList':
            r = ns['Reader'](data, at + 10, names)
            for _ in range(r.i32()):
                r.dict()
                for _ in range(r.i32()):
                    r.string(); r.string(); r.at += 16; r.u8(); r.i32()
                    if version >= 3: r.string(); r.i32(); r.at += 3
            if version >= 2:
                for _ in range(r.i32()): team(r.dict(), 0)
        at += 10 + size
    return len(scripts), len(loaders)

for f in ('Command & Conquer Generals - Zero Hour/Data/Scripts/SkirmishScripts.scb', 'Command and Conquer Generals/Data/Scripts/SkirmishScripts.scb'):
    print(f.split('/')[0], analyse(f.split('/')[0][-9:] + ' skirmish', ns['plain'](open(S + '/' + f, 'rb').read())))
for install in (S + '/Command & Conquer Generals - Zero Hour', S + '/Command and Conquer Generals'):
    for archive in sorted(glob.glob(install + '/*.big')):
        for name, raw in ns['big_entries'](archive):
            if name.lower().endswith('.map'):
                r = analyse(os.path.basename(archive) + ' ' + name.split('\\')[-1], ns['plain'](raw))
