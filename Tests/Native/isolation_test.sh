#!/bin/sh
# The engine runs under the driver's OS isolation (bwrap; Linux): a file in a
# fake install outside --root cannot be created from inside the engine
# process, which a plain run (RTS_HEADLESS_ISOLATION=off) shows it could.
# Skipped (77) without bwrap.
#   isolation_test.sh EXE SCRATCH
set -u
exe=$1
command -v bwrap > /dev/null 2>&1 || [ -x /usr/bin/bwrap ] || { echo "isolation_test: no bwrap; skipped"; exit 77; }
mkdir -p "$2" || exit 2
scratch=$(mktemp -d "$2/isolation_test.XXXXXX") || exit 2
scratch=$(cd "$scratch" && pwd -P) || { echo "isolation_test: FAIL: cannot resolve '$scratch'"; exit 2; }
fake="$scratch/fakeinstall"
mkdir -p "$fake" "$scratch/root"
: > "$fake/.rts_isolation_test"
fail=0
RTS_ISOLATION_TEST_WRITE="$fake/probe.txt" "$exe" --root "$scratch/root" --frames 1 > "$scratch/out.txt" 2>&1
if ! grep -q "isolation: bwrap" "$scratch/out.txt" || ! grep -q "isolation test: creating $fake/probe.txt: Read-only file system" "$scratch/out.txt" \
	|| [ -e "$fake/probe.txt" ]; then
	echo "isolation_test: FAIL: the engine could create a file outside --root under the isolation"
	cat "$scratch/out.txt"
	fail=1
fi
# The control: without the isolation the same hook creates the file.
RTS_HEADLESS_ISOLATION=off RTS_ISOLATION_TEST_WRITE="$fake/probe.txt" "$exe" --root "$scratch/root" --frames 1 > "$scratch/out2.txt" 2>&1
if ! grep -q "isolation test: creating $fake/probe.txt: created" "$scratch/out2.txt" || [ ! -e "$fake/probe.txt" ]; then
	echo "isolation_test: FAIL: the control run did not create the file (the test proves nothing)"
	cat "$scratch/out2.txt"
	fail=1
fi
[ $fail -eq 0 ] && echo "isolation_test: ok" && rm -rf "$scratch"
exit $fail
