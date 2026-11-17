#!/bin/sh
# The CRC word dump (Common/CRCWordDump.h) on a Windows-recorded replay: plays
# one of GeneralsReplays' replays (366648.rep unless REPLAY names another) to
# its first CRC check with RTS_CRC_DUMP_* and RTS_REPLAY_CRC_LOG, then checks
# that the dumped words of frame 100 reproduce the CRC the engine computed (so
# nothing reaches the CRC past the dump), and runs the oracle's single-word
# and seed tests against the recorded CRC (docs/headless-milestone.md, batch
# 25). Their outcome is printed, not judged. Skipped (77) without the retail
# data or the submodule. Debug builds use another replay (batch 27):
# 366648.rep's custom map meets data assertions there.
#
#   retail_crc_words.sh EXE ORACLE ROOT REPLAY_DIR [REPLAY]
set -u
exe=$1 oracle=$2 root=$3 dir=$4 name=${5:-366648.rep}
here=$(dirname "$0")
. "$here/retail_guard.sh"
retail_find_data zh
retail_require_isolation
retail_check_root "$root"
rep="$dir/Replays/$name"
if [ ! -f "$rep" ]; then
	echo "retail_crc_words.sh: no '$rep' (GeneralsReplays not checked out); skipped"
	exit 77
fi
out=$(retail_output_dir "$root") || exit 2
echo "retail_crc_words.sh: output in $out"
mkdir -p "$out/run/words" || exit 2
RTS_REPLAY_CRC_LOG=1 RTS_CRC_DUMP_FRAME=100 RTS_CRC_DUMP_PREFIX="$out/run/words/replay" \
	sh "$here/retail.sh" zh "$exe" "$out/run" replay-file "$rep" --maps "$dir/Maps" --frames 120 --continue-after-mismatch \
	> "$out/run.log" 2>&1
rc=$?
words="$out/run/words/replay.f100.words" ctx="$out/run/words/replay.f100.ctx"
check=$(grep -m1 '^crc check: frame' "$out/run.log")
computed=$(printf '%s\n' "$check" | sed -n 's/.* computed \([0-9A-F]*\) recorded .*/\1/p')
recorded=$(printf '%s\n' "$check" | sed -n 's/.* recorded \([0-9A-F]*\)$/\1/p')
if grep -q -E 'runtime error|Sanitizer' "$out/run.log"; then
	echo "retail_crc_words.sh: FAIL: a sanitizer report in the run"
	grep -E 'runtime error|Sanitizer' "$out/run.log" | head -5
	exit 1
fi
if [ $rc -ne 0 ] || [ ! -s "$words" ] || [ -z "$computed" ] || [ -z "$recorded" ]; then
	echo "retail_crc_words.sh: FAIL: no dump or no CRC check (exit $rc)"
	grep -E 'engine: (FAIL|crash)|runtime error|Sanitizer' "$out/run.log" | head -5
	exit 1
fi
# The oracle's own diagnostics (stderr) are kept: a sanitizer report there
# fails the test whatever the exit status (LeakSanitizer exits 1, which is
# also seed's "no hit").
oracle_clean() {
	if grep -q -E 'Sanitizer|runtime error' "$out/oracle-$1.err"; then
		echo "retail_crc_words.sh: FAIL: a sanitizer report from the oracle ($1)"
		grep -E 'Sanitizer|runtime error' "$out/oracle-$1.err" | head -5
		exit 1
	fi
}
single=$("$oracle" single "$words" "$recorded" 2> "$out/oracle-single.err") || { echo "retail_crc_words.sh: FAIL: oracle"; oracle_clean single; exit 1; }
oracle_clean single
native=$(printf '%s\n' "$single" | sed -n '1s/^native \([0-9A-F]*\) recorded.*/\1/p')
if [ "$native" != "$computed" ]; then
	echo "retail_crc_words.sh: FAIL: the dumped words give $native, the engine computed $computed"
	exit 1
fi
if ! grep -q " end crc $computed\$" "$ctx" || ! grep -q ' object ' "$ctx" || ! grep -q ' seed base ' "$ctx"; then
	echo "retail_crc_words.sh: FAIL: the markers are incomplete ($ctx)"
	exit 1
fi
echo "retail_crc_words.sh: $name, frame 100: computed $computed, recorded $recorded; the dump reproduces the computed CRC"
printf '%s\n' "$single" | tail -n 1 | sed 's/^/retail_crc_words.sh: single word: /'
"$oracle" seed "$words" "$ctx" "$recorded" 2> "$out/oracle-seed.err" | sed 's/^/retail_crc_words.sh: seed: /'
oracle_clean seed
echo "retail_crc_words.sh: PASS"
exit 0
