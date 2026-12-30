#!/bin/sh
# Runs ctest -R '^native_' in each build tree and prints, per tree, how many
# tests passed, were skipped (exit 77: no retail data, no bwrap, ...) and
# failed, naming the skipped and failed ones: ctest's own "100% tests passed,
# 0 tests failed out of N" counts a skipped test as not failed, so "N of N"
# alone can hide skips.
#
#   ctest_matrix.sh [-j N] [-L LABEL | -LE LABEL] [--long] [--display] BUILD_DIR...
#
# Tests labelled "long" (native_retail_*_windows_replays: minutes at -O2,
# hours unoptimized; native_render_backend_fuzz_long: minutes under ASan) are
# left out unless --long is given: -LE '^long$' is added, or joined to the
# -LE given ('(LABEL)|^long$'); with -L LABEL both apply. Tests labelled
# "display" (the native client shown on the session's display, batch 38) are
# left out the same way unless --display is given ('^long$|^display$' by
# default).
#
# Each tree's full output is kept in BUILD_DIR/ctest-matrix.log. A tree counts
# as failed when a test failed, when ctest itself exited nonzero (whatever the
# parsed lines say: an aborted run, a ctest error), or when the parsed results
# do not add up to the "K/N" total ctest announced (a test missing from the
# parsed lines). Exit 1 if any tree failed, 2 on a usage error.
#
# macOS (batch 53b): no bubblewrap keeps the tests from the installs there, so
# outside a sandbox the script runs itself once per tree in tools/macos_sandbox.sh:
# only the tree can be written, HOME, TMPDIR and XDG_* are directories in a new
# one in it (TREE/matrix-home.XXXXXX, removed when all passed; batch 53c), the
# installs stay where they were looked for. Without a
# working sandbox-exec the tree fails and no test runs.
set -u
usage="usage: ctest_matrix.sh [-j N] [-L LABEL | -LE LABEL] [--long] [--display] BUILD_DIR..."
jobs=8 include= exclude= long=0 display=0
while [ $# -gt 0 ]; do
	case $1 in
	-j) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; jobs=$2; shift 2 ;;
	-L) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; include=$2; shift 2 ;;
	-LE) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; exclude=$2; shift 2 ;;
	--long) long=1; shift ;;
	--display) display=1; shift ;;
	-*) echo "$usage"; exit 2 ;;
	*) break ;;
	esac
done
[ $# -gt 0 ] || { echo "$usage"; exit 2; }
if [ "$(uname)" = Darwin ] && [ -z "${RTS_MACOS_SANDBOX:-}" ]; then
	here=$(cd "$(dirname "$0")" && pwd) || exit 2
	export RTS_RETAIL_ZH_DIR="${RTS_RETAIL_ZH_DIR:-${HOME:-}/Games/Command & Conquer Generals - Zero Hour}"
	export RTS_RETAIL_GENERALS_DIR="${RTS_RETAIL_GENERALS_DIR:-${HOME:-}/Games/Command and Conquer Generals}"
	status=0
	: > "${CTEST_MATRIX_SUMMARY:-/dev/null}"
	for given in "$@"; do
		tree=$(cd "$given" 2> /dev/null && pwd -P) && [ -f "$tree/CTestTestfile.cmake" ] || { echo "ctest_matrix: no ctest tree at '$given'"; status=1; continue; }
		# A new directory of this run's (batch 53c: a fixed name could be somebody's, or a link to elsewhere): made
		# exclusively, looked at where it really is, and filled in the sandbox only.
		h=$(mktemp -d "$tree/matrix-home.XXXXXX") || { echo "ctest_matrix: $tree: no directory for the run"; status=1; continue; }
		[ "$(cd "$h" && pwd -P)" = "$h" ] || { echo "ctest_matrix: $h is not where it was made"; status=1; continue; }
		(
			set -- "$tree"
			[ $display -eq 0 ] || set -- --display "$@"
			[ $long -eq 0 ] || set -- --long "$@"
			[ -z "$exclude" ] || set -- -LE "$exclude" "$@"
			[ -z "$include" ] || set -- -L "$include" "$@"
			exec sh "$here/tools/macos_sandbox.sh" "$tree" sh -c '
				mkdir "$0/tmp" "$0/config" "$0/cache" "$0/data" "$0/state" "$0/runtime" && chmod 700 "$0/runtime" || exit 2
				export HOME="$0" TMPDIR="$0/tmp" XDG_CONFIG_HOME="$0/config" XDG_CACHE_HOME="$0/cache" XDG_DATA_HOME="$0/data" \
					XDG_STATE_HOME="$0/state" XDG_RUNTIME_DIR="$0/runtime" CTEST_MATRIX_SUMMARY="$0/summary.txt"
				exec sh "$@"' "$h" "$here/ctest_matrix.sh" -j "$jobs" "$@"
		)
		rc=$?
		[ $rc -eq 0 ] || status=1
		if [ -s "$h/summary.txt" ] && [ ! -L "$h/summary.txt" ]; then
			cat "$h/summary.txt" >> "${CTEST_MATRIX_SUMMARY:-/dev/null}"
		else
			echo "ctest_matrix: $tree: no tests ran in the sandbox"
			status=1 rc=1
		fi
		# (rm follows no link; a failed run keeps it, unless nothing came of it.)
		if [ $rc -eq 0 ]; then rm -rf "$h"; else rmdir "$h" 2> /dev/null; fi
	done
	exit $status
fi
# The labels left out, joined (the -LE given in parentheses when joined).
left=
[ $long -eq 1 ] || left='^long$'
[ $display -eq 1 ] || left=${left:+$left|}'^display$'
if [ -n "$left" ]; then
	exclude=${exclude:+($exclude)|}$left
fi
# ctest over TREE with the label options (a function: its own positional
# parameters, so labels with spaces or regex characters stay one word).
run_ctest() {
	set -- --test-dir "$1" -R '^native_'
	[ -z "$include" ] || set -- "$@" -L "$include"
	[ -z "$exclude" ] || set -- "$@" -LE "$exclude"
	ctest "$@" -j "$jobs" --output-on-failure
}
status=0
summary=
for tree in "$@"; do
	[ -f "$tree/CTestTestfile.cmake" ] || { echo "ctest_matrix: no ctest tree at '$tree'"; status=1; continue; }
	log="$tree/ctest-matrix.log"
	run_ctest "$tree" > "$log" 2>&1
	ctest_rc=$?
	# ctest's per-test lines: "  3/79 Test  #3: native_x ....   Passed    0.01 sec",
	# "***Skipped", "***Failed", "***Timeout", "***Exception: SegFault", "***Not Run".
	# The name is the word after "#N: " (not after the line's last ": ", which
	# in "***Exception: SegFault" is the exception's).
	results=$(grep -E '^ *[0-9]+/[0-9]+ Test +#[0-9]+: ' "$log")
	name() { sed -E 's/^ *[0-9]+\/[0-9]+ Test +#[0-9]+: ([^ ]*).*/\1/' | tr '\n' ' '; }
	passed=$(printf '%s\n' "$results" | grep -cE ' Passed ')
	skipped=$(printf '%s\n' "$results" | grep -E '\*\*\*Skipped' | name)
	failed=$(printf '%s\n' "$results" | grep -E . | grep -vE ' Passed |\*\*\*Skipped' | name)
	nskipped=$(($(printf '%s' "$skipped" | wc -w)))	# (macOS's wc pads the number)
	nfailed=$(($(printf '%s' "$failed" | wc -w)))
	total=$((passed + nskipped + nfailed))
	# The announced total: the N of "K/N" (every result line has the same N).
	announced=$(printf '%s\n' "$results" | sed -nE 's/^ *[0-9]+\/([0-9]+) Test .*/\1/p' | sort -u | tr '\n' ' ' | sed 's/ $//')
	line="$tree: $total test(s): $passed passed, $nskipped skipped${skipped:+ ($skipped)}, $nfailed failed${failed:+ ($failed)}"
	[ "$nfailed" -eq 0 ] || status=1
	if [ "$total" -eq 0 ]; then
		line="$tree: no tests ran (see $log)"; status=1
	elif [ "$announced" != "$total" ]; then
		line="$line; FAIL: ctest announced ${announced:-no} total(s), $total result(s) parsed (see $log)"; status=1
	fi
	[ "$ctest_rc" -eq 0 ] || { line="$line; FAIL: ctest exited $ctest_rc (see $log)"; status=1; }
	echo "ctest_matrix: $line"
	summary="$summary$line
"
done
printf '%s' "$summary" > "${CTEST_MATRIX_SUMMARY:-/dev/null}"
exit $status
