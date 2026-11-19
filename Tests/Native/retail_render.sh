#!/bin/sh
# Runs native_retail_render_test over a retail install's model, or skips (exit
# 77) when the install is absent or (on Linux) no working bwrap exists. The
# install is only read: the test links its archives into a new run directory
# below ROOT, runs (under bwrap) with the whole file system read-only except
# that run directory and a new output directory below OUT (the image and the
# command stream are written there: retail_output_dir, so nothing planted in
# OUT is written through, isolated or not; older output directories in OUT
# are removed), and this script checks that a listing of the install (paths,
# sizes, modification times) is the same after the run. With --update the
# golden file is writable too; it must be a plain file with one name. With
# --texture-footprint BUDGET the test measures the archives' textures against
# BUDGET bytes instead of rendering (retail_render.cpp), isolated the same way.
# --gl, --window and --any-driver are passed on to the test (ww3d2_render.cpp:
# the frame on a GL device as well, in the shim's SDL3 / OpenGL window).
#
#   retail_render.sh zh|generals EXE ROOT GOLDEN OUT [--update | --texture-footprint BUDGET] [--gl | --window] [--any-driver]
set -u
game=$1 exe=$2 root=$3 golden=$4 out=$5
shift 5
update=
budget=
extra=
while [ $# -gt 0 ]; do
	case $1 in
	--update) update=--update ;;
	--texture-footprint)
		budget=${2:?retail_render: --texture-footprint needs a budget}
		shift ;;
	--gl | --window | --any-driver) extra="$extra $1" ;;
	*) echo "retail_render: unknown argument $1"; exit 2 ;;
	esac
	shift
done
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
golden=$(cd -P "$(dirname "$golden")" && pwd -P)/$(basename "$golden") || exit 2
if [ "$update" = --update ] && { [ -L "$golden" ] || [ ! -f "$golden" ] || [ "$(stat -c %h "$golden" 2>/dev/null || stat -f %l "$golden")" != 1 ]; }; then
	echo "retail_render: FAIL: --update needs '$golden' to be a plain file with one name (not a link)"
	exit 2
fi

before=$(retail_listing) || exit 2
run=$(retail_output_dir "$root") || exit 2
outrun=$(retail_output_dir "$out") || { rm -rf "$run"; exit 2; }
mkdir -p "$run/home" "$run/tmp" || exit 2

# With bwrap: verified first, as retail_audio.sh does (73 only from the check).
if [ "${RTS_HEADLESS_ISOLATION:-}" = require ]; then
	# Each path one argument (a build directory may contain spaces).
	isolate() {
		if [ "$update" = --update ]; then
			bwrap --ro-bind / / --dev /dev --proc /proc --bind "$run" "$run" --bind "$outrun" "$outrun" \
				--bind "$golden" "$golden" --die-with-parent --unshare-net -- "$@"
		else
			bwrap --ro-bind / / --dev /dev --proc /proc --bind "$run" "$run" --bind "$outrun" "$outrun" \
				--die-with-parent --unshare-net -- "$@"
		fi
	}
	probe=$(mktemp -d "$root/isolation-probe.XXXXXX") || { rm -rf "$run" "$outrun"; exit 2; }
	isolate /bin/sh -c 'test -w "$1" && exit 3; test -w "$2" && exit 5; test -w "$3" || exit 4; test -w "$4" || exit 6; exit 73' \
		sh "$data" "$probe" "$run" "$outrun"
	rc=$?
	rmdir "$probe"
	if [ $rc -ne 73 ]; then
		echo "retail_render: FAIL: the isolation did not verify (status $rc)"
		rm -rf "$run" "$outrun"
		exit 1
	fi
	echo "retail_render: isolation: bwrap, the file system read-only except $run and $outrun"
else
	isolate() { "$@"; }
fi

if [ -n "$budget" ]; then
	HOME="$run/home" XDG_DATA_HOME="$run/home" TMPDIR="$run/tmp" isolate "$exe" --data "$data" --run "$run" \
		--texture-footprint "$budget"
else
	HOME="$run/home" XDG_DATA_HOME="$run/home" TMPDIR="$run/tmp" isolate "$exe" --data "$data" --run "$run" --model "$model" \
		--golden "$golden" --key "retail_${game}_$model" --out "$outrun" $update $extra
fi
status=$?
# Keep the newest outputs only (rm does not follow a link named run.*).
for old in "$out"/run.*; do
	[ "$(basename "$old")" = "$(basename "$outrun")" ] || rm -rf -- "$old"
done
echo "retail_render: outputs in $outrun"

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
