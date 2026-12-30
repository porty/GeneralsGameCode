#!/usr/bin/env python3
# review53b: which call sites pass a double (not a float) to WWMath's trig functions (the double overloads go to
# Lib/VC6Trig.h, whose results equal the x87's float only for widened floats). The double overloads get a
# [[deprecated]] in a scratch copy of the shadow tree; every unit of the engine is parsed (-fsyntax-only, no PCH).
#   sweep.py BUILD_TREE SCRATCH JOBS
import json, os, re, shlex, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
tree, scratch, jobs = os.path.realpath(sys.argv[1]), os.path.realpath(sys.argv[2]), int(sys.argv[3])
shadow = os.path.join(tree, 'native_shadow')
copy = os.path.join(scratch, 'native_shadow')
if not os.path.isdir(copy):
    shutil.copytree(shadow, copy, symlinks=False)
    p = os.path.join(copy, 'core/WWMath/wwmath.h')
    text = open(p).read()
    text, n = re.subn(r'(static WWINLINE double (Acos|Asin|Atan|Atan2|Cos|Sin|Tan)\(double)', r'[[deprecated("rvw-double-trig")]] \1', text)
    print('marked', n, 'declarations')
    open(p, 'w').write(text)
    # VC6Trig's own entry points, for calls that do not go through WWMath: seen through a wrapper header.
want = ('/GeneralsMD/Code/GameEngine/', '/Generals/Code/GameEngine/', '/WWVegas/WWMath/', '/WWVegas/WW3D2/', '/GameEngineDevice/', '/WWVegas/WWLib/', '/Source/Lib/')
units = []
for e in json.load(open(os.path.join(tree, 'compile_commands.json'))):
    out = e.get('output', '')
    if not any(w in out for w in want) or '/Tools/' in out:
        continue
    args = shlex.split(e['command'])
    new, skip = [], False
    for i, a in enumerate(args):
        if skip: skip = False; continue
        if a == '-o': skip = True; continue
        if a == '-c': continue
        if a == '-include' and args[i + 1].endswith('cmake_pch.hxx'):
            src = args[i + 1]
            dst = os.path.join(scratch, 'pch', src.replace('/', '_'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if not os.path.exists(dst): shutil.copy(src, dst)
            new += ['-include', dst]; skip = True; continue
        if a == '-Winvalid-pch': continue
        new.append(a.replace(shadow, copy))
    new += ['-fsyntax-only', '-Wdeprecated-declarations', '-fdiagnostics-color=never']
    units.append((e['directory'], new, e['file']))
print(len(units), 'units')
def run(u):
    d, args, f = u
    r = subprocess.run(args, cwd=d, capture_output=True, text=True)
    return f, r.returncode, r.stderr
hits, failed = [], []
with ThreadPoolExecutor(jobs) as pool:
    for f, rc, err in pool.map(run, units):
        lines = err.splitlines()
        for i, l in enumerate(lines):
            if 'rvw-double-trig' in l:
                hits.append(l + ' || ' + (lines[i + 1].strip() if i + 1 < len(lines) else ''))
        if rc != 0 and not any('rvw-double-trig' in l for l in lines):
            failed.append((f, lines[:3]))
        elif rc != 0:
            errs = [l for l in lines if ' error' in l]
            if errs: failed.append((f, errs[:3]))
open(os.path.join(scratch, 'hits.txt'), 'w').write('\n'.join(sorted(set(hits))) + '\n')
open(os.path.join(scratch, 'failed.txt'), 'w').write('\n'.join('%s %s' % x for x in failed) + '\n')
print(len(set(hits)), 'distinct call sites;', len(failed), 'units failed to parse')
