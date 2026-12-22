#!/bin/sh
# Zero Hour's maps in a retail compatible Generals (upstream's #3634; batch
# 51b): the maps retail_v4_maps.py writes from the Zero Hour install's
# Twilight Flame, each played back from Data/generals_v4_<kind>.rep, a
# recording made natively (two computer players, 1000 frames) whose CRC
# messages the VC6 build of this source computes too (under Wine): the
# playback must reach its end with no CRC mismatch.
#
#   shipped  the map as Zero Hour ships it
#   water    a water area that the point read past the end of the file makes
#            (misreadEnd): at 0 instead of a stack address it floods both
#            players' bases, from frame 100 on another game
#   head     an area whose head the end of the file cuts: VC6 reads its ID's
#            one byte and goes on with its stack's word
#
# Each playback also prints the map's trigger areas (RTS_PRINT_TRIGGER_AREAS),
# which must be Data/generals_v4_areas.txt's, area for area: their count, heads
# and point counts, and where the points read past the end of the file start
# (batch 51c: the list VC6 makes, with the shadow's misreadEnd).
# Batch 51d: the areas past the end are kept as one point and its count;
# after the area lines the engine compares each such area with a copy that has
# every point ("areas: compact N, checks K, differ D"): what the game asks of
# an area and its edits must give the same, D = 0.
#
# Then each map is saved and loaded natively (retail_saveload.sh: a skirmish
# of computer players saved at frame 200, loaded in game, from the menu and by
# a new process, each continuing with the uninterrupted game's CRCs). Such a
# save does not load in the Windows game, nor a Windows save here: the stack
# address VC6 reads past the end differs by call path (docs/handoff.md, batch
# 51d).
#
# Batch 51e:
#   sameid, sameid3  an area past the end of the file with the ID of the area
#            before it (and in sameid3 a third area past the end). No
#            recording: their areas are printed at the first frame of a
#            skirmish and pinned, and each is saved and loaded. A save names
#            areas by ID and the load puts the second's points and repeats
#            into the first (upstream's lookup; VC6 reads the saved count of
#            points into the first's array): 51d refused its own save there.
#   The compact form is pinned: the shipped map's save is at most 8 MB (6.5
#   MB; every point is 251 MB), and its load in a new process may add at most
#   160 MiB to the memory before it (50 MiB at -O2; every point is 241 MiB
#   more). The same game saved in a Windows build's layout (every point,
#   --windows-layout-save, the native blocks taken out) loads within the same
#   bound: the areas are kept compact as they are read.
#   A bad repeat count in the native block's side channel (the water area's
#   65532 made -1, then 2^31-1, the block's checksum made anew) is refused.
#
#   retail_v4_maps.sh EXE ROOT [PYTHON]
#
# Skipped (77) without the Generals install or Zero Hour's MapsZH.big.
set -u
exe=$1 root=$2 python=${3:-python3}
here=$(cd "$(dirname "$0")" && pwd -P)	# absolute: the engine runs in another directory
. "$here/retail_guard.sh"
retail_find_data zh
zh=$data
retail_find_data generals
retail_require_isolation
retail_check_root "$root"
out=$(retail_output_dir "$root") || exit 2
echo "retail_v4_maps.sh: output in $out"
"$python" -I "$here/retail_v4_maps.py" "$zh" "$out/Maps"
rc=$?
[ $rc -eq 77 ] && exit 77
[ $rc -eq 0 ] || { echo "retail_v4_maps.sh: FAIL: the maps were not written"; exit 1; }
export RTS_REPLAY_CRC_LOG=1	# "crc check" lines: each of the recording's CRCs compared
export RTS_PRINT_TRIGGER_AREAS=1	# "area N ..." lines after the playback
fail=0
# The map reader's own assertions about the misread in a build with
# assertions (none without): the shipped map's areas read past their chunk
# into the next one. Past the end of the file (water, head) the shadow reads
# nothing and takes the stand-in values (batch 51c), so no reader asserts
# there; a Windows debug build would assert at each of those reads, more than
# a million times on these maps.
past="Read past end of chunk"
for kind in sameid sameid3; do
	map="UserData\\Maps\\NativeV4 SameID${kind#sameid}\\NativeV4 SameID${kind#sameid}.map"
	sh "$here/retail.sh" generals "$exe" "$out/$kind" skirmish "$map" 20 --maps "$out/Maps" > "$out/$kind.log" 2>&1
	rc=$?
	[ $rc -eq 77 ] && exit 77
	grep "^$kind area " "$here/Data/generals_v4_areas.txt" | cut -d' ' -f2- > "$out/$kind.areas.expected"
	grep '^area ' "$out/$kind.log" > "$out/$kind.areas"
	compact=$(grep '^areas: compact ' "$out/$kind.log")
	if [ $rc -ne 0 ] || ! grep -q '^engine: PASS' "$out/$kind.log" || [ ! -s "$out/$kind.areas.expected" ] || ! cmp -s "$out/$kind.areas" "$out/$kind.areas.expected" ||
		! echo "$compact" | grep -qE '^areas: compact [1-9][0-9]*, checks [1-9][0-9]*, differ 0$'; then
		echo "retail_v4_maps.sh: FAIL: $kind (exit $rc): the trigger areas at the skirmish's start are not Data/generals_v4_areas.txt's ($(wc -l < "$out/$kind.areas") of $(wc -l < "$out/$kind.areas.expected")), or ${compact:-no compact line}"
		diff "$out/$kind.areas.expected" "$out/$kind.areas" | cut -c1-200 | head -6
		fail=1
	else
		echo "retail_v4_maps.sh: $kind: $(wc -l < "$out/$kind.areas") trigger areas as pinned at the skirmish's start; $compact"
	fi
done
for kind in shipped water head; do
	case $kind in
	shipped) set -- --allow-assertion "$past=1" ;;
	water|head) set -- ;;
	esac
	sh "$here/retail.sh" generals "$exe" "$out/$kind" replay-file "$here/Data/generals_v4_$kind.rep" --maps "$out/Maps" "$@" \
		> "$out/$kind.log" 2>&1
	rc=$?
	[ $rc -eq 77 ] && exit 77
	checks=$(grep -c '^crc check' "$out/$kind.log")
	summary=$(grep -E '^replay: (played|first CRC|the playback stopped)' "$out/$kind.log" | tr '\n' ' ')
	if [ $rc -ne 0 ] || ! grep -q '^engine: PASS' "$out/$kind.log" || [ "$checks" -lt 10 ]; then
		echo "retail_v4_maps.sh: FAIL: $kind (exit $rc, $checks CRC checks) $summary"
		grep -E 'engine: (FAIL|crash)|replay: |runtime error|Sanitizer' "$out/$kind.log" | head -5
		fail=1
	else
		echo "retail_v4_maps.sh: $kind: $checks CRC checks equal to VC6's; $summary"
	fi
	grep "^$kind area " "$here/Data/generals_v4_areas.txt" | cut -d' ' -f2- > "$out/$kind.areas.expected"
	grep '^area ' "$out/$kind.log" > "$out/$kind.areas"
	if [ ! -s "$out/$kind.areas.expected" ] || ! cmp -s "$out/$kind.areas" "$out/$kind.areas.expected"; then
		echo "retail_v4_maps.sh: FAIL: $kind: the trigger areas are not Data/generals_v4_areas.txt's ($(wc -l < "$out/$kind.areas") of $(wc -l < "$out/$kind.areas.expected") areas)"
		diff "$out/$kind.areas.expected" "$out/$kind.areas" | cut -c1-200 | head -6
		fail=1
	else
		echo "retail_v4_maps.sh: $kind: $(wc -l < "$out/$kind.areas") trigger areas as pinned, points $(sed 's/.* points \([0-9]*\) .*/\1/' "$out/$kind.areas" | tr '\n' ' ')"
	fi
	compact=$(grep '^areas: compact ' "$out/$kind.log")
	if ! echo "$compact" | grep -qE '^areas: compact [1-9][0-9]*, checks [1-9][0-9]*, differ 0$'; then
		echo "retail_v4_maps.sh: FAIL: $kind: the compact areas against copies with every point: ${compact:-no line}"
		fail=1
	else
		echo "retail_v4_maps.sh: $kind: $compact"
	fi
done
# The save and load of each map (the reader's assertions as above: the shipped
# map raises one per read of the map: four in the first run, two in the fresh
# one, which loads the loaded game's save again as its areas share an ID, one
# in the Windows-layout one; counted in the ASan tree).
for kind in water head sameid sameid3 shipped; do
	case $kind in
	shipped) map='UserData\Maps\NativeV4 Shipped\NativeV4 Shipped.map'
		set -- --later-assertion "$past=1" --fresh-assertion "$past=2" skirmish "$map" 400 --save-at 200 --windows-layout-save --allow-assertion "$past=4" ;;
	sameid) map='UserData\Maps\NativeV4 SameID\NativeV4 SameID.map'
		set -- skirmish "$map" 400 --save-at 200 ;;
	sameid3) map='UserData\Maps\NativeV4 SameID3\NativeV4 SameID3.map'
		set -- skirmish "$map" 400 --save-at 200 ;;
	water) map='UserData\Maps\NativeV4 Water\NativeV4 Water.map'
		set -- skirmish "$map" 400 --save-at 200 ;;
	head) map='UserData\Maps\NativeV4 Head\NativeV4 Head.map'
		set -- skirmish "$map" 400 --save-at 200 ;;
	esac
	sh "$here/retail_saveload.sh" generals "$exe" "$out/saveload-$kind" --maps "$out/Maps" "$@" > "$out/saveload-$kind.log" 2>&1
	rc=$?
	[ $rc -eq 77 ] && exit 77
	sav=$(ls "$out/saveload-$kind"/run.*/save/run-*/home/*/Save/00000000.sav 2> /dev/null | head -1)
	if [ $rc -ne 0 ] || ! grep -q '^retail_saveload.sh: PASS' "$out/saveload-$kind.log"; then
		echo "retail_v4_maps.sh: FAIL: $kind: the save and load (exit $rc, see $out/saveload-$kind.log)"
		grep -E 'FAIL' "$out/saveload-$kind.log" | head -5
		fail=1
	else
		echo "retail_v4_maps.sh: $kind: saved and loaded, $(wc -c < "$sav") bytes; $(grep '^retail_saveload.sh: PASS' "$out/saveload-$kind.log")"
	fi
	case $kind in
	sameid*)
		if ! grep -q '^save: saveload: the in-game load: .* trigger area(s), some sharing an ID: .*: ok$' "$out/saveload-$kind.log" ||
			! grep -q '^fresh: saveload: the round trip of the loaded game.s save: .* 0 differ' "$out/saveload-$kind.log"; then
			echo "retail_v4_maps.sh: FAIL: $kind: the load did not put the second area into the first, or the loaded game's save did not round trip"
			fail=1
		fi ;;
	esac
done
# The compact form (batch 51e): the shipped map's save, its load's memory,
# the Windows layout's load.
run=$(ls -d "$out/saveload-shipped"/run.* 2> /dev/null | head -1)
sav=$(ls "$run"/save/run-*/home/*/Save/00000000.sav 2> /dev/null | head -1)
size=$(wc -c < "$sav" 2> /dev/null || echo 0)
if [ "$size" -le 0 ] || [ "$size" -gt 8000000 ]; then
	echo "retail_v4_maps.sh: FAIL: shipped: the save is $size bytes, more than 8000000 (the areas past the end not compact?)"
	fail=1
else
	echo "retail_v4_maps.sh: shipped: the save is $size bytes (at most 8000000)"
fi
# peak LOG WHAT: the load's peak memory in LOG within 160 MiB of that before it,
# and the trigger areas' points kept in memory at most 10000 (the shipped map's
# areas past the end, each one point and its repeats; expanded, the first of
# them alone is 1243392: the Windows layout's areas past the end all share its
# ID and are loaded into it).
peak() {
	line=$(grep "^saveload: the load's peak memory: " "$1")
	kept=$(sed -n 's/^saveload: the loaded trigger areas keep \([0-9]*\) of their \([0-9]*\) points$/\1 \2/p' "$1")
	set -- "$2" $(echo "$line" | sed -n 's/^saveload: the load.s peak memory: \([0-9]*\) MiB, \([0-9]*\) MiB before it$/\1 \2/p') $kept
	if [ $# -ne 5 ] || [ $(($2 - $3)) -gt 160 ] || [ "$4" -gt 10000 ]; then
		echo "retail_v4_maps.sh: FAIL: shipped: $1: ${line:-no peak memory line}, points kept: ${kept:-no line} (more than 160 MiB added or 10000 points kept: the areas expanded?)"
		fail=1
	else
		echo "retail_v4_maps.sh: shipped: $1: the load's peak $2 MiB, $3 MiB before it (at most 160 MiB added); $4 of the areas' $5 points kept (at most 10000)"
	fi
}
peak "$run/fresh.log" "the load in a new process"
windows=$(ls "$run"/save/run-*/home/*/Save/windows-layout.sav 2> /dev/null | head -1)
wsize=$(wc -c < "$windows" 2> /dev/null || echo 0)
if [ "$wsize" -lt 200000000 ]; then
	echo "retail_v4_maps.sh: FAIL: shipped: the save in a Windows build's layout is $wsize bytes, not every point (200000000 or more)"
	fail=1
else
	python3 -I "$here/tools/save_blocks.py" --strip-native "$windows" "$out/windows-every-point.sav" > /dev/null || fail=1
	rm -f "$windows"
	sh "$here/retail.sh" generals "$exe" "$out/windows-load" init --load-save "$out/windows-every-point.sav" --frames 300 --maps "$out/Maps" \
		--allow-assertion "$past=1" > "$out/windows-load.log" 2>&1
	rc=$?
	rm -f "$out/windows-every-point.sav" "$out"/windows-load/run.*/run-*/home/*/Save/*.sav
	if [ $rc -ne 0 ] || ! grep -q '^saveload: PASS' "$out/windows-load.log" || ! grep -q '^saveload: the loaded file has no native block' "$out/windows-load.log"; then
		echo "retail_v4_maps.sh: FAIL: shipped: the save in a Windows build's layout ($wsize bytes) did not load as one (exit $rc, see $out/windows-load.log)"
		fail=1
	else
		peak "$out/windows-load.log" "the load of the save in a Windows build's layout ($wsize bytes)"
	fi
fi
# A bad repeat count (batch 51e): the water area's 65532 repeats in the side
# channel, made -1 and 2^31-1 (the block's checksum made anew): refused.
sav=$(ls "$out/saveload-water"/run.*/save/run-*/home/*/Save/00000000.sav 2> /dev/null | head -1)
for bad in -1 2147483647; do
	if ! python3 -I "$here/tools/save_blocks.py" --side-int 65532 "$bad" "$sav" "$out/repeats$bad.sav" > "$out/repeats$bad.txt" 2>&1; then
		echo "retail_v4_maps.sh: FAIL: water: no repeat count 65532 to damage: $(cat "$out/repeats$bad.txt")"
		fail=1
		continue
	fi
	sh "$here/retail.sh" generals "$exe" "$out/repeats$bad" init --load-save "$out/repeats$bad.sav" --frames 300 --maps "$out/Maps" > "$out/repeats$bad.log" 2>&1
	rc=$?
	if [ $rc -ne 1 ] || ! grep -q '^saveload: FAIL: the load in a fresh process: loadGame(.*) returned' "$out/repeats$bad.log" ||
		grep -qE '^engine: crash|runtime error|Sanitizer' "$out/repeats$bad.log"; then
		echo "retail_v4_maps.sh: FAIL: water: a repeat count of $bad was not refused cleanly (exit $rc, see $out/repeats$bad.log)"
		fail=1
	else
		echo "retail_v4_maps.sh: water: a repeat count of $bad: $(grep -m 1 '^saveload: FAIL: the load in a fresh process' "$out/repeats$bad.log" | sed 's/^saveload: FAIL: //') (refused, as it must be)"
	fi
done
[ $fail -eq 0 ] && echo "retail_v4_maps.sh: PASS"
exit $fail
