#!/bin/sh
# Judges one Windows replay's native playback against the CRC pinned for every
# one of its checks (retail_windows_replays_<game>_checks.txt, batch 47b):
#
#   retail_check_pins.sh PINS REPLAY_FILE_NAME LOG [OBSERVED]
#
# LOG: native_headless_engine's output for that replay with RTS_REPLAY_CRC_LOG=1
# ("crc check: frame F computed C recorded R" at every CRC the recording holds).
# PINS holds, after a line "replay FILE NAME", one line per check:
#
#   FRAME CRC vc6          the VC6 build of this source computes the same CRC
#                          (run under Wine, past its mismatch too): verified
#   FRAME CRC native VC6   the VC6 build computes VC6 here: native differs from
#                          it, CRC only pins the native simulation
#
# RTS_CHECK_PINS_PREFIX=1 (batch 51c): a log that ends early (a playback
# stopped by an expected sanitizer report) is judged up to its last check; the
# pinned checks after it are not missing.
#
# Exit 0 when the log's checks are the pinned frames with the pinned CRCs; 1
# when one differs, is missing or is not pinned, or REPLAY_FILE_NAME has no
# pins. Prints one line for the first difference (its kind, and whether the new
# value is the VC6 build's), or one "checks: ... ok" line.
#
# OBSERVED: appends the log's checks in PINS' format, each judged against the
# VC6 build's value PINS knows for its frame ("native unknown" for a frame PINS
# does not have). When a change is meant to alter the simulation, check that the
# new values are the same in every build (GCC and Clang, debug and -O2, arm64),
# then replace PINS with the header and the observed file, and say why in the
# commit; a "vc6" line that became "native" is a regression against VC6.
set -u
pins=$1 name=$2 log=$3 observed=${4:-/dev/null}
awk -v name="$name" -v observed="$observed" -v prefix="${RTS_CHECK_PINS_PREFIX:-0}" '
FNR == 1 { file++ }
file == 1 && /^#/ { next }
file == 1 && /^replay / { current = substr($0, 8); if (current == name) have = 1; next }
file == 1 && current == name && NF >= 3 {
	n++; frame[n] = $1; pin[$1] = $2; kind[$1] = $3; vc6[$1] = ($3 == "vc6") ? $2 : $4
	if ($3 == "vc6") verified++
	next
}
file == 1 { next }
/^crc check: frame [0-9]+ computed / {
	f = $4; c = toupper($6)
	if (f in got) next	# one line per check; a second player s is the same frame
	got[f] = c; seen++; order[seen] = f; if (f + 0 > last + 0) last = f
	if (first == "" && c != toupper($8)) first = f
}
END {
	print "replay " name > observed
	for (i = 1; i <= seen; i++) {
		f = order[i]; v = (f in vc6) ? vc6[f] : "unknown"
		if (got[f] == v) print f, got[f], "vc6" > observed; else print f, got[f], "native", v > observed
	}
	if (!have || n == 0) { print "checks: FAIL: \047" name "\047 has no pinned checks"; exit 1 }
	bad = 0
	judged = n
	if (prefix == 1) { judged = 0; for (i = 1; i <= n; i++) if (frame[i] + 0 <= last + 0) judged++ }
	if (prefix == 1 && judged == 0) { print "checks: FAIL: \047" name "\047: the log has no check"; exit 1 }
	for (i = 1; i <= n; i++) {
		f = frame[i]
		if (prefix == 1 && f + 0 > last + 0) continue
		if (!(f in got)) { bad++; if (bad == 1) what = "no check at frame " f " in the log (pinned " pin[f] ")"; continue }
		if (got[f] == pin[f]) continue
		bad++
		if (bad > 1) continue
		what = "the CRC of the check at frame " f " is " got[f] ", pinned " pin[f]
		if (kind[f] == "vc6") what = what " (the VC6 build\047s value too: a regression"
		else if (got[f] == vc6[f]) what = what " (now the VC6 build\047s value: an improvement, update the pins"
		else what = what " (a native pin, the VC6 build computes " vc6[f] ": the simulation changed"
		what = what ((first != "" && f + 0 > first + 0) ? "; after the recording\047s first mismatch at " first ")" : ")")
	}
	for (i = 1; i <= seen; i++) if (!(order[i] in pin)) { bad++; if (bad == 1) what = "the check at frame " order[i] " is not pinned" }
	if (bad) { print "checks: FAIL: \047" name "\047: " bad " of " judged " pinned checks differ: first " what; exit 1 }
	if (judged < n) { print "checks: \047" name "\047: " judged " of " n " ok, to the log\047s end at frame " last; exit 0 }
	print "checks: \047" name "\047: " n " ok (" verified + 0 " equal the VC6 build\047s, " n - verified " pin the native simulation only)"
}' "$pins" "$log"
