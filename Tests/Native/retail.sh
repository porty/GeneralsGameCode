#!/bin/sh
# Runs native_headless_engine over a retail install, or skips (exit 77) when the
# install is absent. The install is only read; user data goes to a new run
# directory below ROOT (the driver deletes nothing it did not create).
#
#   retail.sh zh|generals EXE ROOT init [driver options]
#   retail.sh zh|generals EXE ROOT skirmish MAP FRAMES
#   retail.sh zh|generals EXE ROOT replay RECORDING_ROOT
#
# The install: $RTS_RETAIL_ZH_DIR or $RTS_RETAIL_GENERALS_DIR, else Steam's
# default library ($HOME/.local/share/Steam/steamapps/common/...). "replay"
# plays the newest .rep the skirmish runs left under RECORDING_ROOT (skips if
# there is none, i.e. the recording test was skipped).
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
case $mode in
init) exec "$exe" --data "$data" --root "$root" "$@" ;;
skirmish) exec "$exe" --data "$data" --root "$root" --skirmish "$1" --frames "$2" ;;
replay)
	# The newest (each run has its own directory); the user data folder has
	# spaces in its name, so the paths are read line by line.
	replay=$(find "$1" -name '*.rep' -type f 2>/dev/null | {
		newest=
		while IFS= read -r f; do
			if [ -z "$newest" ] || [ "$f" -nt "$newest" ]; then
				newest=$f
			fi
		done
		printf '%s' "$newest"
	})
	if [ -z "$replay" ]; then
		echo "retail.sh: no replay under '$1' (the recording test did not run); skipped"
		exit 77
	fi
	exec "$exe" --data "$data" --root "$root" --replay "$replay" ;;
*) echo "retail.sh: unknown mode $mode"; exit 2 ;;
esac
