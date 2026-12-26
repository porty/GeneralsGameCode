import struct, sys
def u16z(b, i):
    j = i
    while b[j:j+2] != b'\0\0': j += 2
    return b[i:j].decode('utf-16le', 'replace'), j + 2
def az(b, i):
    j = b.index(b'\0', i)
    return b[i:j].decode('latin1'), j + 1
for p in sys.argv[1:]:
    b = open(p, 'rb').read(4096)
    assert b[:6] == b'GENREP', p
    i = 6 + 12 + 2 + 8
    name, i = u16z(b, i)
    i += 16
    ver, i = u16z(b, i)
    vt, i = u16z(b, i)
    vn, exe, ini = struct.unpack_from('<III', b, i); i += 12
    opts, i = az(b, i)
    print('%-60s ver=%r time=%r num=%d.%d exe=%08X ini=%08X' % (p.split('GeneralsReplays/')[-1][:60], ver, vt, vn >> 16, vn & 0xffff, exe, ini))
