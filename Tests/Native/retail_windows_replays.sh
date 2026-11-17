#!/bin/sh
# Plays the Windows-recorded replays of the GeneralsReplays submodule
# (Replays/*.rep, custom maps in Maps/) natively to their ends with
# --continue-after-mismatch: the recordings come from VC6 retail clients, which
# native builds are not CRC-equal to, so a mismatch is reported (its first
# frame), not failed, as long as it comes no earlier than the replay's committed
# baseline (retail_windows_replays_<game>.txt, retail_mismatch_baseline.sh;
# RTS_WINDOWS_REPLAY_BASELINE overrides the file): an earlier first mismatch, or
# a replay without a baseline, fails. A crash, a sanitizer report, an unexpected
# assertion (before the mismatch) or a playback that stops early without a
# mismatch fails (after one the simulation follows another game, which may end
# sooner). Skipped (exit 77) without the retail data or without the submodule's
# files (git submodule update --init GeneralsReplays).
#
#   retail_windows_replays.sh zh|generals EXE ROOT REPLAY_DIR
set -u
game=$1 exe=$2 root=$3 dir=$4
here=$(dirname "$0")
# Before anything is created: the install must exist (else skip) and ROOT must
# not overlap it.
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
if ! ls "$dir"/Replays/*.rep > /dev/null 2>&1; then
	echo "retail_windows_replays.sh: no replays in '$dir/Replays' (GeneralsReplays not checked out); skipped"
	exit 77
fi
baseline=${RTS_WINDOWS_REPLAY_BASELINE:-$here/retail_windows_replays_$game.txt}
[ -f "$baseline" ] || { echo "retail_windows_replays.sh: FAIL: no first-mismatch baseline '$baseline'"; exit 1; }
out_dir=$(retail_output_dir "$root") || exit 2
echo "retail_windows_replays.sh: output in $out_dir"
fail=0
count=0
early=0
for rep in "$dir"/Replays/*.rep; do
	name=$(basename "$rep" .rep | tr -c 'A-Za-z0-9_.\n-' '_')
	sh "$here/retail.sh" "$game" "$exe" "$out_dir/$name" replay-file "$rep" --maps "$dir/Maps" --continue-after-mismatch \
		> "$out_dir/$name.log" 2>&1
	rc=$?
	count=$((count + 1))
	summary=$(grep -E '^replay: (played|first CRC|the playback stopped)' "$out_dir/$name.log" | tr '\n' ' ')
	grep -q '^replay: the playback stopped' "$out_dir/$name.log" && early=$((early + 1))
	judged=$(sh "$here/retail_mismatch_baseline.sh" "$baseline" "$(basename "$rep")" "$out_dir/$name.log")
	judged_rc=$?
	if [ $rc -ne 0 ] || ! grep -q '^engine: PASS' "$out_dir/$name.log" \
		|| grep -qE 'runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer|engine: crash' "$out_dir/$name.log"; then
		echo "retail_windows_replays.sh: FAIL: $name (exit $rc) $summary"
		grep -E 'engine: (FAIL|crash)|runtime error|Sanitizer' "$out_dir/$name.log" | head -5
		fail=1
	elif [ $judged_rc -ne 0 ]; then
		echo "retail_windows_replays.sh: FAIL: $name: $judged"
		fail=1
	else
		echo "retail_windows_replays.sh: $name: $summary; $judged"
	fi
done
[ $fail -eq 0 ] && echo "retail_windows_replays.sh: PASS: $count replay(s) played, $((count - early)) to their ends, $early stopped early after their mismatch"
exit $fail
