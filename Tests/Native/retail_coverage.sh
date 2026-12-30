#!/bin/sh
# Retail coverage beyond the one skirmish: several maps and seeds, an AI
# against AI game, run-to-run determinism and replay playback, over a retail
# install; skipped (exit 77) when the install is absent (retail.sh finds it).
#
#   retail_coverage.sh zh|generals EXE ROOT FRAMES
#
# For each case (map, seed, players) a skirmish runs FRAMES frames (every model
# its objects name must load) and records a replay, which is then played back
# with the recorder's per-CRC check. The first case also runs a second time:
# its logic CRCs must be the same. Every
# run's CRC lines are left in ROOT/run.XXXXXX/<case>.crc (a new directory per
# run, printed), for comparisons across builds (retail_crc_compare.sh).
set -u
game=$1 exe=$2 root=$3 frames=$4
here=$(dirname "$0")
# Before anything is created: the install must exist (else skip) and ROOT must
# not overlap it.
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
case $game in
zh)
	cases="Tournament_Desert|Maps\\Tournament Desert\\Tournament Desert.map|777|
Alpine_Assault|Maps\\Alpine Assault\\Alpine Assault.map|12345|
Bitter_Winter|Maps\\Bitter Winter\\Bitter Winter.map|4242|
Dark_Night|Maps\\Dark Night\\Dark Night.map|9|
Lone_Eagle_ai|Maps\\Lone Eagle\\Lone Eagle.map|31337|--ai-vs-ai" ;;
generals)
	cases="Tournament_Desert|Maps\\Tournament Desert\\Tournament Desert.map|777|
Alpine_Assault|Maps\\Alpine Assault\\Alpine Assault.map|12345|
Winter_Wolf|Maps\\Winter Wolf\\Winter Wolf.map|4242|
Lone_Eagle_ai|Maps\\Lone Eagle\\Lone Eagle.map|31337|--ai-vs-ai" ;;
*) echo "retail_coverage.sh: unknown game $game"; exit 2 ;;
esac
# The outputs go to a new directory below ROOT (retail_output_dir), printed.
out_dir=$(retail_output_dir "$root") || exit 2
echo "retail_coverage.sh: output in $out_dir"
fail=0
# A run passes only with exit 0, "engine: PASS" and no sanitizer or runtime report.
run_ok() {
	[ "$1" -eq 0 ] && grep -q '^engine: PASS' "$2" && ! grep -qE 'runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer|engine: crash' "$2"
}
first=1 ran=0
printf '%s\n' "$cases" > "$out_dir/cases.txt"
while IFS='|' read -r name map seed mode; do
	[ -n "$name" ] || continue
	ran=$((ran + 1))
	out="$out_dir/$name"
	# shellcheck disable=SC2086 # $mode is empty or one option
	sh "$here/retail.sh" "$game" "$exe" "$out" skirmish "$map" "$frames" --seed "$seed" $mode > "$out.log" 2>&1
	rc=$?
	grep '^crc:' "$out.log" > "$out.crc"
	if ! run_ok $rc "$out.log"; then
		echo "retail_coverage.sh: FAIL: $name (exit $rc)"; grep -E 'FAIL|KNOWN GAP|runtime error|Sanitizer' "$out.log" | head -5; fail=1; continue
	fi
	if ! grep -q ' 0 model name(s) without a prototype' "$out.log"; then
		echo "retail_coverage.sh: FAIL: $name: models went missing: $(grep '^w3d:' "$out.log")"; fail=1
	fi
	echo "retail_coverage.sh: $name: $(wc -l < "$out.crc") CRCs, $(grep -E '^skirmish: (frame|the game ended)' "$out.log" | head -1)"
	if [ $first -eq 1 ]; then
		first=0
		sh "$here/retail.sh" "$game" "$exe" "$out.again" skirmish "$map" "$frames" --seed "$seed" $mode > "$out.again.log" 2>&1
		rc=$?
		grep '^crc:' "$out.again.log" > "$out.again.crc"
		if ! run_ok $rc "$out.again.log"; then
			echo "retail_coverage.sh: FAIL: $name: the second run failed (exit $rc)"; fail=1
		elif ! cmp -s "$out.crc" "$out.again.crc" || [ ! -s "$out.crc" ]; then
			echo "retail_coverage.sh: FAIL: $name: a second run's CRCs differ"; fail=1
		else
			echo "retail_coverage.sh: $name: a second run gave the same CRCs"
		fi
	fi
	sh "$here/retail.sh" "$game" "$exe" "$out.replay" replay "$out" > "$out.replay.log" 2>&1
	rc=$?
	if ! run_ok $rc "$out.replay.log" || ! grep -q 'no CRC mismatch' "$out.replay.log"; then
		echo "retail_coverage.sh: FAIL: $name: the replay did not play back cleanly"; grep -E 'replay:|FAIL' "$out.replay.log" | head -5; fail=1
	else
		echo "retail_coverage.sh: $name: $(grep '^replay: played' "$out.replay.log")"
	fi
done < "$out_dir/cases.txt"
[ "$ran" -gt 0 ] && [ "$ran" -eq "$(printf '%s\n' "$cases" | grep -c .)" ] || { echo "retail_coverage.sh: FAIL: $ran case(s) ran, not every one"; fail=1; }
[ $fail -eq 0 ] && echo "retail_coverage.sh: PASS"
exit $fail
