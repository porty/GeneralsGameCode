#!/bin/sh
# The CRC word dump (Common/CRCWordDump.h) on a Windows-recorded replay: plays
# GeneralsReplays' 366648.rep to its first CRC check with RTS_CRC_DUMP_* and
# RTS_REPLAY_CRC_LOG, then checks that the dumped words of frame 100 reproduce
# the CRC the engine computed (so nothing reaches the CRC past the dump), and
# runs the oracle's single-word and seed tests against the recorded CRC
# (docs/headless-milestone.md, batch 23). Their outcome is printed, not judged.
# Skipped (77) without the retail data or the submodule.
#
#   retail_crc_words.sh EXE ORACLE ROOT REPLAY_DIR
set -u
exe=$1 oracle=$2 root=$3 dir=$4
here=$(dirname "$0")
. "$here/retail_guard.sh"
retail_find_data zh
retail_require_isolation
retail_check_root "$root"
rep="$dir/Replays/366648.rep"
if [ ! -f "$rep" ]; then
	echo "retail_crc_words.sh: no '$rep' (GeneralsReplays not checked out); skipped"
	exit 77
fi
out=$(retail_output_dir "$root") || exit 2
echo "retail_crc_words.sh: output in $out"
mkdir -p "$out/run/words" || exit 2
RTS_REPLAY_CRC_LOG=1 RTS_CRC_DUMP_FRAME=100 RTS_CRC_DUMP_PREFIX="$out/run/words/366648" \
	sh "$here/retail.sh" zh "$exe" "$out/run" replay-file "$rep" --maps "$dir/Maps" --frames 112 --continue-after-mismatch \
	> "$out/run.log" 2>&1
rc=$?
words="$out/run/words/366648.f100.words" ctx="$out/run/words/366648.f100.ctx"
check=$(grep -m1 '^crc check: frame' "$out/run.log")
computed=$(printf '%s\n' "$check" | sed -n 's/.* computed \([0-9A-F]*\) recorded .*/\1/p')
recorded=$(printf '%s\n' "$check" | sed -n 's/.* recorded \([0-9A-F]*\)$/\1/p')
if [ $rc -ne 0 ] || [ ! -s "$words" ] || [ -z "$computed" ] || [ -z "$recorded" ]; then
	echo "retail_crc_words.sh: FAIL: no dump or no CRC check (exit $rc)"
	grep -E 'engine: (FAIL|crash)|runtime error|Sanitizer' "$out/run.log" | head -5
	exit 1
fi
single=$("$oracle" single "$words" "$recorded") || { echo "retail_crc_words.sh: FAIL: oracle"; exit 1; }
native=$(printf '%s\n' "$single" | sed -n '1s/^native \([0-9A-F]*\) recorded.*/\1/p')
if [ "$native" != "$computed" ]; then
	echo "retail_crc_words.sh: FAIL: the dumped words give $native, the engine computed $computed"
	exit 1
fi
if ! grep -q " end crc $computed\$" "$ctx" || ! grep -q ' object ' "$ctx" || ! grep -q ' seed base ' "$ctx"; then
	echo "retail_crc_words.sh: FAIL: the markers are incomplete ($ctx)"
	exit 1
fi
echo "retail_crc_words.sh: frame 100: computed $computed, recorded $recorded; the dump reproduces the computed CRC"
printf '%s\n' "$single" | tail -n 1 | sed 's/^/retail_crc_words.sh: single word: /'
"$oracle" seed "$words" "$ctx" "$recorded" | sed 's/^/retail_crc_words.sh: seed: /'
echo "retail_crc_words.sh: PASS"
exit 0
