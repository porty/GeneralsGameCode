#!/usr/bin/env python3
"""Writes the check pins of a game's Windows replays (Tests/Native/
retail_windows_replays_<game>_checks.txt, judged by retail_check_pins.sh) from
the logs of the VC6 build on real Windows (vc6_windows_replays.ps1), each
replay played to its end with RTS_REPLAY_CRC_LOG=1 ("crc check: frame F
computed C recorded R"):

    replay_check_pins.py LOG_DIR zh|generals REPLAY_DIR < header > pins

REPLAY_DIR holds the .rep files, LOG_DIR a log per replay, GAME-NAME.rep.log.
The header (the comment lines) is read from standard input. Fails, and says
where, if a computed CRC is not the recorded one: the recording's own CRCs are
what the native builds are held to, so there is nothing to pin then.
"""
import glob
import os
import re
import sys

log_dir, game, replay_dir = sys.argv[1:4]
sys.stdout.write(''.join(line for line in sys.stdin if line.startswith('#')))
bad = total = 0
for name in sorted(os.path.basename(r) for r in glob.glob(os.path.join(glob.escape(replay_dir), '*.rep'))):
    try:
        text = open(os.path.join(log_dir, '%s-%s.log' % (game, name)), errors='replace').read()
    except OSError as e:
        print('%s: no log (%s)' % (name, e), file=sys.stderr)
        bad = 1
        continue
    checks = {}
    for f, c, r in re.findall(r'^crc check: frame (\d+) computed ([0-9A-F]{8}) recorded ([0-9A-F]{8})', text, re.M):
        if c != r or checks.setdefault(int(f), c) != c:
            print('%s: frame %s: computed %s, recorded %s' % (name, f, c, r), file=sys.stderr)
            bad = 1
    if not checks:
        print('%s: no checks in the log' % name, file=sys.stderr)
        bad = 1
    total += len(checks)
    print('replay ' + name)
    for f in sorted(checks):
        print(f, checks[f])
    print('%s: %d checks, the last at frame %d' % (name, len(checks), max(checks, default=0)), file=sys.stderr)
print('%d checks' % total, file=sys.stderr)
sys.exit(bad)
