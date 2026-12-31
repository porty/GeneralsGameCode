#!/usr/bin/env python3
"""Judges the VC6 build's playback of the Windows recordings (batch 54):

    vc6_replays_check.py LOG_DIR [--wine] [--some]

LOG_DIR holds one log per recording, GAME-NAME.rep.log, with a line "crc check:
frame F computed C recorded R" per CRC the recording holds: from
vc6_windows_replays.ps1 (real Windows) or vc6_replays.sh (Wine). The 16
recordings of GeneralsReplays and the three Generals v4 map recordings
(--some: those that have a log).

On real Windows every check must compute the recorded CRC, and the checks of
the 16 must be the pinned ones (../retail_windows_replays_<game>_checks.txt).

--wine: Wine's own msvcrt.dll computes acos, asin and pow otherwise than
Windows' (another last bit of the float in 5%, 13% and up to 86% of the calls),
so the game leaves the 16 recordings there; the three v4 recordings hold. What
such a run still shows: everything up to the first call that differs, on a
machine without Windows. Each recording must compute the recorded CRC at every
check before the frame below and another one there. A Wine whose functions
become Windows' would fail here at the first replay: then WINE_LEAVES goes.
"""
import os
import re
import sys

# The first check at which the VC6 build under Wine (11.23) differs.
WINE_LEAVES = {
    '!Golden Replay #1.rep': 9724,
    '00-03-45_2v6_PC03_ss_HardAI_HardAI_HardAI_HardAI_HardAI_HardAI.rep': 3810,
    '00-31-22_2v2_Derky_DESKTOPJ_HardAI_HardAI.rep': 8310,
    '00-41-30_2v2_Nic_BOMD2MAS_HardAI_HardAI.rep': 3310,
    '05-01-50_2v2_amoor123_beshr_HardAI_HardAI.rep': 6210,
    '11-25-57_2v2_Kana_HardAI_Erbolat_Hulk.rep': 110,
    '12-11-35_2v2_babai_ILnur_HardAI_HardAI.rep': 4810,
    '15-07-24_2v2v2_Emkill_haker_HardAI_HardAI_HardAI_HardAI.rep': 4210,
    '18-13-02_3v3_Supremac_Loonen_JB_HardAI_HardAI_HardAI.rep': 4510,
    '366648.rep': 3611,
    '10-54-36_2v4_1_02_HardAI_HardAI_HardAI_HardAI.rep': 7510,
    '15-00-59_2v6_AKAKIY_umar_HardAI_HardAI_HardAI_HardAI_HardAI_HardAI.rep': 5310,
    '20-49-07_1v1v1v1v1v1v1_Scotsman_Viking_LoMMiKwA_DooM_Mr_jas_RDR.rep': 3630,
    '20_17_41_1v1v1v1v1v1_Scotsman_JoKeR_jas_DooM_Viking_mp3.rep': 6431,
    '20_51_02_2v2v2_mp3_jas_Scotsman_Viking_DooM_JoKeR.rep': 2830,
    'CW_050307_OoE_Silver_CvC_awesome.rep': 5610,
}


def pins(game):
    result, checks = {}, None
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'retail_windows_replays_%s_checks.txt' % game)
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if line.startswith('replay '):
            checks = result.setdefault(line[7:], {})
        elif line and not line.startswith('#'):
            frame, crc = line.split()[:2]
            checks[int(frame)] = crc.upper()
    return result


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    wine, some = '--wine' in sys.argv, '--some' in sys.argv
    if len(args) != 1:
        print(__doc__)
        return 2
    wanted = [(game, name, checks) for game in ('zh', 'generals') for name, checks in pins(game).items()]
    wanted += [('generals', 'generals_v4_%s.rep' % k, None) for k in ('shipped', 'water', 'head')]
    bad = judged = total = equal = 0
    for game, name, pinned in wanted:
        path = os.path.join(args[0], '%s-%s.log' % (game, name))
        if some and not os.path.exists(path):
            continue
        judged += 1
        text = open(path, errors='replace').read() if os.path.exists(path) else ''
        rows = [(int(f), c.upper(), r.upper()) for f, c, r in
                re.findall(r'^crc check: frame (\d+) computed ([0-9A-Fa-f]{8}) recorded ([0-9A-Fa-f]{8})', text, re.M)]
        frames = {f for f, _, _ in rows}
        wrong = sorted({f for f, c, r in rows if c != r})
        total += len(frames)
        equal += len(frames) - len(wrong)
        why = []
        if not rows:
            why.append('no checks in %s' % path)
        if pinned is not None:
            if frames != set(pinned):
                why.append('%d checks, not the %d pinned' % (len(frames), len(pinned)))
            elif any(r != pinned[f] for f, _, r in rows):
                why.append("the recording's CRCs are not the pinned ones")
        elif len(frames) < 10:
            why.append('only %d checks' % len(frames))
        first = wrong[0] if wrong else None
        expected = WINE_LEAVES[name] if wine and pinned is not None else None
        if first != expected:
            why.append("%s, not %s" % ('leaves the recording at the check of frame %d' % first if wrong else 'never leaves the recording',
                                       'at %d as known for Wine' % expected if expected else 'never'))
        print('%s %s %s: %d of %d checks equal the recording\'s%s' % ('FAIL' if why else 'ok  ', game, name, len(frames) - len(wrong), len(frames),
              '; ' + '; '.join(why) if why else ', the first other at frame %d' % first if wrong else ''))
        bad += bool(why)
    print('vc6_replays_check.py: %s: %d recording(s), %d of %d checks equal%s' % ('FAIL' if bad or not judged else 'PASS', judged, equal, total,
          ' (under Wine, where the 16 are known to part)' if wine else ''))
    return 1 if bad or not judged else 0


sys.exit(main())
