#!/bin/sh
# Save and load through the menus of the native W3D client (batch 48;
# Headless/w3d_saveload.cpp, whose header and w3d_frame.h's checkSaveLoad say
# what each run does), in three processes:
#
#   1. skirmish: saved, loaded in the game and from the main menu, listed,
#      overwritten, deleted;
#   2. campaign: the same within the first mission, the mission won, the
#      save made for the next, loaded;
#   3. menu: a new process whose Save folder holds those saves and files that
#      are none: two cut off, in the middle and within the map (listed,
#      refused with a message),
#      an empty one, text, one that cannot be read, a directory, other names
#      (not listed).
#   4. with HEADLESS (batch 51c), the headless engine of the same build: the
#      three saves loaded by it (the W3D client's terrain visual, trees and
#      all, read by the headless device), the skirmish's with the W3D run's
#      CRC at its frame and at every later one. Until batch 51c a save the
#      W3D client made on a map with trees did not load there.
#
#   w3d_saveload.sh zh|generals EXE ROOT [HEADLESS]
#
# Skipped (77) without the retail data, as retail.sh is.
set -u
game=$1 exe=$2 root=$3 headless=${4:-}
here=$(dirname "$0")
. "$here/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
out=$(retail_output_dir "$root") || exit 2
[ -n "$out" ] || exit 2
echo "w3d_saveload.sh: output in $out"
failed=0
step() {
	name=$1
	shift
	env RTS_W3D_SAVELOAD="$name" "$@" sh "$here/retail.sh" "$game" "$exe" "$out/$name" init --frames 300 > "$out/$name.log" 2>&1
	rc=$?
	grep -E '^saves: (ok|FAIL)|^engine: (FAIL|crash)|^retail.sh: FAIL|runtime error|Sanitizer' "$out/$name.log" | sed "s/^/$name: /"
	[ $rc -eq 77 ] && { echo "w3d_saveload.sh: $name skipped"; exit 77; }
	if [ $rc -ne 0 ]; then
		echo "w3d_saveload.sh: FAIL: $name (exit $rc, see $out/$name.log)"
		failed=1
	fi
}
# one RUN PATTERN...: the one file (the user data folder has spaces in its name)
one() {
	[ $# -eq 1 ] && [ -f "$1" ] && printf '%s' "$1"
}
# The dates in English (US), where that locale is installed ("1:05 PM" and a
# four-digit year: the C locale has neither). The skirmish at its save: a
# burning power plant and barracks, a particle uplink, a group on the move,
# an attack on it.
LC_ALL=en_US.UTF-8
export LC_ALL
script='60 make local AmericaPowerPlant 160 -60;
60 make local AmericaParticleCannonUplink 200 100;
60 make local AmericaBarracks 20 170;
62 make local AmericaInfantryPathfinder 60 -100 2;
62 make local AmericaTankCrusader -120 -60 4;
62 make enemy ChinaTankBattleMaster l-130 -190 4;
64 attackmove #9-12 l-120 -60;
100 damage #0 600;
100 damage #2 500;
105 damage #3 50'
step skirmish RTS_W3D_SAVELOAD_SCRIPT="$script"
step campaign
saves=$out/saves
mkdir -p "$saves"
skirmish=$(one "$out"/skirmish/run-*/home/*/Save/00000000.sav)
within=$(one "$out"/campaign/run-*/home/*/Save/00000000.sav)
mission=$(one "$out"/campaign/run-*/home/*/Save/00000001.sav)
reference=$(one "$out"/skirmish/run-*/w3d_saveload_crc.txt)
started=$(one "$out"/campaign/run-*/w3d_saveload_mission.txt)
if [ -z "$skirmish" ] || [ -z "$within" ] || [ -z "$mission" ] || [ -z "$reference" ] || [ -z "$started" ]; then
	echo "w3d_saveload.sh: FAIL: the first runs left no save ('$skirmish', '$within', '$mission') or CRC list ('$reference', '$started')"
	exit 1
fi
cp "$skirmish" "$saves/skirmish.sav"
cp "$skirmish" "$saves/locked.sav"	# (made unreadable by the run)
cp "$within" "$saves/campaign.sav"
cp "$mission" "$saves/mission.sav"
cp "$reference" "$saves/reference.crc"
cp "$started" "$saves/mission.crc"
head -c $(($(wc -c < "$skirmish") / 2)) "$skirmish" > "$saves/cut.sav"
head -c 150000 "$skirmish" > "$saves/cutmap.sav"	# (within its map, the second block)
: > "$saves/empty.sav"
echo "not a save" > "$saves/text.sav"
mkdir "$saves/folder.sav"
echo "notes" > "$saves/notes.txt"
step menu RTS_W3D_SAVES="$saves" RTS_W3D_SAVELOAD_LIST="campaign.sav, cut.sav, cutmap.sav, mission.sav, skirmish.sav"
if [ -n "$headless" ]; then
	# The W3D run's list ("save S end E", then frame and CRC in decimal) as
	# the driver's --saveload-reference: the save's frame first.
	ref=$out/headless-reference.txt
	end=$(awk 'NR == 1 { print $4 }' "$reference")
	awk 'NR == 1 { at = $2; next } $1 >= at { print $1, $2 }' "$reference" | sort -n -u -k1,1 |
		awk '{ printf "saveload: frame %u 0x%08X\n", $1, $2 }' > "$ref"
	for name in skirmish campaign mission; do
		if [ $name = skirmish ]; then
			set -- --saveload-reference "$ref" --frames "$end"
		else
			set -- --frames 5
		fi
		sh "$here/retail.sh" "$game" "$headless" "$out/headless-$name" init --load-save "$saves/$name.sav" "$@" > "$out/headless-$name.log" 2>&1
		grep -E '^saveload: (FAIL|loaded at|the loaded state|the load in a fresh)|^engine: crash|runtime error|Sanitizer' "$out/headless-$name.log" | sed "s/^/headless-$name: /"
		# (Its round trip is not the W3D client's: the headless device writes
		# its own terrain visual, version 2.)
		if ! grep -q '^saveload: loaded at frame' "$out/headless-$name.log" ||
				grep -qE '^engine: crash|runtime error|Sanitizer|^saveload: FAIL: the load in a fresh process' "$out/headless-$name.log" ||
				{ [ $name = skirmish ] && ! grep -q '^saveload: the loaded state: .*: ok$' "$out/headless-$name.log"; }; then
			echo "w3d_saveload.sh: FAIL: the headless engine's load of $name.sav (see $out/headless-$name.log)"
			failed=1
		fi
	done
fi
if [ $failed -ne 0 ]; then
	echo "w3d_saveload.sh: FAIL"
	exit 1
fi
echo "w3d_saveload.sh: PASS"
