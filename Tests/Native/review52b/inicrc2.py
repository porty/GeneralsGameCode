"""inicrc2.py INSTALL TRACE.log: both INI CRCs after each file of the engine's trace ("initrace: NEW RETAIL name"),
emulated from the install's bytes (a loose file before the archives): the merged readLine (new) and Generals'
original readLine (old, 9be5485a4^), each compared with the engine's two running values."""
import struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import big
M = 0xFFFFFFFF
def feed(crc, s):
    n = len(s) // 4
    for i in range(n):
        crc = ((crc << 1) + struct.unpack_from('>I', s, 4 * i)[0] + (crc >> 31)) & M
    rest = s[4 * n:]
    if rest:
        crc = ((crc << 1) + int.from_bytes(rest, 'little') + (crc >> 31)) & M
    return crc
def lines(data, old):
    i, n, MAX = 0, len(data), 1028
    while True:
        buf = bytearray(); comment = False; eof = False
        while len(buf) < MAX:
            if i == n:
                eof = True; break
            c = data[i]; i += 1
            if old:
                # the original: newline ends the line and (isspace) is a space unless in a comment
                nl = c == 10
                if c in (9, 10, 11, 12, 13, 32): c = 32
                if c == 59: comment = True
                buf.append(0 if comment else c)
                if nl: break
            else:
                if c == 10: break
                if c == 59: buf.append(0)
                elif 0 < c < 32: buf.append(32)
                else: buf.append(c)
        yield bytes(buf).split(b'\0')[0], (old and len(buf) == MAX and 0 not in buf)
        if eof:
            return
def loose(install, name):
    at = install
    for part in name.replace('\\', '/').split('/'):
        try:
            found = [e for e in os.listdir(at) if e.lower() == part.lower()]
        except OSError:
            return None
        if not found: return None
        at = os.path.join(at, found[0])
    return at if os.path.isfile(at) else None
install, trace = sys.argv[1:3]
files = {}
for fn in sorted(os.listdir(install)):
    if fn.lower().endswith('.big'):
        for name, off, size in big.entries(os.path.join(install, fn)):
            files.setdefault(name.lower(), (os.path.join(install, fn), off, size))
crc = {False: 0, True: 0}
bad = {False: 0, True: 0}
count = unterminated = 0
sw = lambda v: struct.unpack('<I', struct.pack('>I', v))[0]
for line in open(trace, errors='replace'):
    if not line.startswith('initrace: '): continue
    want_new, want_old, name = line.split(None, 3)[1:]
    name = name.strip()
    p = loose(install, name)
    if p:
        data = open(p, 'rb').read(); src = 'loose'
    else:
        b, off, size = files[name.lower()]
        data = big.read(b, off, size); src = os.path.basename(b)
    for old in (False, True):
        for l, un in lines(data, old):
            crc[old] = feed(crc[old], l); unterminated += un
    ok_new = '%08X' % sw(crc[False]) == want_new; ok_old = '%08X' % sw(crc[True]) == want_old
    bad[False] += not ok_new; bad[True] += not ok_old; count += 1
    if not (ok_new and ok_old) or src == 'loose' or '-v' in sys.argv:
        print('%-44s %-12s %8d bytes  merged: engine %s emu %08X %s   retail: engine %s emu %08X %s' % (
            name, src, len(data), want_new, sw(crc[False]), 'same' if ok_new else 'DIFFERS', want_old, sw(crc[True]), 'same' if ok_old else 'DIFFERS'))
print('%d files; merged CRC differs after %d, retail CRC differs after %d; final merged %08X retail %08X; lines the original leaves unterminated: %d' % (
    count, bad[False], bad[True], sw(crc[False]), sw(crc[True]), unterminated))
