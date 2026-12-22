#!/usr/bin/env python3
# save_blocks.py FILE [FILE2]: a save game's top-level blocks (GameState::xferSaveData:
# a 1-byte-length token, a 4-byte little-endian size, the data; "SG_EOF" ends it),
# with each block's version byte and size; with FILE2, the blocks compared byte by
# byte (the first differing offsets). Batch 46.
# save_blocks.py --strip-native IN OUT: IN without its CHUNK_NativeLogicState
# block and its marker, CHUNK_NativeSave (batch 51d), the layout a Windows build
# writes (its blocks are the native ones).
# save_blocks.py --damage KIND IN OUT: IN with its native block damaged as KIND
# says (DAMAGE below; batch 46b): a load must refuse the file cleanly (no crash;
# batch 50b: every kind but one), for the reason printed; or, for a kind whose
# note begins with "skipped: " (a newer build's save), skip the block for the
# reason after it and load the rest as a Windows build's save.
# save_blocks.py --side-int OLD NEW IN OUT: IN with the one 32-bit value OLD in
# its native block's side channel (it must be there exactly once, at any
# byte) made NEW and the block's checksum made anew
# (batch 51e: a trigger area's repeat count, retail_v4_maps.sh).
import struct, sys, zlib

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
        elif tok == 'CHUNK_NativeSave':
            pass
        elif not tok.startswith('<'):
            keep += b[start:off + len(data)]
    keep += bytes([6]) + b'SG_EOF'
    open(dst, 'wb').write(keep)
    print('save_blocks.py: %s: %d native block(s) dropped, %d of %d bytes kept' % (dst, dropped, len(keep), len(b)))
    return 0 if dropped == 1 else 1

# Each kind: what it does to the file (the block, version 2 and later: a version
# byte, the side channel's size and bytes, the block's state, a CRC-32 of all
# after the version byte, from version 11 on of that byte too), and the words the
# load prints for it (NativeSaveState.cpp).
SKIPPED = 'skipped: '
NO_MATCH = 'checksum does not match'
ELSEWHERE = 'not where the file\'s blocks lead to'
DAMAGE = {
    'newer': ('the next version, the checksum made anew', SKIPPED + 'is newer than this build'),
    'newer-byte': ('the version byte one more', NO_MATCH),
    'newer-file-bit': ('the next version, the checksum made anew, and a bit of the file before the block flipped', 'is damaged'),
    'older-byte': ('the version byte one less', NO_MATCH),
    'version0': ('the version byte 0', 'version is 0'),
    'version1': ('the version byte 1 (a later block called version 1, the checksum kept)', 'do not read as version 1'),
    'flip-side': ('a bit of the side channel flipped', NO_MATCH),
    'flip-state': ('a bit of the block\'s own state flipped', NO_MATCH),
    'flip-both': ('a bit of the block\'s own state and one of the file before it flipped', NO_MATCH),
    'side-size': ('the side channel\'s size past the block, the checksum made anew', 'side channel size is out of range'),
    'cut': ('the block 100 bytes shorter (its size field too)', NO_MATCH),
    'empty': ('the block empty', 'the block is empty'),
    'twice': ('the block twice', 'the block is in the file twice'),
    'name': ('a bit of the block\'s name flipped', ELSEWHERE),
    'name-file-bit': ('a bit of the block\'s name and one of the file before it flipped', ELSEWHERE),
    'size-before': ('the size of the block before it 1 more', ELSEWHERE),
    # The block reads as its version (the side channel is only read as the
    # objects load), so the load fails part way and must clean up: a failed
    # load once left the sleepy update heap with cleared indices and crashed
    # in GameLogic::reset (batch 46c).
    'side-zero': ('the side channel\'s bytes zero, the checksum made anew', ''),
    # The block holds the checksum of the file before it (version 10, batch 50).
    'file-bit': ('a bit of the file before the block flipped', 'is damaged'),
    # The marker (batch 51d, CHUNK_NativeSave): the save is a native build's
    # whatever becomes of the native block.
    'marker-gone': ('the marker block taken out', 'is damaged'),
    'marker-name': ('a bit of the marker\'s name flipped', 'is damaged'),
    'marker-and-name': ('the marker\'s name zeroed (its sixteen bytes tell it), the native block\'s name zeroed and its middle byte flipped', ELSEWHERE),
    # (Batch 51e: the marker is its sixteen bytes only; the native block's
    # offset at the end of its contents tells this one.)
    'marker-bytes-and-name': ('a bit of the marker\'s sixteen bytes flipped, the native block\'s name zeroed and its middle byte flipped', ELSEWHERE),
}

def damage(kind, src, dst):
    b = open(src, 'rb').read()
    found = [(tok, off, data) for tok, off, data in blocks(src) if tok == 'CHUNK_NativeLogicState']
    if len(found) != 1 or len(found[0][2]) < 9 or found[0][2][0] < 2:
        print('save_blocks.py: %s: no native block of version 2 or later' % src)
        return 1
    tok, off, data = found[0]
    head, tail = b[:off - 4], b[off + len(data):]
    markers = [(t, o, d) for t, o, d in blocks(src) if t == 'CHUNK_NativeSave']
    if kind.startswith('marker') and len(markers) != 1:
        print('save_blocks.py: %s: no marker block' % src)
        return 1
    body = bytearray(data)
    side, = struct.unpack_from('<i', body, 1)
    def checksum():
        struct.pack_into('<I', body, len(body) - 4, zlib.crc32(bytes(body[0 if body[0] >= 11 else 1:-4])) & 0xffffffff)
    name = len(head) - len(tok)
    if kind.endswith('file-bit') or kind == 'flip-both':
        head = bytearray(head)
        head[len(head) // 2] ^= 0x10
        head = bytes(head)
    if kind in ('newer', 'newer-file-bit'):
        body[0] += 1
        checksum()
    elif kind == 'newer-byte':
        body[0] += 1
    elif kind == 'older-byte':
        body[0] -= 1
    elif kind in ('name', 'name-file-bit'):
        head = bytearray(head)
        head[name + 9] ^= 0x10
        head = bytes(head)
    elif kind == 'size-before':
        last = [o for t, o, d in blocks(src) if o < off][-1]
        head = bytearray(head)
        struct.pack_into('<i', head, last - 4, struct.unpack_from('<i', head, last - 4)[0] + 1)
        head = bytes(head)
    elif kind == 'version0':
        body[0] = 0
    elif kind == 'version1':
        body[0] = 1
    elif kind == 'side-zero':
        if side < 1:
            print('save_blocks.py: %s: the side channel is empty' % src)
            return 1
        body[5:5 + side] = bytes(side)
        checksum()
    elif kind == 'flip-side':
        if side < 1:
            print('save_blocks.py: %s: the side channel is empty' % src)
            return 1
        body[5 + side // 2] ^= 0x10
    elif kind in ('flip-state', 'flip-both'):
        body[5 + side + (len(body) - 9 - side) // 2] ^= 0x10
    elif kind == 'side-size':
        struct.pack_into('<i', body, 1, len(body))
        checksum()
    elif kind == 'cut':
        del body[len(body) // 2:len(body) // 2 + 100]
    elif kind == 'empty':
        body = bytearray()
    elif kind.startswith('marker'):
        mtok, moff, mdata = markers[0]
        head = bytearray(head)
        if kind == 'marker-gone':
            del head[moff - 4 - 1 - len(mtok):moff + len(mdata)]
        elif kind == 'marker-bytes-and-name':
            head[moff + 1 + 8] ^= 0x10
        elif kind == 'marker-and-name':
            head[moff - 4 - len(mtok):moff - 4] = bytes(len(mtok))
        else:
            head[moff - 4 - len(mtok) + 9] ^= 0x10
        if kind.endswith('and-name'):
            name = len(head) - len(tok)
            head[name:name + len(tok)] = bytes(len(tok))
            body[len(body) // 2] ^= 0x10
        head = bytes(head)
    elif kind not in ('twice', 'file-bit'):
        print('save_blocks.py: no damage kind %s (%s)' % (kind, ', '.join(sorted(DAMAGE))))
        return 2
    block = head[len(head) - 1 - len(tok):] + struct.pack('<i', len(body)) + bytes(body)
    out = head[:len(head) - 1 - len(tok)] + block + (block if kind == 'twice' else b'') + tail
    open(dst, 'wb').write(out)
    print('save_blocks.py: %s: %s (the load must say: %s)' % (dst, DAMAGE[kind][0], DAMAGE[kind][1]))
    return 0

def side_int(old, new, src, dst):
    b = open(src, 'rb').read()
    found = [(tok, off, data) for tok, off, data in blocks(src) if tok == 'CHUNK_NativeLogicState']
    if len(found) != 1 or len(found[0][2]) < 9 or found[0][2][0] < 2:
        print('save_blocks.py: %s: no native block of version 2 or later' % src)
        return 1
    tok, off, data = found[0]
    body = bytearray(data)
    side, = struct.unpack_from('<i', body, 1)
    at = [5 + i for i in range(side - 3) if struct.unpack_from('<i', body, 5 + i)[0] == old]
    if len(at) != 1:
        print('save_blocks.py: %s: the value %d is %d times in the side channel, not once' % (src, old, len(at)))
        return 1
    struct.pack_into('<i', body, at[0], new)
    struct.pack_into('<I', body, len(body) - 4, zlib.crc32(bytes(body[0 if body[0] >= 11 else 1:-4])) & 0xffffffff)
    open(dst, 'wb').write(b[:off] + bytes(body) + b[off + len(data):])
    print('save_blocks.py: %s: the side channel\'s %d at %d made %d' % (dst, old, at[0] - 5, new))
    return 0

def main():
    if sys.argv[1] == '--side-int':
        sys.exit(side_int(int(sys.argv[2], 0), int(sys.argv[3], 0), sys.argv[4], sys.argv[5]))
    if sys.argv[1] == '--strip-native':
        sys.exit(strip(sys.argv[2], sys.argv[3]))
    if sys.argv[1] == '--damage':
        if sys.argv[2] == 'list':
            print(' '.join(DAMAGE))
            print('\n'.join('%s\t%s' % (k, v[1]) for k, v in DAMAGE.items()), file=sys.stderr)
            return
        sys.exit(damage(sys.argv[2], sys.argv[3], sys.argv[4]))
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
