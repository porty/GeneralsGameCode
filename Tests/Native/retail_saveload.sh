#!/bin/sh
# Native save and load over a retail install (docs/headless-milestone.md,
# batch 46), in three runs of the engine:
#
#   1. save: the game given by MODE ARGS (they include --save-at N and the
#      end frame) is saved at frame N, loaded in game and from the main menu,
#      and each load must continue with the uninterrupted game's per-frame
#      CRCs; save -> load -> save must give the same bytes, the differences by
#      design aside (save_load.cpp, runSaveAt).
#   2. fresh: the save loaded by a new process (--load-save), which must give
#      the first run's CRCs from frame N to its end (--saveload-reference).
#   3. windows: the save without its native block (save_blocks.py
#      --strip-native), the layout a Windows build writes, loaded and run for
#      100 frames as on Windows: the load must work, its round trip is
#      reported, not checked (a Windows build's save does not have the state
#      the native block restores).
#   4. damaged (with --damaged; batch 46b): the save damaged in each way
#      save_blocks.py --damage lists (a flipped bit in the native block, in its
#      name or in the file before it, a bad size, the block cut, empty or there
#      twice), each loaded by a new process, which must refuse it cleanly for
#      the reason given (batch 50b; the failed load's cleanup once crashed,
#      batch 46c). A block of a newer version must be skipped, the rest load as
#      a Windows build's save and run 100 frames.
#
#   retail_saveload.sh zh|generals EXE ROOT [--damaged] [--maps DIR]
#                      [--later-assertion TEXT=COUNT] [--fresh-assertion TEXT=COUNT]
#                      MODE [ARGS...]
#
# --maps DIR: the user maps folder of every run (batch 51d: the version-4 maps
# of retail_v4_maps.sh); --later-assertion: the --allow-assertion of each run
# after the first (each loads the map once; the first run's own is in ARGS);
# --fresh-assertion: the fresh run's instead (batch 51e: when trigger areas
# share an ID, save_load.cpp loads the loaded game's save again in that run,
# which reads the map a second time).
#
# Skipped (77) without the retail data, as retail.sh is.
set -u
game=$1 exe=$2 root=$3
shift 3
damaged=0 maps= later= fresh=
while :; do
	case "${1:-}" in
	--damaged) damaged=1; shift ;;
	--maps) maps=$2; shift 2 ;;
	--later-assertion) later=$2; shift 2 ;;
	--fresh-assertion) fresh=$2; shift 2 ;;
	*) break ;;
	esac
done
here=$(dirname "$0")
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
command -v python3 > /dev/null 2>&1 || { echo "retail_saveload.sh: no python3; skipped"; exit 77; }
out=$(retail_output_dir "$root") || exit 2
echo "retail_saveload.sh: output in $out"
failed=0
step() {
	name=$1
	shift
	[ -n "$maps" ] && set -- "$@" --maps "$maps"
	allow=$later
	[ "$name" = fresh ] && [ -n "$fresh" ] && allow=$fresh
	[ -n "$allow" ] && [ "$name" != save ] && set -- "$@" --allow-assertion "$allow"
	sh "$here/retail.sh" "$game" "$exe" "$out/$name" "$@" > "$out/$name.log" 2>&1
	rc=$?
	grep -E '^saveload: |^engine: (PASS|FAIL|crash)|runtime error|Sanitizer' "$out/$name.log" | sed "s/^/$name: /"
	[ $rc -eq 77 ] && { echo "retail_saveload.sh: $name skipped"; exit 77; }
	if [ $rc -ne 0 ] || ! grep -q '^saveload: PASS' "$out/$name.log"; then
		echo "retail_saveload.sh: FAIL: $name (exit $rc, see $out/$name.log)"
		failed=1
		return 1
	fi
	return 0
}
step save "$@" || { echo "retail_saveload.sh: FAIL"; exit 1; }
set -- "$out"/save/run-*/home/*/Save/00000000.sav
sav=$1
set -- "$out"/save/run-*/saveload_crc.txt
crc=$1
if [ ! -f "$sav" ] || [ ! -f "$crc" ]; then
	echo "retail_saveload.sh: FAIL: the first run left no save or CRC list"
	exit 1
fi
at=$(sed -n '1s/^saveload: frame \([0-9]*\) .*/\1/p' "$crc")
end=$(sed -n '$s/^saveload: frame \([0-9]*\) .*/\1/p' "$crc")
step fresh init --load-save "$sav" --saveload-reference "$crc" --frames "$end"
python3 -I "$here/tools/save_blocks.py" --strip-native "$sav" "$out/windows-layout.sav" || { echo "retail_saveload.sh: FAIL: strip"; exit 1; }
step windows init --load-save "$out/windows-layout.sav" --frames $((at + 100))
if [ $damaged -eq 1 ]; then
	kinds=$(python3 -I "$here/tools/save_blocks.py" --damage list 2> "$out/damage-notes.txt") || { echo "retail_saveload.sh: FAIL: damage kinds"; exit 1; }
	for kind in $kinds; do
		python3 -I "$here/tools/save_blocks.py" --damage "$kind" "$sav" "$out/damaged-$kind.sav" || { echo "retail_saveload.sh: FAIL: damage $kind"; failed=1; continue; }
		note=$(sed -n "s/^$kind\t//p" "$out/damage-notes.txt")
		case "$note" in
		"skipped: "*)
			step "damaged-$kind" init --load-save "$out/damaged-$kind.sav" --frames $((at + 100)) || continue
			if ! grep -F "saveload: the native block was skipped (" "$out/damaged-$kind.log" | grep -qF "${note#skipped: }"; then
				echo "retail_saveload.sh: FAIL: damaged-$kind: the load did not skip the block for: ${note#skipped: }"
				failed=1
			fi
			continue;;
		esac
		# The whole load refused (loadGame's error), cleanly: the engine exits
		# with its check failure, not a signal.
		set -- init --load-save "$out/damaged-$kind.sav" --frames $((at + 100))
		[ -n "$maps" ] && set -- "$@" --maps "$maps"
		[ -n "$later" ] && set -- "$@" --allow-assertion "$later"
		sh "$here/retail.sh" "$game" "$exe" "$out/damaged-$kind" "$@" > "$out/damaged-$kind.log" 2>&1
		rc=$?
		grep -E '^saveload: |^NativeSaveState: |^engine: (PASS|FAIL|crash)|runtime error|Sanitizer' "$out/damaged-$kind.log" | sed "s/^/damaged-$kind: /"
		if [ $rc -ne 1 ] || ! grep -q '^saveload: FAIL: the load in a fresh process: loadGame(.*) returned' "$out/damaged-$kind.log" ||
			grep -qE '^engine: crash|runtime error|Sanitizer' "$out/damaged-$kind.log"; then
			echo "retail_saveload.sh: FAIL: damaged-$kind: the load was not refused cleanly (exit $rc, see $out/damaged-$kind.log)"
			failed=1
		elif [ -n "$note" ] && ! grep -E "^NativeSaveState: the save .* is damaged" "$out/damaged-$kind.log" | grep -qF "$note"; then
			echo "retail_saveload.sh: FAIL: damaged-$kind: the load was not refused for: $note"
			failed=1
		fi
	done
fi
if [ $failed -ne 0 ]; then
	echo "retail_saveload.sh: FAIL"
	exit 1
fi
echo "retail_saveload.sh: PASS (saved at $at, run to $end)"
