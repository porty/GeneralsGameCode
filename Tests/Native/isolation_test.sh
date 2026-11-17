#!/bin/sh
# The engine runs under the driver's OS isolation (bwrap; Linux): a file in a
# fake install outside --root cannot be created from inside the engine
# process, which a plain run (RTS_HEADLESS_ISOLATION=off) shows it could.
# First (Linux, real bwrap or not): the driver's verification of the isolation
# rejects a fake bwrap first on PATH that runs the command without isolating
# it, or runs nothing, with RTS_HEADLESS_ISOLATION=require and no --data (the
# verification then rests on a probe directory of the driver's own). The rest
# is skipped (77) without bwrap.
#   isolation_test.sh EXE SCRATCH
set -u
exe=$1
mkdir -p "$2" || exit 2
scratch=$(mktemp -d "$2/isolation_test.XXXXXX") || exit 2
scratch=$(cd "$scratch" && pwd -P) || { echo "isolation_test: FAIL: cannot resolve '$scratch'"; exit 2; }
fail=0
if [ "$(uname)" = Linux ]; then
	mkdir -p "$scratch/fakebin-exec" "$scratch/fakebin-true" "$scratch/fakeroot"
	# Runs what follows "--" with no isolation at all.
	printf '%s\n' '#!/bin/sh' 'while [ $# -gt 0 ] && [ "$1" != -- ]; do shift; done' '[ $# -gt 0 ] && shift' 'exec "$@"' \
		> "$scratch/fakebin-exec/bwrap"
	# Runs nothing and reports success.
	printf '%s\n' '#!/bin/sh' 'exit 0' > "$scratch/fakebin-true/bwrap"
	chmod +x "$scratch/fakebin-exec/bwrap" "$scratch/fakebin-true/bwrap"
	for kind in exec true; do
		PATH="$scratch/fakebin-$kind:$PATH" RTS_HEADLESS_ISOLATION=require "$exe" --root "$scratch/fakeroot" --frames 1 \
			> "$scratch/fake-$kind.txt" 2>&1
		rc=$?
		if [ $rc -eq 0 ] || grep -q "isolation: bwrap:" "$scratch/fake-$kind.txt" \
			|| ! grep -q "RTS_HEADLESS_ISOLATION=require and no verified isolation" "$scratch/fake-$kind.txt"; then
			echo "isolation_test: FAIL: a fake bwrap ($kind) passed the driver's isolation check (exit $rc)"
			cat "$scratch/fake-$kind.txt"
			fail=1
		else
			echo "isolation_test: a fake bwrap ($kind) is rejected: ok"
		fi
	done
fi
if ! command -v bwrap > /dev/null 2>&1 && [ ! -x /usr/bin/bwrap ]; then
	[ $fail -eq 0 ] || exit 1
	echo "isolation_test: no bwrap; the rest skipped"
	rm -rf "$scratch"
	exit 77
fi
fake="$scratch/fakeinstall"
mkdir -p "$fake" "$scratch/root"
: > "$fake/.rts_isolation_test"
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
