#!/usr/bin/env python3
# save_blocks.py FILE [FILE2]: a save game's top-level blocks (GameState::xferSaveData:
# a 1-byte-length token, a 4-byte little-endian size, the data; "SG_EOF" ends it),
# with each block's version byte and size; with FILE2, the blocks compared byte by
# byte (the first differing offsets). Batch 46.
# save_blocks.py --strip-native IN OUT: IN without its CHUNK_NativeLogicState
# block, the layout a Windows build writes (its blocks are the native ones).
import struct, sys

def blocks(path):
    b = open(path, 'rb').read()
    at, out = 0, []
    while True:
        n = b[at]; tok = b[at + 1:at + 1 + n].decode('latin-1'); at += 1 + n
        if tok == 'SG_EOF':
            if at != len(b):
                out.append(('<trailing %d bytes>' % (len(b) - at), at, b''))
            return out
        size, = struct.unpack_from('<i', b, at); at += 4
        out.append((tok, at, b[at:at + size])); at += size

def strip(src, dst):
    b = open(src, 'rb').read()
    keep, dropped = bytearray(), 0
    for tok, off, data in blocks(src):
        start = off - 4 - 1 - len(tok)
        if tok == 'CHUNK_NativeLogicState':
            dropped += 1
        elif not tok.startswith('<'):
            keep += b[start:off + len(data)]
    keep += bytes([6]) + b'SG_EOF'
    open(dst, 'wb').write(keep)
    print('save_blocks.py: %s: %d native block(s) dropped, %d of %d bytes kept' % (dst, dropped, len(keep), len(b)))
    return 0 if dropped == 1 else 1

def main():
    if sys.argv[1] == '--strip-native':
        sys.exit(strip(sys.argv[2], sys.argv[3]))
    a = blocks(sys.argv[1])
    if len(sys.argv) < 3:
        for tok, off, data in a:
            print('%-24s at %8d size %8d version %s' % (tok, off, len(data), data[0] if data else '-'))
        return
    c = blocks(sys.argv[2])
    for i in range(max(len(a), len(c))):
        x = a[i] if i < len(a) else ('-', 0, b'')
        y = c[i] if i < len(c) else ('-', 0, b'')
        if x[0] != y[0]:
            print('block %d: %s / %s' % (i, x[0], y[0])); continue
        d = [k for k in range(max(len(x[2]), len(y[2]))) if k >= len(x[2]) or k >= len(y[2]) or x[2][k] != y[2][k]]
        print('%-24s %8d %8d %s' % (x[0], len(x[2]), len(y[2]), 'same' if not d else '%d differ, first at %s' % (len(d), d[:8])))

main()
