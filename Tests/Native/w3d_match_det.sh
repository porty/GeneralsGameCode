#!/bin/sh
# The W3D client's match in lockstep, three times (batch 39b; Astra's review
# of batch 39): its logic does not depend on how the client draws.
#
#   w3d_match_det.sh zh|generals EXE ROOT
#
# The environment names the match (RTS_W3D_MATCH=skirmish, the factions,
# start positions, seed, RTS_W3D_MATCH_LOCKSTEP=1: every click with logic
# paused, at a logic frame the simulation decides; Headless/w3d_match.cpp).
# Runs a and b: hidden, the engine's own window size; run c: the window
# shown (SDL's offscreen driver), 1024 x 768 (the back buffer stretched over
# it), three client frames more after every logic frame. Each run writes its
# logic CRCs (every REPLAY_CRC_INTERVAL frames) and its commands' logic
# frames (RTS_W3D_MATCH_CRC_FILE); all of them must be equal, each run must
# pass (run d: below). 77 when the install is absent.
set -u
game=$1 exe=$2 root=$3
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$root" || exit 2
fail=0
check() {
	if [ "$1" = ok ]; then echo "w3d_match_det.sh: ok   $2"; else echo "w3d_match_det.sh: FAIL $2"; fail=1; fi
}
run() {
	tag=$1
	shift
	dir=$root/$tag
	rm -rf "$dir"
	mkdir -p "$dir" || exit 2
	env RTS_W3D_MATCH_CRC_FILE="$dir/crc.txt" "$@" sh "$here/retail.sh" "$game" "$exe" "$dir" init --frames 300 > "$root/$tag.log" 2>&1
	status=$?
	sed "s/^/[$tag] /" "$root/$tag.log"
	[ $status -eq 77 ] && { echo "w3d_match_det.sh: skipped (77)"; exit 77; }
	[ $status -eq 0 ] && r=ok || r=no
	check $r "run $tag passes (status $status)"
}
run a
run b
run c RTS_W3D_MATCH_CLIENT_FRAMES=3 RTS_W3D_MATCH_WINDOW=1024x768 RTS_W3D_SHOWN_WINDOW=1
# Run d (batch 43): the display changed during the match (full screen over
# the offscreen display with the back buffer stretched, 1024 x 768 and back,
# windowed again; w3d_match.cpp, RTS_W3D_MATCH_DISPLAY_CHANGES), the window
# shown, 800 x 600 one of the display's modes.
# Not on macOS (batch 53): it needs SDL's offscreen display, which has no
# OpenGL there (a real display would be switched).
displays=1
[ "$(uname -s)" = Darwin ] && displays=0
if [ $displays -eq 1 ]; then
run d RTS_W3D_MATCH_DISPLAY_CHANGES=1 RTS_W3D_SHOWN_WINDOW=1 RTS_W3D_TEST_DISPLAY_MODES=800x600
changes=$(grep -c 'match: ok   display change' "$root/d.log" 2>/dev/null || echo 0)
[ "$changes" -eq 4 ] && r=ok || r=no
check $r "run d changed the display four times during the match ($changes)"
else
	echo "w3d_match_det.sh: note: run d (display changes) is not run on macOS"
fi
crcs=$(grep -c '^crc: ' "$root/a/crc.txt" 2>/dev/null || echo 0)
commands=$(grep -c '^command: ' "$root/a/crc.txt" 2>/dev/null || echo 0)
[ "$crcs" -ge 10 ] && [ "$commands" -ge 5 ] && r=ok || r=no
check $r "run a wrote its logic CRCs and commands ($crcs CRCs, $commands commands)"
for other in b c; do
	if cmp -s "$root/a/crc.txt" "$root/$other/crc.txt"; then
		check ok "run $other's logic CRCs and command frames equal run a's"
	else
		check no "run $other's logic CRCs and command frames equal run a's"
		diff "$root/a/crc.txt" "$root/$other/crc.txt" | head -20
	fi
done
if [ $displays -eq 1 ]; then
# Run d: the logic CRCs equal run a's, and its commands at the same logic
# frames; a command's ground point may differ (a resolution's round trip
# leaves the tactical view a pixel shorter: Display::setDisplayMode scales
# the view's size with truncation, the engine's own rule, so the same
# clicked pixel can name a point a unit away; client-side, not logic).
if [ "$(grep '^crc: ' "$root/a/crc.txt" 2>/dev/null)" = "$(grep '^crc: ' "$root/d/crc.txt" 2>/dev/null)" ] && [ -n "$(grep '^crc: ' "$root/d/crc.txt" 2>/dev/null)" ]; then
	check ok "run d's logic CRCs equal run a's (the display changed four times)"
else
	check no "run d's logic CRCs equal run a's (the display changed four times)"
	diff "$root/a/crc.txt" "$root/d/crc.txt" | head -20
fi
frames_of() { sed -n 's/^command: frame \([0-9]*\) \([a-z]*\).*/\1 \2/p' "$1"; }
if [ "$(frames_of "$root/a/crc.txt")" = "$(frames_of "$root/d/crc.txt")" ]; then
	check ok "run d's commands at run a's logic frames"
else
	check no "run d's commands at run a's logic frames"
fi
cmp -s "$root/a/crc.txt" "$root/d/crc.txt" || { echo "w3d_match_det.sh: note: run d's command lines differ from run a's in their points:"; diff "$root/a/crc.txt" "$root/d/crc.txt" | head -10; }
fi
[ $fail -eq 0 ] && echo "w3d_match_det.sh: PASS" && exit 0
exit 1
