#!/bin/sh
# Per-frame CRC logs of one replay from the native debug engine and from the
# x87 reference build (cmake/reference-x87.cmake) under Wine, and the first
# frame whose logs differ (docs/headless-milestone.md, batches 15, 21, 23, 24).
#
#   compare_replay.sh NATIVE_ENGINE REFERENCE_EXE INSTALL REPLAY_DIR REPLAY_NAME LAST_FRAME WORK
#
# NATIVE_ENGINE: a debug native_headless_engine (CRC logging needs debug).
# REFERENCE_EXE: generalszh.exe of an RTS_REFERENCE_X87 build. INSTALL: the
# Zero Hour install (only read). REPLAY_DIR: a GeneralsReplays game directory
# (Replays/, Maps/). LAST_FRAME: the last logic frame logged and compared (a
# decimal number; leading zeros are ignored). WORK: a directory of the
# caller's, disjoint from the installs and Steam's tree (retail_guard.sh's
# retail_check_root). Each run creates a new directory WORK/run.XXXXXX
# (exclusively, mktemp) and keeps it (the logs, both frame-file sets,
# summary.txt) apart from its copy of the install and the Wine prefix, which
# it removes on every exit once setup has begun (RTS_COMPARE_KEEP=1 keeps
# them).
#
# Linux only, with bubblewrap (a bwrap with --bind-fd; without it the probe
# below fails and nothing is run). What is enforced:
#   - The run directory is opened once it is made (descriptor 9) and checked
#     to be the directory made (not a link swapped in). Everything that
#     writes after that runs under bwrap with the file system read-only, a
#     private /tmp and only that directory writable, bound from the
#     descriptor (--bind-fd), so it stays the directory made even if its path
#     or anything below it is swapped for a link: the setup (subdirectories,
#     the copy of the install, the reference executable, the d3dx8 stub),
#     wineboot, winepath, the game, the native engine (which isolates itself
#     again, RTS_HEADLESS_ISOLATION=require) and the cleanup. No network, own
#     pid namespace; HOME, the XDG directories and TMPDIR inside the run
#     directory, so the prefix's Documents (where the game writes replays and
#     CRC files) cannot reach the account's.
#   - Before any of that, the same wrapper is probed: inside it the run
#     directory must be writable and a new directory made outside it (next
#     to it in WORK) must not be, answered by a status only the probe gives
#     (73) and a token the host reads back. A bwrap that runs the command
#     unisolated, or runs nothing, fails the probe; the script then stops
#     (exit 2) before any Wine tool or copy runs.
#   - The script's own writes outside the sandbox: the run directory and the
#     probe directory (mktemp -d in WORK, after WORK passed retail_check_root;
#     path based), the probe directory's removal, and the logs, summary.txt
#     and two scratch files written through /proc/PID/fd/9 (the pinned
#     directory, not its path).
# A prefix whose user folders link outside the run directory is refused too
# (inside the sandbox they could not be written anyway).
#
# What is compared: every DebugFrame_N.txt for N in 0..LAST_FRAME, as written
# by -SaveDebugCRCPerFrame. Object CRC lines ("CRC of Object ...") are only
# logged at the logic CRC checkpoints (every 100 frames in a multiplayer
# replay); the other frame files hold incidental debug lines (pathfinding, AI
# groups). A frame file present on one side only is a difference, unless the
# runner of the other side did not complete (then the frame is skipped and the
# comparison goes on). The comparison is complete only if
#   - the native runner played past LAST_FRAME ("replay: played N", N >
#     LAST_FRAME) and exited 0 with no FAIL line, or 1 with the debug-data
#     assertions as its only failure ("engine: FAIL: K unexpected
#     assertion(s)"), with no crash or sanitizer report;
#   - the reference ended its playback: exit 0 with its last "Elapsed Time"
#     line showing the whole replay played (game time = replay length; the
#     progress lines ReplaySimulation prints every 10 game minutes show
#     less), or exit 1 with "CRC Mismatch in Frame N" followed by the final
#     "Elapsed Time" line (it stops there; frames after the check that found
#     it are not compared and make the comparison incomplete);
#   - both sides have a complete checkpoint record for every checkpoint frame
#     0, 100, ... <= LAST_FRAME: "CRC at start of frame K", at least one "CRC
#     of Object", then "CRC after objects", "after partition manager", "after
#     PlayerList" and "after AI for frame K", in that order.
#
# Exit status: 0 complete, no difference; 1 a difference (the frame, the
# lines); 3 no difference but incomplete: never reported as agreement; 2 setup
# errors, including a failed isolation probe.
#
# Test seam: RTS_COMPARE_TEST_HOOK, if set, is run as "HOOK before-copy RUN"
# between creating the run directory's subdirectories and copying the install
# (compare_replay_test.sh swaps directories for links there).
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
# Decimal: leading zeros dropped ($((08 + 1)) would be read as octal and abort).
last=${last#"${last%%[!0]*}"}
[ -n "$last" ] || last=0
[ ${#last} -le 9 ] || fail "LAST_FRAME '$6' is too large"
[ "$(uname)" = Linux ] || fail "Linux only (the Wine run needs bwrap)"
bwrap=$(command -v bwrap) || fail "no bwrap: the Wine run is not run unisolated"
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
dir=$(cd "$dir" && pwd -P) || exit 2	# absolute: the runners run elsewhere
native=$(cd "$(dirname "$native")" && pwd -P)/$(basename "$native")

# WORK is checked before anything is created; the run directory is new
# (mktemp -d below WORK, re-checked once made), then pinned: descriptor 9,
# which must name the directory made, not a link swapped in meanwhile.
retail_check_root "$work"
run=$(retail_output_dir "$work") || exit 2
chmod 700 "$run" || exit 2
exec 9< "$run" || fail "cannot open the run directory '$run'"
R=/proc/$$/fd/9
[ "$(readlink "$R")" = "$run" ] && [ ! -L "$run" ] && [ "$R" -ef "$run" ] || fail "the run directory '$run' moved before it was pinned"
echo "compare_replay: run directory $run"

# The sandbox: the file system read-only, a private /tmp (wineserver's socket
# directory, /tmp/.wine-UID, must be writable; directories of PATH below /tmp
# are bound back read-only, so the tools found on PATH stay visible), and the
# pinned run directory writable at its path (bound last, so on top of any
# read-only bind that contains it), the working directory.
tmp_binds=
old_ifs=$IFS; IFS=:
for p_dir in $PATH; do
	case $p_dir in
	*[[:space:]]*) case $p_dir in /tmp/*) fail "a PATH directory under /tmp with spaces ('$p_dir')" ;; esac ;;
	/tmp/*) [ -d "$p_dir" ] && tmp_binds="$tmp_binds --ro-bind $p_dir $p_dir" ;;
	esac
done
IFS=$old_ifs
# The inputs (install, replays, both executables' directories, this script's
# directory) are bound back read-only too, in case they lie below /tmp.
ref_dir=$(dirname "$ref") native_dir=$(dirname "$native")
sandbox() {
	# shellcheck disable=SC2086
	"$bwrap" --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp $tmp_binds --ro-bind "$data" "$data" --ro-bind "$dir" "$dir" \
		--ro-bind "$ref_dir" "$ref_dir" --ro-bind "$native_dir" "$native_dir" --ro-bind "$here" "$here" --bind-fd 9 "$run" \
		--unshare-net --unshare-pid --die-with-parent --chdir "$run" -- "$@"
}
# Wine's environment: cleared, then HOME, XDG and TMPDIR inside the run directory.
wine_sandbox() {
	sandbox env -i PATH="$PATH" USER="$(id -un)" LOGNAME="$(id -un)" LANG=C HOME="$run/home" \
		XDG_CONFIG_HOME="$run/home/.config" XDG_DATA_HOME="$run/home/.local/share" XDG_CACHE_HOME="$run/home/.cache" \
		XDG_STATE_HOME="$run/home/.local/state" XDG_RUNTIME_DIR="$run/home/runtime" TMPDIR="$run/tmp" \
		WINEPREFIX="$run/wineprefix" WINEDEBUG=-all WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=;mshtml=${RTS_WINEDLLOVERRIDES:+;$RTS_WINEDLLOVERRIDES}" \
		"$@"
}

# The probe, through the same wrapper, before any Wine tool or copy runs.
probe=$(mktemp -d "$(dirname "$run")/probe.XXXXXX") || fail "cannot create a probe directory in '$work'"
nonce=$(od -An -N8 -tx8 /dev/urandom | tr -d ' \n')
wine_sandbox sh -c 'printf "%s\n" "$3" > "$1/isolation-probe" || exit 1
	if (: > "$2/w") 2> /dev/null; then exit 1; fi
	exit 73' sh "$run" "$probe" "$nonce" > "$R/probe.log" 2>&1
probe_rc=$?
probe_wrote=0
[ -e "$probe/w" ] && probe_wrote=1
rm -f "$probe/w"; rmdir "$probe" 2> /dev/null
if [ $probe_rc -ne 73 ] || [ $probe_wrote -ne 0 ] || [ "$(cat "$R/isolation-probe" 2> /dev/null)" != "$nonce" ]; then
	cat "$R/probe.log"
	fail "'$bwrap' failed the isolation probe (status $probe_rc, a write outside the run directory: $probe_wrote; a bwrap without --bind-fd cannot pin the run directory): not isolated; no Wine tool was run"
fi
rm -f "$R/isolation-probe"

# From here on the copy and the prefix are removed on every exit (inside the
# sandbox: a link swapped in for them is removed, not followed).
setup_started=0
cleanup() {
	[ "$setup_started" = 1 ] && [ "${RTS_COMPARE_KEEP:-0}" != 1 ] || return 0
	sandbox rm -rf --one-file-system -- zh-wine wineprefix > /dev/null 2>&1
}
trap cleanup EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
setup_started=1
wine_sandbox sh -c 'for sub in zh-wine wineprefix home home/runtime tmp native-root native-root/crc crcM; do
		if [ -e "$sub" ] || [ -L "$sub" ]; then echo "compare_replay: $1/$sub exists in a new run directory"; exit 1; fi
		mkdir "$sub" || exit 1
	done
	chmod 700 home/runtime' sh "$run" > "$R/setup.log" 2>&1 || { cat "$R/setup.log"; fail "cannot create the run directory's subdirectories"; }
[ -n "${RTS_COMPARE_TEST_HOOK:-}" ] && "$RTS_COMPARE_TEST_HOOK" before-copy "$run"

# The install copied (reflinked where the file system can), links kept as
# links and then refused: the Wine game must not write through one.
pthread=
for f in "$(i686-w64-mingw32-gcc -print-file-name=libwinpthread-1.dll)" /usr/i686-w64-mingw32/bin/libwinpthread-1.dll \
	/usr/i686-w64-mingw32/lib/libwinpthread-1.dll; do
	case $f in /*) [ -f "$f" ] && { pthread=$f; break; } ;; esac
done
wine_sandbox sh -c 'cp -R -P --reflink=auto "$1/." zh-wine/ || { echo "compare_replay: cannot copy the install"; exit 1; }
	links=$(find zh-wine -type l | head -n 3)
	[ -z "$links" ] || { echo "compare_replay: the install has symbolic links ($links ...); not run"; exit 1; }
	rm -f zh-wine/generalszh.exe zh-wine/d3dx8d.dll zh-wine/libwinpthread-1.dll || exit 1
	cp "$2" zh-wine/generalszh.exe || exit 1
	i686-w64-mingw32-gcc -shared -Wl,--kill-at -o zh-wine/d3dx8d.dll "$3" || exit 1
	[ -z "$4" ] || cp "$4" zh-wine/ || exit 1' sh "$data" "$ref" "$here/d3dx8stub.c" "$pthread" >> "$R/setup.log" 2>&1 \
	|| { tail -n 5 "$R/setup.log"; fail "setting up the Wine game directory failed (cannot copy the install?)"; }

wine_sandbox sh -c 'cd zh-wine && wineboot -i && wineserver -w' > "$R/wineboot.log" 2>&1 || { cat "$R/wineboot.log"; fail "wineboot failed"; }
# No user folder of the prefix may lead outside the run directory (wineboot
# links Documents and the others to the XDG directories, here inside it);
# then the replay and the maps go into the prefix's user data folder.
wine_sandbox sh -c 'run=$1 me=$(id -un) users=wineprefix/drive_c/users
	[ -d "$users/$me" ] || { echo "compare_replay: no Wine user folder $users/$me"; exit 1; }
	outside=$(find "$users" -maxdepth 3 -type l | while IFS= read -r l; do
		t=$(readlink -f "$l") || { printf "%s (unresolvable)\n" "$l"; continue; }
		case "$t/" in "$run"/*) ;; *) printf "%s -> %s\n" "$l" "$t" ;; esac
	done)
	[ -z "$outside" ] || { echo "compare_replay: the Wine prefix links outside the run directory: $outside"; exit 1; }
	[ -d "$users/$me/Documents" ] || { echo "compare_replay: no Documents folder in the Wine prefix"; exit 1; }
	user="$(cd -P "$users/$me/Documents" && pwd -P)/Command and Conquer Generals Zero Hour Data"
	case "$user/" in "$run"/*) ;; *) echo "compare_replay: the Wine user data folder $user is outside the run directory"; exit 1 ;; esac
	mkdir -p "$user/Replays" "$user/Maps" || exit 1
	cp "$2/Replays/$3.rep" "$user/Replays/" || exit 1
	[ ! -d "$2/Maps" ] || cp -R -P "$2/Maps/." "$user/Maps/" || exit 1' sh "$run" "$dir" "$rep" > "$R/prefix.log" 2>&1 \
	|| { cat "$R/prefix.log"; fail "the Wine prefix was refused or could not be prepared"; }

# Native, in the sandbox too (the driver requires the log directory inside
# --root and isolates itself again).
sandbox env HOME="$run/home" XDG_CONFIG_HOME="$run/home/.config" XDG_DATA_HOME="$run/home/.local/share" \
	XDG_CACHE_HOME="$run/home/.cache" XDG_STATE_HOME="$run/home/.local/state" XDG_RUNTIME_DIR="$run/home/runtime" \
	TMPDIR="$run/tmp" RTS_HEADLESS_ISOLATION=require RTS_ASSET_BASELINE_RECORD=1 ASAN_OPTIONS=detect_leaks=0 \
	"$native" --data "$data" --root "$run/native-root" --maps "$dir/Maps" --replay "$dir/Replays/$rep.rep" \
	--frames $((last + 1)) --continue-after-mismatch -ignoreAsserts -DebugCRCFromFrame 0 -DebugCRCUntilFrame "$last" \
	-LogObjectCRCs -SaveDebugCRCPerFrame "$run/native-root/crc" > "$R/native.log" 2>&1
native_rc=$?

# The reference under Wine.
wine_sandbox sh -c 'cd zh-wine || exit 91
	w=$(winepath -w "$1") || exit 90
	timeout 1800 wine generalszh.exe -headless -replay "$2" -ignoreAsserts -DebugCRCFromFrame 0 -DebugCRCUntilFrame "$3" \
		-LogObjectCRCs -SaveDebugCRCPerFrame "$w"
	rc=$?; wineserver -w; exit $rc' sh "$run/crcM" "$rep.rep" "$last" > "$R/reference.log" 2>&1
ref_rc=$?
crcN=$R/native-root/crc crcM=$R/crcM

# Whether each runner ended normally and played through LAST_FRAME.
complete=1 native_ok=1 ref_ok=1
played=$(sed -n 's/^replay: played \([0-9]*\) of .*/\1/p' "$R/native.log" | tail -n 1)
fails=$(grep -E '^engine: FAIL|^replay: FAIL' "$R/native.log")
other=$(printf '%s\n' "$fails" | grep -vE '^engine: FAIL: [0-9]+ unexpected assertion\(s\)$' | grep -E .)
if grep -qE 'engine: crash|AddressSanitizer|runtime error|LeakSanitizer' "$R/native.log" || [ -n "$other" ] \
	|| [ -z "$played" ] || [ "$played" -le "$last" ] \
	|| { [ $native_rc -eq 0 ] && [ -n "$fails" ]; } || { [ $native_rc -eq 1 ] && [ -z "$fails" ]; } || [ $native_rc -gt 1 ]; then
	echo "compare_replay: native runner did not complete (exit $native_rc, played ${played:-?} frame(s), need $((last + 1)); exit 1 is accepted only with 'engine: FAIL: K unexpected assertion(s)' as its only failure):"
	grep -E 'engine: (FAIL|crash)|replay: |Sanitizer|runtime error' "$R/native.log" | head -n 8
	complete=0 native_ok=0
elif [ $native_rc -eq 1 ]; then
	# A debug run over a Windows replay raises data assertions the driver does
	# not expect (it judges them, the comparison does not); listed.
	echo "compare_replay: native runner: $fails (played $played frames; not a comparison failure)"
fi
# The reference: "Simulating Replay", then its end. ReplaySimulation prints
# "Elapsed Time: MM:SS Game Time: G/T" every 10 game minutes and once more
# when its loop ends; it breaks at its first mismatch with the recording
# ("CRC Mismatch in Frame N", Recorder.cpp) and returns 1 then, else 0.
tr -d '\r' < "$R/reference.log" > "$R/reference.txt"
mismatch_line=$(grep -n '^CRC Mismatch in Frame [0-9]*$' "$R/reference.txt" | head -n 1 | cut -d: -f1)
end_line=$(grep -n '^Elapsed Time: ' "$R/reference.txt" | tail -n 1 | cut -d: -f1)
end_time=$(sed -n "${end_line:-0}s/^Elapsed Time: [0-9:]* Game Time: \\([0-9:]*\\/[0-9:]*\\)\$/\\1/p" "$R/reference.txt" 2> /dev/null)
ref_end_ok=0 why=
if ! grep -q "^Simulating Replay \"$rep.rep\"" "$R/reference.txt"; then
	why="no 'Simulating Replay' line"
elif [ $ref_rc -eq 1 ]; then
	if [ -z "$mismatch_line" ]; then why="exit 1 without 'CRC Mismatch in Frame N'"
	elif [ -z "$end_line" ] || [ "$end_line" -lt "$mismatch_line" ]; then why="no final 'Elapsed Time' line after its mismatch"
	else ref_end_ok=1; fi
elif [ $ref_rc -eq 0 ]; then
	if [ -n "$mismatch_line" ]; then why="exit 0 after 'CRC Mismatch'"
	elif [ -z "$end_time" ] || [ "${end_time%/*}" != "${end_time#*/}" ]; then why="its last 'Elapsed Time' line (game time ${end_time:-none}) does not show the whole replay played"
	else ref_end_ok=1; fi
else
	why="exit $ref_rc"
fi
if [ $ref_end_ok -ne 1 ]; then
	echo "compare_replay: reference runner did not complete (exit $ref_rc: $why):"
	tail -n 5 "$R/reference.txt"
	complete=0 ref_ok=0
fi
# After a mismatch with the recording the reference stops in the frame that
# executed the failing check: the replay's next MSG_LOGIC_CRC after the
# mismatching frame (ReplaySimulation breaks there; Recorder.cpp prints the
# checked frame). Frames after it exist only natively and are not compared.
limit=$last
ref_stop=$(sed -n 's/^CRC Mismatch in Frame \([0-9]*\)$/\1/p' "$R/reference.txt" | head -n 1)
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

norm() { tr -d '\r' < "$1" | sed 's/^[0-9]*:[0-9]* //'; }
# A complete checkpoint record for frame $2 in the frame file $1.
record_ok() {
	[ -f "$1" ] || return 1
	norm "$1" | awk -v k="$2" '
		s == 0 && index($0, "CRC at start of frame " k " is 0x") == 1 { s = 1; next }
		s == 1 && index($0, "CRC of Object ") == 1 { objects++; next }
		s == 1 && objects > 0 && index($0, "CRC after objects for frame " k " is 0x") == 1 { s = 2; next }
		s == 2 && index($0, "CRC after partition manager for frame " k " is 0x") == 1 { s = 3; next }
		s == 3 && index($0, "CRC after PlayerList for frame " k " is 0x") == 1 { s = 4; next }
		s == 4 && index($0, "CRC after AI for frame " k " is 0x") == 1 { s = 5 }
		END { exit s == 5 ? 0 : 1 }'
}
# Every checkpoint frame <= the compared range, complete on both sides.
missing=
k=0
while [ $k -le "$limit" ]; do
	f=$(printf 'DebugFrame_%06d.txt' $k)
	record_ok "$crcN/$f" $k || missing="$missing native:$k"
	record_ok "$crcM/$f" $k || missing="$missing reference:$k"
	k=$((k + 100))
done
[ -n "$missing" ] && { echo "compare_replay: checkpoint records missing or incomplete (side:frame):$missing"; complete=0; }

compared=0 checkpoints= first= lastseen= skipped=
i=0
while [ $i -le "$limit" ]; do
	f=$(printf 'DebugFrame_%06d.txt' $i)
	a="$crcM/$f" b="$crcN/$f"
	if [ -f "$a" ] || [ -f "$b" ]; then
		if [ ! -f "$a" ] || [ ! -f "$b" ]; then
			[ -f "$a" ] && only=reference || only=native
			# Missing from a runner that did not complete: skipped (the
			# comparison is incomplete anyway); later frames are still compared.
			if { [ $only = reference ] && [ $native_ok -eq 0 ]; } || { [ $only = native ] && [ $ref_ok -eq 0 ]; }; then
				skipped="$skipped $i"
				i=$((i + 1))
				continue
			fi
			first=$i
			echo "compare_replay: first difference: frame $i: a frame file only on the $only side"
			{ [ -f "$a" ] && norm "$a" || norm "$b"; } | head -n 10 | cut -c1-260
			break
		fi
		compared=$((compared + 1)) lastseen=$i
		grep -q 'CRC at start of frame' "$b" && checkpoints="$checkpoints $i"
		norm "$a" > "$R/a.txt"; norm "$b" > "$R/b.txt"
		if ! cmp -s "$R/a.txt" "$R/b.txt"; then
			first=$i
			echo "compare_replay: first difference: frame $i (reference <, native >)"
			diff "$R/a.txt" "$R/b.txt" | head -n 40 | cut -c1-260
			break
		fi
	fi
	i=$((i + 1))
done
[ -n "$skipped" ] && echo "compare_replay: frame files on one side only, the other runner did not complete; skipped: $(echo $skipped | cut -d' ' -f1-20)"
range="frames 0-$last requested; $compared frame file(s) on both sides compared${lastseen:+ through frame $lastseen}; object CRC checkpoints compared:${checkpoints:- none}"
if [ $complete -eq 1 ]; then state="complete"; else state="INCOMPLETE (see above): not an agreement"; fi
if [ -n "$first" ]; then
	echo "compare_replay: DIFFERENCE at frame $first; $range; comparison $state" | tee "$R/summary.txt"
	status=1
elif [ $complete -eq 1 ]; then
	echo "compare_replay: no difference; $range; comparison $state" | tee "$R/summary.txt"
	status=0
else
	echo "compare_replay: no difference found, but the comparison is $state; $range" | tee "$R/summary.txt"
	status=3
fi
[ "$R" -ef "$run" ] || echo "compare_replay: the run directory was moved during the run: its files are in $(readlink "$R"), not at $run"
exit $status
