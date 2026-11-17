#!/bin/sh
# Runs native_retail_audio_test over a retail install's audio, or skips (exit
# 77) when the install is absent or (on Linux) no working bwrap exists. The
# install is only read: the test links its archives into a new run directory
# below ROOT, runs (under bwrap) with the whole file system read-only except
# that run directory, and this script checks that a listing of the install
# (paths, sizes, modification times) is the same after the run. Miles'
# lengths come from TABLE (default Data/miles_lengths.tsv), which must cover
# exactly the pinned number of files of the game (Zero Hour 6423, Generals
# 4810, as measured), every one the same; retail_audio_lost_rows.sh runs this
# with a table missing rows, which must fail.
#
#   retail_audio.sh zh|generals EXE ROOT [TABLE]
set -u
game=$1 exe=$2 root=$3
table=${4:-"$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)/Data/miles_lengths.tsv"}
case $game in
zh) milesFiles=6423 ;;
generals) milesFiles=4810 ;;
*) milesFiles= ;;
esac
. "$(dirname "$0")/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"

before=$(retail_listing) || exit 2
run=$(retail_output_dir "$root") || exit 2
mkdir -p "$run/home" "$run/tmp" || exit 2

# With bwrap: verified first, as the driver verifies its own (batch 23): the
# install and a directory of this script's own outside the run directory
# (writable outside, so the check is not vacuous) not writable inside, the run
# directory writable, answered by a status only the check gives (73), so that
# a bwrap that runs nothing, or runs the command unisolated, is refused.
if [ "${RTS_HEADLESS_ISOLATION:-}" = require ]; then
	isolate() { bwrap --ro-bind / / --dev /dev --proc /proc --bind "$run" "$run" --die-with-parent --unshare-net -- "$@"; }
	probe=$(mktemp -d "$root/isolation-probe.XXXXXX") || { rm -rf "$run"; exit 2; }
	isolate /bin/sh -c 'test -w "$1" && exit 3; test -w "$2" && exit 5; test -w "$3" || exit 4; exit 73' sh "$data" "$probe" "$run"
	rc=$?
	rmdir "$probe"
	if [ $rc -ne 73 ]; then
		echo "retail_audio: FAIL: the isolation did not verify (status $rc)"
		rm -rf "$run"
		exit 1
	fi
	echo "retail_audio: isolation: bwrap, the file system read-only except $run"
else
	isolate() { "$@"; }
fi

HOME="$run/home" XDG_DATA_HOME="$run/home" TMPDIR="$run/tmp" isolate "$exe" --data "$data" --run "$run" \
	--miles-lengths "$table" ${milesFiles:+--miles-files "$milesFiles"}
status=$?

after=$(retail_listing) || exit 2
# The run directory holds only links into the install and the user data: removed
# without following links.
rm -rf "$run"
if [ "$before" != "$after" ]; then
	echo "retail_audio: FAIL: the install at '$data' changed during the run"
	exit 1
fi
echo "retail_audio: the install is unchanged"
exit $status
