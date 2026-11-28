#!/bin/sh
# Starts the native @GAME_TITLE@ client over an existing retail install (the
# game data is not part of this package).
#
#   @LAUNCHER@ [--install DIR] [game options...]
#
# The install is the first of: --install DIR, $@INSTALL_VAR@, the directory
# saved in ${XDG_CONFIG_HOME:-~/.config}/generalsgamecode/@CONFIG_NAME@ (written
# by --install), the game data package (@DATA_PKG@, from a private
# repository: package-gamedata.sh), and Steam's default libraries. Settings, saves and replays go
# to your home directory, as the client's Windows build writes to Documents.
#
# Environment passed through to the client (see Tests/Native/tools/native_client.sh):
#   RTS_NATIVE_AUDIO       openal (the default here) or none
#   RTS_NATIVE_VIDEO       off: no movies
#   RTS_NATIVE_FONT_DIR    ':'-separated font directories
#   RTS_NATIVE_FULLSCREEN  exclusive: switch the display mode
set -eu
exe=@LIBDIR@/@EXE@
conf=${XDG_CONFIG_HOME:-$HOME/.config}/generalsgamecode/@CONFIG_NAME@

install=
if [ $# -ge 2 ] && [ "$1" = --install ]; then
	install=$2; shift 2
	[ -d "$install/Data" ] || { echo "@LAUNCHER@: no game install at '$install' (no Data folder)" >&2; exit 2; }
	install=$(cd "$install" && pwd -P)
	mkdir -p "${conf%/*}" && printf '%s\n' "$install" > "$conf"
fi
if [ -z "$install" ]; then
	saved=; [ -r "$conf" ] && saved=$(cat "$conf")
	for d in "${@INSTALL_VAR@:-}" "$saved" \
		"/usr/share/generalsgamecode/data/@DATA_NAME@" \
		"$HOME/.local/share/Steam/steamapps/common/@STEAM_DIR@" \
		"$HOME/.steam/steam/steamapps/common/@STEAM_DIR@" \
		"$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/common/@STEAM_DIR@"; do
		[ -n "$d" ] && [ -d "$d/Data" ] && { install=$d; break; }
	done
fi
if [ -z "$install" ]; then
	echo "@LAUNCHER@: no @GAME_TITLE@ install found." >&2
	echo "  Run '@LAUNCHER@ --install /path/to/the/game' once (the folder holding Data/), or set @INSTALL_VAR@." >&2
	exit 2
fi

export RTS_NATIVE_AUDIO=${RTS_NATIVE_AUDIO:-openal}
# The engine starts in its executable's directory unless told otherwise.
exec "$exe" -setCwd "$install" "$@"
