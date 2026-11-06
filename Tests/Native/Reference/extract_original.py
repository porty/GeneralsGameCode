"""Extract original EA definitions for the Windows reference captures.

Usage: extract_original.py {xfer|random|quoted} OUT.inc [COMMIT]
Writes the named definitions, verbatim, from COMMIT (default: the initial EA
source drop; 'worktree': the checked-out files) so a capture compiles the original code without PreRTS.h. A name
ending in '(' or containing one is matched as written (to pick an overload); a
name starting with 'static ' is a namespace-scope variable, copied through ';';
one starting with '#define ' is a macro, copied to the end of its line.
"""
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
GROUP = sys.argv[1]
COMMIT = sys.argv[3] if len(sys.argv) > 3 else '3d0ee53a0'
ZH = 'GeneralsMD/Code/GameEngine/Source/Common/'
GROUPS = {
    'xfer': [
        (ZH + 'System/XferCRC.cpp', ['XferCRC::addCRC', 'XferCRC::xferImplementation', 'XferCRC::getCRC']),
        (ZH + 'System/Xfer.cpp', ['Xfer::xferVersion', 'Xfer::xferInt', 'Xfer::xferInt64', 'Xfer::xferUnsignedInt',
                                  'Xfer::xferUnsignedShort', 'Xfer::xferReal', 'Xfer::xferAsciiString',
                                  'Xfer::xferUser', 'Xfer::xferUpgradeMask']),
        (ZH + 'INI/INI.cpp', ['INI::readLine']),
    ],
    'random': [
        (ZH + 'crc.cpp', ['CRC::addCRC', 'CRC::computeCRC', 'CRC::get']),
        (ZH + 'RandomValue.cpp', ['static const Real theMultFactor', 'static UnsignedInt theGameClientSeed',
                                  'static UnsignedInt theGameAudioSeed', 'static UnsignedInt theGameLogicBaseSeed',
                                  'static UnsignedInt theGameLogicSeed',
                                  '#define ADC', 'randomValue', 'seedRandom', 'GetGameLogicRandomSeed', 'GetGameLogicRandomSeedCRC',
                                  'InitRandom( UnsignedInt seed )',
                                  'GetGameLogicRandomValue', 'GetGameClientRandomValue', 'GetGameAudioRandomValue',
                                  'GetGameLogicRandomValueReal', 'GetGameClientRandomValueReal',
                                  'GetGameAudioRandomValueReal']),
    ],
    # The current Windows code (upstream made its byte reads unsigned after the
    # initial drop): reference.sh passes the commit before the native rewrite.
    'quoted': [
        (ZH + 'System/QuotedPrintable.cpp', ['#define MAGIC_CHAR', 'intToHexDigit', 'hexDigitToInt',
                                             'UnicodeStringToQuotedPrintable', 'AsciiStringToQuotedPrintable',
                                             'QuotedPrintableToUnicodeString', 'QuotedPrintableToAsciiString']),
    ],
}


def extract(source, name):
    if name.startswith('#define '):
        start = source.index(name)
        return source[start:source.index('\n', start)]
    if name.startswith('static '):
        start = source.index(name)
        return source[start:source.index(';', start) + 1]
    pattern = re.escape(name) if '(' in name else r'\b' + re.escape(name) + r'\s*\('
    match = re.search(r'^[A-Za-z][^\n;]*' + pattern, source, re.M)
    if match is None:
        raise SystemExit('missing ' + name)
    brace = source.index('{', match.end())
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end]


out = ['// Extracted from %s by extract_original.py; do not edit.' % COMMIT]
for path, names in GROUPS[GROUP]:
    if COMMIT == 'worktree':
        source = (ROOT / path).read_text()
    else:
        source = subprocess.check_output(['git', '-C', str(ROOT), 'show', COMMIT + ':' + path], text=True)
    for name in names:
        out.append('// %s: %s' % (path, name))
        out.append(extract(source, name))
pathlib.Path(sys.argv[2]).write_text('\n'.join(out) + '\n')
