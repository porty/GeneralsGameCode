#!/bin/sh
# The CRC oracle (tools/crc_oracle.c): its self-test, then each mode (single,
# seed, object) on the synthetic stream the self-test leaves in SCRATCH,
# against the CRC of that stream with the perturbation the mode looks for:
# each must exit 0 and find it. In the sanitizer trees LeakSanitizer is on
# (ASAN_OPTIONS from the test), so a mode that leaks fails here, as
# native_retail_zh_crc_words would in a non-debug sanitizer tree.
#   crc_oracle_test.sh ORACLE SCRATCH
set -u
oracle=$1
mkdir -p "$2" || exit 2
scratch=$(mktemp -d "$2/crc_oracle_test.XXXXXX") || exit 2
fail=0
"$oracle" selftest "$scratch" || { echo "crc_oracle_test: FAIL: the self-test (exit $?)"; exit 1; }
target() { sed -n "s/^$1 //p" "$scratch/selftest.targets"; }
words=$scratch/selftest.words ctx=$scratch/selftest.ctx
run() {	# run NAME EXPECTED_PATTERN ORACLE_ARGS...
	name=$1 pattern=$2; shift 2
	"$oracle" "$@" > "$scratch/$name.txt" 2>&1
	rc=$?
	if [ $rc -ne 0 ] || ! grep -q -e "$pattern" "$scratch/$name.txt"; then
		echo "crc_oracle_test: FAIL: $name (exit $rc)"
		cat "$scratch/$name.txt"
		fail=1
	else
		echo "crc_oracle_test: $name: $(grep -m1 -e "$pattern" "$scratch/$name.txt")"
	fi
}
run single '^hit: word 2222 ' single "$words" "$(target single)" 16
run seed '^HIT: the needed seed state is 82 call' seed "$words" "$ctx" "$(target seed)" 1000
run object '^HIT: object 42 Thing41 deltas -2 +0 +1$' object "$words" "$ctx" "$(target object)" 3 4 8 12
[ $fail -eq 0 ] || exit 1
rm -rf "$scratch"
echo "crc_oracle_test: ok"
