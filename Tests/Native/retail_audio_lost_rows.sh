#!/bin/sh
# The retail audio test must fail when its Miles table lost rows: runs
# retail_audio.sh with a copy of Data/miles_lengths.tsv missing every 50th row
# (in SCRATCH) and passes only if the run fails on the table, naming the
# missing files, and on nothing else. Skipped (77) as retail_audio.sh skips.
#   retail_audio_lost_rows.sh zh|generals EXE ROOT
set -u
game=$1 exe=$2 root=$3
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$root" || exit 2
scratch=$(mktemp -d "$root/lost_rows.XXXXXX") || exit 2
awk '/^#/ { print; next } { if (++n % 50 != 0) print }' "$here/Data/miles_lengths.tsv" > "$scratch/miles_lengths.tsv"
sh "$here/retail_audio.sh" "$game" "$exe" "$scratch/runs" "$scratch/miles_lengths.tsv" > "$scratch/out.txt" 2>&1
rc=$?
[ $rc -eq 77 ] && { cat "$scratch/out.txt"; rm -rf "$scratch"; exit 77; }
fails=$(grep -c '^FAIL [^(]' "$scratch/out.txt")
if [ $rc -ne 0 ] && grep -q '^FAIL every audio file is in the Miles table' "$scratch/out.txt" \
	&& grep -q 'not in the Miles table: ' "$scratch/out.txt" && [ "$fails" -eq 2 ]; then
	grep 'Miles' "$scratch/out.txt" | sed 's/^/retail_audio_lost_rows: /'
	rm -rf "$scratch"
	echo "retail_audio_lost_rows: a table missing rows fails: ok"
	exit 0
fi
echo "retail_audio_lost_rows: FAILED: a table missing rows did not fail on the table alone (exit $rc, $fails failed check(s)):"
cat "$scratch/out.txt"
exit 1
