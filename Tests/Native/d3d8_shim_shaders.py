#!/usr/bin/env python3
"""The retail shaders against the D3D8 shim (native_retail_d3d8_shim_shaders).

Every compiled shader (.pso / .vso) in the retail archives (*.big of the Zero
Hour and Generals installs, read only) passes the shim's token parse
(native_d3d8_shim_test --validate: CreatePixelShader / CreateVertexShader);
and every engine shader source (.nvp / .nvv in the repository) with a
compiled counterpart of its name assembles with the shim's
D3DXAssembleShader (--assemble) to the retail tokens (comment tokens of the
compiled file left out). The sources are preprocessed first (#define,
#ifdef / #ifndef / #else / #endif; each variant of the #ifdef names they test
is tried: one must match). A source using what the assembler documents as
not accepted (relative addressing) is reported as such and not compared.

    d3d8_shim_shaders.py TEST_EXE REPO WORK_DIR

The installs: RTS_RETAIL_ZH_DIR / RTS_RETAIL_GENERALS_DIR, else Steam's
default paths under $HOME. Exit 77 when neither install is there.
"""

import itertools
import os
import re
import struct
import subprocess
import sys


def installs():
    steam = os.path.join(os.path.expanduser('~'), '.local/share/Steam/steamapps/common')
    found = []
    for env, default, tag in (('RTS_RETAIL_ZH_DIR', 'Command & Conquer Generals - Zero Hour', 'zh'),
                              ('RTS_RETAIL_GENERALS_DIR', 'Command and Conquer Generals', 'generals')):
        d = os.environ.get(env) or os.path.join(steam, default)
        if os.path.isdir(d):
            found.append((tag, d))
    return found


def shaders_in(root):
    """{lower-case base name: bytes} of the .pso / .vso files in ROOT's archives."""
    out = {}
    for name in sorted(os.listdir(root)):
        if not name.lower().endswith('.big'):
            continue
        with open(os.path.join(root, name), 'rb') as f:
            head = f.read(16)
            if head[:4] not in (b'BIGF', b'BIG4'):
                continue
            entries = []
            for _ in range(struct.unpack('>I', head[8:12])[0]):
                offset, size = struct.unpack('>II', f.read(8))
                path = b''
                while (c := f.read(1)) != b'\0':
                    path += c
                entries.append((offset, size, path.decode('latin-1')))
            for offset, size, path in entries:
                if path.lower().endswith(('.pso', '.vso')):
                    f.seek(offset)
                    out[path.replace('\\', '/').split('/')[-1].lower()] = f.read(size)
    return out


def without_comments(data):
    words = list(struct.unpack('<%dI' % (len(data) // 4), data[:len(data) // 4 * 4]))
    out, i = [], 0
    while i < len(words):
        w = words[i]
        if (w & 0xffff) == 0xfffe and i > 0:	# D3DSIO_COMMENT: its length in bits 16-30
            i += 1 + ((w >> 16) & 0x7fff)
            continue
        out.append(w)
        i += 1
        if w == 0x0000ffff:
            break
    return out


def preprocess(text, defined):
    """#define (object-like) and #ifdef / #ifndef / #else / #endif."""
    macros, out, stack = {}, [], []
    for line in text.split('\n'):
        s = line.strip()
        active = all(stack)
        if s.startswith('#ifdef') or s.startswith('#ifndef'):
            name = s.split()[1]
            on = (name in defined or name in macros)
            stack.append(on if s.startswith('#ifdef') else not on)
            continue
        if s.startswith('#else'):
            stack[-1] = not stack[-1]
            continue
        if s.startswith('#endif'):
            stack.pop()
            continue
        if not active:
            continue
        if s.startswith('#define'):
            parts = s.split(None, 2)
            macros[parts[1]] = parts[2] if len(parts) > 2 else ''
            continue
        for k, v in macros.items():
            line = re.sub(r'\b%s\b' % re.escape(k), v, line)
        out.append(line)
    return '\n'.join(out) + '\n'


def run(exe, mode, path):
    p = subprocess.run([exe, mode, path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    return p.returncode, p.stdout.decode('latin-1').strip()


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    exe, repo, work = sys.argv[1:]
    found = installs()
    if not found:
        print('d3d8_shim_shaders: no retail install: skipped')
        return 77
    os.makedirs(work, exist_ok=True)
    sources = {}
    for d in ('Core', 'Generals', 'GeneralsMD'):
        for root, _, files in os.walk(os.path.join(repo, d)):
            for f in files:
                if f.lower().endswith(('.nvp', '.nvv')):
                    tag = 'zh' if d == 'GeneralsMD' else 'generals' if d == 'Generals' else 'core'
                    sources.setdefault(f.lower(), []).append((tag, os.path.join(root, f)))
    failures = 0
    compiled_count = matched = 0
    for tag, root in found:
        for name, data in sorted(shaders_in(root).items()):
            compiled_count += 1
            path = os.path.join(work, '%s_%s' % (tag, name))
            with open(path, 'wb') as f:
                f.write(data)
            rc, text = run(exe, '--validate', path)
            print('%s %s/%s: %s' % ('ok  ' if rc == 0 else 'FAIL', tag, name, text))
            failures += rc != 0
            # The sources of this name: the game's own (Zero Hour: GeneralsMD,
            # Generals: Generals) and Core's (shared by both).
            src_name = name[:-4] + ('.nvp' if name.endswith('.pso') else '.nvv')
            mine = [p for t, p in sources.get(src_name, []) if t == 'core' or t == tag]
            want = without_comments(data)
            for src in mine:
                with open(src, encoding='latin-1') as f:
                    raw = f.read()
                names = sorted(set(re.findall(r'#ifn?def\s+(\w+)', raw)))
                if 'c[a0.' in raw.replace(' ', ''):
                    print('note %s/%s: %s uses relative addressing (not accepted by the assembler): not compared'
                          % (tag, name, os.path.relpath(src, repo)))
                    continue
                results = []
                for bits in itertools.product((False, True), repeat=len(names)):
                    defined = {n for n, b in zip(names, bits) if b}
                    pre = os.path.join(work, '%s_%s.%s.txt' % (tag, name, '_'.join(sorted(defined)) or 'plain'))
                    with open(pre, 'w') as f:
                        f.write(preprocess(raw, defined))
                    rc, text = run(exe, '--assemble', pre)
                    got = [int(w, 16) for w in text.split()[1:]] if rc == 0 else None
                    results.append((defined, rc, text, got))
                hit = [r for r in results if r[3] == want]
                if hit:
                    matched += 1
                    print('ok   %s/%s: %s assembles to the retail tokens (%d words%s)'
                          % (tag, name, os.path.relpath(src, repo), len(want),
                             ', with ' + ' '.join(sorted(hit[0][0])) if hit[0][0] else ''))
                else:
                    failures += 1
                    print('FAIL %s/%s: %s does not assemble to the retail tokens' % (tag, name, os.path.relpath(src, repo)))
                    print('     retail:    %s' % ' '.join('%08x' % w for w in want))
                    for defined, rc, text, got in results:
                        print('     %-10s %s' % ('+'.join(sorted(defined)) or 'plain', text[:400]))
    print('d3d8_shim_shaders: %s: %d compiled shaders, %d sources assembled to their tokens, %d failure(s)'
          % ('FAIL' if failures else 'ok', compiled_count, matched, failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
