#!/bin/sh
# Runs native_retail_render_test over a retail install's model, or skips (exit
# 77) when the install is absent or (on Linux) no working bwrap exists. The
# install is only read: the test links its archives into a new run directory
# below ROOT, runs (under bwrap) with the whole file system read-only except
# that run directory and OUT, and this script checks that a listing of the
# install (paths, sizes, modification times) is the same after the run.
#
#   retail_render.sh zh|generals EXE ROOT GOLDEN OUT [--update]
set -u
game=$1 exe=$2 root=$3 golden=$4 out=$5
update=${6:-}
case $game in
zh) model=PMFireHydrt ;;
generals) model=PMFireHydrt2 ;;
*) echo "retail_render: unknown game $game"; exit 2 ;;
esac
. "$(dirname "$0")/retail_guard.sh"
retail_find_data "$game"
retail_require_isolation
retail_check_root "$root"
retail_check_root "$out"
mkdir -p "$out" || exit 2
out=$(cd -P "$out" && pwd -P) || exit 2
golden=$(cd -P "$(dirname "$golden")" && pwd -P)/$(basename "$golden") || exit 2

before=$(retail_listing) || exit 2
run=$(retail_output_dir "$root") || exit 2
mkdir -p "$run/home" "$run/tmp" || exit 2

# With bwrap: verified first, as retail_audio.sh does (73 only from the check).
if [ "${RTS_HEADLESS_ISOLATION:-}" = require ]; then
	writable="--bind $run $run --bind $out $out"
	[ "$update" = --update ] && writable="$writable --bind $golden $golden"
	# shellcheck disable=SC2086
	isolate() { bwrap --ro-bind / / --dev /dev --proc /proc $writable --die-with-parent --unshare-net -- "$@"; }
	probe=$(mktemp -d "$root/isolation-probe.XXXXXX") || { rm -rf "$run"; exit 2; }
	isolate /bin/sh -c 'test -w "$1" && exit 3; test -w "$2" && exit 5; test -w "$3" || exit 4; exit 73' sh "$data" "$probe" "$run"
	rc=$?
	rmdir "$probe"
	if [ $rc -ne 73 ]; then
		echo "retail_render: FAIL: the isolation did not verify (status $rc)"
		rm -rf "$run"
		exit 1
	fi
	echo "retail_render: isolation: bwrap, the file system read-only except $run and $out"
else
	isolate() { "$@"; }
fi

HOME="$run/home" XDG_DATA_HOME="$run/home" TMPDIR="$run/tmp" isolate "$exe" --data "$data" --run "$run" --model "$model" \
	--golden "$golden" --key "retail_${game}_$model" --out "$out" $update
status=$?

after=$(retail_listing) || exit 2
# The run directory holds only links into the install and the user data: removed
# without following links.
rm -rf "$run"
if [ "$before" != "$after" ]; then
	echo "retail_render: FAIL: the install at '$data' changed during the run"
	exit 1
fi
echo "retail_render: the install is unchanged"
exit $status
