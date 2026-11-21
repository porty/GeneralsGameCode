"""gdi_reference_compare.py: the D3D8 shim's GDI text metrics against a
reference captured by tools/gdi_text_reference.cpp (batch 39b).

    gdi_reference_compare.py REFERENCE SHIM_OUTPUT [--faces A,B] [--expect-diff N]

REFERENCE: the Windows capture (Tests/Native/Reference/gdi_text_windows.txt)
or, for the comparer's own test, a copy of the shim's output; SHIM_OUTPUT:
gdi_text_reference built natively over the shim, run. Every "tm", "adv" and
"text" line of the reference (of the faces named, default all) must be in
the shim's output with the same numbers, and without --faces every one of
them compared (as many as the file has). 77 when REFERENCE does not exist.
With --expect-diff N the run passes when exactly N lines differ (the
comparer's self-test on a perturbed copy).
"""
import os
import re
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


# "KIND KEY VALUES": KEY is "FACE|POINTS|BOLD|GENERALS" (gdi_text_reference.cpp's
# "%s|%d|%d|%d"), FACE may hold spaces ("Times New Roman"), never '|'; a
# "text" line's first value is the string's hex. Split on whitespace, a key
# of a spaced face came apart: "Times", "New", "Roman|12|0|0" (batch 39c, the
# review of 39b: only 3228 of 5040 lines were compared, every line of the
# three spaced faces collapsed into its first).
LINE = re.compile(r'^(tm|adv|text) (.+?\|-?[0-9]+\|[0-9]+\|[0-9]+)((?: \S+)*)\s*$')


def load(path):
    """The comparable lines of PATH by key, and their count; a line of a
    comparable kind that does not parse, or a key seen twice, is an error."""
    lines = {}
    count = 0
    errors = []
    with open(path, encoding='utf-8', errors='replace') as f:
        for number, line in enumerate(f, 1):
            kind = line.split(' ', 1)[0]
            if kind not in ('tm', 'adv', 'text'):
                continue
            count += 1
            m = LINE.match(line)
            if not m:
                errors.append('%s:%d: not KIND FACE|POINTS|BOLD|GENERALS VALUES: %r' % (path, number, line.rstrip()))
                continue
            key = m.group(2)
            face = key.rsplit('|', 3)[0]
            values = m.group(3).split()
            k = ('text', key, values[0]) if kind == 'text' and values else (kind, key)
            if kind == 'text':
                values = values[1:]
            if k in lines:
                errors.append('%s:%d: %s seen twice' % (path, number, ' '.join(k)))
            lines[k] = (face, values)
    return lines, count, errors


want, want_count, want_errors = load(reference)
got, got_count, got_errors = load(shim)
for e in (want_errors + got_errors)[:20]:
    print('gdi_reference_compare.py: ' + e)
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
print('gdi_reference_compare.py: %d line(s) compared of the reference\'s %d, %d differ' % (compared, want_count, len(differ)))
if compared == 0:
    print('gdi_reference_compare.py: FAIL nothing compared')
    sys.exit(1)
if want_errors or got_errors:
    print('gdi_reference_compare.py: FAIL %d line(s) not understood' % len(want_errors + got_errors))
    sys.exit(1)
if not faces and compared != want_count:
    print('gdi_reference_compare.py: FAIL %d line(s) compared, the reference has %d' % (compared, want_count))
    sys.exit(1)
if expect is not None:
    ok = len(differ) == expect
    print('gdi_reference_compare.py: %s %d difference(s), %d expected' % ('ok  ' if ok else 'FAIL', len(differ), expect))
    sys.exit(0 if ok else 1)
if differ:
    print('gdi_reference_compare.py: FAIL the shim differs from the reference')
    sys.exit(1)
print('gdi_reference_compare.py: PASS')
