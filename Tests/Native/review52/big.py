import struct, sys, os, hashlib
def entries(path):
    with open(path, 'rb') as f:
        head = f.read(16)
        if head[:4] not in (b'BIGF', b'BIG4'): return []
        count, hsize = struct.unpack('>II', head[8:16])
        data = f.read(hsize)
    out, i = [], 0
    for _ in range(count):
        off, size = struct.unpack_from('>II', data, i); i += 8
        j = data.index(b'\0', i); name = data[i:j].decode('latin1'); i = j + 1
        out.append((name, off, size))
    return out
def read(path, off, size):
    with open(path, 'rb') as f:
        f.seek(off); return f.read(size)
if __name__ == '__main__':
    mode, d = sys.argv[1], sys.argv[2]
    pats = [p.lower() for p in sys.argv[3:]]
    for root, dirs, files in os.walk(d):
        for fn in sorted(files):
            if not fn.lower().endswith('.big'): continue
            p = os.path.join(root, fn)
            for name, off, size in entries(p):
                if any(pt in name.lower() for pt in pats):
                    b = read(p, off, size)
                    print('%-40s %-45s %8d %s' % (os.path.relpath(p, d), name, size, hashlib.sha1(b).hexdigest()[:12]))
                    if mode == 'extract':
                        o = os.path.join(sys.argv[-1] if False else 'build/f52-runs/ini/x', os.path.relpath(p, d).replace('/', '_'), name.replace('\\', '/'))
                        os.makedirs(os.path.dirname(o), exist_ok=True); open(o, 'wb').write(b)
