#!/bin/sh
# Per-frame CRC logs of one replay from the native debug engine and from the
# x87 reference build (cmake/reference-x87.cmake) under Wine, and the first
# frame whose logs differ (docs/headless-milestone.md, batches 15 and 21).
#
#   compare_replay.sh NATIVE_ENGINE REFERENCE_EXE INSTALL REPLAY_DIR REPLAY_NAME LAST_FRAME WORK
#
# NATIVE_ENGINE: a debug native_headless_engine (CRC logging needs debug).
# REFERENCE_EXE: generalszh.exe of an RTS_REFERENCE_X87 build. INSTALL: the
# Zero Hour install (only read; the Wine run uses a reflinked copy in WORK).
# REPLAY_DIR: a GeneralsReplays game directory (Replays/, Maps/). WORK: a
# directory of the caller's; everything is written below it.
set -u
native=$1 ref=$2 install=$3 dir=$4 rep=$5 last=$6 work=$7
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$work" || exit 2
work=$(cd "$work" && pwd -P)
game="$work/zh-wine"
prefix="$work/wineprefix"
if [ ! -e "$game/generalszh.exe" ]; then
	echo "compare_replay: copying the install (reflinked where possible) to $game"
	mkdir -p "$game"
	cp -r --reflink=auto "$install/." "$game/" || exit 2
	i686-w64-mingw32-gcc -shared -Wl,--kill-at -o "$game/d3dx8d.dll" "$here/d3dx8stub.c" || exit 2
	for dll in libwinpthread-1.dll; do
		for f in "$(i686-w64-mingw32-gcc -print-file-name=$dll)" /usr/i686-w64-mingw32/bin/$dll /usr/i686-w64-mingw32/lib/$dll; do
			[ -f "$f" ] && { cp "$f" "$game/"; break; }
		done
	done
fi
cp "$ref" "$game/generalszh.exe" || exit 2
user="$prefix/drive_c/users/$(id -un)/Documents/Command and Conquer Generals Zero Hour Data"
WINEPREFIX="$prefix" WINEDEBUG=-all wineboot -i > /dev/null 2>&1
mkdir -p "$user/Replays" "$user/Maps"
cp "$dir/Replays/$rep.rep" "$user/Replays/" || exit 2
cp -r "$dir/Maps/." "$user/Maps/" 2>/dev/null

# Native: the logs go inside --root (the driver requires it).
root="$work/native-root"
rm -rf "$work/crcN" "$work/crcM" "$root/crc"
mkdir -p "$root/crc"
RTS_ASSET_BASELINE_RECORD=1 ASAN_OPTIONS=detect_leaks=0 "$native" --data "$install" --root "$root" --maps "$dir/Maps" --replay "$dir/Replays/$rep.rep" \
	--frames $((last + 1)) --continue-after-mismatch -ignoreAsserts -DebugCRCFromFrame 0 -DebugCRCUntilFrame "$last" \
	-LogObjectCRCs -SaveDebugCRCPerFrame "$root/crc" > "$work/native.log" 2>&1
mv "$root/crc" "$work/crcN"

# Reference under Wine.
mkdir -p "$work/crcM"
winedir=$(WINEPREFIX="$prefix" winepath -w "$work/crcM" 2>/dev/null)
(cd "$game" && env WINEPREFIX="$prefix" WINEDEBUG=-all ${RTS_WINEDLLOVERRIDES:+"WINEDLLOVERRIDES=$RTS_WINEDLLOVERRIDES"} \
	timeout 1800 wine generalszh.exe -headless -replay "$rep.rep" -ignoreAsserts -DebugCRCFromFrame 0 -DebugCRCUntilFrame "$last" \
	-LogObjectCRCs -SaveDebugCRCPerFrame "$winedir" > "$work/reference.log" 2>&1)
WINEPREFIX="$prefix" wineserver -k 2>/dev/null

norm() { tr -d '\r' < "$1" | sed 's/^[0-9]*:[0-9]* //; s/m_objectUpgradesCompleted: *[0-9A-Fa-f]*,//'; }
compared=0
for i in $(seq -f %06g 0 "$last"); do
	a="$work/crcM/DebugFrame_$i.txt" b="$work/crcN/DebugFrame_$i.txt"
	[ -f "$a" ] && [ -f "$b" ] || continue
	compared=$((compared + 1))
	if ! cmp -s "$(norm "$a" > "$work/a.txt"; echo "$work/a.txt")" "$(norm "$b" > "$work/b.txt"; echo "$work/b.txt")"; then
		echo "compare_replay: first differing frame: $i (after $compared compared)"
		diff "$work/a.txt" "$work/b.txt" | head -40 | cut -c1-260
		exit 1
	fi
done
echo "compare_replay: no difference in $compared frame(s) through frame $last"
[ $compared -gt 0 ]
