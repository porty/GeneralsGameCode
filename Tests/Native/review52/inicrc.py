"""inicrc.py INSTALL TRACE.log: the INI CRC over the files of the trace (in its order, from the install's archives),
as the unified readLine feeds it (new) and as Generals' original readLine did (old: the newline kept as a space)."""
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
    """What readLine hands to the CRC for each call until the end of the file."""
    i, n, MAX = 0, len(data), 1028
    while True:
        buf = bytearray()
        comment = False
        eof = False
        while len(buf) < MAX:
            if i == n:
                eof = True
                break
            c = data[i]; i += 1
            if c == 10:
                if old and not comment:
                    buf.append(32)
                break
            if c == 59:
                comment = True
            if comment:
                buf.append(0)
            elif (old and c in (9, 11, 12, 13, 32)) or (not old and 0 < c < 32):
                buf.append(32)
            else:
                buf.append(c)
        yield bytes(buf).split(b'\0')[0]
        if eof:
            return
install, trace = sys.argv[1:3]
files = {}
for fn in sorted(os.listdir(install)):
    if fn.lower().endswith('.big'):
        for name, off, size in big.entries(os.path.join(install, fn)):
            files.setdefault(name.lower(), (os.path.join(install, fn), off, size))
crc = {False: 0, True: 0}
bad = 0
for line in open(trace):
    if not line.startswith('initrace: '): continue
    want, name = line.split(None, 2)[1:]
    name = name.strip()
    p, off, size = files[name.lower()]
    data = big.read(p, off, size)
    for old in (False, True):
        for l in lines(data, old):
            crc[old] = feed(crc[old], l)
    shown = {k: struct.unpack('<I', struct.pack('>I', v))[0] for k, v in crc.items()}
    ok = '%08X' % shown[False] == want
    bad += not ok
    print('%-42s engine %s  new %08X %s  old %08X' % (name, want, shown[False], 'same' if ok else 'DIFFERS', shown[True]))
print('files where the emulation of the unified readLine differs from the engine:', bad)
