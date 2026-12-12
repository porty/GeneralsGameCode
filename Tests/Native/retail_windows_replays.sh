#!/bin/sh
# Plays the Windows-recorded replays of the GeneralsReplays submodule
# (Replays/*.rep, custom maps in Maps/) natively to their ends with
# --continue-after-mismatch: the recordings come from VC6 retail clients, which
# native builds are not CRC-equal to, so a mismatch is reported (its first
# frame), not failed, as long as it comes no earlier than the replay's committed
# baseline (retail_windows_replays_<game>.txt, retail_mismatch_baseline.sh;
# RTS_WINDOWS_REPLAY_BASELINE overrides the file): an earlier first mismatch, or
# a replay without a baseline, fails. Until batch 44 that baseline was each
# replay's first recorded check itself (the earliest frame a mismatch can be
# seen); since, most replays match the recording for thousands of frames. The
# native CRCs of frames 0, 100 and 200 are pinned too
# (retail_windows_replays_<game>_crcs.txt, retail_crc_pins.sh; RTS_WINDOWS_REPLAY_CRC_PINS overrides the file), and any
# difference fails; the values observed are written to crc_pins_observed.txt
# in the output directory, in that file's format. So is the CRC of every check
# of each replay, to its end (batch 47b: retail_windows_replays_<game>_checks.txt,
# retail_check_pins.sh; RTS_WINDOWS_REPLAY_CHECK_PINS overrides the file,
# check_pins_observed.txt holds the observed ones): a change of the simulation
# that moves no first mismatch, or shows only after it, fails too. A crash, a sanitizer report, an unexpected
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
pins=${RTS_WINDOWS_REPLAY_CRC_PINS:-$here/retail_windows_replays_${game}_crcs.txt}
[ -f "$pins" ] || { echo "retail_windows_replays.sh: FAIL: no pinned CRCs '$pins'"; exit 1; }
check_pins=${RTS_WINDOWS_REPLAY_CHECK_PINS:-$here/retail_windows_replays_${game}_checks.txt}
[ -f "$check_pins" ] || { echo "retail_windows_replays.sh: FAIL: no pinned checks '$check_pins'"; exit 1; }
out_dir=$(retail_output_dir "$root") || exit 2
echo "retail_windows_replays.sh: output in $out_dir"
observed="$out_dir/crc_pins_observed.txt"
grep '^#' "$pins" > "$observed"
check_observed="$out_dir/check_pins_observed.txt"
grep '^#' "$check_pins" > "$check_observed"
export RTS_REPLAY_CRC_LOG=1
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
	pinned=$(sh "$here/retail_crc_pins.sh" "$pins" "$(basename "$rep")" "$out_dir/$name.log")
	pinned_rc=$?
	checked=$(sh "$here/retail_check_pins.sh" "$check_pins" "$(basename "$rep")" "$out_dir/$name.log" "$out_dir/$name.checks")
	checked_rc=$?
	cat "$out_dir/$name.checks" >> "$check_observed"
	for f in 0 100 200; do
		c=$(sed -n "s/^crc: frame $f \\(0x[0-9A-Fa-f]*\\)\$/\\1/p" "$out_dir/$name.log" | head -n 1)
		printf '%s %s %s\n' "$f" "${c:-missing}" "$(basename "$rep")" >> "$observed"
	done
	if [ $rc -ne 0 ] || ! grep -q '^engine: PASS' "$out_dir/$name.log" \
		|| grep -qE 'runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer|engine: crash' "$out_dir/$name.log"; then
		echo "retail_windows_replays.sh: FAIL: $name (exit $rc) $summary"
		grep -E 'engine: (FAIL|crash)|runtime error|Sanitizer' "$out_dir/$name.log" | head -5
		fail=1
	elif [ $judged_rc -ne 0 ] || [ $pinned_rc -ne 0 ] || [ $checked_rc -ne 0 ]; then
		echo "retail_windows_replays.sh: FAIL: $name: $judged"
		printf '%s\n%s\n' "$pinned" "$checked" | sed 's/^/retail_windows_replays.sh: FAIL:   /'
		fail=1
	else
		echo "retail_windows_replays.sh: $name: $summary; $judged; $pinned; $checked"
	fi
done
echo "retail_windows_replays.sh: the native CRCs observed (pins format): $observed"
echo "retail_windows_replays.sh: the native checks observed (check pins format): $check_observed"
[ $fail -eq 0 ] && echo "retail_windows_replays.sh: PASS: $count replay(s) played, $((count - early)) to their ends, $early stopped early after their mismatch"
exit $fail
