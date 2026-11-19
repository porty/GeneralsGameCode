"""gdi_reference_compare.py: the D3D8 shim's GDI text metrics against a
reference captured by tools/gdi_text_reference.cpp (batch 39b).

    gdi_reference_compare.py REFERENCE SHIM_OUTPUT [--faces A,B] [--expect-diff N]

REFERENCE: the Windows capture (Tests/Native/Reference/gdi_text_windows.txt)
or, for the comparer's own test, a copy of the shim's output; SHIM_OUTPUT:
gdi_text_reference built natively over the shim, run. Every "tm", "adv" and
"text" line of the reference (of the faces named, default all) must be in
the shim's output with the same numbers. 77 when REFERENCE does not exist.
With --expect-diff N the run passes when exactly N lines differ (the
comparer's self-test on a perturbed copy).
"""
import os
import sys

args = sys.argv[1:]
faces = None
expect = None
while len(args) > 2:
    if args[-2] == '--faces':
        faces = set(args[-1].split(','))
        args = args[:-2]
    elif args[-2] == '--expect-diff':
        expect = int(args[-1])
        args = args[:-2]
    else:
        break
if len(args) != 2:
    print('usage: gdi_reference_compare.py REFERENCE SHIM_OUTPUT [--faces A,B] [--expect-diff N]')
    sys.exit(2)
reference, shim = args
if not os.path.exists(reference):
    print('gdi_reference_compare.py: no reference %s (capture it on Windows: tools/gdi_text_reference.cpp); skipped' % reference)
    sys.exit(77)


def load(path):
    lines = {}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            parts = line.split()
            if len(parts) < 3 or parts[0] not in ('tm', 'adv', 'text'):
                continue
            key = parts[1]
            face = key.split('|')[0]
            if parts[0] == 'text':
                lines[('text', key, parts[2])] = (face, parts[3:])
            else:
                lines[(parts[0], key)] = (face, parts[2:])
    return lines


want = load(reference)
got = load(shim)
differ = []
compared = 0
for k, (face, values) in sorted(want.items()):
    if faces and face not in faces:
        continue
    compared += 1
    other = got.get(k)
    if other is None or other[1] != values:
        differ.append('%s: reference %s, shim %s' % (' '.join(k), ' '.join(values), ' '.join(other[1]) if other else '(missing)'))
for d in differ[:40]:
    print('gdi_reference_compare.py: differs: ' + d)
print('gdi_reference_compare.py: %d line(s) compared, %d differ' % (compared, len(differ)))
if compared == 0:
    print('gdi_reference_compare.py: FAIL nothing compared')
    sys.exit(1)
if expect is not None:
    ok = len(differ) == expect
    print('gdi_reference_compare.py: %s %d difference(s), %d expected' % ('ok  ' if ok else 'FAIL', len(differ), expect))
    sys.exit(0 if ok else 1)
if differ:
    print('gdi_reference_compare.py: FAIL the shim differs from the reference')
    sys.exit(1)
print('gdi_reference_compare.py: PASS')
