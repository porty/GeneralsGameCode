#!/bin/sh
# The game's own command line save (upstream's -saveatframe / -saveto, #3135;
# debug builds only) over a retail install, in three runs of the engine
# (batch 51b):
#
#   1. reference: the skirmish MAP to frame END with the driver's save at AT
#      (--save-at), whose saveload_crc.txt holds the uninterrupted game's CRC
#      at AT and at every frame after it.
#   2. save: the same skirmish with -saveatframe AT -saveto cmdline: the game
#      saves itself at frame AT ("Command line save ... returned 0").
#   3. load: that save loaded by a new process (--load-save), which must have
#      the reference's CRC at AT and at every frame to END; save -> load ->
#      save gives the same bytes (the driver's checks, save_load.cpp).
#
#   retail_saveatframe.sh zh|generals EXE ROOT MAP AT END
#
# Skipped (77) without the retail data, as retail.sh is.
set -u
game=$1 exe=$2 root=$3 map=$4 at=$5 end=$6
here=$(dirname "$0")
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
out=$(retail_output_dir "$root") || exit 2
echo "retail_saveatframe.sh: output in $out"
run() {
	name=$1
	shift
	sh "$here/retail.sh" "$game" "$exe" "$out/$name" "$@" > "$out/$name.log" 2>&1
	rc=$?
	grep -E '^saveload: (PASS|FAIL|the loaded state|the load in a fresh)|^engine: (PASS|FAIL|crash)|Command line save|runtime error|Sanitizer' "$out/$name.log" | sed "s/^/$name: /"
	[ $rc -eq 77 ] && { echo "retail_saveatframe.sh: $name skipped"; exit 77; }
	if [ $rc -ne 0 ]; then
		echo "retail_saveatframe.sh: FAIL: $name (exit $rc, see $out/$name.log)"
		exit 1
	fi
}
run reference skirmish "$map" "$end" --save-at "$at"
set -- "$out"/reference/run-*/saveload_crc.txt
crc=$1
[ -f "$crc" ] || { echo "retail_saveatframe.sh: FAIL: the reference run wrote no saveload_crc.txt"; exit 1; }
run save skirmish "$map" "$end" -saveatframe "$at" -saveto cmdline
if ! grep -q "Command line save to 'cmdline.sav' at frame $at returned 0" "$out/save.log"; then
	echo "retail_saveatframe.sh: FAIL: the game did not save itself at frame $at"
	exit 1
fi
set -- "$out"/save/run-*/home/*/Save/cmdline.sav
sav=$1
[ -f "$sav" ] || { echo "retail_saveatframe.sh: FAIL: no cmdline.sav"; exit 1; }
run load init --load-save "$sav" --saveload-reference "$crc" --frames "$end"
grep -q '^saveload: PASS' "$out/load.log" || { echo "retail_saveatframe.sh: FAIL: the load (see $out/load.log)"; exit 1; }
echo "retail_saveatframe.sh: PASS: saved by the game at frame $at, loaded by a new process, equal to the uninterrupted game to frame $end"
