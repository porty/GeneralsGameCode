#!/bin/sh
# The VC6 build of this source plays the 16 Windows replays of GeneralsReplays
# and the three Generals v4 map recordings under Wine (vc6_wine_replay.sh), and
# vc6_replays_check.py --wine judges the logs. Not the comparison of record any
# more (batch 54): that is vc6_windows_replays.ps1, on real Windows, where the
# VC6 build computes every recorded CRC. Wine's msvcrt.dll has another acos,
# asin and pow, and there the game leaves the 16 recordings at the frames the
# judge knows. What a run here still shows, without a Windows machine: that a
# change of the source keeps the VC6 build's simulation up to those frames, and
# to the end of the v4 recordings; and, with RTS_CRC_DUMP_*, the words behind a
# CRC. It says nothing about a call of acos, asin or pow.
#
#   vc6_replays.sh VC6_BUILD_DIR OUT_DIR [JOBS]
#
# VC6_BUILD_DIR is scripts/docker-build.sh's build/docker (GeneralsMD/
# generalszh.exe, Generals/generalsv.exe), configured again with
# -DRTS_DEBUG_CRC_WORD_DUMP=ON: the "crc check" lines come from
# Common/CRCWordDump.h, which a Windows build has only with it. From the
# source root, after docker-build.sh made build/docker:
#   docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/build/cnc" --entrypoint bash zerohour-build -c \
#     'cd /build/cnc/build/docker && wineboot > /dev/null 2>&1; wine /build/tools/cmake/bin/cmake.exe -DRTS_DEBUG_CRC_WORD_DUMP=ON . &&
#      wine cmd /c "set TMP=Z:\build\tmp& set TEMP=Z:\build\tmp& Z:\build\tools\ninja.exe z_generals g_generals"'
# A log without "crc check" lines fails below (no check equals its pin).
# OUT_DIR gets one log per recording and the maps; each run's
# directory (a Wine prefix, about 500 MB) is removed after its run. JOBS
# recordings at once (default 5; about 5 minutes for all at 5 on 32 cores).
# Needs RTS_RETAIL_ZH_DIR and RTS_RETAIL_GENERALS_DIR. Exit 0 when each run is
# as known (vc6_replays_check.py), 1 otherwise, 2 on a setup error.
set -u
[ $# -ge 2 ] || { sed -n '2,33p' "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd -P)
native=$(cd "$here/.." && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
vc6=$(cd "$1" && pwd -P) || exit 2
mkdir -p "$2" && out=$(cd "$2" && pwd -P) || exit 2
jobs=${3:-5}
for e in GeneralsMD/generalszh.exe Generals/generalsv.exe; do
	[ -f "$vc6/$e" ] || { echo "vc6_replays.sh: no $vc6/$e"; exit 2; }
done
python3 -I "$native/retail_v4_maps.py" "${RTS_RETAIL_ZH_DIR:-}" "$out/v4maps" > "$out/v4maps.log" 2>&1 || { cat "$out/v4maps.log"; exit 2; }
list="$out/list.tsv"
: > "$list"
for k in shipped water head; do printf 'generals\t%s\tv4-%s\tv4\n' "$native/Data/generals_v4_$k.rep" "$k" >> "$list"; done
for r in "$root"/GeneralsReplays/GeneralsZH/1.04/Replays/*.rep; do printf 'zh\t%s\tzh-%s\t\n' "$r" "$(basename "$r" .rep | tr -c 'A-Za-z0-9_.\n-' '_')" >> "$list"; done
for r in "$root"/GeneralsReplays/Generals/1.08/Replays/*.rep; do printf 'generals\t%s\tg-%s\t\n' "$r" "$(basename "$r" .rep | tr -c 'A-Za-z0-9_.\n-' '_')" >> "$list"; done
[ "$(wc -l < "$list")" -eq 19 ] || { echo "vc6_replays.sh: $(wc -l < "$list") recordings, not 19 (the GeneralsReplays submodule?)"; exit 2; }
# One recording: TAB-separated GAME REPLAY TAG KIND.
one() {
	IFS='	' read -r game rep tag kind <<EOF
$1
EOF
	case $game in zh) exe=$vc6/GeneralsMD/generalszh.exe ;; *) exe=$vc6/Generals/generalsv.exe ;; esac
	if [ "$kind" = v4 ]; then m=$out/v4maps; else m=; fi
	RTS_REPLAY_CRC_LOG=1 MAPS=$m TMO=${TMO:-7200} sh "$here/vc6_wine_replay.sh" "$game" "$exe" "$out/run-$tag" "$rep" -ignoreReplaySyncErrors \
		> "$out/$game-$(basename "$rep").log" 2>&1
	echo "vc6_replays.sh: $tag: exit $?, $(grep -c '^crc check' "$out/$game-$(basename "$rep").log") checks"
	case "$(cd "$out/run-$tag" 2> /dev/null && pwd -P)" in "$out"/run-*) rm -rf "$out/run-$tag" ;; esac
}
while IFS= read -r line; do printf '%s\n' "$line"; done < "$list" | {
	n=0
	while IFS= read -r line; do
		one "$line" &
		n=$((n + 1))
		[ $n -lt "$jobs" ] || { wait; n=0; }
	done
	wait
}
python3 -I "$here/vc6_replays_check.py" "$out" --wine
