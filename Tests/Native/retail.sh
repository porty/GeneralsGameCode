#!/bin/sh
# Runs native_headless_engine over a retail install, or skips (exit 77) when the
# install is absent. The install is only read (the driver runs the engine in an
# overlay of it); this script checks that a listing of the install (paths,
# sizes, modification times) is the same after the run. User data goes to a new
# run directory below ROOT.
#
#   retail.sh zh|generals EXE ROOT init [driver options]
#   retail.sh zh|generals EXE ROOT skirmish MAP FRAMES [driver options]
#   retail.sh zh|generals EXE ROOT replay RECORDING_ROOT [driver options]
#   retail.sh zh|generals EXE ROOT replay-file FILE [driver options]
#
# The install: $RTS_RETAIL_ZH_DIR or $RTS_RETAIL_GENERALS_DIR, else Steam's
# default library ($HOME/.local/share/Steam/steamapps/common/...). "replay"
# plays the newest .rep the skirmish runs left under RECORDING_ROOT; only a
# missing install skips: with the install present, a missing replay fails.
set -u
game=$1 exe=$2 root=$3 mode=$4
shift 4
steam="${HOME:-}/.local/share/Steam/steamapps/common"
case $game in
zh) data=${RTS_RETAIL_ZH_DIR:-"$steam/Command & Conquer Generals - Zero Hour"} ;;
generals) data=${RTS_RETAIL_GENERALS_DIR:-"$steam/Command and Conquer Generals"} ;;
*) echo "retail.sh: unknown game $game"; exit 2 ;;
esac
if [ ! -d "$data" ]; then
	echo "retail.sh: no retail $game data at '$data' (set RTS_RETAIL_ZH_DIR or RTS_RETAIL_GENERALS_DIR); skipped"
	exit 77
fi

listing() {
	# GNU stat, else BSD stat.
	find "$data" -exec stat -c '%n %s %Y' {} + 2>/dev/null | sort ||
		find "$data" -exec stat -f '%N %z %m' {} + | sort
}
before=$(listing)

case $mode in
init) "$exe" --data "$data" --root "$root" "$@" ;;
skirmish)
	map=$1 frames=$2
	shift 2
	"$exe" --data "$data" --root "$root" --skirmish "$map" --frames "$frames" "$@" ;;
replay)
	recordings=$1
	shift
	# The newest (each run has its own directory); the user data folder has
	# spaces in its name, so the paths are read line by line.
	replay=$(find "$recordings" -name '*.rep' -type f 2>/dev/null | {
		newest=
		while IFS= read -r f; do
			if [ -z "$newest" ] || [ "$f" -nt "$newest" ]; then
				newest=$f
			fi
		done
		printf '%s' "$newest"
	})
	if [ -z "$replay" ]; then
		echo "retail.sh: FAIL: no replay under '$recordings' although the retail data exists (did the recording test fail?)"
		exit 1
	fi
	"$exe" --data "$data" --root "$root" --replay "$replay" "$@" ;;
replay-file)
	replay=$1
	shift
	"$exe" --data "$data" --root "$root" --replay "$replay" "$@" ;;
*) echo "retail.sh: unknown mode $mode"; exit 2 ;;
esac
status=$?

after=$(listing)
if [ "$before" != "$after" ]; then
	echo "retail.sh: FAIL: the install at '$data' changed during the run:"
	printf '%s\n' "$before" > "$root/listing-before.txt"
	printf '%s\n' "$after" > "$root/listing-after.txt"
	diff "$root/listing-before.txt" "$root/listing-after.txt" | head -n 20
	exit 1
fi
echo "retail.sh: the install is unchanged"
exit $status
