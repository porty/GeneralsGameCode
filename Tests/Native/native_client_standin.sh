#!/bin/sh
# A stand-in for the native client: STANDIN_MODE report (default) writes
# $HOME/report.txt; write-outside exits 5 when its write to $STANDIN_OUTSIDE
# fails (a client stopping on an I/O error).
r=$HOME/report.txt
mode=${STANDIN_MODE:-report}
if [ "$mode" = write-outside ]; then
	{ echo y > "$STANDIN_OUTSIDE/y"; } 2> "$HOME/err.txt" || exit 5
	exit 0
fi
{
	echo "cwd=$(pwd)"
	echo "home=$HOME"
	echo "tmpdir=$TMPDIR"
	for a in "$@"; do echo "arg=$a"; done
	env | grep '^RTS_' | sed 's/^/env=/'
	echo "wayland=${WAYLAND_DISPLAY:-unset}"
	if { echo x > "$STANDIN_OUTSIDE/x"; } 2> "$HOME/e1"; then echo "outside=written"; else echo "outside=$(cat "$HOME/e1")"; fi
	if { echo x > "$PWD/Data/new"; } 2> "$HOME/e2"; then echo "install=written"; else echo "install=$(cat "$HOME/e2")"; fi
	if { echo x > "$HOME/data/mine"; } 2> "$HOME/e3"; then echo "scratch=written"; else echo "scratch=$(cat "$HOME/e3")"; fi
} > "$r"
touch "$STANDIN_MARK" 2> /dev/null
exit 0
