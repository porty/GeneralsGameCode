#!/bin/sh
# Runs the native W3D client (generalszh-native / generals-native, batch 38)
# over a retail install, the install read-only:
#
#   native_client.sh [options] BUILD_DIR [-- game options...]
#
# BUILD_DIR is a native build tree with RTS_BUILD_RENDER_BACKEND_GL and
# RTS_BUILD_SDL3_DEVICE on (the client is built by its native_tests target, or
# `cmake --build BUILD_DIR --target native_client_zh native_client_generals`).
#
# Options:
#   --generals          vanilla Generals (generals-native) instead of Zero Hour
#   --install DIR       the install (default: $RTS_RETAIL_ZH_DIR /
#                       $RTS_RETAIL_GENERALS_DIR, else Steam's default library)
#   --scratch DIR       HOME, XDG_* and TMPDIR of the game (Options.ini, saves,
#                       replays, screenshots land in DIR/home/...); default
#                       ./native-client-scratch; created when missing
#   --audio openal      the OpenAL Soft audio manager (RTS_NATIVE_AUDIO; needs
#                       a build with RTS_BUILD_OPENAL_AUDIO); default: none
#   --cursor os|drawn   the cursor shown by the OS (default) or drawn by the
#                       engine into the frame (RTS_NATIVE_CURSOR)
#   --frames N          close the window after N frames (a smoke run)
#   --screenshot N      the engine's screenshot at frame N (DIR/home/.../Screenshots)
#   --hidden            no visible window (SDL's offscreen driver; no display
#                       needed)
#   --fullscreen        do not add -win (the default adds it; a full-screen
#                       mode is not supported natively yet: the window stays)
#   --no-sandbox        run without bwrap: refused unless the install is not
#                       writable by this user anyway
#
# Game options are the game's command line (-xres 1024 -yres 768, -nologo,
# -mod, -noshellmap, ...). The working directory is the install (-setCwd,
# added first; the engine otherwise starts in the executable's directory). Isolation: bwrap with the whole file system as it is, the install
# bound read-only over itself (any write there fails, EROFS), the scratch
# directory writable; HOME, XDG_DATA_HOME, XDG_CONFIG_HOME, XDG_CACHE_HOME,
# XDG_STATE_HOME, XDG_RUNTIME_DIR and TMPDIR point into the scratch directory.
# The compositor's socket stays where it is: WAYLAND_DISPLAY is made an
# absolute path (libwayland accepts one), DISPLAY (X11) is kept. The install
# is listed (paths, sizes, times) before and after the run and must not change.
#
# Exit: the client's status; 77 without a display (no WAYLAND_DISPLAY or
# DISPLAY, and not --hidden) or without the install; 2 on a usage or setup
# error (no bwrap, the scratch inside the install, ...); 3 if the install
# changed.
set -u
usage="usage: native_client.sh [--generals] [--install DIR] [--scratch DIR] [--audio openal] [--cursor os|drawn] [--frames N] [--screenshot N] [--hidden] [--fullscreen] [--no-sandbox] BUILD_DIR [-- game options]"
game=zh install= scratch=./native-client-scratch audio= cursor= frames= shot= hidden=0 windowed=1 sandbox=1
while [ $# -gt 0 ]; do
	case $1 in
	--generals) game=generals; shift ;;
	--install) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; install=$2; shift 2 ;;
	--scratch) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; scratch=$2; shift 2 ;;
	--audio) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; audio=$2; shift 2 ;;
	--cursor) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; cursor=$2; shift 2 ;;
	--frames) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; frames=$2; shift 2 ;;
	--screenshot) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; shot=$2; shift 2 ;;
	--hidden) hidden=1; shift ;;
	--fullscreen) windowed=0; shift ;;
	--no-sandbox) sandbox=0; shift ;;
	-h|--help) echo "$usage"; exit 0 ;;
	-*) echo "$usage"; exit 2 ;;
	*) break ;;
	esac
done
[ $# -ge 1 ] || { echo "$usage"; exit 2; }
build=$1
shift
[ $# -eq 0 ] || { [ "$1" = "--" ] && shift; }

case $audio in ''|openal) ;; *) echo "native_client.sh: --audio takes openal"; exit 2 ;; esac
case $cursor in ''|os|drawn) ;; *) echo "native_client.sh: --cursor takes os or drawn"; exit 2 ;; esac
for n in "$frames" "$shot"; do
	case $n in ''|*[!0-9]*) [ -z "$n" ] || { echo "native_client.sh: --frames / --screenshot take a number"; exit 2; } ;; esac
done

if [ $game = zh ]; then exe=$build/Tests/Native/generalszh-native; else exe=$build/Tests/Native/generals-native; fi
[ -x "$exe" ] || { echo "native_client.sh: no client at $exe (build native_client_$game)"; exit 2; }
exe=$(cd "$(dirname "$exe")" && pwd)/$(basename "$exe")

if [ -z "$install" ]; then
	if [ $game = zh ]; then
		install=${RTS_RETAIL_ZH_DIR:-$HOME/.local/share/Steam/steamapps/common/Command & Conquer Generals - Zero Hour}
	else
		install=${RTS_RETAIL_GENERALS_DIR:-$HOME/.local/share/Steam/steamapps/common/Command and Conquer Generals}
	fi
fi
[ -d "$install/Data" ] || { echo "native_client.sh: SKIP: no install at '$install'"; exit 77; }
install=$(cd "$install" && pwd -P)

if [ $hidden -eq 0 ] && [ -z "${WAYLAND_DISPLAY:-}" ] && [ -z "${DISPLAY:-}" ]; then
	echo "native_client.sh: SKIP: no display (neither WAYLAND_DISPLAY nor DISPLAY is set; --hidden runs without one)"
	exit 77
fi

mkdir -p "$scratch" || exit 2
scratch=$(cd "$scratch" && pwd -P)
case $scratch/ in "$install"/*) echo "native_client.sh: the scratch directory lies inside the install"; exit 2 ;; esac
case $install/ in "$scratch"/*) echo "native_client.sh: the install lies inside the scratch directory"; exit 2 ;; esac
home=$scratch/home
mkdir -p "$home/data" "$home/config" "$home/cache" "$home/state" "$home/runtime" "$home/tmp" || exit 2
chmod 700 "$home/runtime"

# The compositor's socket, absolute, before XDG_RUNTIME_DIR moves.
wayland=
if [ $hidden -eq 0 ] && [ -n "${WAYLAND_DISPLAY:-}" ]; then
	case $WAYLAND_DISPLAY in
	/*) wayland=$WAYLAND_DISPLAY ;;
	*) wayland=${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/$WAYLAND_DISPLAY ;;
	esac
	[ -S "$wayland" ] || { echo "native_client.sh: no Wayland socket at $wayland"; wayland=; }
fi

listing() {
	find "$install" -printf '%P\t%s\t%T@\t%y\n' 2>/dev/null | LC_ALL=C sort
}
before=$(listing)

# The engine starts in its executable's directory unless told otherwise (as
# on Windows): -setCwd the install.
set -- -setCwd "$install" "$@"
[ $windowed -eq 0 ] || set -- -win "$@"

run() {
	# (env -u keeps the variables named out of the game's environment.)
	if [ $hidden -eq 1 ]; then
		set -- env -u WAYLAND_DISPLAY -u DISPLAY SDL_VIDEO_DRIVER=offscreen RTS_NATIVE_HIDDEN_WINDOW=1 "$@"
	elif [ -n "$wayland" ]; then
		set -- env WAYLAND_DISPLAY="$wayland" "$@"
	fi
	[ -z "$audio" ] || set -- env RTS_NATIVE_AUDIO="$audio" "$@"
	[ -z "$cursor" ] || set -- env RTS_NATIVE_CURSOR="$cursor" "$@"
	[ -z "$frames" ] || set -- env RTS_NATIVE_CLIENT_FRAMES="$frames" "$@"
	[ -z "$shot" ] || set -- env RTS_NATIVE_CLIENT_SCREENSHOT="$shot" "$@"
	set -- env HOME="$home" XDG_DATA_HOME="$home/data" XDG_CONFIG_HOME="$home/config" XDG_CACHE_HOME="$home/cache" \
		XDG_STATE_HOME="$home/state" XDG_RUNTIME_DIR="$home/runtime" TMPDIR="$home/tmp" "$@"
	if [ $sandbox -eq 1 ]; then
		command -v bwrap > /dev/null 2>&1 || { echo "native_client.sh: no bwrap (--no-sandbox runs without one if the install is read-only anyway)"; return 2; }
		bwrap --dev-bind / / --ro-bind "$install" "$install" --bind "$scratch" "$scratch" --chdir "$install" --die-with-parent -- "$@"
	else
		if [ -w "$install" ] || [ -w "$install/Data" ]; then
			echo "native_client.sh: --no-sandbox refused: the install is writable by this user"
			return 2
		fi
		(cd "$install" && "$@")
	fi
}
echo "native_client.sh: $exe in $install (read-only), user data in $home"
run "$exe" "$@"
status=$?
# A shell's (and bwrap's) status of a process a signal ended: 128 + the signal.
if [ $status -gt 128 ] && [ $status -lt 160 ]; then
	sig=$((status - 128))
	echo "native_client.sh: the client died of signal $sig (SIG$(kill -l $sig 2>/dev/null || echo '?'))"
fi
after=$(listing)
if [ "$before" != "$after" ]; then
	echo "native_client.sh: FAIL: the install changed during the run"
	exit 3
fi
echo "native_client.sh: the install is unchanged; exit $status"
exit $status
