#!/bin/sh
# review53b: one script mutant. smut.sh NAME FILE PYTHON-REPLACE-OLD PYTHON-REPLACE-NEW TEST_REGEX
# Edits FILE (tracked) in place, runs the ctest tests, restores FILE with git. "killed" when a test fails.
W=$(git rev-parse --show-toplevel)
. $W/build/r53b-runs/env.sh
cd $W || exit 2
name=$1 file=$2 old=$3 new=$4 tests=$5
git diff --quiet -- "$file" || { echo "$name: $file is not clean"; exit 2; }
python3 -I - "$file" "$old" "$new" <<'P' || { echo "$name: pattern not found"; git checkout -- "$file"; exit 2; }
import sys
f, old, new = sys.argv[1:4]
t = open(f).read()
if t.count(old) != 1: sys.exit(1)
open(f, 'w').write(t.replace(old, new))
P
out=$(ctest --test-dir build/r53b-rel -R "$tests" 2>&1 | grep -E 'Passed|Failed|\*\*\*|tests passed')
git checkout -- "$file"
case $out in *Failed*|*'***'*) echo "$name: killed ($(echo "$out" | grep -E 'Failed|\*\*\*' | head -n 2 | awk '{print $4}' | tr '\n' ' '))" ;; *) echo "$name: SURVIVED" ;; esac
