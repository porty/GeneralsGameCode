#!/bin/sh
# Judges one Windows replay's native playback by the logic CRCs of its
# recording (batch 54): at every check the native build must compute the CRC the
# recorded game sent, which is the one VC6's build computes on real Windows.
#
#   retail_check_pins.sh PINS REPLAY_FILE_NAME LOG
#
# LOG: native_headless_engine's output for that replay with RTS_REPLAY_CRC_LOG=1
# ("crc check: frame F computed C recorded R" at every CRC the recording holds).
# PINS (retail_windows_replays_<game>_checks.txt) holds, after a line
# "replay FILE NAME", one line "FRAME CRC" per check: what VC6's build of this
# source computed there on real Windows. The pins say which checks there must
# be (a playback that lost some would otherwise pass) and that the recorded
# CRCs the playback compares with are those.
#
# RTS_CHECK_PINS_PREFIX=1 (batch 51c): a log that ends early (a playback
# stopped by an expected sanitizer report) is judged up to its last check; the
# pinned checks after it are not missing.
#
# Exit 0 when the log's checks are the pinned frames and every line's computed
# and recorded CRC is the pinned one; 1 when one differs, is missing or is not
# pinned, or REPLAY_FILE_NAME has no pins. Prints one line for the first
# difference, or one "checks: ... ok" line.
set -u
pins=$1 name=$2 log=$3
awk -v name="$name" -v prefix="${RTS_CHECK_PINS_PREFIX:-0}" '
FNR == 1 { file++ }
file == 1 && /^#/ { next }
file == 1 && /^replay / { current = substr($0, 8); if (current == name) have = 1; next }
file == 1 && current == name && NF >= 2 { n++; frame[n] = $1; pin[$1] = toupper($2); next }
file == 1 { next }
/^crc check: frame [0-9]+ computed / {	# one line per player whose CRC the recording has at that frame
	f = $4; c = toupper($6); r = toupper($8)
	if (!(f in got)) { seen++; got[f] = c }
	if (f + 0 > last + 0) last = f
	if (!(f in pin)) note(f, "the check at frame " f " is not pinned")
	else if (c != pin[f]) note(f, "the CRC of the check at frame " f " is " c ", the recorded game\047s is " pin[f])
	else if (r != pin[f]) note(f, "the recording\047s CRC at frame " f " is " r ", pinned " pin[f])
}
function note(f, text) { if (f in noted) return; noted[f] = 1; bad++; if (bad == 1) what = text }
END {
	if (!have || n == 0) { print "checks: FAIL: \047" name "\047 has no pinned checks"; exit 1 }
	if (seen == 0) { print "checks: FAIL: \047" name "\047: the log has no check"; exit 1 }
	for (i = 1; i <= n; i++) {
		f = frame[i]
		if (prefix == 1 && f + 0 > last + 0) continue
		judged++
		if (!(f in got)) note(f, "no check at frame " f " in the log (pinned " pin[f] ")")
	}
	if (bad) { print "checks: FAIL: \047" name "\047: " bad " of " judged " checks are wrong: first " what; exit 1 }
	if (judged < n) { print "checks: \047" name "\047: " judged " of " n " ok, to the log\047s end at frame " last; exit 0 }
	print "checks: \047" name "\047: all " n " equal the recorded game\047s"
}' "$pins" "$log"
