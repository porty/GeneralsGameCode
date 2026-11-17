#!/bin/sh
# Per-frame CRC logs of one replay from the native debug engine and from the
# x87 reference build (cmake/reference-x87.cmake) under Wine, and the first
# frame whose logs differ (docs/headless-milestone.md, batches 15, 21 and 23).
#
#   compare_replay.sh NATIVE_ENGINE REFERENCE_EXE INSTALL REPLAY_DIR REPLAY_NAME LAST_FRAME WORK
#
# NATIVE_ENGINE: a debug native_headless_engine (CRC logging needs debug).
# REFERENCE_EXE: generalszh.exe of an RTS_REFERENCE_X87 build. INSTALL: the
# Zero Hour install (only read). REPLAY_DIR: a GeneralsReplays game directory
# (Replays/, Maps/). LAST_FRAME: the last logic frame logged and compared.
# WORK: a directory of the caller's, disjoint from the installs and Steam's
# tree (retail_guard.sh's retail_check_root); each run writes only inside a
# new directory WORK/run.XXXXXX it creates exclusively, which it keeps (the
# logs, both frame-file sets, summary.txt) apart from its copy of the install
# and the Wine prefix, which it removes.
#
# Linux only, with bubblewrap: Wine (wineboot, winepath, the game) runs under
# bwrap with the file system read-only except the run directory, no network,
# its own /tmp, and HOME and the XDG directories inside the run directory, so
# the prefix's Documents (where the game writes replays and CRC files) cannot
# reach the account's; a prefix whose user folders link outside the run
# directory is refused. The native driver isolates itself (it is run with
# RTS_HEADLESS_ISOLATION=require).
#
# What is compared: every DebugFrame_N.txt for N in 0..LAST_FRAME, as written
# by -SaveDebugCRCPerFrame. Object CRC lines ("CRC of Object ...") are only
# logged at the logic CRC checkpoints (frames with a "CRC at start of frame"
# line, every 100 frames in a multiplayer replay); the other frame files hold
# incidental debug lines (pathfinding, AI groups). A frame file present on one
# side only is a difference. The comparison is complete only if both runners
# ended normally and both have every checkpoint frame 0, 100, ... <= LAST_FRAME.
#
# Exit status: 0 complete, no difference; 1 a difference (the frame, the
# lines); 3 no difference but incomplete (a runner failed, or a checkpoint is
# missing): never reported as agreement; 2 setup errors.
set -u
if [ $# -ne 7 ]; then
	echo "usage: compare_replay.sh NATIVE_ENGINE REFERENCE_EXE INSTALL REPLAY_DIR REPLAY_NAME LAST_FRAME WORK"
	exit 2
fi
native=$1 ref=$2 install=$3 dir=$4 rep=$5 last=$6 work=$7
fail() { echo "compare_replay: FAIL: $*"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd -P) || exit 2
. "$here/../../retail_guard.sh"
case $last in ''|*[!0-9]*) fail "LAST_FRAME must be a frame number, not '$last'" ;; esac
[ "$(uname)" = Linux ] || fail "Linux only (the Wine run needs bwrap)"
command -v bwrap > /dev/null 2>&1 && bwrap --ro-bind / / --dev /dev --proc /proc --unshare-net -- /bin/true > /dev/null 2>&1 \
	|| fail "no working bwrap: the Wine run is not run unisolated"
for tool in wine wineboot winepath wineserver i686-w64-mingw32-gcc; do
	command -v $tool > /dev/null 2>&1 || fail "$tool not found"
done
[ -x "$native" ] && [ -f "$native" ] || fail "no native engine at '$native'"
[ -f "$ref" ] || fail "no reference executable at '$ref'"
[ -f "$dir/Replays/$rep.rep" ] || fail "no replay '$dir/Replays/$rep.rep'"
# The install: an existing Zero Hour install (so that swapped arguments are
# caught here), protected from here on like the others (retail_protected).
data=$(retail_canonical "$install") && [ -d "$data" ] && [ -f "$data/INIZH.big" ] \
	|| fail "'$install' is not a Zero Hour install (no INIZH.big)"
ref=$(cd "$(dirname "$ref")" && pwd -P)/$(basename "$ref")
dir=$(cd "$dir" && pwd -P) || exit 2	# absolute: the native engine runs elsewhere
native=$(cd "$(dirname "$native")" && pwd -P)/$(basename "$native")

# WORK and everything below it is checked before anything is created; the run
# directory is new (mktemp -d, below WORK, re-checked once made), so nothing a
# caller or an earlier run left there (a link named like an output) is used.
retail_check_root "$work"
run=$(retail_output_dir "$work") || exit 2
chmod 700 "$run" || exit 2
echo "compare_replay: run directory $run"
# (retail_guard.sh's functions set global variables: the loop's is "sub".)
for sub in zh-wine wineprefix home home/runtime tmp native-root native-root/crc crcM; do
	retail_check_root "$run/$sub" || exit 2
	[ -e "$run/$sub" ] || [ -L "$run/$sub" ] && fail "'$run/$sub' exists in a new run directory"
	mkdir "$run/$sub" || exit 2
done
chmod 700 "$run/home/runtime"
game=$run/zh-wine prefix=$run/wineprefix crcN=$run/native-root/crc crcM=$run/crcM

# The install copied (reflinked where the file system can), links kept as
# links and then refused: the Wine game must not write through one.
cp -R -P --reflink=auto "$data/." "$game/" || fail "cannot copy the install"
links=$(find "$game" -type l | head -n 3)
[ -z "$links" ] || fail "the install has symbolic links ($links ...); not run"
rm -f "$game/generalszh.exe" "$game/d3dx8d.dll"
cp "$ref" "$game/generalszh.exe" || exit 2
i686-w64-mingw32-gcc -shared -Wl,--kill-at -o "$game/d3dx8d.dll" "$here/d3dx8stub.c" || exit 2
for f in "$(i686-w64-mingw32-gcc -print-file-name=libwinpthread-1.dll)" /usr/i686-w64-mingw32/bin/libwinpthread-1.dll \
	/usr/i686-w64-mingw32/lib/libwinpthread-1.dll; do
	[ -f "$f" ] && { rm -f "$game/libwinpthread-1.dll"; cp "$f" "$game/"; break; }
done

# Wine under bwrap, with its environment inside the run directory. /tmp is a
# private tmpfs (wineserver's socket directory, /tmp/.wine-UID, must be
# writable); directories of PATH below /tmp are bound back read-only, so the
# tools found on PATH stay visible.
tmp_binds=
old_ifs=$IFS; IFS=:
for p_dir in $PATH; do
	case $p_dir in
	*[[:space:]]*) case $p_dir in /tmp/*) fail "a PATH directory under /tmp with spaces ('$p_dir')" ;; esac ;;
	/tmp/*) [ -d "$p_dir" ] && tmp_binds="$tmp_binds --ro-bind $p_dir $p_dir" ;;
	esac
done
IFS=$old_ifs
wine_sandbox() {
	env -i PATH="$PATH" USER="$(id -un)" LOGNAME="$(id -un)" LANG=C HOME="$run/home" \
		XDG_CONFIG_HOME="$run/home/.config" XDG_DATA_HOME="$run/home/.local/share" XDG_CACHE_HOME="$run/home/.cache" \
		XDG_STATE_HOME="$run/home/.local/state" XDG_RUNTIME_DIR="$run/home/runtime" TMPDIR="$run/tmp" \
		WINEPREFIX="$prefix" WINEDEBUG=-all WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=;mshtml=${RTS_WINEDLLOVERRIDES:+;$RTS_WINEDLLOVERRIDES}" \
		bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp $tmp_binds --bind "$run" "$run" \
			--unshare-net --unshare-pid --die-with-parent --chdir "$game" -- "$@"
}
wine_sandbox sh -c 'wineboot -i && wineserver -w' > "$run/wineboot.log" 2>&1 || { cat "$run/wineboot.log"; fail "wineboot failed"; }
# No user folder of the prefix may lead outside the run directory (wineboot
# links Documents and the others to the XDG directories, here inside it).
users="$prefix/drive_c/users"
[ -d "$users/$(id -un)" ] || fail "no Wine user folder '$users/$(id -un)'"
outside=$(find "$users" -maxdepth 3 -type l | while IFS= read -r l; do
	t=$(readlink -f "$l") || { printf '%s (unresolvable)\n' "$l"; continue; }
	case "$t/" in "$run"/*) ;; *) printf '%s -> %s\n' "$l" "$t" ;; esac
done)
[ -z "$outside" ] || fail "the Wine prefix links outside the run directory: $outside"
docs="$users/$(id -un)/Documents"
[ -d "$docs" ] || fail "no Documents folder in the Wine prefix"
user="$(cd -P "$docs" && pwd -P)/Command and Conquer Generals Zero Hour Data"
case "$user/" in "$run"/*) ;; *) fail "the Wine user data folder '$user' is outside the run directory" ;; esac
mkdir -p "$user/Replays" "$user/Maps" || exit 2
cp "$dir/Replays/$rep.rep" "$user/Replays/" || exit 2
[ -d "$dir/Maps" ] && { cp -R -P "$dir/Maps/." "$user/Maps/" || exit 2; }

# Native (the driver requires the log directory inside --root).
RTS_HEADLESS_ISOLATION=require RTS_ASSET_BASELINE_RECORD=1 ASAN_OPTIONS=detect_leaks=0 "$native" --data "$data" --root "$run/native-root" \
	--maps "$dir/Maps" --replay "$dir/Replays/$rep.rep" --frames $((last + 1)) --continue-after-mismatch -ignoreAsserts \
	-DebugCRCFromFrame 0 -DebugCRCUntilFrame "$last" -LogObjectCRCs -SaveDebugCRCPerFrame "$crcN" > "$run/native.log" 2>&1
native_rc=$?

# The reference under Wine.
wine_sandbox sh -c 'w=$(winepath -w "$1") || exit 90
	timeout 1800 wine generalszh.exe -headless -replay "$2" -ignoreAsserts -DebugCRCFromFrame 0 -DebugCRCUntilFrame "$3" \
		-LogObjectCRCs -SaveDebugCRCPerFrame "$w"
	rc=$?; wineserver -w; exit $rc' sh "$crcM" "$rep.rep" "$last" > "$run/reference.log" 2>&1
ref_rc=$?

# Whether each runner ended normally and played through LAST_FRAME.
complete=1 native_ok=1 ref_ok=1
played=$(sed -n 's/^replay: played \([0-9]*\) of .*/\1/p' "$run/native.log" | tail -n 1)
other=$(grep -E '^engine: FAIL|^replay: FAIL' "$run/native.log" | grep -v 'unexpected assertion(s)$')
if grep -qE 'engine: crash|AddressSanitizer|runtime error|LeakSanitizer' "$run/native.log" || [ -n "$other" ] \
	|| [ $native_rc -gt 1 ] || [ -z "$played" ] || [ "$played" -le "$last" ]; then
	echo "compare_replay: native runner did not complete (exit $native_rc, played ${played:-?} frame(s), need $((last + 1))):"
	grep -E 'engine: (FAIL|crash)|replay: |Sanitizer|runtime error' "$run/native.log" | head -n 8
	complete=0 native_ok=0
elif [ $native_rc -eq 1 ]; then
	# A debug run over a Windows replay raises data assertions the driver does
	# not expect (it judges them, the comparison does not); listed.
	echo "compare_replay: native runner: $(grep '^engine: FAIL' "$run/native.log" | head -n 1) (played $played frames; not a comparison failure)"
fi
# ReplaySimulation prints "Elapsed Time" when its loop ends (the replay's end
# or its first mismatch with the recording) and exits 1 after a mismatch.
if [ $ref_rc -gt 1 ] || ! grep -q "^Simulating Replay \"$rep.rep\"" "$run/reference.log" \
	|| ! grep -q '^Elapsed Time:' "$run/reference.log"; then
	echo "compare_replay: reference runner did not complete (exit $ref_rc):"
	tr -d '\r' < "$run/reference.log" | tail -n 5
	complete=0 ref_ok=0
fi
# After a mismatch with the recording the reference stops in the frame that
# executed the failing check: the replay's next MSG_LOGIC_CRC after the
# mismatching frame (ReplaySimulation breaks there; Recorder.cpp prints the
# checked frame). Frames after it exist only natively and are not compared.
limit=$last
ref_stop=$(tr -d '\r' < "$run/reference.log" | sed -n 's/^CRC Mismatch in Frame \([0-9]*\).*/\1/p' | head -n 1)
if [ -n "$ref_stop" ]; then
	ref_end=$(python3 -I "$here/../../tools/replay_list.py" "$here/../../../../Core/GameEngine/Include/Common/MessageStream.h" \
		"$dir/Replays/$rep.rep" 1000000 | awk -v s="$ref_stop" '!n && $3 == "MSG_LOGIC_CRC" && substr($1, 2) + 0 > s { print substr($1, 2) + 0; n = 1 }')
	[ -n "$ref_end" ] || fail "cannot find the check that stopped the reference (after frame $ref_stop)"
	echo "compare_replay: the reference stopped at frame $ref_end, the check that found its mismatch with the recording (Recorder.cpp reports frame $ref_stop)"
	if [ "$ref_end" -lt "$last" ]; then
		echo "compare_replay: frames $((ref_end + 1))-$last exist only natively: not compared"
		limit=$ref_end
		complete=0
	fi
fi

# Every checkpoint frame <= LAST_FRAME, on both sides.
missing=
k=0
while [ $k -le "$limit" ]; do
	f=$(printf 'DebugFrame_%06d.txt' $k)
	for side in crcN crcM; do
		eval "d=\$$side"
		grep -q 'CRC at start of frame' "$d/$f" 2>/dev/null || missing="$missing $side:$k"
	done
	k=$((k + 100))
done
[ -n "$missing" ] && { echo "compare_replay: checkpoint frames missing (side:frame):$missing"; complete=0; }

norm() { tr -d '\r' < "$1" | sed 's/^[0-9]*:[0-9]* //'; }
compared=0 checkpoints= first= lastseen=
i=0
while [ $i -le "$limit" ]; do
	f=$(printf 'DebugFrame_%06d.txt' $i)
	a="$crcM/$f" b="$crcN/$f"
	if [ -f "$a" ] || [ -f "$b" ]; then
		if [ ! -f "$a" ] || [ ! -f "$b" ]; then
			[ -f "$a" ] && only=reference || only=native
			# Missing from a runner that did not complete: the comparison ends here.
			if { [ $only = reference ] && [ $native_ok -eq 0 ]; } || { [ $only = native ] && [ $ref_ok -eq 0 ]; }; then
				echo "compare_replay: frame $i: a frame file only on the $only side, the other runner did not complete; compared up to here"
				break
			fi
			first=$i
			echo "compare_replay: first difference: frame $i: a frame file only on the $only side"
			{ [ -f "$a" ] && norm "$a" || norm "$b"; } | head -n 10 | cut -c1-260
			break
		fi
		compared=$((compared + 1)) lastseen=$i
		grep -q 'CRC at start of frame' "$b" && checkpoints="$checkpoints $i"
		norm "$a" > "$run/a.txt"; norm "$b" > "$run/b.txt"
		if ! cmp -s "$run/a.txt" "$run/b.txt"; then
			first=$i
			echo "compare_replay: first difference: frame $i (reference <, native >)"
			diff "$run/a.txt" "$run/b.txt" | head -n 40 | cut -c1-260
			break
		fi
	fi
	i=$((i + 1))
done
range="frames 0-$last requested; $compared frame file(s) on both sides compared${lastseen:+ through frame $lastseen}; object CRC checkpoints compared:${checkpoints:- none}"
if [ $complete -eq 1 ]; then state="complete"; else state="INCOMPLETE (see above): not an agreement"; fi
if [ -n "$first" ]; then
	echo "compare_replay: DIFFERENCE at frame $first; $range; comparison $state" | tee "$run/summary.txt"
	status=1
elif [ $complete -eq 1 ]; then
	echo "compare_replay: no difference; $range; comparison $state" | tee "$run/summary.txt"
	status=0
else
	echo "compare_replay: no difference found, but the comparison is $state; $range" | tee "$run/summary.txt"
	status=3
fi

# The copy of the install and the prefix: the run's own directories (created
# above in a new run directory, not links), removed unless RTS_COMPARE_KEEP=1.
if [ "${RTS_COMPARE_KEEP:-0}" != 1 ]; then
	for own in "$game" "$prefix"; do
		[ -d "$own" ] && [ ! -L "$own" ] && [ "$(cd -P "$own" && pwd -P)" = "$own" ] && rm -rf --one-file-system -- "$own"
	done
fi
exit $status
