# windows_epp_hash.py COMPILE_COMMANDS OUT.tsv [JOBS]: the Windows text check
# (docs/handoff.md, "Build and test"): runs each unit of a MinGW i686 tree's
# compile_commands.json with -E -P instead of -c and writes one line per unit,
# "<object>\t<sha256 of the output>\t<bytes>" ("FAIL" when it does not
# preprocess), sorted. Run it on a debug and a release tree at the base commit
# and at the new one (the same tree, its compile_commands.json unchanged) and
# diff the two files: only the WinMain units may differ, by __TIME__.
# 23 units of a debug tree need generated files first (the browser IDL
# headers and resources/gitinfo.cpp):
#   cmake --build TREE --target check_git core_browserdispatchwin core_browserenginewin
# gitinfo.cpp holds the commit, so generate it once and compare both commits
# with that one file.
import concurrent.futures as cf
import hashlib
import json
import shlex
import subprocess
import sys

cc, out = sys.argv[1], sys.argv[2]
jobs = int(sys.argv[3]) if len(sys.argv) > 3 else 16
units = json.load(open(cc))


def run(u):
    a = shlex.split(u['command'])
    b = []
    i = 0
    while i < len(a):
        if a[i] == '-o':
            i += 2
            continue
        if a[i] == '-c':
            i += 1
            continue
        b.append(a[i])
        i += 1
    p = subprocess.run(b[:-1] + ['-E', '-P', b[-1]], cwd=u['directory'], capture_output=True)
    h = hashlib.sha256(p.stdout).hexdigest() if p.returncode == 0 else 'FAIL'
    return u.get('output', u['file']), h, len(p.stdout)


with cf.ThreadPoolExecutor(jobs) as ex:
    res = list(ex.map(run, units))
with open(out, 'w') as f:
    for o, h, n in sorted(res):
        f.write(f'{o}\t{h}\t{n}\n')
print(out, len(res), 'units,', sum(1 for r in res if r[1] == 'FAIL'), 'failed to preprocess')
