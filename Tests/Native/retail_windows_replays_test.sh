#!/bin/sh
# retail_windows_replays.sh's first-mismatch baseline with a fake engine and a
# fake install (RTS_RETAIL_ZH_DIR): a replay whose first CRC mismatch comes
# earlier than its baseline fails, as does one without a baseline line; at or
# after the baseline, or no mismatch, passes. The pinned native CRCs of
# frames 0, 100 and 200 (RTS_WINDOWS_REPLAY_CRC_PINS): a replay whose CRC at
# a pinned frame differs (with its first mismatch still at the baseline,
# which the baseline alone passed), one without pins, or a log without a
# pinned frame's CRC fails; the observed values are written in the pins
# format. The fake engine prints what the driver prints for a replay. Skipped
# (77) without a working bwrap, as the retail scripts are.
#   retail_windows_replays_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd -P)
mkdir -p "$1" || exit 2
t=$(mktemp -d "$(cd "$1" && pwd -P)/retail_windows_replays_test.XXXXXX") || exit 2
mkdir -p "$t/install" "$t/games/Replays" "$t/games/Maps" "$t/root"
: > "$t/install/INIZH.big"
for r in a b "c d"; do : > "$t/games/Replays/$r.rep"; done
# The fake engine: the frame of each replay's first mismatch from $t/frames
# ("-": none).
{
	echo '#!/bin/sh'
	echo 'while [ $# -gt 0 ]; do [ "$1" = --replay ] && r=$(basename "$2"); shift; done'
	echo "f=\$(awk -v n=\"\$r\" '{ f = \$1; sub(/^[0-9-]+ /, \"\"); if (\$0 == n) print f }' \"$t/frames\")"
	echo "awk -v n=\"\$r\" '{ f = \$1; c = \$2; sub(/^[0-9]+ [^ ]+ /, \"\"); if (\$0 == n) print \"crc: frame \" f \" \" c }' \"$t/crcs\""
	echo 'echo "replay: played 300 of 300 frames, 3 logic CRCs computed, CRC MISMATCH"'
	echo '[ "$f" = - ] || echo "replay: first CRC mismatch seen at logic frame $f (played on; assertions after it are counted, not judged)"'
	echo 'echo "engine: PASS: replay"'
} > "$t/engine"
chmod +x "$t/engine"
printf '%s\n' '# test baseline' '112 a.rep' '113 b.rep' '166 c d.rep' > "$t/baseline"
# The pins, and the CRCs the fake engine prints (the same unless a case changes them).
pins() {
	echo '# test pins'
	for r in a.rep b.rep "c d.rep"; do printf '0 0x0000000A %s\n100 0x000000B0 %s\n200 0x00000C00 %s\n' "$r" "$r" "$r"; done
}
pins > "$t/pins"; grep -v '^#' "$t/pins" > "$t/crcs"
fail=0
run() {	# run EXPECTED_EXIT PATTERN FRAMES...
	expected=$1 pattern=$2; shift 2
	printf '%s\n' "$@" > "$t/frames"
	RTS_RETAIL_ZH_DIR="$t/install" RTS_WINDOWS_REPLAY_BASELINE="$t/baseline" RTS_WINDOWS_REPLAY_CRC_PINS="$t/pins" \
		sh "$here/retail_windows_replays.sh" zh "$t/engine" "$t/root" "$t/games" > "$t/out.txt" 2>&1
	rc=$?
	if [ $rc -eq 77 ]; then
		echo "retail_windows_replays_test: skipped (the retail scripts skip without a working bwrap)"
		rm -rf "$t"
		exit 77
	fi
	if [ $rc -ne "$expected" ] || ! grep -q -e "$pattern" "$t/out.txt"; then
		echo "retail_windows_replays_test: FAIL: frames '$*': exit $rc (expected $expected) or no '$pattern'"
		cat "$t/out.txt"
		fail=1
	else
		echo "retail_windows_replays_test: frames '$*': exit $rc: ok"
	fi
}
run 0 "PASS: 3 replay(s) played" "112 a.rep" "113 b.rep" "166 c d.rep"
run 0 "later than its baseline 112: update it" "200 a.rep" "113 b.rep" "- c d.rep"
run 1 "first CRC mismatch at frame 111, earlier than its baseline 112" "111 a.rep" "113 b.rep" "166 c d.rep"
run 1 "frame 165, earlier than its baseline 166" "112 a.rep" "113 b.rep" "165 c d.rep"
# The observed CRCs, in the pins format.
obs=$(sed -n 's/^retail_windows_replays.sh: the native CRCs observed (pins format): //p' "$t/out.txt")
if [ -z "$obs" ] || ! cmp -s "$obs" "$t/pins"; then
	echo "retail_windows_replays_test: FAIL: the observed CRCs ('$obs') are not the pins"; fail=1
else
	echo "retail_windows_replays_test: observed CRCs written in the pins format: ok"
fi
# A pinned CRC changed, the first mismatch still at its baseline.
sed 's/^100 0x000000B0 c d.rep$/100 0x000000B1 c d.rep/' "$t/pins" | grep -v '^#' > "$t/crcs"
run 1 "the native CRC of frame 100 is 0x000000B1, pinned 0x000000B0" "112 a.rep" "113 b.rep" "166 c d.rep"
# A log without the CRC of a pinned frame.
grep -v '^200 0x00000C00 a.rep$' "$t/pins" | grep -v '^#' > "$t/crcs"
run 1 "'a.rep': no native CRC of frame 200 in the log" "112 a.rep" "113 b.rep" "166 c d.rep"
# A replay without pins.
grep -v '^#' "$t/pins" > "$t/crcs"
grep -v ' b.rep$' "$t/pins" > "$t/pins.new"; mv "$t/pins.new" "$t/pins"
run 1 "'b.rep' has no pinned CRCs" "112 a.rep" "113 b.rep" "166 c d.rep"
pins > "$t/pins"
printf '%s\n' '112 a.rep' '113 b.rep' > "$t/baseline"
run 1 "'c d.rep' has no first-mismatch baseline" "112 a.rep" "113 b.rep" "166 c d.rep"
[ $fail -eq 0 ] && echo "retail_windows_replays_test: ok" && rm -rf "$t"
exit $fail
