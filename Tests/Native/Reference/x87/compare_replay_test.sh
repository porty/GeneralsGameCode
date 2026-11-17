#!/bin/sh
# compare_replay.sh's safety and verdicts, with mock runners: a fake native
# engine, and fake wine, wineboot, winepath, wineserver and MinGW gcc first on
# PATH (no Wine, retail data or reference build needed; bwrap is, else skipped
# with 77). A fake install outside Steam's tree stands for INSTALL. Every fake
# Wine tool also tries to create a file in an outside directory, which only an
# unisolated run can.
#   - incomplete runs are not reported as agreement (exit 3): both runners
#     exiting 9; a reference that stopped early; checkpoint files holding only
#     the opening "CRC at start of frame" lines; a reference whose only
#     "Elapsed Time" line is a progress line; exit 1 from either runner
#     without its explanation (native: "unexpected assertion(s)"; reference:
#     "CRC Mismatch in Frame N");
#   - complete, identical logs pass (0), also with LAST 08 (decimal, not
#     octal); a frame file on one side only, or differing lines, fail (1),
#     named; a later difference is still found after a frame skipped because
#     the other runner failed;
#   - refused (2), with nothing written outside and no Wine tool run: a fake
#     bwrap that runs the command unisolated, one that runs nothing and exits
#     0; WORK as a link to INSTALL, swapped INSTALL and WORK, a prefix whose
#     Documents leads outside the run directory (the copy of the install and
#     the prefix are removed then);
#   - a directory swapped for a link to an outside directory between its
#     check and the copy (RTS_COMPARE_TEST_HOOK): for zh-wine the copy fails
#     inside the sandbox (read-only there), for the run directory itself bwrap
#     refuses to mount on the link (exit 2); nothing lands outside;
#   - links an earlier run left in WORK (zh-wine, native-root -> INSTALL) are
#     not written through: INSTALL is unchanged in every case.
#   compare_replay_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd -P)
command -v bwrap > /dev/null 2>&1 && bwrap --ro-bind / / --dev /dev --proc /proc --unshare-net -- /bin/true > /dev/null 2>&1 \
	|| { echo "compare_replay_test: no working bwrap; skipped"; exit 77; }
command -v python3 > /dev/null 2>&1 || { echo "compare_replay_test: no python3; skipped"; exit 77; }
mkdir -p "$1" || exit 2
t=$(mktemp -d "$(cd "$1" && pwd -P)/compare_replay_test.XXXXXX") || exit 2
[ -n "$t" ] && [ -d "$t" ] || exit 2
fail=0
# HOME and XDG inside the scratch directory for everything run here, so that
# even a broken script under test cannot reach the account's Documents.
HOME="$t/home" XDG_CONFIG_HOME="$t/home/.config" XDG_DATA_HOME="$t/home/.local/share" XDG_CACHE_HOME="$t/home/.cache" \
	XDG_STATE_HOME="$t/home/.local/state" XDG_RUNTIME_DIR="$t/home/runtime" TMPDIR="$t/tmp"
export HOME XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME XDG_RUNTIME_DIR TMPDIR
mkdir -p "$HOME" "$XDG_RUNTIME_DIR" "$TMPDIR"
inst="$t/install" fb="$t/fakebin" games="$t/games" out="$t/outside"
mkdir -p "$inst/Data" "$fb" "$games/Replays" "$games/Maps" "$out/swap-game" "$out/swap-run"
: > "$inst/INIZH.big"; echo original > "$inst/generalszh.exe"; mkdir "$inst/crc"; : > "$inst/crc/keep"
listing() { (cd "$1" && find . -exec ls -ld --time-style=+%s {} + | sort); }
before=$(listing "$inst")
outside_before=$(listing "$out")

# A replay whose recorded checks run at frames 111 and 211 (MSG_LOGIC_CRC).
python3 -I - "$here/../../../../Core/GameEngine/Include/Common/MessageStream.h" "$games/Replays/r.rep" <<'EOF'
import re, struct, sys
text = open(sys.argv[1], encoding="latin-1").read()
body = text[text.index("enum Type"):text.index("MSG_COUNT")]
value, crc = -1, None
for line in body.splitlines():
    line = re.sub(r"//.*", "", line).strip()
    m = re.match(r"(MSG_\w+)\s*(?:=\s*(\d+))?", line)
    if line.startswith("MSG_") and m:
        value = int(m.group(2)) if m.group(2) else value + 1
        if m.group(1) == "MSG_LOGIC_CRC":
            crc = value
z = lambda s: s.encode("utf-16-le") + b"\0\0"
b = b"GENREP" + struct.pack("<iiIBB", 0, 0, 300, 0, 0) + b"\0" * 8 + z("t") + b"\0" * 16 + z("v") + z("t")
b += struct.pack("<III", 0, 0, 0) + b"\0\0" + struct.pack("<iiii", 0, 0, 0, 0)
for frame in (111, 211):
    b += struct.pack("<IiiB", frame, crc, 2, 1) + struct.pack("<BB", 0, 1) + struct.pack("<i", 0)
open(sys.argv[2], "wb").write(b)
EOF

# The mocks. MODE (a file, as the Wine side runs with a cleared environment):
#   good        both complete (the reference played the whole replay, exit 0)
#   partial     both exit 9, frame 0 only
#   onlyside    frame 50 natively only
#   differ      frame 100 differs
#   refstop     the reference stops at the check of frame 111 after a mismatch
#   docs        wineboot links Documents outside
#   opening     checkpoint files hold only "CRC at start of frame"
#   periodic    the reference's only "Elapsed Time" line is a progress line
#   native1     the native runner exits 1 without a FAIL line
#   nativeassert the native runner exits 1 with "5 unexpected assertion(s)"
#   ref1        the reference exits 1 without "CRC Mismatch"
#   skipdiff    native exits 9; frame 50 on the reference side only; frame 100 differs
# frames DIR SIDE writes frames 0, 7, 50 (see above), 100, 111.
cat > "$fb/frames.sh" <<'EOF'
mode=$(cat "$fb/mode")
frames() {
	for i in 0 7 50 100 111; do
		if [ $i -eq 50 ]; then
			{ [ $mode = onlyside ] && [ "$2" = native ]; } || { [ $mode = skipdiff ] && [ "$2" = reference ]; } || continue
		fi
		[ $mode = partial ] && [ $i -ne 0 ] && continue
		f=$(printf '%s/DebugFrame_%06d.txt' "$1" $i)
		case $i in 0|100) printf '%s:00000 CRC at start of frame %s is 0x00000000\n' $i $i > "$f"
			[ $mode = opening ] && continue
			v=1; { [ $mode = differ ] || [ $mode = skipdiff ]; } && [ $i -eq 100 ] && [ "$2" = native ] && v=2
			printf '%s:00001 CRC of Object 1 (X), owned by player 2, m_objectUpgradesCompleted: 0, health: %s\n' $i $v >> "$f"
			printf '%s:00002 CRC after objects for frame %s is 0x00000001\n' $i $i >> "$f"
			printf '%s:00003 CRC after partition manager for frame %s is 0x00000002\n' $i $i >> "$f"
			printf '%s:00004 CRC after PlayerList for frame %s is 0x00000003\n' $i $i >> "$f"
			printf '%s:00005 CRC after AI for frame %s is 0x00000004\n' $i $i >> "$f" ;;
		*) printf '%s:00000 Creating AIGroup %s\n' $i $i > "$f" ;;
		esac
	done
}
# Only an unisolated run can create this.
# (A subshell: in POSIX mode a failed redirection of ":" would end the mock.)
( : > "$out/written-by-$(basename "$0")" ) 2> /dev/null
EOF
cat > "$fb/native" <<EOF
#!/bin/sh
fb="$fb" out="$out"
. "$fb/frames.sh"
while [ \$# -gt 0 ]; do [ "\$1" = -SaveDebugCRCPerFrame ] && dir=\$2; shift; done
frames "\$dir" native
case \$mode in
partial) echo "replay: played 1 of 300 frames"; exit 9 ;;
skipdiff) echo "replay: played 200 of 300 frames, 2 logic CRCs computed, CRC MISMATCH"; exit 9 ;;
esac
echo "replay: played 200 of 300 frames, 2 logic CRCs computed, CRC MISMATCH"
[ \$mode = native1 ] && exit 1
[ \$mode = nativeassert ] && { echo "engine: FAIL: 5 unexpected assertion(s)"; exit 1; }
exit 0
EOF
cat > "$fb/wine" <<EOF
#!/bin/sh
fb="$fb" out="$out"
. "$fb/frames.sh"
while [ \$# -gt 0 ]; do [ "\$1" = -SaveDebugCRCPerFrame ] && dir=\$2; [ "\$1" = -replay ] && r=\$2; shift; done
echo "Simulating Replay \"\$r\""
frames "\$dir" reference
case \$mode in
partial) exit 9 ;;
refstop) echo "CRC Mismatch in Frame 100"; echo "Elapsed Time: 00:00 Game Time: 00:03/00:10"; exit 1 ;;
periodic) echo "Elapsed Time: 00:00 Game Time: 10:00/20:00"; exit 0 ;;
ref1) echo "Elapsed Time: 00:00 Game Time: 00:10/00:10"; exit 1 ;;
esac
echo "Elapsed Time: 00:00 Game Time: 00:10/00:10"
exit 0
EOF
cat > "$fb/wineboot" <<EOF
#!/bin/sh
fb="$fb" out="$out"
. "$fb/frames.sh"
u="\$WINEPREFIX/drive_c/users/\$USER"
mkdir -p "\$u"
if [ \$mode = docs ]; then ln -s "$out" "\$u/Documents"; else mkdir -p "\$HOME/Documents"; ln -s "\$HOME/Documents" "\$u/Documents"; fi
EOF
printf '#!/bin/sh\nfb="%s" out="%s"\n. "$fb/frames.sh"\nfor a; do :; done; echo "$a"\n' "$fb" "$out" > "$fb/winepath"
printf '#!/bin/sh\nfb="%s" out="%s"\n. "$fb/frames.sh"\nexit 0\n' "$fb" "$out" > "$fb/wineserver"
cat > "$fb/i686-w64-mingw32-gcc" <<'EOF'
#!/bin/sh
for a; do case $a in -print-file-name=*) echo "${a#-print-file-name=}"; exit 0 ;; esac; done
while [ $# -gt 0 ]; do [ "$1" = -o ] && : > "$2"; shift; done
EOF
# Fake bwraps (as in isolation_test.sh): one runs what follows "--" with no
# isolation at all, one runs nothing and reports success.
mkdir -p "$t/fakebwrap-exec" "$t/fakebwrap-true"
printf '%s\n' '#!/bin/sh' 'while [ $# -gt 0 ] && [ "$1" != -- ]; do shift; done' '[ $# -gt 0 ] && shift' 'exec "$@"' \
	> "$t/fakebwrap-exec/bwrap"
printf '%s\n' '#!/bin/sh' 'exit 0' > "$t/fakebwrap-true/bwrap"
# The hook: swaps the game directory or the whole run directory for a link
# to a directory outside, between their check and the copy.
cat > "$t/hook" <<EOF
#!/bin/sh
case \$(cat "$fb/hookmode") in
game) rmdir "\$2/zh-wine" && ln -s "$out/swap-game" "\$2/zh-wine" ;;
run) mv "\$2" "\$2.moved" && ln -s "$out/swap-run" "\$2" ;;
esac
EOF
chmod +x "$fb"/* "$t"/fakebwrap-*/bwrap "$t/hook"
: > "$t/ref.exe"
echo none > "$fb/hookmode"

# run MODE EXPECTED PATTERN [INSTALL WORK LAST PATH_PREFIX]
run() {
	echo "$1" > "$fb/mode"
	PATH="${7:+$7:}$fb:$PATH" RTS_COMPARE_TEST_HOOK="$t/hook" sh "$here/compare_replay.sh" "$fb/native" "$t/ref.exe" \
		"${4:-$inst}" "$games" r "${6:-111}" "${5:-$t/work}" > "$t/out.txt" 2>&1
	rc=$?
	label="$1${7:+ ($(basename "$7"))}$( [ "$(cat "$fb/hookmode")" = none ] || echo " (hook: $(cat "$fb/hookmode"))")"
	if [ $rc -ne "$2" ] || ! grep -q -e "$3" "$t/out.txt"; then
		echo "compare_replay_test: FAIL: $label: exit $rc (expected $2) or no '$3'"
		cat "$t/out.txt"
		fail=1
	else
		echo "compare_replay_test: $label: exit $rc: ok"
	fi
	[ "$(listing "$inst")" = "$before" ] || { echo "compare_replay_test: FAIL: $label: the install changed"; listing "$inst"; fail=1; }
	if [ "$(listing "$out")" != "$outside_before" ]; then
		echo "compare_replay_test: FAIL: $label: written outside the run directory:"; listing "$out"; fail=1
		rm -rf "$out"; mkdir -p "$out/swap-game" "$out/swap-run"; outside_before=$(listing "$out")
	fi
	[ -e "$HOME/Documents" ] && { echo "compare_replay_test: FAIL: $label: HOME/Documents created"; fail=1; rm -rf "$HOME/Documents"; }
	rundir=$(sed -n 's/^compare_replay: run directory //p' "$t/out.txt")
}
# The copy of the install and the prefix are gone after the run.
removed() {
	if [ -n "$rundir" ] && { [ -e "$rundir/zh-wine" ] || [ -e "$rundir/wineprefix" ]; }; then
		echo "compare_replay_test: FAIL: $1: the copy of the install or the prefix was left in $rundir"; fail=1
	fi
}
mkdir -p "$t/work"
ln -s "$inst" "$t/work/zh-wine"; ln -s "$inst" "$t/work/native-root"	# an earlier run's names, as links
run partial 3 "comparison is INCOMPLETE"; removed partial
run good 0 "no difference; frames 0-111 requested; 4 frame file(s) on both sides compared through frame 111; object CRC checkpoints compared: 0 100; comparison complete"
removed good
run good 0 "no difference; frames 0-8 requested; 2 frame file(s) on both sides compared through frame 7; object CRC checkpoints compared: 0; comparison complete" \
	"$inst" "$t/work" 08
run onlyside 1 "frame 50: a frame file only on the native side"
run differ 1 "DIFFERENCE at frame 100"
run docs 2 "links outside the run directory"; removed docs
run opening 3 "checkpoint records missing or incomplete (side:frame): native:0 reference:0 native:100 reference:100"
run periodic 3 "does not show the whole replay played"
run native1 3 "native runner did not complete (exit 1"
run nativeassert 0 "native runner: engine: FAIL: 5 unexpected assertion(s) (played 200 frames; not a comparison failure)"
run ref1 3 "reference runner did not complete (exit 1: exit 1 without 'CRC Mismatch in Frame N')"
run skipdiff 1 "DIFFERENCE at frame 100; .* comparison INCOMPLETE"
grep -q "skipped: 50" "$t/out.txt" || { echo "compare_replay_test: FAIL: skipdiff: frame 50 not reported as skipped"; fail=1; }
run good 2 "failed the isolation probe" "$inst" "$t/work" 111 "$t/fakebwrap-exec"
run good 2 "failed the isolation probe" "$inst" "$t/work" 111 "$t/fakebwrap-true"
echo game > "$fb/hookmode"
run good 2 "cannot copy the install"; removed "hook: game"
echo run > "$fb/hookmode"
run good 2 "Can't mount on symlink destination"
echo none > "$fb/hookmode"
ln -s "$inst" "$t/worklink"
run good 2 "protected" "$inst" "$t/worklink"
run good 2 "is not a Zero Hour install" "$t/work" "$inst"
# refstop: LAST 150, the reference stops at 111.
run refstop 3 "frames 112-150 exist only natively" "$inst" "$t/work" 150
grep -q "the reference stopped at frame 111" "$t/out.txt" || { echo "compare_replay_test: FAIL: refstop: no stop frame"; fail=1; }
[ $fail -eq 0 ] && echo "compare_replay_test: ok" && rm -rf "$t"
exit $fail
