"""native_strict_aliasing_flags: every unit of a native tree is compiled with
-fno-strict-aliasing (cmake/compilers.cmake, batch 35b), the renderer's
dx8wrapper.cpp among them when the tree builds it.

    strict_aliasing_flags.py BUILD_DIR

The engine type-puns (a Vector3 stored through a reference into a D3DLIGHT8's
colour in DX8Wrapper::Set_Light_Environment, a Coord3D used as a Vector3 in
ScriptActions, Dict's data, the network's packets): GCC -O2 with type-based
aliasing drops such stores (batch 35: the light's colour arrived as zero).
The last of -fstrict-aliasing / -fno-strict-aliasing on a command line wins:
it must be the latter.
"""
import json
import os
import shlex
import sys

build = sys.argv[1]
units = json.load(open(os.path.join(build, 'compile_commands.json')))
bad = []
renderer = 0
for u in units:
    args = shlex.split(u['command']) if 'command' in u else u['arguments']
    flags = [a for a in args if a in ('-fstrict-aliasing', '-fno-strict-aliasing')]
    if not flags or flags[-1] != '-fno-strict-aliasing':
        bad.append(u['file'])
    if os.path.basename(u['file']) == 'dx8wrapper.cpp':
        renderer += 1
for f in bad[:20]:
    print('     without -fno-strict-aliasing: %s' % f)
ok = not bad and units
print('%s %d of %d units with -fno-strict-aliasing%s' % ('ok  ' if ok else 'FAIL', len(units) - len(bad), len(units),
      ', dx8wrapper.cpp among them (%d)' % renderer if renderer else ' (the renderer is not built in this tree)'))
sys.exit(0 if ok else 1)
