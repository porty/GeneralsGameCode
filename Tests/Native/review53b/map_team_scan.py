#!/usr/bin/env python3
# review53b: where retail maps can reach PartitionSolver's std::sort with more than 16 elements (from 17 on, the
# order of equal elements differs between libstdc++, libc++ and VC6's STLport).
#   map_team_scan.py INSTALL_DIR...
# Reads the .map files of every .big archive (read-only): the teams of the SidesList chunk (unit types and maximum
# counts, teamStartsFull) and every ScriptAction of type TEAM_LOAD_TRANSPORTS (51) with its team; counts the map
# objects placed on each team (originalOwner).
import glob, os, struct, sys

LOAD_TRANSPORTS = 51


def big_entries(path):
    data = open(path, 'rb').read()
    if data[:4] not in (b'BIGF', b'BIG4'):
        return
    count, = struct.unpack_from('>I', data, 8)
    at = 16
    for _ in range(count):
        offset, size = struct.unpack_from('>II', data, at)
        end = data.index(b'\0', at + 8)
        yield data[at + 8:end].decode('latin-1'), data[offset:offset + size]
        at = end + 1


def refpack(src):
    at = 0
    if src[0] & 0x01:
        at += 3
    big = src[0] & 0x80
    at += 2
    at += 4 if big else 3
    out = bytearray()
    while at < len(src):
        b0 = src[at]
        if b0 < 0x80:
            b1 = src[at + 1]; at += 2
            lit, length, offset = b0 & 3, ((b0 & 0x1c) >> 2) + 3, ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xc0:
            b1, b2 = src[at + 1], src[at + 2]; at += 3
            lit, length, offset = b1 >> 6, (b0 & 0x3f) + 4, ((b1 & 0x3f) << 8) + b2 + 1
        elif b0 < 0xe0:
            b1, b2, b3 = src[at + 1], src[at + 2], src[at + 3]; at += 4
            lit, length, offset = b0 & 3, ((b0 & 0x0c) << 6) + b3 + 5, ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xfc:
            n = ((b0 & 0x1f) << 2) + 4; at += 1
            out += src[at:at + n]; at += n
            continue
        else:
            n = b0 & 3; at += 1
            out += src[at:at + n]
            break
        out += src[at:at + lit]; at += lit
        start = len(out) - offset
        if offset >= length:
            out += out[start:start + length]
        else:
            for i in range(length):
                out.append(out[start + i])
    return bytes(out)


def plain(data):
    if data[:4] == b'EAR\0':
        return refpack(data[8:])
    if data[:4] == b'ZL5\0':
        import zlib
        return zlib.decompress(data[8:])
    return data


class Reader:
    def __init__(self, data, at, names):
        self.d, self.at, self.names = data, at, names

    def i32(self):
        v, = struct.unpack_from('<i', self.d, self.at); self.at += 4; return v

    def f32(self):
        v, = struct.unpack_from('<f', self.d, self.at); self.at += 4; return v

    def u8(self):
        v = self.d[self.at]; self.at += 1; return v

    def string(self):
        n, = struct.unpack_from('<H', self.d, self.at); self.at += 2
        v = self.d[self.at:self.at + n].decode('latin-1'); self.at += n; return v

    def dict(self):
        n, = struct.unpack_from('<H', self.d, self.at); self.at += 2
        out = {}
        for _ in range(n):
            key_type = self.i32()
            kind, key = key_type & 0xff, self.names.get(key_type >> 8, '?%d' % (key_type >> 8))
            if kind == 0: out[key] = bool(self.u8())
            elif kind == 1: out[key] = self.i32()
            elif kind == 2: out[key] = self.f32()
            elif kind == 3: out[key] = self.string()
            elif kind == 4:
                m, = struct.unpack_from('<H', self.d, self.at); self.at += 2
                out[key] = self.d[self.at:self.at + 2 * m].decode('utf-16-le', 'replace'); self.at += 2 * m
            else: raise ValueError('dict type %d' % kind)
        return out


def scan(name, data):
    if data[:4] != b'CkMp':
        return None
    count, = struct.unpack_from('<I', data, 4)
    at, names, ids = 8, {}, {}
    for _ in range(count):
        n = data[at]
        label = data[at + 1:at + 1 + n].decode('latin-1')
        ident, = struct.unpack_from('<I', data, at + 1 + n)
        names[ident] = label; ids[label] = ident
        at += 5 + n
    teams, placed, loads = {}, {}, []
    # Top-level chunks.
    while at + 10 <= len(data):
        ident, version, size = struct.unpack_from('<IHI', data, at)
        label = names.get(ident, '?')
        body = at + 10
        if label == 'SidesList':
            r = Reader(data, body, names)
            for _ in range(r.i32()):
                r.dict()
                for _ in range(r.i32()):
                    r.string(); r.string(); r.at += 16; r.u8(); r.i32()
                    if version >= 3:
                        r.string(); r.i32(); r.at += 3
            if version >= 2:
                for _ in range(r.i32()):
                    d = r.dict()
                    units = [(d.get('teamUnitType%d' % k), d.get('teamUnitMaxCount%d' % k, 0)) for k in range(1, 8)]
                    units = [(t, n) for t, n in units if t and n > 0]
                    teams[d.get('teamName', '?')] = (units, bool(d.get('teamStartsFull')), d.get('teamTransport', ''))
        elif label == 'ObjectsList':
            sub = body
            while sub + 10 <= body + size:
                ident2, version2, size2 = struct.unpack_from('<IHI', data, sub)
                if names.get(ident2) == 'Object' and version2 >= 2:
                    r = Reader(data, sub + 10 + 20, names)
                    r.string()
                    owner = r.dict().get('originalOwner', '')
                    team = owner.split('/')[-1]
                    placed[team] = placed.get(team, 0) + 1
                sub += 10 + size2
        at = body + size
    # Script actions, wherever they nest: the chunk's header by its id, then the type.
    for label in ('ScriptAction', 'ScriptActionFalse'):
        if label not in ids:
            continue
        for version in (1, 2, 3):
            key = struct.pack('<IH', ids[label], version)
            found = data.find(key)
            while found >= 0:
                size, kind = struct.unpack_from('<Ii', data, found + 6)
                if kind == LOAD_TRANSPORTS and 8 <= size < 4096:
                    r = Reader(data, found + 14, names)
                    try:
                        if version >= 2:
                            r.i32()
                        team = None
                        for _ in range(r.i32()):
                            ptype = r.i32()
                            if ptype == 16:	# COORD3D
                                r.at += 12
                            else:
                                r.i32(); r.f32(); text = r.string()
                                team = team or text
                        loads.append(team)
                    except Exception as e:
                        loads.append('?(%s)' % e)
                found = data.find(key, found + 1)
    return teams, placed, loads, 'TEAM_LOAD_TRANSPORTS' in ids


def main():
    maps = full = 0
    for install in sys.argv[1:]:
        for archive in sorted(glob.glob(os.path.join(install, '*.big'))):
            for name, raw in big_entries(archive):
                if not name.lower().endswith('.map'):
                    continue
                try:
                    result = scan(name, plain(raw))
                except Exception as e:
                    print('%s: %s: not read (%s)' % (os.path.basename(archive), name, e))
                    continue
                if result is None:
                    print('%s: %s: not a map' % (os.path.basename(archive), name))
                    continue
                maps += 1
                teams, placed, loads, named = result
                where = '%s: %s' % (os.path.basename(archive), name.split('\\')[-1])
                for team, (units, starts_full, transport) in sorted(teams.items()):
                    total = sum(n for _, n in units)
                    if starts_full:
                        full += 1
                    if starts_full and total >= 17:
                        print('%s: STARTS FULL team %s: %d units %s transport=%s' % (where, team, total, units, transport))
                for team in loads:
                    units = teams.get(team, ([], False, ''))[0]
                    total = sum(n for _, n in units)
                    mark = 'OVER 16' if max(total, placed.get(team, 0)) >= 17 else 'small'
                    print('%s: LOAD_TRANSPORTS team %s: template %d %s, placed %d: %s' % (where, team, total, units, placed.get(team, 0), mark))
                if named and not loads:
                    print('%s: names TEAM_LOAD_TRANSPORTS but no action parsed' % where)
    print('%d maps, %d teams that start full' % (maps, full))


main()
