#!/bin/sh
# Runs ctest -R '^native_' in each build tree and prints, per tree, how many
# tests passed, were skipped (exit 77: no retail data, no bwrap, ...) and
# failed, naming the skipped and failed ones: ctest's own "100% tests passed,
# 0 tests failed out of N" counts a skipped test as not failed, so "N of N"
# alone can hide skips.
#
#   ctest_matrix.sh [-j N] [-L LABEL | -LE LABEL] BUILD_DIR...
#
# Each tree's full output is kept in BUILD_DIR/ctest-matrix.log. Exit 1 if any
# test failed in any tree, 2 on a usage error.
set -u
jobs=8 label=
while [ $# -gt 0 ]; do
	case $1 in
	-j) jobs=$2; shift 2 ;;
	-L|-LE) label="$1 $2"; shift 2 ;;
	-*) echo "usage: ctest_matrix.sh [-j N] [-L LABEL | -LE LABEL] BUILD_DIR..."; exit 2 ;;
	*) break ;;
	esac
done
[ $# -gt 0 ] || { echo "usage: ctest_matrix.sh [-j N] [-L LABEL | -LE LABEL] BUILD_DIR..."; exit 2; }
status=0
summary=
for tree in "$@"; do
	[ -f "$tree/CTestTestfile.cmake" ] || { echo "ctest_matrix: no ctest tree at '$tree'"; status=1; continue; }
	log="$tree/ctest-matrix.log"
	# shellcheck disable=SC2086
	ctest --test-dir "$tree" -R '^native_' $label -j "$jobs" --output-on-failure > "$log" 2>&1
	# ctest's per-test lines: "  3/79 Test  #3: native_x ....   Passed    0.01 sec",
	# "***Skipped", "***Failed", "***Timeout", "***Exception: ...", "Not Run".
	passed=$(grep -cE '^ *[0-9]+/[0-9]+ Test +#[0-9]+: .* Passed ' "$log")
	skipped=$(grep -E '^ *[0-9]+/[0-9]+ Test +#[0-9]+: .*\*\*\*Skipped' "$log" | sed 's/.*: \([^ ]*\) .*/\1/' | tr '\n' ' ')
	failed=$(grep -E '^ *[0-9]+/[0-9]+ Test +#[0-9]+: ' "$log" | grep -vE ' Passed |\*\*\*Skipped' | sed 's/.*: \([^ ]*\) .*/\1/' | tr '\n' ' ')
	nskipped=$(printf '%s' "$skipped" | wc -w)
	nfailed=$(printf '%s' "$failed" | wc -w)
	total=$((passed + nskipped + nfailed))
	line="$tree: $total test(s): $passed passed, $nskipped skipped${skipped:+ ($skipped)}, $nfailed failed${failed:+ ($failed)}"
	[ "$total" -gt 0 ] || { line="$tree: no tests ran (see $log)"; status=1; }
	[ "$nfailed" -eq 0 ] || status=1
	echo "ctest_matrix: $line"
	summary="$summary$line
"
done
printf '%s' "$summary" > "${CTEST_MATRIX_SUMMARY:-/dev/null}"
exit $status
