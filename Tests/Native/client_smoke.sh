#!/bin/sh
# A smoke run of the playable native client (batch 38) through its launcher,
# Tests/Native/tools/native_client.sh:
#
#   client_smoke.sh zh|generals hidden|display|fullscreen BUILD_DIR ROOT [openal]
#
# In a new ROOT/run-XXXXXX (the launcher's scratch directory: the game's
# HOME, XDG_* and TMPDIR): 600 frames from the start (the intro, then the
# main menu over the shell map), the engine's own screenshot at frame 500,
# then a close request (the window's close button). Passes when the client
# exits 0 after GameMain returned, the install is unchanged (the launcher's
# listing), and the user data folder in the scratch directory holds
# Options.ini and the screenshot. "hidden": SDL's offscreen driver (no
# display needed); "display": the window shown on the session's display, 77
# when there is none (no WAYLAND_DISPLAY or DISPLAY). 77 without the install.
# "openal": the OpenAL Soft audio manager selected (--audio openal; the test
# sets ALSOFT_DRIVERS=null: no sound reaches a device) and reported.
# "fullscreen" (batch 43): hidden, the launcher's --fullscreen: the client
# says its device presents full screen and its window is desktop full
# screen (a hidden window keeps its size; the full-screen sizes are the
# W3D display tests', Headless/w3d_display_modes.cpp). On SDL's offscreen
# driver the display's only mode is its 1024 x 768 desktop: the stored
# 800 x 600 is replaced by it (a "display:" line says so).
set -u
game=$1 variant=$2 build=$3 root=$4 audio=${5:-}
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$root" || exit 2
run=$(mktemp -d "$root/run-XXXXXX") || exit 2
set -- --frames 600 --screenshot 500 --scratch "$run"
[ "$game" = generals ] && set -- --generals "$@"
[ "$variant" = hidden ] && set -- --hidden "$@"
[ "$variant" = fullscreen ] && set -- --hidden --fullscreen "$@"
[ "$audio" = openal ] && set -- --audio openal "$@"
log=$run/client.log
# A client that never quits fails in 300 s (not at ctest's timeout); bwrap's
# --die-with-parent takes the client down with the launcher.
timeout 300 sh "$here/tools/native_client.sh" "$@" "$build" > "$log" 2>&1
status=$?
[ $status -eq 124 ] && echo "client_smoke.sh: FAIL the client did not quit within 300 s"
cat "$log"
[ $status -eq 77 ] && { echo "client_smoke.sh: skipped (77)"; exit 77; }
fail=0
check() {
	if [ "$1" = ok ]; then echo "client_smoke.sh: ok   $2"; else echo "client_smoke.sh: FAIL $2"; fail=1; fi
}
[ $status -eq 0 ] && r=ok || r=no; check $r "the client exited 0 (status $status)"
grep -q '^client: GameMain returned 0$' "$log" && r=ok || r=no; check $r "GameMain returned 0 (the engine quit on the close request)"
grep -q '^client: 600 frames: a close request$' "$log" && r=ok || r=no; check $r "the close request came after 600 frames"
# The game's version (WinMain's setVersion: Main/CMakeLists.txt's
# BuildVersion.h; the replay header and the executable CRC carry it).
if [ "$game" = generals ]; then want=0x00010008; else want=0x00010004; fi
grep -q "^client: version .*, number $want\$" "$log" && r=ok || r=no; check $r "the client's version is the game's (number $want)"
grep -q 'the install is unchanged' "$log" && r=ok || r=no; check $r "the install is unchanged"
# The hidden run is llvmpipe's on any machine (the test names Mesa's EGL
# vendor file; glvnd would pick the GPU vendor's otherwise).
if [ "$variant" != display ]; then
	grep -q '^client: GL llvmpipe' "$log" && r=ok || r=no; check $r "the hidden run's GL is llvmpipe ($(sed -n 's/^client: GL \([^;]*\);.*/\1/p' "$log" | head -n 1))"
fi
if [ "$variant" = fullscreen ]; then
	grep -q '^display: the device presents [0-9]* x [0-9]* full screen; the window desktop full screen' "$log" && r=ok || r=no
	check $r "-fullscreen: the device presents full screen, the window desktop full screen"
else
	grep -q '^display: the device presents [0-9]* x [0-9]* windowed; the window windowed' "$log" && r=ok || r=no
	check $r "-win: the device presents windowed, the window windowed"
fi
if [ "$audio" = openal ]; then
	grep -q '^client: GL .*; audio OpenAL Soft$' "$log" && r=ok || r=no; check $r "the OpenAL Soft audio manager was the engine's"
fi
options=$(find "$run/home" -name Options.ini -type f 2>/dev/null | head -n 1)
[ -n "$options" ] && r=ok || r=no; check $r "Options.ini written in the scratch user data (${options:-none})"
# In the user data's Screenshots folder (W3DScreenshot names it with a
# backslash: natively a folder 'Screenshots\' and a file 'Screenshots\sshot_...'
# before batch 38b), and no file or folder named with a backslash.
shot=$(find "$run/home" -path '*/Screenshots/sshot_*.png' -type f -size +10k 2>/dev/null | head -n 1)
[ -n "$shot" ] && r=ok || r=no; check $r "the engine's screenshot written in the scratch user data's Screenshots folder (${shot:-none})"
odd=$(find "$run/home" -name '*\\*' 2>/dev/null | head -n 1)
[ -z "$odd" ] && r=ok || r=no; check $r "no file or folder named with a backslash in the user data (${odd:-none})"
[ $fail -eq 0 ] && echo "client_smoke.sh: PASS" && exit 0
exit 1
