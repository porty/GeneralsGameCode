#!/usr/bin/env python3
"""The native D3D8 shim's headers against the DirectX SDK's (MinGW's).

usage: d3d8_shim_values.py SHIM_INCLUDE UTILITY_INCLUDE CXX MINGW_CXX WORK_DIR

Every enumerator and object-like macro of the shim's d3d8types.h, d3d8caps.h,
d3d8.h and ddraw.h is evaluated by the native compiler (CXX, a generated
program printing each value), then compared at compile time with MinGW's
<d3d8.h> / <ddraw.h> (MINGW_CXX -fsyntax-only, one static_assert per name
MinGW also defines). Likewise every field offset of the shim's structs
without pointers (the native and i686 layouts agree there) and every struct
size where no field is 8-byte aligned, and the interface GUIDs (parsed from
both headers). A name the shim defines and MinGW lacks must be listed in
SHIM_ONLY below with its reason; names MinGW defines and the shim lacks are
reported (the shim provides what the engine uses, not all of the SDK). The
same comparison with one value deliberately wrong must fail (the checks are
enforced). Exit 77 without MINGW_CXX.
"""
import os
import re
import subprocess
import sys

HEADERS = ['d3d8types.h', 'd3d8caps.h', 'd3d8.h', 'ddraw.h']

# In the DirectX 8.1 SDK but not in MinGW's (Wine's) headers.
SHIM_ONLY = {
    'D3DSP_REGNUM_MASK', 'D3DSP_REPLICATERED', 'D3DSP_REPLICATEGREEN', 'D3DSP_REPLICATEBLUE', 'D3DSP_REPLICATEALPHA',
    'D3DSGR_NO_CALIBRATION', 'D3DSGR_CALIBRATE',	# SetGammaRamp's flags (d3d8.h; dx8wrapper.cpp uses them)
    'D3DCURSOR_IMMEDIATE_UPDATE', 'D3DPRESENT_BACK_BUFFERS_MAX', 'D3DCURRENT_DISPLAY_MODE',	# d3d8.h
    'D3DVBF_FORCE_DWORD',
}

# Where MinGW's headers (Wine's) differ from the DirectX 8.1 SDK's: the
# FORCE_DWORD sentinels some of Wine's enums give 0xffffffff, the SDK
# 0x7fffffff (they only make the enumerations 32 bits wide). The shim keeps
# the SDK's; these are not compared.
WINE_DIFFERS = {'D3DSBT_FORCE_DWORD', 'D3DDEVTYPE_FORCE_DWORD', 'D3DFMT_FORCE_DWORD', 'D3DSWAPEFFECT_FORCE_DWORD',
                'D3DCUBEMAP_FACE_FORCE_DWORD'}

# Fields per struct (pointer-free ones), and whether the size compares too.
STRUCTS = {
    'D3DVECTOR': (['x', 'y', 'z'], True),
    'D3DCOLORVALUE': (['r', 'g', 'b', 'a'], True),
    'D3DRECT': (['x1', 'y1', 'x2', 'y2'], True),
    'D3DVIEWPORT8': (['X', 'Y', 'Width', 'Height', 'MinZ', 'MaxZ'], True),
    'D3DCLIPSTATUS8': (['ClipUnion', 'ClipIntersection'], True),
    'D3DMATERIAL8': (['Diffuse', 'Ambient', 'Specular', 'Emissive', 'Power'], True),
    'D3DLIGHT8': (['Type', 'Diffuse', 'Specular', 'Ambient', 'Position', 'Direction', 'Range', 'Falloff', 'Attenuation0',
                   'Attenuation1', 'Attenuation2', 'Theta', 'Phi'], True),
    'D3DLINEPATTERN': (['wRepeatFactor', 'wLinePattern'], True),
    'D3DDISPLAYMODE': (['Width', 'Height', 'RefreshRate', 'Format'], True),
    'D3DGAMMARAMP': (['red', 'green', 'blue'], True),
    'D3DVERTEXBUFFER_DESC': (['Format', 'Type', 'Usage', 'Pool', 'Size', 'FVF'], True),
    'D3DINDEXBUFFER_DESC': (['Format', 'Type', 'Usage', 'Pool', 'Size'], True),
    'D3DSURFACE_DESC': (['Format', 'Type', 'Usage', 'Pool', 'Size', 'MultiSampleType', 'Width', 'Height'], True),
    'D3DVOLUME_DESC': (['Format', 'Type', 'Usage', 'Pool', 'Size', 'Width', 'Height', 'Depth'], True),
    'D3DBOX': (['Left', 'Top', 'Right', 'Bottom', 'Front', 'Back'], True),
    'D3DRANGE': (['Offset', 'Size'], True),
    'D3DRASTER_STATUS': (['InVBlank', 'ScanLine'], True),
    'D3DRECTPATCH_INFO': (['StartVertexOffsetWidth', 'StartVertexOffsetHeight', 'Width', 'Height', 'Stride', 'Basis', 'Order'], True),
    'D3DTRIPATCH_INFO': (['StartVertexOffset', 'NumVertices', 'Basis', 'Order'], True),
    # LARGE_INTEGER is 8-byte aligned natively, 4 under i386's pack(4): the
    # offsets agree, the sizes do not (1072 natively, 1068 on Windows).
    'D3DADAPTER_IDENTIFIER8': (['Driver', 'Description', 'DriverVersion', 'VendorId', 'DeviceId', 'SubSysId', 'Revision',
                                'DeviceIdentifier', 'WHQLLevel'], False),
}


def struct_fields(caps_text):
    """D3DCAPS8's fields, in order, from the shim's d3d8caps.h."""
    body = re.search(r'typedef struct _D3DCAPS8\s*\{(.*?)\}\s*D3DCAPS8;', caps_text, re.S).group(1)
    fields = []
    for decl in body.split(';'):
        decl = decl.strip()
        if not decl:
            continue
        names = decl.split(None, 1)[1]
        fields += [n.strip() for n in names.split(',')]
    return fields


def shim_names(include):
    names = []
    for h in HEADERS:
        text = open(os.path.join(include, h)).read()
        text = re.sub(r'//.*', '', text)
        for m in re.finditer(r'^\s*#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)(\s+|$)', text, re.M):
            name = m.group(1)
            line = text[m.end():].split('\n', 1)[0].strip()
            if not line or name.startswith('_FAC') or name in ('MAKE_D3DHRESULT', 'D3D_OK'):
                continue
            names.append(name)
        for block in re.finditer(r'typedef\s+enum\s+\w*\s*\{(.*?)\}', text, re.S):
            for m in re.finditer(r'^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(=|,|$)', block.group(1), re.M):
                names.append(m.group(1))
    # Function-like macros are not values.
    out, seen = [], set()
    for n in names:
        if n not in seen:
            seen.add(n)
            out.append(n)
    return out


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def main():
    if len(sys.argv) != 6:
        print(__doc__)
        return 2
    include, utility, cxx, mingw, work = sys.argv[1:]
    if not mingw or run(['sh', '-c', 'command -v "$0"', mingw]).returncode != 0:
        print('d3d8_shim_values: no Windows cross compiler (i686-w64-mingw32-g++); skipped')
        return 77
    os.makedirs(work, exist_ok=True)
    caps_fields = struct_fields(open(os.path.join(include, 'd3d8caps.h')).read())
    structs = dict(STRUCTS)
    structs['D3DCAPS8'] = (caps_fields, True)
    names = shim_names(include)
    # Which names are function-like macros (skipped) is decided by the
    # compiler: a dumper line per name that compiles as a value.
    probe = os.path.join(work, 'probe.cpp')
    with open(probe, 'w') as f:
        f.write('#include "d3d8.h"\n#include "ddraw.h"\n#include <cstddef>\n#include <cstdio>\nint main()\n{\n')
        for n in names:
            f.write('\tstd::printf("%s %%lld\\n", (long long)(%s));\n' % (n, n))
        for s, (fields, _) in structs.items():
            for fl in fields:
                f.write('\tstd::printf("offsetof(%s,%s) %%lld\\n", (long long)offsetof(%s, %s));\n' % (s, fl, s, fl))
            f.write('\tstd::printf("sizeof(%s) %%lld\\n", (long long)sizeof(%s));\n' % (s, s))
        f.write('\treturn 0;\n}\n')
    exe = os.path.join(work, 'probe')
    # Names that do not compile as values (function-like macros) are dropped
    # one by one from the compiler's errors.
    for _ in range(50):
        r = run([cxx, '-std=c++17', '-w', '-I' + include, '-I' + utility, probe, '-o', exe])
        if r.returncode == 0:
            break
        lines = open(probe).read().split('\n')
        dropped = False
        # Drop any line the compiler pointed at.
        for m in re.finditer(r'probe\.cpp:(\d+):', r.stderr):
            idx = int(m.group(1)) - 1
            if 0 <= idx < len(lines) and lines[idx].startswith('\tstd::printf'):
                lines[idx] = ''
                dropped = True
        if not dropped:
            print('d3d8_shim_values: FAIL: the native probe does not compile:\n' + r.stderr[:3000])
            return 1
        open(probe, 'w').write('\n'.join(lines))
    else:
        print('d3d8_shim_values: FAIL: the native probe does not compile')
        return 1
    values = {}
    for line in run([exe]).stdout.splitlines():
        key, val = line.rsplit(' ', 1)
        values[key] = int(val)
    # What MinGW defines: its macros by -dM, its enumerators by a probe.
    mingw_macros = set()
    r = run([mingw, '-x', 'c++', '-E', '-dM', '-'], input='#include <d3d8.h>\n#include <ddraw.h>\n')
    for line in r.stdout.splitlines():
        m = re.match(r'#define (\w+)', line)
        if m:
            mingw_macros.add(m.group(1))
    mingw_text = ''
    for h in ['d3d8types.h', 'd3d8caps.h', 'd3d8.h', 'ddraw.h']:
        mingw_text += open(os.path.join('/usr/i686-w64-mingw32/include', h), encoding='latin1').read() if os.path.exists(
            os.path.join('/usr/i686-w64-mingw32/include', h)) else ''
    mingw_enums = set(re.findall(r'^\s*(D3D\w+|DD\w+)\s*=', mingw_text, re.M))

    def checks(wrong):
        out = ['#include <windows.h>', '#include <d3d8.h>', '#include <ddraw.h>', '#include <cstddef>']
        compared = 0
        for key, val in values.items():
            if key.startswith('offsetof(') or key.startswith('sizeof('):
                continue
            if (key in mingw_macros or key in mingw_enums) and key not in WINE_DIFFERS:
                out.append('static_assert((long long)(%s) == %dLL, "%s");' % (key, val, key))
                compared += 1
        for s, (fields, with_size) in structs.items():
            for fl in fields:
                out.append('static_assert(offsetof(%s, %s) == %d, "offsetof(%s, %s)");' % (
                    s, fl, values['offsetof(%s,%s)' % (s, fl)], s, fl))
                compared += 1
            if with_size:
                out.append('static_assert(sizeof(%s) == %d, "sizeof(%s)");' % (s, values['sizeof(%s)' % s], s))
                compared += 1
        if wrong:
            out.append('static_assert((long long)(D3DRS_ZENABLE) == 8LL, "self-test");')
        return '\n'.join(out) + '\n', compared

    src = os.path.join(work, 'mingw_check.cpp')
    text, compared = checks(False)
    open(src, 'w').write(text)
    r = run([mingw, '-std=gnu++17', '-fsyntax-only', '-w', src])
    if r.returncode != 0:
        print('d3d8_shim_values: FAIL: a value or layout differs from the SDK\'s:\n' + '\n'.join(l for l in r.stderr.splitlines() if 'static assertion failed' in l or 'error' in l))
        return 1
    bad_src = os.path.join(work, 'mingw_self_test.cpp')
    open(bad_src, 'w').write(checks(True)[0])
    if run([mingw, '-std=gnu++17', '-fsyntax-only', '-w', bad_src]).returncode == 0:
        print('d3d8_shim_values: FAIL: a deliberately wrong value compiled: the checks are not enforced')
        return 1
    # GUIDs, textually.
    def guids(text):
        out = {}
        for m in re.finditer(r'DEFINE_GUID\(\s*(IID_\w+)\s*,([^)]*)\)', text):
            out[m.group(1)] = [int(x.strip(), 0) for x in m.group(2).split(',')]
        return out
    ours = guids(open(os.path.join(include, 'd3d8.h')).read())
    theirs = guids(mingw_text)
    guid_bad = [k for k in ours if k in theirs and ours[k] != theirs[k]]
    if guid_bad or not ours:
        print('d3d8_shim_values: FAIL: interface GUIDs differ: ' + ' '.join(guid_bad))
        return 1
    shim_only = sorted(k for k in values if not k.startswith(('offsetof(', 'sizeof('))
                       and k not in mingw_macros and k not in mingw_enums)
    unexplained = [k for k in shim_only if k not in SHIM_ONLY]
    if unexplained:
        print('d3d8_shim_values: FAIL: defined by the shim, not by the SDK headers: ' + ' '.join(unexplained))
        return 1
    stale = sorted(SHIM_ONLY - set(shim_only))
    if stale:
        print('d3d8_shim_values: FAIL: SHIM_ONLY lists names MinGW does define (compare them): ' + ' '.join(stale))
        return 1
    shim_text = ''.join(open(os.path.join(include, h)).read() for h in HEADERS)
    missing = sorted(n for n in (mingw_enums | {m for m in mingw_macros if m.startswith(('D3D', 'DD'))})
                     if re.search(r'\b%s\b' % n, mingw_text) and not re.search(r'\b%s\b' % n, shim_text))
    missing_d3d = [n for n in missing if n.startswith('D3D')]
    print('d3d8_shim_values: SDK names the shim does not define: %d of D3D8 (e.g. %s), %d of DirectDraw (ddraw.h: '
          'the shim has the DDS flags only)' % (len(missing_d3d), ' '.join(missing_d3d[:10]), len(missing) - len(missing_d3d)))
    print('d3d8_shim_values: %d values, field offsets and sizes equal MinGW\'s; %d interface GUIDs equal; '
          '%d names the shim has beyond MinGW\'s (listed in SHIM_ONLY)' % (compared, len(ours), len(shim_only)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
