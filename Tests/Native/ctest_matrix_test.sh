#!/bin/sh
# ctest_matrix.sh's verdicts, with a mock ctest first on PATH and a fake build
# tree (no real tests run):
#   - all passed with one skipped: exit 0, the skip named;
#   - one passed, then ctest exited 8 with nothing else printed (an aborted
#     run): exit 1, "ctest exited 8", although no parsed line failed;
#   - ctest announced 3 tests ("K/3") but only 2 results were printed: exit 1;
#   - "***Exception: SegFault": the failed test is named (native_c), not
#     "SegFault";
#   - the label options ctest is given: -LE '^long$' by default, joined to a
#     -LE given, beside a -L given, none with --long;
#   - on macOS (a stand-in uname; batch 53b) the script runs itself per tree in
#     macos_sandbox.sh, with the options and a new HOME, TMPDIR and XDG_* in the
#     tree, and runs no test when there is no sandbox; what lay at the names in
#     the tree it once used (matrix-home, a directory or a link out of the tree)
#     stays as it was, and nothing is made before the sandbox holds (batch 53c).
#   ctest_matrix_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd -P)
mkdir -p "$1" || exit 2
t=$(mktemp -d "$(cd "$1" && pwd -P)/ctest_matrix_test.XXXXXX") || exit 2
[ -n "$t" ] && [ -d "$t" ] || exit 2
fail=0
# (On a Mac the cases with the mock ctest are not to be wrapped: they write beside the tree.)
RTS_MACOS_SANDBOX=ctest_matrix_test
export RTS_MACOS_SANDBOX
mkdir -p "$t/bin" "$t/tree" || exit 2
: > "$t/tree/CTestTestfile.cmake"
# The mock prints the case's lines ($t/lines) and exits with $t/rc.
printf '#!/bin/sh\nprintf "%%s|" "$@" > "%s/args"\ncat "%s/lines"\nexit "$(cat "%s/rc")"\n' "$t" "$t" "$t" > "$t/bin/ctest"
chmod +x "$t/bin/ctest"
P() { printf '%3s/%s Test %3s: %s .......   Passed    0.01 sec\n' "$1" "$2" "#$1" "$3"; }
check() {	# check NAME RC EXPECTED_EXIT PATTERN (lines in $t/lines)
	echo "$2" > "$t/rc"
	PATH="$t/bin:$PATH" sh "$here/ctest_matrix.sh" "$t/tree" > "$t/out.txt" 2>&1
	rc=$?
	if [ $rc -ne "$3" ] || ! grep -q -e "$4" "$t/out.txt"; then
		echo "ctest_matrix_test: FAIL: $1: exit $rc (expected $3) or no '$4'"
		cat "$t/out.txt"
		fail=1
	else
		echo "ctest_matrix_test: $1: ok"
	fi
}
{ P 1 3 native_a; P 2 3 native_b; printf '  3/3 Test  #3: native_d .......***Skipped   0.01 sec\n'; } > "$t/lines"
check "two passed, one skipped" 0 0 "3 test(s): 2 passed, 1 skipped (native_d ), 0 failed$"
P 1 1 native_a > "$t/lines"	# complete as printed: only the status tells
check "one passed, then ctest exited 8" 8 1 "FAIL: ctest exited 8"
{ P 1 3 native_a; P 2 3 native_b; } > "$t/lines"
check "3 announced, 2 parsed" 0 1 "FAIL: ctest announced 3 total(s), 2 result(s) parsed"
{ P 1 3 native_a; P 2 3 native_b; printf '  3/3 Test  #3: native_c .......***Exception: SegFault  0.12 sec\n'; } > "$t/lines"
check "an exception names its test" 8 1 "2 passed, 0 skipped, 1 failed (native_c )"
# The label options passed to ctest (the mock writes its arguments to $t/args).
labels() {	# labels NAME EXPECTED-ARGS OPTION...
	name=$1 expected=$2
	shift 2
	P 1 1 native_a > "$t/lines"
	echo 0 > "$t/rc"
	PATH="$t/bin:$PATH" sh "$here/ctest_matrix.sh" "$@" "$t/tree" > "$t/out.txt" 2>&1
	if [ "$(cat "$t/args")" != "--test-dir|$t/tree|-R|^native_|$expected-j|8|--output-on-failure|" ]; then
		echo "ctest_matrix_test: FAIL: $name: ctest was given '$(cat "$t/args")'"
		fail=1
	else
		echo "ctest_matrix_test: $name: ok"
	fi
}
labels "long and display tests left out by default" "-LE|^long\$|^display\$|"
labels "--long runs them" "-LE|^display\$|" --long
labels "--display runs those" "-LE|^long\$|" --display
labels "--long --display: none left out" "" --long --display
labels "-LE joined" "-LE|(retail)|^long\$|^display\$|" -LE retail
labels "-L beside" "-L|thread|-LE|^long\$|^display\$|" -L thread
labels "-LE with --long" "-LE|(retail)|^display\$|" -LE retail --long
labels "-LE with --long --display" "-LE|retail|" -LE retail --long --display
# On macOS: a copy of the script beside a stand-in for the sandbox script, which
# notes what it is given and runs it as the real one does (RTS_MACOS_SANDBOX set).
mkdir -p "$t/mac/tools" "$t/tree two" "$t/macbin"
: > "$t/tree two/CTestTestfile.cmake"
cp "$here/ctest_matrix.sh" "$t/mac/"
printf '#!/bin/sh\necho Darwin\n' > "$t/macbin/uname"
chmod +x "$t/macbin/uname"
# (The stand-in ctest notes the environment it runs in, and that the directories are there.)
printf '%s\n' '#!/bin/sh' "{ for d in HOME TMPDIR XDG_CONFIG_HOME XDG_CACHE_HOME XDG_DATA_HOME XDG_STATE_HOME XDG_RUNTIME_DIR; do" \
	'eval "v=\$$d"; [ -d "$v" ] && [ ! -L "$v" ] || v="no directory $v"; echo "$d=$v"; done; ls -ld "$XDG_RUNTIME_DIR" | cut -c 1-10; } >> '"'$t/environment'" \
	"exec '$t/bin/ctest' \"\$@\"" > "$t/macbin/ctest"
chmod +x "$t/macbin/ctest"
printf '%s\n' '#!/bin/sh' "[ ! -f '$t/broken' ] || { echo 'macos_sandbox.sh: the sandbox does not hold'; exit 2; }" \
	"echo \"writable=\$1 home=\$HOME tmp=\$TMPDIR \$(ls -A \"\$1\"/matrix-home.* | wc -l | tr -d ' ') made\" >> '$t/sandboxed'" 'RTS_MACOS_SANDBOX=$1; export RTS_MACOS_SANDBOX; shift; exec "$@"' > "$t/mac/tools/macos_sandbox.sh"
# Somebody else's files at the name the script once used: a directory in one tree, a link out of the other.
mkdir -p "$t/tree/matrix-home/runtime" "$t/elsewhere/runtime"
echo keep > "$t/tree/matrix-home/summary.txt"
echo keep > "$t/elsewhere/summary.txt"
chmod 755 "$t/tree/matrix-home/runtime" "$t/elsewhere/runtime"
ln -s "$t/elsewhere" "$t/tree two/matrix-home"
theirs() { (cd "$t" && ls -ld "tree two/matrix-home" && ls -lRA tree/matrix-home elsewhere && cat tree/matrix-home/summary.txt elsewhere/summary.txt); }
before=$(theirs)
P 1 1 native_a > "$t/lines"
echo 0 > "$t/rc"
mac() {	# mac OPTION... TREE...: the script on macOS, with the account's own HOME and TMPDIR
	rm -f "$t/args" "$t/sandboxed" "$t/environment" "$t/summary"
	out=$(unset RTS_MACOS_SANDBOX XDG_CONFIG_HOME XDG_CACHE_HOME XDG_DATA_HOME XDG_STATE_HOME XDG_RUNTIME_DIR
		HOME=/account TMPDIR=/account/tmp PATH="$t/macbin:$t/bin:$PATH" CTEST_MATRIX_SUMMARY="$t/summary" sh "$t/mac/ctest_matrix.sh" "$@" 2>&1)
	rc=$?
	: >> "$t/sandboxed"; : >> "$t/environment"; : >> "$t/summary"; : >> "$t/args"
}
mac -j 3 --long -L 'a b' "$t/tree" "$t/tree two"
wanted="writable=$t/tree home=/account tmp=/account/tmp 0 made
writable=$t/tree two home=/account tmp=/account/tmp 0 made"
environment=
for tree in "$t/tree" "$t/tree two"; do
	for d in HOME= TMPDIR=/tmp XDG_CONFIG_HOME=/config XDG_CACHE_HOME=/cache XDG_DATA_HOME=/data XDG_STATE_HOME=/state XDG_RUNTIME_DIR=/runtime; do
		environment="$environment${d%%=*}=$tree/matrix-home.XXXXXX${d#*=}
"
	done
	environment="${environment}drwx------
"
done
if [ $rc -ne 0 ] || [ "$(cat "$t/sandboxed")" != "$wanted" ] || [ "$(grep -c '1 passed, 0 skipped, 0 failed$' "$t/summary")" -ne 2 ] \
	|| [ "$(cat "$t/args")" != "--test-dir|$t/tree two|-R|^native_|-L|a b|-LE|^display\$|-j|3|--output-on-failure|" ]; then
	echo "ctest_matrix_test: FAIL: on macOS each tree in the sandbox: exit $rc: $out; $(cat "$t/sandboxed" "$t/args")"
	fail=1
elif [ "$(sed 's,/matrix-home\.[A-Za-z0-9]\{6\},/matrix-home.XXXXXX,' "$t/environment")
" != "$environment" ]; then
	echo "ctest_matrix_test: FAIL: on macOS the tests' HOME, TMPDIR and XDG_*: $(cat "$t/environment")"
	fail=1
else
	echo "ctest_matrix_test: on macOS each tree runs in the sandbox: ok"
fi
if [ "$(theirs)" != "$before" ] || [ -n "$(find "$t/tree" "$t/tree two" -name 'matrix-home.*')" ]; then
	echo "ctest_matrix_test: FAIL: on macOS the files at the tree's matrix-home changed, or the run left its own:"
	theirs
	ls -lA "$t/tree" "$t/tree two"
	fail=1
else
	echo "ctest_matrix_test: on macOS nothing else in the tree is touched: ok"
fi
mac -LE retail --display "$t/tree"
if [ $rc -ne 0 ] || [ "$(cat "$t/args")" != "--test-dir|$t/tree|-R|^native_|-LE|(retail)|^long\$|-j|8|--output-on-failure|" ]; then
	echo "ctest_matrix_test: FAIL: on macOS -LE and --display: exit $rc: $out; $(cat "$t/args")"
	fail=1
else
	echo "ctest_matrix_test: on macOS -LE and --display reach ctest: ok"
fi
: > "$t/broken"
mac "$t/tree"
if [ $rc -ne 1 ] || [ -s "$t/args" ] || [ "$(theirs)" != "$before" ] || [ -n "$(find "$t/tree" -name 'matrix-home.*')" ]; then
	echo "ctest_matrix_test: FAIL: on macOS without a sandbox: exit $rc: $out"
	fail=1
else
	echo "ctest_matrix_test: on macOS without a sandbox no test runs, and nothing is written: ok"
fi
[ $fail -eq 0 ] && echo "ctest_matrix_test: ok" && rm -rf "$t"
exit $fail
