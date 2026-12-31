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
# native CRCs of frames 100 and 200 are pinned too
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
# RTS_WINDOWS_REPLAY_ONLY (batch 51b): the replays to play, file names
# separated by "|" (the others are left out and counted). RTS_WINDOWS_REPLAY_
# CHECKS_ONLY=1: a replay is judged by its CRC lines (the baseline and both
# pin files) and by crashes and sanitizer reports only, not by the engine's
# verdict on assertions (a debug build's: the AddressSanitizer trees).
# RTS_WINDOWS_REPLAY_EXPECT_REPORT="KIND|ACCESS|FUNCTION|SIZE|FREED_IN|FRAME"
# (batch 51c, exact since 51d): the one sanitizer report the playback is to
# end with, e.g. "heap-use-after-free|READ of size 8|Object::onDestroy|848|
# Object::~Object|24630": an AddressSanitizer error of KIND, whose access line
# begins with ACCESS, whose stack's frame #1 is FUNCTION, in a SIZE-byte
# region that FREED_IN freed (in the stack of "freed by"), after the check of
# FRAME as the log's last "crc check" line (a check after the report fails:
# the report ends the process). Anything else fails: another
# report or a second, a sanitizer's other output, an assertion line (unless
# CHECKS_ONLY=1: a debug build's assertions), the engine's FAIL, a crash, or
# no report; and the checks before it must have their pins
# (retail_check_pins.sh with RTS_CHECK_PINS_PREFIX=1). With CHECKS_ONLY=1 an
# assertion of the port's own code (its text begins with "Native") still
# fails (batch 51e).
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
only=${RTS_WINDOWS_REPLAY_ONLY:-}
checks_only=${RTS_WINDOWS_REPLAY_CHECKS_ONLY:-0}
expect=${RTS_WINDOWS_REPLAY_EXPECT_REPORT:-}
# without_same_object LOG: LOG; on macOS without the UndefinedBehaviorSanitizer
# lines that say what the expected AddressSanitizer report says, a step
# earlier: Apple's checks the object's vtable (-fsanitize=vptr) at the member
# call that then reads the freed object. Only lines after the last check and
# before the report, and only of the object at the start of the very region the
# report names as freed: "member call on" (or "access within") that address, and the SUMMARY
# line of the same place. Another address, place, text or order stays.
without_same_object() {
	[ "$(uname)" = Darwin ] || { cat "$1"; return; }
	awk '
		NR == FNR {
			if (/^crc check: frame / && !error) check = FNR
			if (/ERROR: AddressSanitizer: / && !error) error = FNR
			if (error && region == "" && /is located .* inside of [0-9]+-byte region \[0x/) { region = $0; sub(/.*\[/, "", region); sub(/,.*/, "", region) }
			next
		}
		region != "" && FNR > check && FNR < error {
			at = index($0, ": runtime error: ")
			if (at) {
				text = substr($0, at + 17)
				if (index(text, "member call on address " region " which does not point to an object of type ") == 1 ||
					index(text, "member access within address " region " which does not point to an object of type ") == 1) { place = substr($0, 1, at - 1); next }
				place = ""
			}
			if (place != "" && $0 ~ /^SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior /) {
				s = $0; sub(/^SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior /, "", s); sub(/ *$/, "", s)
				if (s == place) { place = ""; next }
			}
		}
		{ print }' "$1" "$1"
}
# report_is_expected LOG: whether LOG's sanitizer report is exactly the one
# expected (above), and nothing else a sanitizer, an assertion or the
# engine's verdict prints is in it. Prints why not.
report_is_expected() {
	[ "$(grep -c 'ERROR: AddressSanitizer' "$1")" -eq 1 ] || { echo "not exactly one AddressSanitizer error"; return 1; }
	# Any other line a sanitizer prints (batch 51e: every line that names a
	# sanitizer, but the error's own first line and its SUMMARY), UBSan's
	# runtime errors, a crash or the engine's FAIL. A debug build's own
	# assertions (thousands in a replay, the engine carries on) are judged
	# with RTS_WINDOWS_REPLAY_CHECKS_ONLY=1 as without a report (native_
	# assertions); else an assertion line fails too.
	others='Sanitizer|runtime error|engine: crash|engine: FAIL'
	[ "$checks_only" = 1 ] || others="$others|^engine: assertion"
	other=$(without_same_object "$1" | grep -E "$others" | grep -vE '^==[0-9]+==ERROR: AddressSanitizer: |^SUMMARY: AddressSanitizer: ' | head -n 1)
	if [ -n "$other" ]; then
		echo "another report, an assertion or a FAIL: $other"
		return 1
	fi
	native_assertions "$1" || return 1
	awk -v spec="$expect" '
		BEGIN { n = split(spec, f, "[|]"); kind = f[1]; access = f[2]; fn = f[3]; size = f[4]; freed = f[5]; frame = f[6]
			if (n != 6) { why = "RTS_WINDOWS_REPLAY_EXPECT_REPORT is not KIND|ACCESS|FUNCTION|SIZE|FREED_IN|FRAME"; bad = 1 } }
		function named(line, name) { return index(line, " in " name "(") || index(line, " in " name " ") || substr(line, length(line) - length(name) - 3) == " in " name }
		/^crc check: frame / && !seen { last = $4 }
		/^crc check: frame / && seen && after == "" { after = $4 }
		/ERROR: AddressSanitizer: / { seen = 1; part = "access"; if (index($0, "AddressSanitizer: " kind " on ")) kinds = 1; lines = 0; next }
		seen && part == "access" && lines == 0 { lines = 1; if (index($0, access " at ") == 1) accessed = 1 }
		seen && part == "access" && /^ *#1 / { if (named($0, fn)) first = 1 }
		seen && /is located .* inside of [0-9]+-byte region/ { s = $0; sub(/.* inside of /, "", s); sub(/-byte region.*/, "", s); region = s }
		seen && /^freed by thread / { part = "freed"; next }
		seen && /^previously allocated by thread / { part = "allocated"; next }
		seen && part == "freed" && /^ *#[0-9]+ / { if (named($0, freed)) wasFreed = 1 }
		END {
			if (bad) { print why; exit 1 }
			if (!kinds) why = why " not a " kind ";"
			if (!accessed) why = why " the access is not \"" access "\";"
			if (!first) why = why " frame #1 is not " fn ";"
			if (region != size) why = why " the region is " (region == "" ? "not given" : region " bytes") ", not " size ";"
			if (!wasFreed) why = why " not freed in " freed ";"
			if (last != frame) why = why " the last check before it is " (last == "" ? "none" : "at frame " last) ", not " frame ";"
			if (after != "") why = why " a check at frame " after " after it;"
			if (why != "") { print "the report is not the expected one:" why; exit 1 }
		}' "$1"
}
# native_assertions LOG (batch 51e): with RTS_WINDOWS_REPLAY_CHECKS_ONLY=1 the
# debug build's own assertions are not judged, but the port's own are: an
# assertion whose text begins with "Native" (NativeSaveState's and the
# other Native* files') fails. Prints the first.
native_assertions() {
	native=$(grep -m 1 -E '^engine: assertion (during|after) GameEngine::init: Native' "$1")
	[ -z "$native" ] || { echo "a native assertion: $native"; return 1; }
}
skipped=0
for rep in "$dir"/Replays/*.rep; do
	if [ -n "$only" ]; then
		case "|$only|" in
		*"|$(basename "$rep")|"*) ;;
		*) skipped=$((skipped + 1)); continue ;;
		esac
	fi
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
	checked=$(RTS_CHECK_PINS_PREFIX=$([ -n "$expect" ] && echo 1 || echo 0) sh "$here/retail_check_pins.sh" "$check_pins" "$(basename "$rep")" "$out_dir/$name.log" "$out_dir/$name.checks")
	checked_rc=$?
	cat "$out_dir/$name.checks" >> "$check_observed"
	for f in 100 200; do
		c=$(sed -n "s/^crc: frame $f \\(0x[0-9A-Fa-f]*\\)\$/\\1/p" "$out_dir/$name.log" | head -n 1)
		printf '%s %s %s\n' "$f" "${c:-missing}" "$(basename "$rep")" >> "$observed"
	done
	verdict_ok=1
	reports=0
	if [ -n "$expect" ]; then
		why=$(report_is_expected "$out_dir/$name.log") || { verdict_ok=0; summary="$summary($why) "; }
		[ $verdict_ok -eq 1 ] && summary="$summary(ended by the expected report: $expect) "
	elif [ "$checks_only" = 1 ]; then
		grep -q '^replay: played' "$out_dir/$name.log" || verdict_ok=0
		why=$(native_assertions "$out_dir/$name.log") || { verdict_ok=0; summary="$summary($why) "; }
	elif [ $rc -ne 0 ] || ! grep -q '^engine: PASS' "$out_dir/$name.log"; then
		verdict_ok=0
	fi
	[ -z "$expect" ] && grep -qE 'Sanitizer|runtime error|engine: crash' "$out_dir/$name.log" && reports=1
	if [ $verdict_ok -eq 0 ] || [ $reports -ne 0 ]; then
		echo "retail_windows_replays.sh: FAIL: $name (exit $rc) $summary${expect:+(expected exactly one report: $expect)}"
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
[ $count -gt 0 ] || { echo "retail_windows_replays.sh: FAIL: no replay played (RTS_WINDOWS_REPLAY_ONLY '$only')"; fail=1; }
[ $fail -eq 0 ] && echo "retail_windows_replays.sh: PASS: $count replay(s) played, $((count - early)) to their ends, $early stopped early after their mismatch${only:+, $skipped left out}"
exit $fail
