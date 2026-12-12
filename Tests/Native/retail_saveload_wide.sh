#!/bin/sh
# Native save and load over many retail games (batch 46b; ctest label long):
# each setup in Tests/Native/Data/saveload_setups.txt for the game, through
# the first run of retail_saveload.sh: the game saved at its frame and loaded
# in game and from the main menu, each load continuing with the uninterrupted
# game's CRC at every frame, and save -> load -> save giving the same bytes
# (the differences by design aside). The setups are what the reviews of
# batch 46 found and more: saves at the first frames, every campaign
# mission's first minutes, the training and challenge maps, and AI against AI
# games of each pair of sides and generals up to frame 18000. Batch 46c:
# the review of 46b's fresh setups, and the scripted scenarios of
# Data/saveload_scenarios.txt and of Data/saveload_trains.txt (batch 48b,
# trains; not long) (SETUPS; their own tests). Each setup's check
# includes a second save on the way and its load (save_load.h).
#
#   retail_saveload_wide.sh zh|generals EXE ROOT [SETUPS]
#
# The asset errors are recorded, not judged (RTS_ASSET_BASELINE_RECORD=1):
# the campaign maps raise ones the skirmish baseline does not list, and they
# are not what this checks. Skipped (77) without the retail data.
set -u
game=$1 exe=$2 root=$3
here=$(dirname "$0")
setups=${4:-$here/Data/saveload_setups.txt}
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
out=$(retail_output_dir "$root") || exit 2
echo "retail_saveload_wide.sh: output in $out"
export RTS_ASSET_BASELINE_RECORD=1
total=0 failed=0
while IFS= read -r line; do
	case $line in ''|'#'*) continue ;; esac
	eval "set -- $line"
	[ "$1" = "$game" ] || continue
	name=$2
	shift 2
	total=$((total + 1))
	start=$(date +%s)
	# Each run in a numbered folder: the save's path must stay within the
	# engine's _MAX_PATH (260, as on Windows), and a setup's name is long.
	mkdir -p "$out/$total"
	sh "$here/retail.sh" "$game" "$exe" "$out/$total" "$@" > "$out/$name.log" 2>&1 < /dev/null
	rc=$?
	[ $rc -eq 77 ] && { echo "retail_saveload_wide.sh: $name skipped"; exit 77; }
	summary=$(grep -E '^saveload: (the in-game load|the main menu.s load[^:]*|the second save.s load): [0-9]+ of' "$out/$name.log" | sed 's/^saveload: //; s/ frame(s) equal the uninterrupted game.s//' | tr '\n' ' ')
	if [ $rc -ne 0 ] || ! grep -q '^saveload: PASS' "$out/$name.log"; then
		failed=$((failed + 1))
		echo "retail_saveload_wide.sh: FAIL: $name (exit $rc, $(( $(date +%s) - start )) s, see $out/$name.log and $out/$total): $summary"
		grep -E '^saveload: FAIL|^engine: crash|runtime error|Sanitizer' "$out/$name.log" | head -5 | sed "s/^/  $name: /"
	else
		echo "retail_saveload_wide.sh: ok: $name ($(( $(date +%s) - start )) s): $summary"
		rm -rf "$out/$total"
	fi
done < "$setups"
if [ $total -eq 0 ]; then
	echo "retail_saveload_wide.sh: FAIL: no setups for $game in $setups"
	exit 1
fi
if [ $failed -ne 0 ]; then
	echo "retail_saveload_wide.sh: FAIL ($failed of $total setup(s))"
	exit 1
fi
echo "retail_saveload_wide.sh: PASS ($total setup(s))"
