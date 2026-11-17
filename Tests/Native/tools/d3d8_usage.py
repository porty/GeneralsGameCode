# d3d8_usage.py ROOT D3D8_H: the renderer's Direct3D 8 surface as measured
# for docs/renderer-backend-design.md, section 1. Greps the renderer library
# (Core's and Zero Hour's WW3D2) and the W3D device with // and /* */
# comments removed (string literals kept) and dx8wrapper.cpp's debug name
# tables (lines 3800-4445) left out of the state lists. D3D8_H is a d3d8.h
# (MinGW's /usr/i686-w64-mingw32/include/d3d8.h) for the interface's method
# names.
import os
import re
import sys

root, header = sys.argv[1], sys.argv[2]
dirs = ['Core/Libraries/Source/WWVegas/WW3D2', 'GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2',
        'Core/GameEngineDevice', 'GeneralsMD/Code/GameEngineDevice']


def strip(text):
    out, i, n, mode = [], 0, len(text), None
    while i < n:
        c = text[i]
        if mode is None:
            if text.startswith('//', i):
                mode, i = 'line', i + 2
            elif text.startswith('/*', i):
                mode, i = 'block', i + 2
            elif c == '"':
                j = i + 1
                while j < n and text[j] != '"':
                    j += 2 if text[j] == '\\' else 1
                out.append(text[i:j + 1])
                i = j + 1
            else:
                out.append(c)
                i += 1
        elif mode == 'line':
            if c == '\n':
                out.append(c)
                mode = None
            i += 1
        else:
            if text.startswith('*/', i):
                mode, i = None, i + 2
                continue
            if c == '\n':
                out.append(c)
            i += 1
    return ''.join(out)


lines = []	# (path, line number, text)
for d in dirs:
    for base, _, files in os.walk(os.path.join(root, d)):
        for f in sorted(files):
            if f.endswith(('.cpp', '.h', '.inl')):
                p = os.path.join(base, f)
                for k, l in enumerate(strip(open(p, encoding='latin1').read()).split('\n'), 1):
                    lines.append((os.path.relpath(p, root), k, l))
text = '\n'.join(l for _, _, l in lines)


def no_tables(p, k):
    return not (p.endswith('WW3D2/dx8wrapper.cpp') and 3800 <= k <= 4445)


print('DX8Wrapper:: sites %d, methods %d' % (len(re.findall(r'DX8Wrapper::\w+', text)), len(set(re.findall(r'DX8Wrapper::\w+', text)))))
dev_files = sorted({os.path.basename(p) for p, _, l in lines if re.search(r'_Get_D3D_Device8|IDirect3DDevice8|LPDIRECT3DDEVICE8', l)})
print('_Get_D3D_Device8 sites %d in %d files: %s' % (len(re.findall(r'_Get_D3D_Device8', text)), len(dev_files), ' '.join(dev_files)))
hdr = open(header, encoding='latin1').read()
for iface in ['IDirect3DDevice8', 'IDirect3D8']:
    body = re.search(r'DECLARE_INTERFACE(?:_IID)?_\(\s*%s\s*,.*?\n};' % iface, hdr, re.S).group(0)
    methods = sorted(set(re.findall(r'STDMETHOD_?\((?:[^,)]*,)?\s*(\w+)\)', body)) - {'QueryInterface', 'AddRef', 'Release'})
    used = sorted(((len(re.findall(r'(?:->|DX8CALL(?:_HRES)?\()\s*%s\s*\(' % m, text)), m) for m in methods), reverse=True)
    used = [(n, m) for n, m in used if n]
    print('%s methods called: %d of %d: %s' % (iface, len(used), len(methods), ', '.join('%s %d' % (m, n) for n, m in used)))
for prefix in ['D3DRS', 'D3DTSS', 'D3DTOP', 'D3DTA', 'D3DBLEND', 'D3DCMP', 'D3DSTENCILOP', 'D3DFMT', 'D3DFVF', 'D3DTTFF', 'D3DTEXF', 'D3DTADDRESS', 'D3DPT']:
    names = sorted({m for p, k, l in lines if no_tables(p, k) for m in re.findall(r'\b%s_[A-Z0-9_]+' % prefix, l) if 'FORCE_DWORD' not in m})
    print('%s: %d: %s' % (prefix, len(names), ' '.join(names)))
