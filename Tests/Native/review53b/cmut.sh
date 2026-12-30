#!/bin/sh
# review53b: one source mutant. cmut.sh NAME FILE OLD NEW TARGET... -- COMMAND...
# Edits FILE in place, builds the targets (-j8), runs COMMAND (from the build tree), restores FILE with git.
# The caller rebuilds the targets after the last mutant.
W=$(git rev-parse --show-toplevel)
. $W/build/r53b-runs/env.sh
cd $W || exit 2
ulimit -c 0
name=$1 file=$2 old=$3 new=$4
shift 4
targets=
while [ $# -gt 0 ] && [ "$1" != -- ]; do targets="$targets $1"; shift; done
shift
git diff --quiet -- "$file" || { echo "$name: $file is not clean"; exit 2; }
python3 -I - "$file" "$old" "$new" <<'P' || { echo "$name: pattern not found once"; git checkout -- "$file"; exit 2; }
import sys
f, old, new = sys.argv[1:4]
t = open(f).read()
if t.count(old) != 1: sys.exit(1)
open(f, 'w').write(t.replace(old, new))
P
if ! ninja -C build/r53b-rel -j8 $targets > build/r53b-runs/cmut-build.log 2>&1; then
	echo "$name: does not build: $(grep -m1 'error' build/r53b-runs/cmut-build.log | cut -c1-160)"
	git checkout -- "$file"; exit 0
fi
(cd build/r53b-rel && "$@") > build/r53b-runs/cmut-$name.log 2>&1
rc=$?
git checkout -- "$file"
if [ $rc -ne 0 ] || grep -q 'FAIL' build/r53b-runs/cmut-$name.log; then echo "$name: killed (exit $rc: $(grep -m1 -E 'FAIL|failed' build/r53b-runs/cmut-$name.log | cut -c1-150))"; else echo "$name: SURVIVED"; fi
