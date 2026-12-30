#!/bin/sh
# Runs the native W3D client (generalszh-native / generals-native, batch 38;
# the sandbox made strict in batch 38b) over a retail install, the install
# and everything else outside the scratch directory read-only:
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
#                       ./native-client-scratch; created when missing (never
#                       inside the install, nor the install inside it)
#   --audio openal      the OpenAL Soft audio manager (RTS_NATIVE_AUDIO; needs
#                       a build with RTS_BUILD_OPENAL_AUDIO); default: none
#   --cursor os|drawn   the cursor shown by the OS (default) or drawn by the
#                       engine into the frame (RTS_NATIVE_CURSOR)
#   --font-dir DIR      the directories (':'-separated) searched for the text's
#                       TrueType files instead of the built-in list
#                       (RTS_NATIVE_FONT_DIR; batch 41: Arial / Times New
#                       Roman / Courier New, else the Liberation fonts; the
#                       built-in list under the launcher is the scratch
#                       HOME's fonts, then $XDG_DATA_DIRS' (/usr/share/fonts));
#                       relative ones from the current directory (made
#                       absolute before the client starts in the install), a
#                       warning for one the client takes no font from (its
#                       own search: BUILD_DIR's native_font_probe)
#   --font bitmap       the shim's built-in bitmap font for all text
#                       (RTS_NATIVE_FONT)
#   --movies off        no movies (RTS_NATIVE_VIDEO=off: the intro and the
#                       other movies are skipped as when they cannot be
#                       opened); the default plays them in a build with
#                       RTS_BUILD_FFMPEG_VIDEO (batch 42; the intro: the game
#                       option -nologo skips it, ESC skips a movie)
#   --video-log         a line per movie opened, refused and closed on stdout
#                       (RTS_NATIVE_VIDEO_LOG)
#   --frames N          close the window after N frames (a smoke run)
#   --screenshot N      the engine's screenshot at frame N (DIR/home/.../Screenshots)
#   --raise N:WHAT      at frame N the client raises signal WHAT (a number) or
#                       the fault WHAT (segv, fpe, ill, trap, stack-thread), or
#                       exits with exit=S (tests of its fatal-signal report
#                       and of this script's status line, RTS_NATIVE_CLIENT_RAISE)
#   --hidden            no visible window (SDL's offscreen driver; no display
#                       needed)
#   --fullscreen        full screen: -fullscreen instead of -win (the
#                       default adds -win); a borderless window over the
#                       display at the desktop's mode, the game's resolution
#                       stretched over it (batch 43)
#   --exclusive         full screen with the display switched to the game's
#                       resolution when the display has that mode, else as
#                       --fullscreen (RTS_NATIVE_FULLSCREEN=exclusive; on
#                       Wayland SDL emulates the mode by scaling)
#   --no-sandbox        run without the sandbox: refused unless no file or folder of
#                       the install is writable by this user (find -writable)
#
# Game options are the game's command line (-xres 1024 -yres 768, -nologo,
# -mod, -noshellmap, ...). The working directory is the install (-setCwd,
# added first; the engine otherwise starts in the executable's directory).
#
# Isolation (bwrap): the whole file system bound read-only (--ro-bind / /),
# a new /dev and /proc, the GPU's device nodes (/dev/dri, /dev/nvidia*), and
# the scratch directory the only writable place: any write elsewhere fails
# (EROFS). HOME, XDG_DATA_HOME, XDG_CONFIG_HOME, XDG_CACHE_HOME,
# XDG_STATE_HOME, XDG_RUNTIME_DIR and TMPDIR point into the scratch directory.
# What stays reachable read-only (connecting to a socket is not a write): the
# compositor's socket (WAYLAND_DISPLAY made an absolute path), X11's
# (DISPLAY kept; XAUTHORITY set to the real ~/.Xauthority when unset, since
# HOME moves), and the sound server's in the real runtime directory
# (PULSE_SERVER and PIPEWIRE_RUNTIME_DIR set to it when unset and the socket
# is there). Output paths taken from the environment are refused (the
# engine's RTS_CRC_DUMP_PREFIX, RTS_REGISTRY_FILE and the test driver's
# RTS_HEADLESS_RUN_DIR, RTS_ISOLATION_TEST_WRITE, RTS_ASSET_BASELINE_RECORD:
# exit 2), the libraries' cache and log paths dropped (MESA_SHADER_CACHE_DIR,
# MESA_GLSL_CACHE_DIR, __GL_SHADER_DISK_CACHE_PATH, ALSOFT_LOGFILE: their
# defaults lie under XDG_CACHE_HOME / HOME, in the scratch directory), and
# every other inherited RTS_* variable left out (the launcher sets its own).
#
# The scratch directory is resolved (symbolic links of its existing part
# followed: realpath -m) and checked against the install before anything is
# created; its home/ folders must not be symbolic links (a link out of the
# scratch directory would carry the setup's writes out of it), and they are
# made inside the same sandbox as the game. The install is listed (paths,
# sizes, times) before and after the run and must not change.
#
# Without bwrap (none installed, or --no-sandbox) the client runs only when
# no file or folder of the install is writable by this user; writes outside
# the scratch directory are then not prevented.
#
# macOS (batch 53): the sandbox is sandbox-exec's (macos_sandbox.sh beside
# this script: no writes outside the scratch directory and /dev; the network
# open), or the caller's when it runs in macos_sandbox.sh already
# (RTS_MACOS_SANDBOX: the scratch directory must lie in it). The default
# install is ~/Games' (then Steam's); --hidden is a hidden window of the Cocoa
# driver (SDL's offscreen driver has no OpenGL there); no display check.
#
# Exit: the client's status; 77 without a display (no WAYLAND_DISPLAY or
# DISPLAY, and not --hidden) or without the install; 2 on a usage or setup
# error (the scratch directory and the install overlapping, a link in the
# scratch directory, an output path in the environment, a writable install
# without bwrap, ...); 3 if the install changed.
# RTS_NATIVE_CLIENT_BWRAP names the bwrap to run (tests: a missing one; on
# macOS any value: no sandbox).
set -u
usage="usage: native_client.sh [--generals] [--install DIR] [--scratch DIR] [--audio openal] [--cursor os|drawn] [--font-dir DIR] [--font bitmap] [--movies off] [--video-log] [--frames N] [--screenshot N] [--raise N:WHAT] [--hidden] [--fullscreen] [--exclusive] [--no-sandbox] BUILD_DIR [-- game options]"
game=zh install= scratch=./native-client-scratch audio= cursor= fontdir= font= movies= videolog=0 frames= shot= raise= hidden=0 windowed=1 exclusive=0 sandbox=1
bwrap=${RTS_NATIVE_CLIENT_BWRAP:-bwrap}
mac=0
[ "$(uname)" = Darwin ] && mac=1
outer=${RTS_MACOS_SANDBOX:-}
macbox=$(cd "$(dirname "$0")" && pwd)/macos_sandbox.sh
# realpath -m: absolute, the links of the existing part resolved, the rest
# need not exist. macOS's realpath has no -m.
absolute() {
	if [ $mac -eq 0 ]; then realpath -m -- "$1"; return; fi
	p=$1 rest=
	case $p in /*) ;; *) p=$(pwd -P)/$p ;; esac
	while [ ! -d "$p" ]; do
		[ ! -e "$p" ] && [ ! -L "$p" ] || return 1
		case $(basename "$p") in .) ;; ..) return 1 ;; *) rest=/$(basename "$p")$rest ;; esac
		p=$(dirname "$p")
	done
	p=$(cd "$p" && pwd -P) || return 1
	printf '%s\n' "${p%/}$rest"
}
while [ $# -gt 0 ]; do
	case $1 in
	--generals) game=generals; shift ;;
	--install) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; install=$2; shift 2 ;;
	--scratch) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; scratch=$2; shift 2 ;;
	--audio) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; audio=$2; shift 2 ;;
	--cursor) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; cursor=$2; shift 2 ;;
	--font-dir) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; fontdir=$2; shift 2 ;;
	--font) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; font=$2; shift 2 ;;
	--movies) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; movies=$2; shift 2 ;;
	--video-log) videolog=1; shift ;;
	--frames) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; frames=$2; shift 2 ;;
	--screenshot) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; shot=$2; shift 2 ;;
	--raise) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; raise=$2; shift 2 ;;
	--hidden) hidden=1; shift ;;
	--fullscreen) windowed=0; shift ;;
	--exclusive) windowed=0; exclusive=1; shift ;;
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
case $font in ''|bitmap) ;; *) echo "native_client.sh: --font takes bitmap"; exit 2 ;; esac
case $movies in ''|off) ;; *) echo "native_client.sh: --movies takes off"; exit 2 ;; esac
for n in "$frames" "$shot"; do
	case $n in ''|*[!0-9]*) [ -z "$n" ] || { echo "native_client.sh: --frames / --screenshot take a number"; exit 2; } ;; esac
done
# --font-dir's directories made absolute here (batch 41b, the review: the
# client runs in the install, -setCwd and bwrap's --chdir, so a relative one
# named a directory of the install), each warned about when the client would
# take no font from it. Batch 41c (the review of 41b: a find of the script's
# own disagreed with the client's search, which follows links, skips hidden
# directories and knows only its file names): the client's own search
# answers, BUILD_DIR's native_font_probe (Tests/Native/font_probe.cpp, built
# with the client) run over each directory alone, then over the whole list
# (the faces it gives printed; Arial without a file warned about).
probe=$build/Tests/Native/native_font_probe
if [ -n "$fontdir" ]; then
	command -v realpath > /dev/null 2>&1 || { echo "native_client.sh: needs realpath (coreutils)"; exit 2; }
	[ -x "$probe" ] || echo "native_client.sh: warning: no $probe (build native_font_probe): --font-dir not checked"
	resolved=
	rest=$fontdir:
	while [ -n "$rest" ]; do
		d=${rest%%:*}
		rest=${rest#*:}
		[ -n "$d" ] || continue
		a=$(absolute "$d") || { echo "native_client.sh: --font-dir: $d cannot be resolved"; exit 2; }
		if [ ! -d "$a" ]; then
			echo "native_client.sh: warning: --font-dir $d ($a) is no directory: no font from it"
		elif [ -x "$probe" ] && ! RTS_NATIVE_FONT_DIR=$a RTS_NATIVE_FONT= "$probe" 2> /dev/null | grep -q '^font: .*: /'; then
			echo "native_client.sh: warning: --font-dir $d ($a) holds no font the client uses (Arial, Times New Roman, Courier New or" \
				"Tahoma by their Windows file names, or the Liberation or Croscore fonts; hidden directories are skipped): no font from it"
		fi
		resolved=${resolved:+$resolved:}$a
	done
	fontdir=$resolved
	[ -n "$fontdir" ] || { echo "native_client.sh: --font-dir names no directory"; exit 2; }
	if [ -x "$probe" ]; then
		faces=$(RTS_NATIVE_FONT_DIR=$fontdir RTS_NATIVE_FONT=$font "$probe" 2> /dev/null)
		printf '%s\n' "$faces" | sed -n 's/^font: /native_client.sh: --font-dir: /p'
		printf '%s\n' "$faces" | grep -q '^font: Arial 400: /' || [ "$font" = bitmap ] ||
			echo "native_client.sh: warning: --font-dir gives Arial no file: the client's text in the bitmap font"
	fi
fi

# Output paths from the environment: refused (the game must write only into
# the scratch directory; under bwrap such a write would fail anyway).
for v in RTS_CRC_DUMP_PREFIX RTS_REGISTRY_FILE RTS_HEADLESS_RUN_DIR RTS_ISOLATION_TEST_WRITE RTS_ASSET_BASELINE_RECORD; do
	val=$(printenv "$v" 2> /dev/null) || val=
	if [ -n "$val" ]; then
		echo "native_client.sh: $v is set ('$val'): an output path from the environment is refused (unset it)"
		exit 2
	fi
done

if [ $game = zh ]; then exe=$build/Tests/Native/generalszh-native; else exe=$build/Tests/Native/generals-native; fi
[ -x "$exe" ] || { echo "native_client.sh: no client at $exe (build native_client_$game)"; exit 2; }
exe=$(cd "$(dirname "$exe")" && pwd)/$(basename "$exe")

if [ -z "$install" ] && [ $mac -eq 1 ]; then
	if [ $game = zh ]; then install=${RTS_RETAIL_ZH_DIR:-} name="Command & Conquer Generals - Zero Hour"
	else install=${RTS_RETAIL_GENERALS_DIR:-} name="Command and Conquer Generals"; fi
	for d in "$HOME/Games" "$HOME/Library/Application Support/Steam/steamapps/common"; do
		[ -n "$install" ] || { [ -d "$d/$name/Data" ] && install=$d/$name; }
	done
	[ -n "$install" ] || install=$HOME/Games/$name
elif [ -z "$install" ]; then
	if [ $game = zh ]; then
		install=${RTS_RETAIL_ZH_DIR:-$HOME/.local/share/Steam/steamapps/common/Command & Conquer Generals - Zero Hour}
	else
		install=${RTS_RETAIL_GENERALS_DIR:-$HOME/.local/share/Steam/steamapps/common/Command and Conquer Generals}
	fi
fi
[ -d "$install/Data" ] || { echo "native_client.sh: SKIP: no install at '$install'"; exit 77; }
install=$(cd "$install" && pwd -P)

if [ $mac -eq 0 ] && [ $hidden -eq 0 ] && [ -z "${WAYLAND_DISPLAY:-}" ] && [ -z "${DISPLAY:-}" ]; then
	echo "native_client.sh: SKIP: no display (neither WAYLAND_DISPLAY nor DISPLAY is set; --hidden runs without one)"
	exit 77
fi

# The scratch directory, resolved and checked before anything is created.
command -v realpath > /dev/null 2>&1 || { echo "native_client.sh: needs realpath (coreutils)"; exit 2; }
scratch=$(absolute "$scratch") || { echo "native_client.sh: the scratch directory cannot be resolved"; exit 2; }
case $scratch/ in "$install"/*) echo "native_client.sh: the scratch directory lies inside the install ($scratch)"; exit 2 ;; esac
case $install/ in "$scratch"/*) echo "native_client.sh: the install lies inside the scratch directory ($scratch)"; exit 2 ;; esac
home=$scratch/home
subdirs="home home/data home/config home/cache home/state home/runtime home/tmp"
for d in $subdirs; do
	if [ -L "$scratch/$d" ]; then
		echo "native_client.sh: $scratch/$d is a symbolic link (refused: the setup's writes would follow it)"
		exit 2
	fi
	if [ -e "$scratch/$d" ] && [ ! -d "$scratch/$d" ]; then
		echo "native_client.sh: $scratch/$d is not a directory"
		exit 2
	fi
done

# Whether bwrap runs here at all (a missing one, or user namespaces off).
havebwrap=0
if [ $sandbox -eq 1 ] && command -v "$bwrap" > /dev/null 2>&1 && "$bwrap" --ro-bind / / -- true > /dev/null 2>&1; then
	havebwrap=1
fi
# macOS: sandbox-exec, or the sandbox this script already runs in (which must
# hold the scratch directory; that the install is not writable is checked
# below: access(2) answers for the sandbox).
havemacbox=0
if [ $mac -eq 1 ] && [ $sandbox -eq 1 ] && [ -z "$outer" ] && [ -z "${RTS_NATIVE_CLIENT_BWRAP:-}" ]; then
	/usr/bin/sandbox-exec -p '(version 1)(allow default)' /usr/bin/true > /dev/null 2>&1 && [ -f "$macbox" ] && havemacbox=1
elif [ $mac -eq 1 ] && [ -n "$outer" ]; then
	case $scratch/ in "$outer"/*) ;; *) echo "native_client.sh: the scratch directory lies outside the caller's sandbox ($outer)"; exit 2 ;; esac
fi
if [ $havebwrap -eq 0 ] && [ $havemacbox -eq 0 ]; then
	# Without a sandbox only an install this user cannot write anywhere.
	if [ $mac -eq 1 ]; then
		writable=$(find "$install" -exec sh -c 'for f; do [ ! -w "$f" ] || { printf "%s\n" "$f"; exit; }; done' sh {} + 2> /dev/null | head -n 1)
	else
		writable=$(find "$install" -writable -print 2> /dev/null | head -n 1)
	fi
	if ! find "$install" > /dev/null 2>&1; then
		echo "native_client.sh: refused without bwrap: parts of the install cannot be listed (their writability unknown)"
		exit 2
	fi
	if [ -n "$writable" ]; then
		if [ $sandbox -eq 1 ]; then
			[ $mac -eq 0 ] || bwrap="sandbox-exec"
			echo "native_client.sh: no usable bwrap ($bwrap), and the install is writable by this user ($writable): refused"
		else
			echo "native_client.sh: --no-sandbox refused: the install is writable by this user ($writable)"
		fi
		exit 2
	fi
	[ $mac -eq 1 ] && [ -n "$outer" ] && echo "native_client.sh: in the caller's sandbox: writes only in $outer" ||
	echo "native_client.sh: no sandbox: the install is read-only for this user; writes elsewhere are not prevented"
fi

# The scratch directory itself (its parents too); then, in the sandbox, its folders.
mkdir -p -- "$scratch" || exit 2
[ "$(cd "$scratch" && pwd -P)" = "$scratch" ] || { echo "native_client.sh: the scratch directory moved while it was made"; exit 2; }
setup() {
	cd "$scratch" || exit 2
	mkdir -p $subdirs || exit 2
	chmod 700 home/runtime || exit 2
}
if [ $havebwrap -eq 1 ]; then
	"$bwrap" --ro-bind / / --dev /dev --bind "$scratch" "$scratch" --die-with-parent -- \
		sh -c "cd \"\$1\" && mkdir -p $subdirs && chmod 700 home/runtime" sh "$scratch" \
		|| { echo "native_client.sh: the scratch directory's folders could not be made in the sandbox"; exit 2; }
elif [ $havemacbox -eq 1 ]; then
	sh "$macbox" --network "$scratch" sh -c "cd \"\$1\" && mkdir -p $subdirs && chmod 700 home/runtime" sh "$scratch" \
		|| { echo "native_client.sh: the scratch directory's folders could not be made in the sandbox"; exit 2; }
else
	(setup) || exit 2
fi

# The compositor's socket, absolute, before XDG_RUNTIME_DIR moves; X11's
# authority file, before HOME moves; the sound server's socket.
# The session's runtime directory: $XDG_RUNTIME_DIR, else (or when the
# socket is not there: a caller may have pointed XDG_RUNTIME_DIR elsewhere,
# as ctest does for the instance lock) /run/user/UID.
session=/run/user/$(id -u)
runtime=${XDG_RUNTIME_DIR:-$session}
wayland=
nowayland=0
if [ $hidden -eq 0 ] && [ -n "${WAYLAND_DISPLAY:-}" ]; then
	case $WAYLAND_DISPLAY in
	/*) wayland=$WAYLAND_DISPLAY ;;
	*) wayland=$runtime/$WAYLAND_DISPLAY
	   [ -S "$wayland" ] || wayland=$session/$WAYLAND_DISPLAY ;;
	esac
	if [ ! -S "$wayland" ]; then
		# A name resolving nowhere is not passed on (SDL would look for it in
		# the scratch runtime directory): X11, if DISPLAY is set.
		echo "native_client.sh: no Wayland socket for '$WAYLAND_DISPLAY' (looked in $runtime and $session)"
		wayland=
		nowayland=1
	fi
fi
xauthority=${XAUTHORITY:-}
if [ $hidden -eq 0 ] && [ -n "${DISPLAY:-}" ] && [ -z "$xauthority" ] && [ -r "$HOME/.Xauthority" ]; then
	xauthority=$HOME/.Xauthority
fi
pulse=${PULSE_SERVER:-}
pipewire=${PIPEWIRE_RUNTIME_DIR:-}
for r in "$runtime" "$session"; do
	[ -n "$pulse" ] || { [ -S "$r/pulse/native" ] && pulse=unix:$r/pulse/native; }
	[ -n "$pipewire" ] || { [ -S "$r/pipewire-0" ] && pipewire=$r; }
done

listing() {
	if [ $mac -eq 1 ]; then
		find "$install" -exec stat -f '%N %z %Fm %HT' {} + 2>/dev/null | LC_ALL=C sort
		return
	fi
	find "$install" -printf '%P\t%s\t%T@\t%y\n' 2>/dev/null | LC_ALL=C sort
}
before=$(listing)

# The engine starts in its executable's directory unless told otherwise (as
# on Windows): -setCwd the install.
set -- -setCwd "$install" "$@"
if [ $windowed -eq 1 ]; then set -- -win "$@"; else set -- -fullscreen "$@"; fi

# Every inherited RTS_* variable, and the libraries' output paths, left out.
dropped=$(env | sed -n 's/^\(RTS_[A-Za-z0-9_]*\)=.*/\1/p')

run() {
	set -- "$exe" "$@"
	# (env -u keeps the variables named out of the game's environment.)
	if [ $hidden -eq 1 ] && [ $mac -eq 1 ]; then
		set -- env SDL_VIDEO_DRIVER=cocoa SDL_MAC_BACKGROUND_APP=1 RTS_NATIVE_HIDDEN_WINDOW=1 "$@"
	elif [ $hidden -eq 1 ]; then
		set -- env -u WAYLAND_DISPLAY -u DISPLAY SDL_VIDEO_DRIVER=offscreen RTS_NATIVE_HIDDEN_WINDOW=1 "$@"
	else
		[ -z "$wayland" ] || set -- env WAYLAND_DISPLAY="$wayland" "$@"
		[ $nowayland -eq 0 ] || set -- env -u WAYLAND_DISPLAY "$@"
		[ -z "$xauthority" ] || set -- env XAUTHORITY="$xauthority" "$@"
	fi
	[ -z "$pulse" ] || set -- env PULSE_SERVER="$pulse" "$@"
	[ -z "$pipewire" ] || set -- env PIPEWIRE_RUNTIME_DIR="$pipewire" "$@"
	[ -z "$audio" ] || set -- env RTS_NATIVE_AUDIO="$audio" "$@"
	[ -z "$cursor" ] || set -- env RTS_NATIVE_CURSOR="$cursor" "$@"
	[ $exclusive -eq 0 ] || set -- env RTS_NATIVE_FULLSCREEN=exclusive "$@"
	[ -z "$fontdir" ] || set -- env RTS_NATIVE_FONT_DIR="$fontdir" "$@"
	[ -z "$font" ] || set -- env RTS_NATIVE_FONT="$font" "$@"
	[ -z "$movies" ] || set -- env RTS_NATIVE_VIDEO="$movies" "$@"
	[ $videolog -eq 0 ] || set -- env RTS_NATIVE_VIDEO_LOG=1 "$@"
	[ -z "$frames" ] || set -- env RTS_NATIVE_CLIENT_FRAMES="$frames" "$@"
	[ -z "$shot" ] || set -- env RTS_NATIVE_CLIENT_SCREENSHOT="$shot" "$@"
	[ -z "$raise" ] || set -- env RTS_NATIVE_CLIENT_RAISE="$raise" "$@"
	set -- env RTS_NATIVE_CLIENT_SIGNAL_FILE="$marker" "$@"
	set -- env HOME="$home" XDG_DATA_HOME="$home/data" XDG_CONFIG_HOME="$home/config" XDG_CACHE_HOME="$home/cache" \
		XDG_STATE_HOME="$home/state" XDG_RUNTIME_DIR="$home/runtime" TMPDIR="$home/tmp" "$@"
	set -- env -u MESA_SHADER_CACHE_DIR -u MESA_GLSL_CACHE_DIR -u __GL_SHADER_DISK_CACHE_PATH -u ALSOFT_LOGFILE "$@"
	for v in $dropped; do
		set -- env -u "$v" "$@"
	done
	if [ $havebwrap -eq 1 ]; then
		set -- --bind "$scratch" "$scratch" --chdir "$install" --die-with-parent -- "$@"
		for node in /dev/dri /dev/nvidia0 /dev/nvidia1 /dev/nvidia2 /dev/nvidia3 /dev/nvidiactl /dev/nvidia-modeset /dev/nvidia-uvm \
			/dev/nvidia-uvm-tools /dev/nvidia-caps; do
			[ -e "$node" ] && set -- --dev-bind "$node" "$node" "$@"
		done
		"$bwrap" --ro-bind / / --dev /dev --proc /proc "$@"
	elif [ $havemacbox -eq 1 ]; then
		(cd "$install" && TMPDIR=$home/tmp sh "$macbox" --network "$scratch" "$@")
	else
		(cd "$install" && "$@")
	fi
}
# The client's fatal-signal report writes "SIGNAL N NAME" here (FatalSignal.h):
# the evidence that a signal ended it. A shell's (and bwrap's) status of a
# process a signal ended is 128 + the signal, which an exit(128 + N) gives too.
marker=$home/fatal-signal
if [ -L "$marker" ] || { [ -e "$marker" ] && [ ! -f "$marker" ]; }; then
	echo "native_client.sh: $marker is not a regular file (refused)"
	exit 2
fi
rm -f -- "$marker"
echo "native_client.sh: $exe in $install (read-only), user data in $home"
run "$@"
status=$?
if [ $status -gt 128 ] && [ $status -lt 160 ]; then
	sig=$((status - 128))
	name=SIG$(kill -l $sig 2>/dev/null || echo '?')
	reported=
	[ -f "$marker" ] && [ ! -L "$marker" ] && reported=$(sed -n 's/^SIGNAL \([0-9]*\) .*/\1/p' "$marker" | head -n 1)
	if [ "$reported" = "$sig" ]; then
		echo "native_client.sh: the client was killed by signal $sig ($name; its fatal-signal report says so); exit status $status"
	else
		echo "native_client.sh: the client ended with exit status $status (128 + $sig: $name if a signal ended it; the client's fatal-signal report recorded none: an exit($status), or a signal it cannot report such as SIGKILL)"
	fi
elif [ $status -ne 0 ]; then
	echo "native_client.sh: the client ended with exit status $status"
fi
after=$(listing)
if [ "$before" != "$after" ]; then
	echo "native_client.sh: FAIL: the install changed during the run"
	exit 3
fi
echo "native_client.sh: the install is unchanged; exit $status"
exit $status
