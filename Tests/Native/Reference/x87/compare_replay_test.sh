#!/bin/sh
# compare_replay.sh's safety and verdicts, with mock runners: a fake native
# engine, and fake wine, wineboot, winepath, wineserver and MinGW gcc first on
# PATH (no Wine, retail data or reference build needed; bwrap is, else skipped
# with 77). A fake install outside Steam's tree stands for INSTALL.
#   - incomplete runs (both runners exit 9 and write only frame 0) are not
#     reported as agreement (exit 3), nor is a reference that stopped early;
#   - complete, identical logs pass (0); a frame file on one side only, or
#     differing lines, fail (1), named;
#   - WORK as a link to INSTALL, swapped INSTALL and WORK, a prefix whose
#     Documents leads outside the run directory are refused (2), and links
#     an earlier run left in WORK (zh-wine, native-root -> INSTALL) are not
#     written through: INSTALL is unchanged in every case.
#   compare_replay_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd -P)
command -v bwrap > /dev/null 2>&1 && bwrap --ro-bind / / --dev /dev --proc /proc --unshare-net -- /bin/true > /dev/null 2>&1 \
	|| { echo "compare_replay_test: no working bwrap; skipped"; exit 77; }
command -v python3 > /dev/null 2>&1 || { echo "compare_replay_test: no python3; skipped"; exit 77; }
mkdir -p "$1" || exit 2
t=$(mktemp -d "$(cd "$1" && pwd -P)/compare_replay_test.XXXXXX") || exit 2
fail=0
# HOME inside the scratch directory for everything run here, so that even a
# broken script under test cannot reach the account's Documents.
HOME="$t/home"; export HOME; mkdir -p "$HOME"
inst="$t/install" fb="$t/fakebin" games="$t/games"
mkdir -p "$inst/Data" "$fb" "$games/Replays" "$games/Maps" "$t/outside"
: > "$inst/INIZH.big"; echo original > "$inst/generalszh.exe"; mkdir "$inst/crc"; : > "$inst/crc/keep"
listing() { (cd "$inst" && find . -exec ls -ld --time-style=+%s {} + | sort); }
before=$(listing)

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
# good, partial (exit 9, frame 0 only), onlyside (frame 50 natively only),
# differ (frame 100 differs), refstop (the reference stops at the check of
# frame 111 after a mismatch), docs (wineboot links Documents outside).
# frames DIR SIDE writes frames 0, 7, 50 (native only, in onlyside), 100, 111.
cat > "$fb/frames.sh" <<'EOF'
frames() {
	for i in 0 7 50 100 111; do
		[ $i -eq 50 ] && { [ "$(cat "$fb/mode")" = onlyside ] && [ "$2" = native ] || continue; }
		[ "$(cat "$fb/mode")" = partial ] && [ $i -ne 0 ] && continue
		[ "$(cat "$fb/mode")" = refstop ] && [ "$2" = reference ] && [ $i -gt 111 ] && continue
		f=$(printf '%s/DebugFrame_%06d.txt' "$1" $i)
		case $i in 0|100) printf '%s:00000 CRC at start of frame %s is 0x00000000\n' $i $i > "$f"
			v=1; [ $i -eq 100 ] && [ "$(cat "$fb/mode")" = differ ] && [ "$2" = native ] && v=2
			printf '%s:00001 CRC of Object 1 (X), owned by player 2, m_objectUpgradesCompleted: 0, health: %s\n' $i $v >> "$f" ;;
		*) printf '%s:00000 Creating AIGroup %s\n' $i $i > "$f" ;;
		esac
	done
}
EOF
cat > "$fb/native" <<EOF
#!/bin/sh
fb="$fb"
. "$fb/frames.sh"
while [ \$# -gt 0 ]; do [ "\$1" = -SaveDebugCRCPerFrame ] && dir=\$2; shift; done
frames "\$dir" native
[ "\$(cat "\$fb/mode")" = partial ] && { echo "replay: played 1 of 300 frames"; exit 9; }
echo "replay: played 200 of 300 frames, 2 logic CRCs computed, CRC MISMATCH"
exit 0
EOF
cat > "$fb/wine" <<EOF
#!/bin/sh
fb="$fb"
. "$fb/frames.sh"
while [ \$# -gt 0 ]; do [ "\$1" = -SaveDebugCRCPerFrame ] && dir=\$2; [ "\$1" = -replay ] && r=\$2; shift; done
echo "Simulating Replay \"\$r\""
frames "\$dir" reference
[ "\$(cat "\$fb/mode")" = partial ] && exit 9
[ "\$(cat "\$fb/mode")" = refstop ] && echo "CRC Mismatch in Frame 100"
echo "Elapsed Time: 00:00 Game Time: 00:03/00:10"
exit 1
EOF
cat > "$fb/wineboot" <<EOF
#!/bin/sh
u="\$WINEPREFIX/drive_c/users/\$USER"
mkdir -p "\$u"
if [ "\$(cat "$fb/mode")" = docs ]; then ln -s "$t/outside" "\$u/Documents"; else mkdir -p "\$HOME/Documents"; ln -s "\$HOME/Documents" "\$u/Documents"; fi
EOF
printf '#!/bin/sh\nfor a; do :; done; echo "$a"\n' > "$fb/winepath"
printf '#!/bin/sh\nexit 0\n' > "$fb/wineserver"
cat > "$fb/i686-w64-mingw32-gcc" <<'EOF'
#!/bin/sh
for a; do case $a in -print-file-name=*) echo "${a#-print-file-name=}"; exit 0 ;; esac; done
while [ $# -gt 0 ]; do [ "$1" = -o ] && : > "$2"; shift; done
EOF
chmod +x "$fb"/*
: > "$t/ref.exe"

run() {	# run MODE EXPECTED PATTERN INSTALL WORK
	echo "$1" > "$fb/mode"
	PATH="$fb:$PATH" sh "$here/compare_replay.sh" "$fb/native" "$t/ref.exe" "$4" "$games" r 111 "$5" > "$t/out.txt" 2>&1
	rc=$?
	if [ $rc -ne "$2" ] || ! grep -q -e "$3" "$t/out.txt"; then
		echo "compare_replay_test: FAIL: $1 ($5): exit $rc (expected $2) or no '$3'"
		cat "$t/out.txt"
		fail=1
	else
		echo "compare_replay_test: $1: exit $rc: ok"
	fi
	[ "$(listing)" = "$before" ] || { echo "compare_replay_test: FAIL: $1: the install changed"; listing; fail=1; }
}
mkdir -p "$t/work"
ln -s "$inst" "$t/work/zh-wine"; ln -s "$inst" "$t/work/native-root"	# an earlier run's names, as links
run partial 3 "comparison is INCOMPLETE" "$inst" "$t/work"
run good 0 "no difference; frames 0-111 requested; 4 frame file(s) on both sides compared through frame 111; object CRC checkpoints compared: 0 100; comparison complete" "$inst" "$t/work"
run onlyside 1 "frame 50: a frame file only on the native side" "$inst" "$t/work"
run differ 1 "DIFFERENCE at frame 100" "$inst" "$t/work"
run docs 2 "links outside the run directory" "$inst" "$t/work"
ln -s "$inst" "$t/worklink"
run good 2 "protected" "$inst" "$t/worklink"
run good 2 "is not a Zero Hour install" "$t/work" "$inst"
[ -e "$t/outside/Command and Conquer Generals Zero Hour Data" ] && { echo "compare_replay_test: FAIL: written outside"; fail=1; }
# refstop: LAST 150, the reference stops at 111.
echo refstop > "$fb/mode"
PATH="$fb:$PATH" sh "$here/compare_replay.sh" "$fb/native" "$t/ref.exe" "$inst" "$games" r 150 "$t/work" > "$t/out.txt" 2>&1
rc=$?
if [ $rc -ne 3 ] || ! grep -q "the reference stopped at frame 111" "$t/out.txt" || ! grep -q "frames 112-150 exist only natively" "$t/out.txt"; then
	echo "compare_replay_test: FAIL: refstop: exit $rc"; cat "$t/out.txt"; fail=1
else
	echo "compare_replay_test: refstop: exit $rc: ok"
fi
[ $fail -eq 0 ] && echo "compare_replay_test: ok" && rm -rf "$t"
exit $fail
