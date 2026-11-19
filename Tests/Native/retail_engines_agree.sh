#!/bin/sh
# Plays Windows-recorded replays (the GeneralsReplays submodule) to their ends
# in the headless engine and in the W3D client's engine (native_w3d_engine),
# both with --continue-after-mismatch, and fails unless every logic CRC the
# two print ("crc: frame F 0x...", every 100th frame) is the same: the
# headless engine is the same simulation without a renderer, and the W3D
# engine is the reference for what the device layer feeds the logic (batch
# 40: the headless terrain visual left the ground under a new structure
# unflattened, and its stand-in for W3DDebrisDraw drew one logic random
# number fewer per animated debris). The replays mismatch their Windows
# recordings at the first check either way (retail_windows_replays.sh); that
# is reported, not judged here.
#
#   retail_engines_agree.sh zh|generals HEADLESS_EXE W3D_EXE ROOT REPLAY_DIR REPLAY_FILE_NAME...
#
# Fails when either run fails (exit status, no "engine: PASS", a sanitizer
# report), when the runs print different CRC lines or a different number of
# them, or when fewer than 3 were compared. Skipped (77) without the retail
# data, bwrap or the submodule's files.
set -u
game=$1 headless=$2 w3d=$3 root=$4 dir=$5
shift 5
here=$(dirname "$0")
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
for name in "$@"; do
	if [ ! -f "$dir/Replays/$name" ]; then
		echo "retail_engines_agree.sh: no '$dir/Replays/$name' (GeneralsReplays not checked out); skipped"
		exit 77
	fi
done
out_dir=$(retail_output_dir "$root") || exit 2
echo "retail_engines_agree.sh: output in $out_dir"
fail=0
for name in "$@"; do
	tag=$(basename "$name" .rep | tr -c 'A-Za-z0-9_.\n-' '_')
	for engine in headless w3d; do
		if [ $engine = headless ]; then exe=$headless; else exe=$w3d; fi
		sh "$here/retail.sh" "$game" "$exe" "$out_dir/$tag-$engine" replay-file "$dir/Replays/$name" \
			--maps "$dir/Maps" --continue-after-mismatch > "$out_dir/$tag-$engine.log" 2>&1
		rc=$?
		if [ $rc -ne 0 ] || ! grep -q '^engine: PASS' "$out_dir/$tag-$engine.log" \
			|| grep -qE 'runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer|engine: crash' "$out_dir/$tag-$engine.log"; then
			echo "retail_engines_agree.sh: FAIL: $name in the $engine engine (exit $rc; $out_dir/$tag-$engine.log)"
			grep -E 'engine: (FAIL|crash)|runtime error|Sanitizer' "$out_dir/$tag-$engine.log" | head -5
			fail=1
		fi
		grep '^crc: frame ' "$out_dir/$tag-$engine.log" > "$out_dir/$tag-$engine.crc"
	done
	n=$(wc -l < "$out_dir/$tag-headless.crc")
	m=$(wc -l < "$out_dir/$tag-w3d.crc")
	first=$(diff "$out_dir/$tag-headless.crc" "$out_dir/$tag-w3d.crc" | sed -n 's/^[<>] crc: frame \([0-9]*\) .*/\1/p' | head -n 1)
	if [ -n "$first" ] || [ "$n" -ne "$m" ]; then
		echo "retail_engines_agree.sh: FAIL: $name: the engines' CRCs differ from logic frame ${first:-?} on ($n headless, $m W3D)"
		fail=1
	elif [ "$n" -lt 3 ]; then
		echo "retail_engines_agree.sh: FAIL: $name: only $n CRC(s) compared"
		fail=1
	else
		echo "retail_engines_agree.sh: $name: $n CRCs equal in both engines; $(grep -E '^replay: first' "$out_dir/$tag-headless.log")"
	fi
done
[ $fail -eq 0 ] && echo "retail_engines_agree.sh: PASS: $# replay(s), every CRC equal in both engines"
exit $fail
