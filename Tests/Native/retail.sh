#!/bin/sh
# Runs native_headless_engine over a retail install, or skips (exit 77) when the
# install is absent. The install is only read (the driver runs the engine in an
# overlay of it); this script checks that a listing of the install (paths,
# sizes, modification times) is the same after the run. User data goes to a new
# run directory below ROOT.
#
#   retail.sh zh|generals EXE ROOT init [driver options]
#   retail.sh zh|generals EXE ROOT data-dir ARCHIVE [driver options]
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
. "$(dirname "$0")/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"

before=$(retail_listing) || exit 2

# The asset errors the retail data is known to raise (engine_main.cpp,
# --asset-baseline): a run that raises another one fails. Each run prints its
# own ("engine: asset error: ..."), from which the list can be re-derived.
baseline="$(cd "$(dirname "$0")" && pwd)/retail_asset_errors_$game.txt"
set -- "$@" --asset-baseline "$baseline"

case $mode in
init) "$exe" --data "$data" --root "$root" "$@" ;;
data-dir)
	# The engine's -dataDir: the install without ARCHIVE (links to the rest),
	# and ARCHIVE alone in another folder. The game starts with that folder
	# named, and does not without it.
	archive=$1
	shift
	[ -f "$data/$archive" ] || { echo "retail.sh: FAIL: no $archive in the install"; exit 1; }
	split=$(retail_output_dir "$root") || exit 2
	mkdir "$split/game" "$split/more" "$split/run"
	for f in "$data"/*; do
		[ "$(basename "$f")" = "$archive" ] || ln -s "$f" "$split/game/"
	done
	ln -s "$data/$archive" "$split/more/"
	# (Zero Hour's Generals archives, in a folder of the install: a linked folder is not searched.)
	[ -d "$data/ZH_Generals" ] && set -- -dataDir "$data/ZH_Generals" "$@"
	if "$exe" --data "$split/game" --root "$split/run" "$@" > "$split/without.log" 2>&1; then
		echo "retail.sh: FAIL: the game starts without $archive: this shows nothing"
		exit 1
	fi
	grep -q "^engine: crash during GameEngine::init" "$split/without.log" || { echo "retail.sh: FAIL: without $archive: $(tail -n 1 "$split/without.log")"; exit 1; }
	"$exe" --data "$split/game" --root "$split/run" -dataDir "$split/more" "$@" ;;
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

after=$(retail_listing) || exit 2
if [ "$before" != "$after" ]; then
	echo "retail.sh: FAIL: the install at '$data' changed during the run:"
	listings=$(retail_output_dir "$root") || exit 2
	printf '%s\n' "$before" > "$listings/listing-before.txt"
	printf '%s\n' "$after" > "$listings/listing-after.txt"
	diff "$listings/listing-before.txt" "$listings/listing-after.txt" | head -n 20
	exit 1
fi
echo "retail.sh: the install is unchanged"
exit $status
