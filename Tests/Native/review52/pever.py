import struct, sys, subprocess
p = sys.argv[1]
b = open(p, 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
nsec = struct.unpack_from('<H', b, pe + 6)[0]
opt = pe + 24
base = struct.unpack_from('<I', b, opt + 28)[0]
sects = []
so = opt + struct.unpack_from('<H', b, pe + 20)[0]
for i in range(nsec):
    name, vs, va, rs, ro = struct.unpack_from('<8sIIII', b, so + 40 * i)
    sects.append((name.rstrip(b'\0').decode(), va, vs, ro, rs))
print('base %08X' % base, sects)
def va_of(off):
    for n, va, vs, ro, rs in sects:
        if ro <= off < ro + rs: return base + va + off - ro
def off_of(va):
    for n, v, vs, ro, rs in sects:
        if base + v <= va < base + v + max(vs, rs): return ro + va - base - v
import re
for m in re.finditer(rb'(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ 0-9][0-9] 20[0-9][0-9]\0', b):
    va = va_of(m.start())
    print('date string %r at off %x va %s' % (m.group(0), m.start(), va and hex(va)))
    if va is None: continue
    pat = b'\x68' + struct.pack('<I', va)
    for r in re.finditer(re.escape(pat), b):
        o = r.start()
        print(' push at off %x va %x; bytes around:' % (o, va_of(o) or 0))
        print('  ', b[o-48:o+64].hex())
