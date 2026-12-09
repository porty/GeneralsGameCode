#!/usr/bin/env python3
"""The D3D8 shim beside the port's own Win32 / D3DX stand-ins (docs/renderer-
backend-design.md, section 9, "Risks"): Utility/dynlib_compat.h defines
LoadLibrary / GetProcAddress / FreeLibrary inline for the engine's tool DLL
probes, Utility/d3dx8math_compat.h D3DXMATRIX / D3DXVECTOR4 and their two
functions for BezierSegment.h; the shim defines the same names (out of line in
its library, and as the SDK's classes). Checked:

1. a unit including both of a pair does not compile (a clash is a compile
   error, never a silent mix of two definitions);
2. objects built from each side define no symbol in common, so linking the
   engine's units with the shim's library cannot merge two definitions of one
   name (an ODR violation the linker would not report: a strong definition
   silently replaces the inline ones).

    d3d8_shim_clash.py CXX SHIM_INCLUDE UTILITY_INCLUDE SHIM_WIN32_CPP OUTDIR

NM names the nm to use (default nm; the test sets the toolchain's, CMAKE_NM,
for a cross build's objects; batch 45).
"""

import os
import subprocess
import sys


def main():
    if len(sys.argv) != 6:
        print(__doc__)
        return 2
    cxx, shim, utility, win32cpp, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    flags = [cxx, '-std=c++20', '-D_UNIX', '-O0', '-I' + shim, '-I' + utility]
    failures = 0

    def check(ok, what):
        nonlocal failures
        print('%s %s' % ('ok  ' if ok else 'FAIL', what))
        if not ok:
            failures += 1

    def compile_(name, text, extra=()):
        src = os.path.join(out, name + '.cpp')
        obj = os.path.join(out, name + '.o')
        with open(src, 'w') as f:
            f.write(text)
        r = subprocess.run(flags + list(extra) + ['-c', src, '-o', obj], capture_output=True, text=True)
        return r.returncode == 0, obj, r.stderr

    def defined(obj):
        r = subprocess.run([os.environ.get('NM') or 'nm', '--defined-only', '--extern-only', '-P', obj], capture_output=True, text=True, check=True)
        return {line.split()[0] for line in r.stdout.splitlines() if line.split() and line.split()[1] in 'TtWwVvBbDdRr'}

    for first, second in (('<windows.h>', '"Utility/dynlib_compat.h"'), ('"Utility/dynlib_compat.h"', '<windows.h>')):
        ok, _, _ = compile_('both_dynlib', '#include %s\n#include %s\nvoid *f(void *m) { return (void *)GetProcAddress(m, "x"); }\n'
                            % (first, second))
        check(not ok, 'a unit including %s then %s does not compile' % (first, second))
    for first, second in (('<d3dx8math.h>', '"Utility/d3dx8math_compat.h"'), ('"Utility/d3dx8math_compat.h"', '<d3dx8math.h>')):
        ok, _, _ = compile_('both_math', '#include %s\n#include %s\nD3DXMATRIX m;\n' % (first, second))
        check(not ok, 'a unit including %s then %s does not compile' % (first, second))

    ok1, dyn, e1 = compile_('dynlib_side', '#include "Utility/dynlib_compat.h"\n'
                            'void *probe(void *m) { void *p = (void *)GetProcAddress(m, "x"); FreeLibrary(m); '
                            'return p ? p : LoadLibrary("y"); }\n')
    src = os.path.join(out, 'shim_win32.o')
    r = subprocess.run(flags + ['-c', win32cpp, '-o', src], capture_output=True, text=True)
    check(ok1 and r.returncode == 0, 'the engine side (dynlib_compat.h) and the shim\'s Win32.cpp compile' + (e1 + r.stderr if not ok1 or r.returncode else ''))
    if ok1 and r.returncode == 0:
        common = defined(dyn) & defined(src)
        check(not common, 'they define no symbol in common%s' % (': ' + ', '.join(sorted(common)) if common else ''))
    body = ('float g_%s(D3DXVECTOR4 *a, D3DXMATRIX *m) { D3DXVECTOR4 o; D3DXVec4Transform(&o, a, m); return D3DXVec4Dot(&o, a); }\n'
            'D3DXMATRIX make_%s() { D3DXMATRIX m; return m; }\n')
    ok1, cmp_, e1 = compile_('math_compat_side', '#include "Utility/d3dx8math_compat.h"\n' + body % ('compat', 'compat'))
    ok2, shm, e2 = compile_('math_shim_side', '#include <d3dx8math.h>\n' + body % ('shim', 'shim'))
    check(ok1 and ok2, 'the same code compiles against each math header' + ('' if ok1 and ok2 else e1 + e2))
    if ok1 and ok2:
        common = defined(cmp_) & defined(shm)
        check(not common, 'the two objects define no symbol in common%s' % (': ' + ', '.join(sorted(common)) if common else ''))
    print('d3d8_shim_clash: %s (%d failure(s))' % ('FAIL' if failures else 'ok', failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
