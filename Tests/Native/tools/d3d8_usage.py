# d3d8_usage.py ROOT D3D8_H: the renderer's Direct3D 8 surface as measured
# for docs/renderer-backend-design.md, section 1.
#
# Scope: the renderer library (Core's WW3D2 plus the game's) and the W3D
# device (Core's plus the game's), for Zero Hour (GeneralsMD) and for vanilla
# Generals separately; then whether the two games use the same methods.
#
# What is counted: live source text. // and /* */ comments are removed
# (string literals kept), and so are preprocessor blocks that no build
# compiles: #if 0, and #ifdef PRE_TRANSFORM_VERTEX (BaseHeightMap.h defines
# no_PRE_TRANSFORM_VERTEX instead; its blocks hold the only ProcessVertices
# calls). Other conditionals count in all their branches. dx8wrapper.cpp's
# debug name tables (the functions that name every D3D8 enumerator, lines
# 3800-4445) are left out of the state lists.
#
# A method count is the number of call sites whose receiver is that
# interface: for IDirect3DDevice8 the device pointer as the engine spells it
# (DX8Wrapper::_Get_D3D_Device8()->, DX8CALL(...) and DX8CALL_HRES(...),
# which expand to it, and the variables m_pDev, pDev, device, D3DDevice, all
# declared IDirect3DDevice8* / LPDIRECT3DDEVICE8); for IDirect3D8
# (DX8Wrapper::_Get_D3D8()->, DX8CALL_D3D(...), D3DInterface, Direct3D,
# d3d8Interface). Not by method name alone: Reset, Clear, CreateDevice,
# GetIndices and Release are also methods of other classes (m_2DRender->Reset,
# DirectInput's CreateDevice, pRoad->GetIndices). Release is left out
# (reference counting, every COM object has it). Calls through another
# variable holding the device would be missed: the receivers above are every
# receiver of a D3D8 method name in these directories that is a D3D8
# interface (--receivers lists them all with what they call, to check).
#
# D3D8_H is a d3d8.h for the interfaces' method names (MinGW's
# /usr/i686-w64-mingw32/include/d3d8.h; its declarations pad the names with
# spaces).
import collections
import os
import re
import sys

root, header = sys.argv[1], sys.argv[2]
list_receivers = '--receivers' in sys.argv[3:]
games = {
    'Zero Hour': ['Core/Libraries/Source/WWVegas/WW3D2', 'GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2',
                  'Core/GameEngineDevice', 'GeneralsMD/Code/GameEngineDevice'],
    'Generals': ['Core/Libraries/Source/WWVegas/WW3D2', 'Generals/Code/Libraries/Source/WWVegas/WW3D2',
                 'Core/GameEngineDevice', 'Generals/Code/GameEngineDevice'],
}
DEVICE_RECEIVERS = r'(?:_Get_D3D_Device8\(\)|\bm_pDev|\bpDev|\bdevice|\bD3DDevice)'
D3D_RECEIVERS = r'(?:_Get_D3D8\(\)|\bD3DInterface|\bDirect3D|\bd3d8Interface)'
DEAD_IFDEF = {'PRE_TRANSFORM_VERTEX'}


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


def live(lines):
    """Blanks the lines of #if 0 and #ifdef DEAD_IFDEF blocks (their #else
    branches stay); other conditionals stay in all branches."""
    stack, out = [], []	# each entry: 'dead', 'live-after-dead' (the #else of a dead block) or 'unknown'
    for l in lines:
        d = re.match(r'\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b\s*(\w*)', l)
        if d:
            kind, arg = d.group(1), d.group(2)
            if kind == 'if':
                stack.append('dead' if re.match(r'\s*#\s*if\s+0\b', l) else 'unknown')
            elif kind == 'ifdef':
                stack.append('dead' if arg in DEAD_IFDEF else 'unknown')
            elif kind == 'ifndef':
                stack.append('unknown')
            elif kind in ('else', 'elif') and stack:
                stack[-1] = 'live-after-dead' if stack[-1] == 'dead' and kind == 'else' else 'unknown'
            elif kind == 'endif' and stack:
                stack.pop()
            out.append('')
            continue
        out.append('' if 'dead' in stack else l)
    return out


def load(dirs):
    lines = []	# (path, line number, text)
    for d in dirs:
        for base, subdirs, files in os.walk(os.path.join(root, d)):
            subdirs.sort()
            for f in sorted(files):
                if f.endswith(('.cpp', '.h', '.inl')):
                    p = os.path.join(base, f)
                    text = live(strip(open(p, encoding='latin1').read()).split('\n'))
                    for k, l in enumerate(text, 1):
                        lines.append((os.path.relpath(p, root), k, l))
    return lines


def methods(iface):
    hdr = open(header, encoding='latin1').read()
    body = re.search(r'DECLARE_INTERFACE(?:_IID)?_\(\s*%s\s*,.*?\n};' % iface, hdr, re.S).group(0)
    return sorted(set(re.findall(r'STDMETHOD_?\((?:[^,)]*,)?\s*(\w+)\s*\)', body)) - {'QueryInterface', 'AddRef', 'Release'})


def calls(text, names, receivers, macros):
    counts = collections.Counter()
    for m in names:
        n = len(re.findall(r'%s\s*->\s*%s\s*\(' % (receivers, m), text))
        n += len(re.findall(r'\b(?:%s)\(\s*%s\s*\(' % ('|'.join(macros), m), text))
        if n:
            counts[m] = n
    return counts


def no_tables(p, k):
    return not (p.endswith('WW3D2/dx8wrapper.cpp') and 3800 <= k <= 4445)


device_methods, d3d_methods = methods('IDirect3DDevice8'), methods('IDirect3D8')
used = {}
for game, dirs in games.items():
    lines = load(dirs)
    text = '\n'.join(l for _, _, l in lines)
    print('== %s: %s' % (game, ', '.join(dirs)))
    print('DX8Wrapper:: sites %d, methods %d' % (len(re.findall(r'DX8Wrapper::\w+', text)), len(set(re.findall(r'DX8Wrapper::\w+', text)))))
    dev_files = sorted({os.path.basename(p) for p, _, l in lines if re.search(r'_Get_D3D_Device8|IDirect3DDevice8|LPDIRECT3DDEVICE8', l)})
    print('_Get_D3D_Device8 sites %d in %d files: %s' % (len(re.findall(r'_Get_D3D_Device8', text)), len(dev_files), ' '.join(dev_files)))
    dev = calls(text, device_methods, DEVICE_RECEIVERS, ['DX8CALL', 'DX8CALL_HRES'])
    d3d = calls(text, d3d_methods, D3D_RECEIVERS, ['DX8CALL_D3D'])
    used[game] = (set(dev), set(d3d))
    print('IDirect3DDevice8 methods called: %d of %d (call sites %d): %s' % (len(dev), len(device_methods), sum(dev.values()),
          ', '.join('%s %d' % (m, n) for m, n in sorted(dev.items(), key=lambda x: (-x[1], x[0])))))
    print('IDirect3D8 methods called: %d of %d: %s' % (len(d3d), len(d3d_methods),
          ', '.join('%s %d' % (m, n) for m, n in sorted(d3d.items(), key=lambda x: (-x[1], x[0])))))
    d3dx = collections.Counter(m for m in re.findall(r'\b(D3DX\w+)\s*\(', text)
                               if not re.match(r'D3DX(Matrix|Vec[234]|Quaternion|Plane|Color|ToRadian|ToDegree)|D3DX[A-Z0-9_]+$', m))
    print('D3DX functions called (not the math): %d: %s' % (len(d3dx), ', '.join('%s %d' % (m, n) for m, n in sorted(d3dx.items(), key=lambda x: (-x[1], x[0])))))
    if list_receivers:
        recv = collections.defaultdict(collections.Counter)
        for p, _, l in lines:
            for m in re.finditer(r'([\w\.\(\)\[\]>-]*?)\s*->\s*(\w+)\s*\(', l):
                if m.group(2) in device_methods or m.group(2) in d3d_methods:
                    recv[re.sub(r'.*?(\w+(\(\))?)$', r'\1', m.group(1))][m.group(2)] += 1
        for r, c in sorted(recv.items(), key=lambda x: -sum(x[1].values())):
            print('receiver %s: %s' % (r, ', '.join('%s %d' % x for x in sorted(c.items()))))
    for prefix in ['D3DRS', 'D3DTSS', 'D3DTOP', 'D3DTA', 'D3DBLEND', 'D3DCMP', 'D3DSTENCILOP', 'D3DFMT', 'D3DFVF', 'D3DTTFF', 'D3DTEXF', 'D3DTADDRESS', 'D3DPT']:
        names = sorted({m for p, k, l in lines if no_tables(p, k) for m in re.findall(r'\b%s_[A-Z0-9_]+' % prefix, l) if 'FORCE_DWORD' not in m})
        print('%s: %d: %s' % (prefix, len(names), ' '.join(names)))
zh, gen = used['Zero Hour'], used['Generals']
print('== the same methods in both games: device %s, IDirect3D8 %s%s' % (
    'yes' if zh[0] == gen[0] else 'no', 'yes' if zh[1] == gen[1] else 'no',
    '' if zh == gen else ' (Zero Hour only: %s; Generals only: %s)' % (
        ' '.join(sorted((zh[0] | zh[1]) - (gen[0] | gen[1]))), ' '.join(sorted((gen[0] | gen[1]) - (zh[0] | zh[1]))))))
