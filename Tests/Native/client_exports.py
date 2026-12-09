"""client_exports.py: the native client's exported symbols clash with no
library's (batch 39b; the review of batch 39: ENABLE_EXPORTS exported all
68,101 global symbols of the client, GameSpy's MD5Init / MD5Update /
MD5Final among them, which preempt libmd's and libbsd's for any library
loaded into the process).

    client_exports.py CLIENT

Checks, with nm, readelf and ldd (NM and READELF name the first two: the test
sets the toolchain's, for a cross build's client; batch 45; without an ldd
for the client's architecture, its program interpreter's --list):
1. Every symbol the client exports (its dynamic symbol table, defined) is a
   C++ name ("_Z...") or glibc's _IO_stdin_used (client_exports.map).
2. The engine's functions the fatal-signal report names are exported
   (GameMain, GameEngine::execute).
3. No exported symbol is defined strongly (T, D, B, R) by a shared library
   the client loads (its ldd closure) or by libmd, libbsd, libz, the GL
   vendor libraries and SDL's / OpenAL Soft's, where present: weak and
   unique definitions (template instantiations, inline functions: one
   definition by the language's rule) are not clashes.
"""
import glob
import os
import re
import subprocess
import sys

if len(sys.argv) != 2:
    print('usage: client_exports.py CLIENT')
    sys.exit(2)
client = sys.argv[1]
NM = os.environ.get('NM') or 'nm'
READELF = os.environ.get('READELF') or 'readelf'


def dynamic_symbols(path):
    out = subprocess.run([NM, '-D', '--defined-only', path], capture_output=True, text=True)
    symbols = {}
    for line in out.stdout.splitlines():
        parts = line.split()
        if len(parts) == 3:
            symbols[parts[2].split('@')[0]] = parts[1]
    return symbols


fail = False
def check(ok, what):
    global fail
    print('client_exports.py: %s %s' % ('ok  ' if ok else 'FAIL', what))
    fail = fail or not ok


exported = dynamic_symbols(client)
# Not the executable's own: data of a library it uses directly (stdout,
# environ, a sanitizer's options), copied into it at load (COPY relocations:
# the library binds to the copy, one object), and the global allocation
# functions the engine replaces (GameMemory.cpp's operator new / delete: a
# replacement the language provides for, meant for the whole program).
copies = set()
relocations = subprocess.run([READELF, '-rW', client], capture_output=True, text=True)
for line in relocations.stdout.splitlines():
    parts = line.split()
    if len(parts) >= 5 and parts[2].endswith('_COPY'):
        copies.add(parts[4].split('@')[0])
# (Aliases at a copy's address are the copy: environ of __environ.)
addresses = {}
for line in subprocess.run([NM, '-D', '--defined-only', client], capture_output=True, text=True).stdout.splitlines():
    parts = line.split()
    if len(parts) == 3:
        addresses.setdefault(parts[0], set()).add(parts[2].split('@')[0])
for names in addresses.values():
    if names & copies:
        copies |= names
replaced = {s for s in exported if re.match(r'^_Z(nw|na|dl|da)[mPj]', s)}
print('client_exports.py: %d exported, %d copied data symbols (%s), %d replaced allocation functions'
      % (len(exported), len(copies), ', '.join(sorted(copies)), len(replaced)))
for name in copies | replaced:
    exported.pop(name, None)
check(len(exported) > 0, 'the client exports symbols (%d)' % len(exported))
c_names = sorted(s for s in exported if not s.startswith('_Z') and s != '_IO_stdin_used')
check(not c_names, 'every exported symbol is a C++ name (%d other: %s)' % (len(c_names), ', '.join(c_names[:12])))
for name in ('MD5Init', 'MD5Update', 'MD5Final'):
    check(name not in exported, '%s is not exported' % name)
for name, mangled in (('GameMain', '_Z8GameMainv'), ('GameEngine::execute', '_ZN10GameEngine7executeEv')):
    check(mangled in exported, '%s (%s) is exported for the backtrace' % (name, mangled))

libraries = set()
ldd = subprocess.run(['ldd', client], capture_output=True, text=True)
if ldd.returncode != 0 or '=>' not in ldd.stdout:
    # The host's ldd knows only its own architecture's loaders (a cross build's
    # client run by binfmt emulation: "not a dynamic executable"); the
    # client's own program interpreter lists the same closure.
    interp = re.search(r'program interpreter: (/\S+)\]', subprocess.run([READELF, '-lW', client], capture_output=True, text=True).stdout)
    if interp:
        ldd = subprocess.run([interp.group(1), '--list', client], capture_output=True, text=True)
library_dirs = ['/usr/lib', '/usr/lib64', '/usr/lib/x86_64-linux-gnu', '/lib/x86_64-linux-gnu']
for line in ldd.stdout.splitlines():
    m = re.search(r'=>\s*(/\S+)', line) or re.match(r'\s*(/\S+)', line)
    if m and os.path.exists(m.group(1)):
        libraries.add(os.path.realpath(m.group(1)))
        if os.path.dirname(m.group(1)) not in library_dirs:
            library_dirs.append(os.path.dirname(m.group(1)))  # the client's architecture's (aarch64-linux-gnu)
check(len(libraries) > 0, 'the client\'s shared libraries are listed (%d)' % len(libraries))
for pattern in ('libmd.so*', 'libbsd.so*', 'libz.so*', 'libGLX_mesa.so*', 'libEGL_mesa.so*', 'libgallium*.so*', 'libSDL3.so*',
                'libopenal.so*', 'libLLVM*.so*', 'libGLdispatch.so*'):
    for d in library_dirs:
        for path in glob.glob(os.path.join(d, pattern)):
            libraries.add(os.path.realpath(path))
strong = set('TDBRtdbr')
clashes = []
for lib in sorted(libraries):
    for name, kind in dynamic_symbols(lib).items():
        if kind in 'TDBR' and name in exported and exported[name] in 'TDBR':
            clashes.append('%s (%s)' % (name, os.path.basename(lib)))
check(not clashes, 'no exported symbol is defined strongly by %d libraries the client loads or may load (%d clash(es): %s)'
      % (len(libraries), len(clashes), ', '.join(clashes[:12])))
if fail:
    sys.exit(1)
print('client_exports.py: PASS')
