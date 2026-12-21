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
done
[ $fail -eq 0 ] && echo "retail_v4_maps.sh: PASS"
exit $fail
