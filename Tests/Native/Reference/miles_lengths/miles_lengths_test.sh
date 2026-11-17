#!/bin/sh
# miles_lengths.sh's isolation, without Wine, MinGW or the retail installs:
# stand-ins for wine, wineboot, wineserver and i686-w64-mingw32-gcc first on
# PATH (wineboot makes a directory in $HOME, as the real one fills
# $HOME/Documents and the prefix), fake installs (an empty BIG archive, a
# dummy mss32.dll), and HOME pointing at a stand-in for the account's home.
#  - a fake bwrap that runs the command without isolating it, and one that
#    runs nothing and reports success: the script refuses before anything
#    runs (exit 3), and the stand-in home stays empty;
#  - the real bwrap (skipped without it), with the private temporary
#    directory mounted over SCRATCH's parent (MILES_LENGTHS_TMPFS; the order
#    that hid a SCRATCH under /tmp): the run completes, writes its table, and
#    leaves the stand-in home empty (HOME is SCRATCH's).
#   miles_lengths_test.sh SCRATCH
set -u
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$1" || exit 2
t=$(mktemp -d "$1/miles_lengths_test.XXXXXX") || exit 2
t=$(cd "$t" && pwd -P) || exit 2
fail=0
mkdir -p "$t/stubs" "$t/fakebin-exec" "$t/fakebin-true" "$t/zh/MSS" "$t/gen" "$t/home"
printf '%s\n' '#!/bin/sh' 'case "$1" in --version) echo wine-stand-in ;; *) [ "$2" = lengths ] && echo "# driver ok" ;; esac' \
	'exit 0' > "$t/stubs/wine"
printf '%s\n' '#!/bin/sh' 'mkdir -p "$HOME/wineboot-was-here"' > "$t/stubs/wineboot"
printf '%s\n' '#!/bin/sh' 'exit 0' > "$t/stubs/wineserver"
printf '%s\n' '#!/bin/sh' 'while [ $# -gt 1 ] && [ "$1" != -o ]; do shift; done' ': > "$2"' > "$t/stubs/i686-w64-mingw32-gcc"
printf '%s\n' '#!/bin/sh' 'while [ $# -gt 0 ] && [ "$1" != -- ]; do shift; done' '[ $# -gt 0 ] && shift' 'exec "$@"' \
	> "$t/fakebin-exec/bwrap"
printf '%s\n' '#!/bin/sh' 'exit 0' > "$t/fakebin-true/bwrap"
chmod +x "$t/stubs/"* "$t/fakebin-exec/bwrap" "$t/fakebin-true/bwrap"
# An empty BIG archive (no entries) in each fake install.
printf 'BIGF\000\000\000\020\000\000\000\000\000\000\000\020' > "$t/zh/empty.big"
cp "$t/zh/empty.big" "$t/gen/empty.big"
: > "$t/zh/mss32.dll"
home_empty() { [ -z "$(find "$t/home" -mindepth 1)" ]; }
for kind in exec true; do
	HOME="$t/home" PATH="$t/fakebin-$kind:$t/stubs:$PATH" sh "$here/miles_lengths.sh" "$t/zh" "$t/gen" "$t/scratch-$kind" \
		"$t/out-$kind.tsv" > "$t/log-$kind.txt" 2>&1
	rc=$?
	if [ $rc -ne 3 ] || ! grep -q 'isolation did not verify' "$t/log-$kind.txt" || ! home_empty || [ -e "$t/out-$kind.tsv" ]; then
		echo "miles_lengths_test: FAIL: a fake bwrap ($kind) was not refused (exit $rc), or the home was written:"
		cat "$t/log-$kind.txt"; find "$t/home" -mindepth 1
		fail=1
	else
		echo "miles_lengths_test: a fake bwrap ($kind) is refused, the home untouched: ok"
	fi
done
if command -v bwrap > /dev/null 2>&1; then
	mkdir -p "$t/parent"
	HOME="$t/home" PATH="$t/stubs:$PATH" MILES_LENGTHS_TMPFS="$t/parent" sh "$here/miles_lengths.sh" "$t/zh" "$t/gen" \
		"$t/parent/scratch" "$t/out-bwrap.tsv" > "$t/log-bwrap.txt" 2>&1
	rc=$?
	if [ $rc -ne 0 ] || ! grep -q '^miles_lengths: 0 lengths written' "$t/log-bwrap.txt" || ! home_empty \
		|| [ ! -d "$t/parent/scratch/home/wineboot-was-here" ]; then
		echo "miles_lengths_test: FAIL: the isolated run (exit $rc):"
		cat "$t/log-bwrap.txt"; find "$t/home" -mindepth 1
		fail=1
	else
		echo "miles_lengths_test: the run under bwrap, SCRATCH below the private tmpfs: complete, HOME in SCRATCH: ok"
	fi
else
	echo "miles_lengths_test: no bwrap; the isolated run skipped"
fi
[ $fail -eq 0 ] || exit 1
rm -rf "$t"
echo "miles_lengths_test: ok"
