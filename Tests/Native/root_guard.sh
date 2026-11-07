#!/bin/sh
# The driver must refuse a --root that overlaps --data, before it creates or
# deletes anything, and must never delete a caller's --root.
#   root_guard.sh EXE SCRATCH
set -u
exe=$1 scratch=$2
fail=0
rm -rf "$scratch"
data="$scratch/install"
mkdir -p "$data/Data"
echo keep > "$data/sentinel.txt"
echo keep > "$data/Data/sentinel.txt"
for root in "$data" "$data/Data" "$data/sub/dir" "$scratch"; do
	"$exe" --data "$data" --root "$root" --frames 1 > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "overlap; refusing" "$scratch/out.txt"; then
		echo "root_guard: FAIL: --root '$root' over --data '$data' was not refused (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
	if [ ! -f "$data/sentinel.txt" ] || [ ! -f "$data/Data/sentinel.txt" ] || [ -e "$data/sub" ]; then
		echo "root_guard: FAIL: the install changed with --root '$root'"
		fail=1
	fi
done
# Options that would move the engine's working directory (into the install,
# say) are refused before anything is created.
for opt in -setCwd -SETCWD -useCwd; do
	"$exe" --data "$data" --root "$scratch/cwd" --frames 1 $opt "$data" -logAssets > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "is not accepted" "$scratch/out.txt" || [ -e "$scratch/cwd" ]; then
		echo "root_guard: FAIL: '$opt' was not refused before the run (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
done
if [ -e "$data/PreloadedAssets.txt" ]; then
	echo "root_guard: FAIL: something was written into the install"
	fail=1
fi
# A caller's --root that already holds files keeps them (synthetic run).
keep="$scratch/keep"
mkdir -p "$keep"
echo keep > "$keep/mine.txt"
"$exe" --root "$keep" --frames 1 > "$scratch/out.txt" 2>&1
if [ ! -f "$keep/mine.txt" ]; then
	echo "root_guard: FAIL: the driver deleted a file in its --root"
	fail=1
fi
[ $fail -eq 0 ] && echo "root_guard: ok"
exit $fail
