#!/bin/sh
# A W3D engine run with the tests' variables exported as a shell would
# (batch 39c, the review of 39b: RTS_W3D_ANY_DRIVER was not pinned, so an
# exported one made the tests use the environment's video driver, a real
# display): the test's ENVIRONMENT exports them, its ENVIRONMENT_MODIFICATION
# (rts_w3d_test_env) must undo them, and the engine must run 300 frames of a
# skirmish (native_retail_zh_w3d_frame_300's run and frame check) on SDL's offscreen driver and Mesa's llvmpipe (createWindow sets
# them over SDL_VIDEO_DRIVER=dummy and GALLIUM_DRIVER=softpipe exported too).
#
#   w3d_env_pinned.sh GAME EXE ROOT
#
# 77 only when retail.sh skips (no install, no bwrap); a skip for want of a
# GL window (the dummy video driver the export names) is a failure.
set -u
game=$1 exe=$2 root=$3
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$root" || exit 2
log=$root/run.log
sh "$here/retail.sh" "$game" "$exe" "$root" skirmish "Maps\\Tournament Desert\\Tournament Desert.map" 300 > "$log" 2>&1
status=$?
cat "$log"
if grep -q "^retail: .*skipped" "$log"; then
	exit 77
fi
fail=0
for v in RTS_W3D_ANY_DRIVER SDL_VIDEO_DRIVER GALLIUM_DRIVER; do
	echo "w3d_env_pinned.sh: this script's environment: $v=$(printenv $v)"
done
if grep -q "RTS_W3D_ANY_DRIVER set" "$log"; then
	echo "w3d_env_pinned.sh: FAIL the engine saw RTS_W3D_ANY_DRIVER (not pinned)"; fail=1
fi
# macOS (batch 53): SDL's offscreen driver has no OpenGL there; createWindow
# sets the Cocoa driver, its window hidden.
driver=offscreen
[ "$(uname -s)" = Darwin ] && driver=cocoa
if ! grep -q "^frame: video driver $driver$" "$log"; then
	echo "w3d_env_pinned.sh: FAIL the engine did not run on SDL's $driver video driver"; fail=1
fi
# (macOS: the machine's own renderer, named by the report's own line; the
# tests' stand-in for the detail level names llvmpipe elsewhere.)
renderer=llvmpipe
[ $driver = cocoa ] && renderer="^frame: GL Apple"
if ! grep -qi "$renderer" "$log"; then
	echo "w3d_env_pinned.sh: FAIL the GL renderer is not the expected one ($renderer)"; fail=1
fi
if [ $status -ne 0 ]; then
	echo "w3d_env_pinned.sh: FAIL the run ended with status $status"; fail=1
fi
[ $fail -eq 0 ] && echo "w3d_env_pinned.sh: PASS"
exit $fail
