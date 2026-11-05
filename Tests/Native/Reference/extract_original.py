"""Extract original EA definitions for the Windows reference captures.

Usage: extract_original.py OUT.inc [COMMIT]
Writes the named member functions, verbatim, from COMMIT (default: the initial
EA source drop) so the capture compiles the original code without PreRTS.h.
"""
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
COMMIT = sys.argv[2] if len(sys.argv) > 2 else '3d0ee53a0'
ZH = 'GeneralsMD/Code/GameEngine/Source/Common/'
FUNCTIONS = [
    (ZH + 'System/XferCRC.cpp', ['XferCRC::addCRC', 'XferCRC::xferImplementation', 'XferCRC::getCRC']),
    (ZH + 'System/Xfer.cpp', ['Xfer::xferVersion', 'Xfer::xferInt', 'Xfer::xferInt64', 'Xfer::xferUnsignedInt',
                              'Xfer::xferUnsignedShort', 'Xfer::xferReal', 'Xfer::xferAsciiString',
                              'Xfer::xferUser', 'Xfer::xferUpgradeMask']),
    (ZH + 'INI/INI.cpp', ['INI::readLine']),
]


def extract(source, name):
    match = re.search(r'^[A-Za-z][^\n;]*\b' + re.escape(name) + r'\s*\(', source, re.M)
    if match is None:
        raise SystemExit('missing ' + name)
    brace = source.index('{', match.end())
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end]


out = ['// Extracted from %s by extract_original.py; do not edit.' % COMMIT]
for path, names in FUNCTIONS:
    source = subprocess.check_output(['git', '-C', str(ROOT), 'show', COMMIT + ':' + path], text=True)
    for name in names:
        out.append('// %s: %s' % (path, name))
        out.append(extract(source, name))
pathlib.Path(sys.argv[1]).write_text('\n'.join(out) + '\n')
