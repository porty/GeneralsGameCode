#!/bin/sh
# The driver's argument checks that run before anything is created:
# --dump-objects-at takes a logic frame number (0 or more) and needs --replay;
# anything else, or a missing value, is refused with a message (exit 2), not
# read as 0 or ignored.
#   driver_args_test.sh EXE SCRATCH
set -u
exe=$1
mkdir -p "$2" || exit 2
scratch=$(mktemp -d "$2/driver_args_test.XXXXXX") || exit 2
fail=0
expect() {	# expect PATTERN ARGS...: exit 2 and PATTERN in the output
	pattern=$1; shift
	"$exe" --root "$scratch/root" "$@" > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q -e "$pattern" "$scratch/out.txt"; then
		echo "driver_args_test: FAIL: '$*' gave exit $rc without '$pattern'"
		cat "$scratch/out.txt"
		fail=1
	else
		echo "driver_args_test: '$*' refused: ok"
	fi
}
number="--dump-objects-at needs a logic frame number"
expect "$number" --dump-objects-at abc --replay "$scratch/none.rep"
expect "$number" --dump-objects-at -1 --replay "$scratch/none.rep"
expect "$number" --dump-objects-at 5x --replay "$scratch/none.rep"
expect "$number" --dump-objects-at "" --replay "$scratch/none.rep"
expect "$number" --dump-objects-at 99999999999 --replay "$scratch/none.rep"
expect "--dump-objects-at needs --replay" --dump-objects-at 3 --frames 1
# The option last, without a value (was ignored: the run went ahead and passed).
expect "$number" --frames 1 --dump-objects-at
expect "$number" --replay "$scratch/none.rep" --dump-objects-at
[ -e "$scratch/root" ] && { echo "driver_args_test: FAIL: a refused run created its root"; fail=1; }
[ $fail -eq 0 ] && echo "driver_args_test: ok" && rm -rf "$scratch"
exit $fail
