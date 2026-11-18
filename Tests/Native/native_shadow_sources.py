"""native_shadow_sources: the native shadows of engine text are made against
the engine files they were written for, and nothing compiles the originals
(Core/Libraries/Source/NativeShadow/NativeShadow.cmake; docs/renderer-backend-
design.md, section 9, "Native shadows").

    native_shadow_sources.py BUILD_DIR RECORD

1. Every patched original's SHA-256 is the one RECORD holds (Tests/Native/
   Data/native_shadow.txt), and RECORD lists exactly the patched originals:
   an upstream change to a patched file fails here until someone has looked
   at the patch again (and recorded the new hash). The copied files of a
   closure are regenerated from their originals at every configure.
2. No object the build has made depends on an original that has a shadow
   (Ninja's dependency log, `ninja -t deps`): a unit that reached
   WWLib/mempool.h instead of its shadow would compile the 64-bit bug back
   in, and mix two definitions of ObjectPoolClass in one program. At least
   one object must depend on a shadow (else nothing was checked).

Exit 0 when both hold, 1 otherwise, 77 when BUILD_DIR is not a Ninja tree.
"""
import hashlib
import os
import subprocess
import sys

build, record = sys.argv[1], sys.argv[2]
root = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
failures = 0


def check(ok, what):
    global failures
    print('%s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        failures += 1


shadows = []
with open(os.path.join(build, 'native_shadow', 'shadows.txt')) as f:
    for line in f:
        if line.strip():
            original, shadow, kind = line.rstrip('\n').split('|')
            shadows.append((os.path.realpath(original), os.path.realpath(shadow), kind))
recorded = {}
with open(record) as f:
    for line in f:
        line = line.strip()
        if line and not line.startswith('#'):
            digest, path = line.split(None, 1)
            recorded[os.path.realpath(os.path.join(root, path))] = digest
patched = {o for o, _, k in shadows if k == 'patched'}
check(set(recorded) == patched, 'the record lists exactly the patched originals (%d)' % len(patched))
for original in sorted(patched):
    with open(original, 'rb') as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    rel = os.path.relpath(original, root)
    check(recorded.get(original) == digest,
          '%s is the file its patch was made against%s' % (rel, '' if recorded.get(original) == digest
                                                           else ' (sha256 %s): look at the patch, then record it' % digest))

if not os.path.exists(os.path.join(build, 'build.ninja')):
    print('SKIP not a Ninja tree: no dependency log to check')
    sys.exit(77 if failures == 0 else 1)
deps = subprocess.run(['ninja', '-C', build, '-t', 'deps'], capture_output=True, text=True)
check(deps.returncode == 0, 'ninja -t deps')
originals = {o for o, _, _ in shadows}
shadow_files = {s for _, s, _ in shadows}
using_shadow = 0
offenders = {}
target = None
for line in deps.stdout.splitlines():
    if line and not line.startswith(' '):
        target = line.split(':')[0]
        continue
    path = line.strip()
    if not path:
        continue
    full = os.path.realpath(path if os.path.isabs(path) else os.path.join(build, path))
    if full in originals:
        offenders.setdefault(target, set()).add(os.path.relpath(full, root))
    elif full in shadow_files:
        using_shadow += 1
for obj in sorted(offenders)[:20]:
    print('     %s: %s' % (obj, ', '.join(sorted(offenders[obj]))))
check(not offenders, 'no object depends on an original that has a shadow (%d do)' % len(offenders))
check(using_shadow > 0, 'objects depend on the shadows (%d dependencies)' % using_shadow)
print('%s (%d failure(s))' % ('PASS' if failures == 0 else 'FAIL', failures))
sys.exit(0 if failures == 0 else 1)
