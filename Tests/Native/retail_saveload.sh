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
#
#   retail_saveload.sh zh|generals EXE ROOT MODE [ARGS...]
#
# Skipped (77) without the retail data, as retail.sh is.
set -u
game=$1 exe=$2 root=$3
shift 3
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
if [ $failed -ne 0 ]; then
	echo "retail_saveload.sh: FAIL"
	exit 1
fi
echo "retail_saveload.sh: PASS (saved at $at, run to $end)"
