#!/bin/sh
# The VC6 build of this source (scripts/docker-build.sh; build/docker) plays
# one recording headless under Wine, in bwrap: / read-only, only RUNDIR
# writable, no network (--unshare-net), no display and no sound (Wine's null
# graphics and audio drivers). Batch 51e, from batch 44's scratch script.
#
#   vc6_wine_replay.sh GAME EXE RUNDIR REPLAY [game options...]
#
# GAME zh or generals; EXE generalszh.exe or generalsv.exe; REPLAY a .rep
# file. The install is $RTS_RETAIL_ZH_DIR / $RTS_RETAIL_GENERALS_DIR (read
# only: RUNDIR/game holds links to its files and a copy of EXE). The maps of
# GeneralsReplays (the submodule beside this script's tree) go into the
# prefix's user Maps folder, and with MAPS=DIR the map folders in DIR too.
# RTS_REPLAY_CRC_LOG=1 makes a build with -DRTS_DEBUG_CRC_WORD_DUMP=ON print
# "crc check: frame F computed C recorded R" for each CRC message (see
# vc6_replays.sh); RTS_CRC_DUMP_* pass through. TMO is the
# time limit in seconds (default 3600). The first run in a RUNDIR makes its
# Wine prefix (wineboot). WINEDEBUG defaults to -all.
# Exit: the game's (0 played; 124 timed out), 2 on a setup error.
set -u
[ $# -ge 4 ] || { sed -n '2,19p' "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
game=$1 exe=$2 run=$3 rep=$4; shift 4
case $game in
zh) inst=${RTS_RETAIL_ZH_DIR:-} exename=generalszh.exe ud="Command and Conquer Generals Zero Hour Data" sub=GeneralsZH/1.04 ;;
generals) inst=${RTS_RETAIL_GENERALS_DIR:-} exename=generalsv.exe ud="Command and Conquer Generals Data" sub=Generals/1.08 ;;
*) echo "vc6_wine_replay.sh: GAME is zh or generals"; exit 2 ;;
esac
[ -n "$inst" ] && [ -d "$inst" ] || { echo "vc6_wine_replay.sh: no install (RTS_RETAIL_ZH_DIR / RTS_RETAIL_GENERALS_DIR)"; exit 2; }
[ -f "$exe" ] && [ -f "$rep" ] || { echo "vc6_wine_replay.sh: no '$exe' or no '$rep'"; exit 2; }
command -v wine > /dev/null && command -v bwrap > /dev/null || { echo "vc6_wine_replay.sh: needs wine and bwrap"; exit 2; }
mkdir -p "$run" && run=$(cd "$run" && pwd -P) || exit 2
[ "$run" != / ] && [ "$run" != "$HOME" ] || { echo "vc6_wine_replay.sh: refusing RUNDIR '$run'"; exit 2; }
sb() {
	bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --bind "$run" "$run" --unshare-net --unshare-pid --die-with-parent --chdir "$run" -- \
		env -i PATH=/usr/bin:/bin USER="$(id -un)" LANG=C HOME="$run/home" XDG_CONFIG_HOME="$run/home/.config" XDG_DATA_HOME="$run/home/.local/share" \
		XDG_CACHE_HOME="$run/home/.cache" XDG_RUNTIME_DIR="$run/home/runtime" TMPDIR="$run/tmp" WINEPREFIX="$run/wineprefix" WINEDEBUG="${WINEDEBUG:--all}" \
		${RTS_REPLAY_CRC_LOG:+RTS_REPLAY_CRC_LOG=1} ${RTS_CRC_DUMP_PREFIX:+RTS_CRC_DUMP_PREFIX=$RTS_CRC_DUMP_PREFIX} \
		${RTS_CRC_DUMP_FRAME:+RTS_CRC_DUMP_FRAME=$RTS_CRC_DUMP_FRAME} ${RTS_CRC_DUMP_EVERY_FRAME:+RTS_CRC_DUMP_EVERY_FRAME=$RTS_CRC_DUMP_EVERY_FRAME} \
		${RTS_CRC_DUMP_FROM:+RTS_CRC_DUMP_FROM=$RTS_CRC_DUMP_FROM} TMO="${TMO:-3600}" \
		WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=;mshtml=" "$@"
}
if [ ! -d "$run/wineprefix" ]; then
	mkdir -p "$run/home/runtime" "$run/tmp" && chmod 700 "$run/home/runtime"
	sb sh -c 'wineboot -i && wine reg add "HKCU\\Software\\Wine\\Drivers" /v Graphics /d null /f && wine reg add "HKCU\\Software\\Wine\\Drivers" /v Audio /d "" /f && wineserver -w' \
		> "$run/wineboot.log" 2>&1 || { echo "vc6_wine_replay.sh: wineboot failed ($run/wineboot.log)"; exit 2; }
fi
rm -rf "$run/game" && mkdir "$run/game" || exit 2
for f in "$inst"/*; do ln -s "$f" "$run/game/"; done
rm -f "$run/game/$exename" && cp "$exe" "$run/game/$exename" || exit 2
for d in "$(dirname "$exe")"/*.dll; do [ -f "$d" ] && cp "$d" "$run/game/"; done
docs="$run/wineprefix/drive_c/users/$(id -un)/Documents"
[ -L "$docs" ] && { echo "vc6_wine_replay.sh: the prefix's Documents is a link ($(readlink -f "$docs"))"; exit 2; }
user="$(cd -P "$docs" && pwd -P)/$ud"
case "$user/" in "$run"/*) ;; *) echo "vc6_wine_replay.sh: user dir outside RUNDIR: $user"; exit 2 ;; esac
rm -rf "$user/Replays" && mkdir -p "$user/Replays" "$user/Maps" || exit 2
cp "$rep" "$user/Replays/" || exit 2
[ ! -d "$root/GeneralsReplays/$sub/Maps" ] || cp -R "$root/GeneralsReplays/$sub/Maps/." "$user/Maps/"
[ -z "${MAPS:-}" ] || cp -R "$MAPS/." "$user/Maps/" || exit 2
sb sh -c 'cd game && timeout "$TMO" wine "$0" -headless -replay "$1" "$@"; rc=$?; wineserver -w; exit $rc' "$exename" "$(basename "$rep")" "$@"
