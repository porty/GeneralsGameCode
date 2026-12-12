#!/usr/bin/env python3
"""Writes the check pins of a game's Windows replays (Tests/Native/
retail_windows_replays_<game>_checks.txt, judged by retail_check_pins.sh) from
the logs of the two builds, each replay played to its end with
RTS_REPLAY_CRC_LOG=1 ("crc check: frame F computed C recorded R"):

    replay_check_pins.py NATIVE_DIR VC6_DIR REPLAY_DIR < header > pins

REPLAY_DIR holds the .rep files. NATIVE_DIR and VC6_DIR hold one log per
replay, NAME.rep.log or GAME-HASH.log with a GAME-HASH.name file holding the
replay's name. NATIVE: native_headless_engine --continue-after-mismatch. VC6:
a VC6 build (preset vc6, -DRTS_DEBUG_CRC_WORD_DUMP=ON) whose Recorder.cpp does
not pause at a mismatch, run headless under Wine (docs/headless-milestone.md,
batch 47b). The header (the comment lines) is read from standard input. A
summary per replay goes to standard error.
"""
import glob
import os
import sys


def logs(d):
    res = {}
    for log in glob.glob(os.path.join(glob.escape(d), '*.log')):
        base = log[:-4]
        name = open(base + '.name').read().strip() if os.path.exists(base + '.name') else os.path.basename(base)
        checks = {}
        for line in open(log, errors='replace'):
            if line.startswith('crc check: frame '):
                w = line.split()
                checks.setdefault(int(w[3]), (w[5].upper(), w[7].upper()))
        if checks:
            res[name] = checks
    return res


native, vc6 = logs(sys.argv[1]), logs(sys.argv[2])
sys.stdout.write(''.join(line for line in sys.stdin if line.startswith('#')))
bad = 0
for name in sorted(os.path.basename(r) for r in glob.glob(os.path.join(glob.escape(sys.argv[3]), '*.rep'))):
    if name not in native or name not in vc6 or sorted(native[name]) != sorted(vc6[name]):
        print('%s: %s' % (name, 'no native log' if name not in native else 'no VC6 log' if name not in vc6 else 'the two builds check other frames'), file=sys.stderr)
        bad = 1
        continue
    n, v = native[name], vc6[name]
    assert all(n[f][1] == v[f][1] for f in n), name  # the same recording
    print('replay ' + name)
    same = 0
    for f in sorted(n):
        if n[f][0] == v[f][0]:
            same += 1
            print(f, n[f][0], 'vc6')
        else:
            print(f, n[f][0], 'native', v[f][0])
    leave = next((f for f in sorted(v) if v[f][0] != v[f][1]), None)
    differ = next((f for f in sorted(n) if n[f][0] != v[f][0]), None)
    print('%-70s %4d checks, %4d the VC6 build\'s; the VC6 build leaves the recording at %s, native first differs from it at %s'
          % (name, len(n), same, leave, differ), file=sys.stderr)
sys.exit(bad)
