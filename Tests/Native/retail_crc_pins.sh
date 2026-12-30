#!/bin/sh
# Judges one Windows replay's native playback against its pinned native logic
# CRCs (retail_windows_replays_<game>_crcs.txt):
#
#   retail_crc_pins.sh PINS REPLAY_FILE_NAME LOG
#
# LOG: native_headless_engine's output for that replay ("crc: frame F 0xC",
# printed for every 100th logic frame). Exit 0 when every frame pinned for
# REPLAY_FILE_NAME has its pinned CRC in LOG; 1 when one differs or is
# missing, or when PINS has no line for REPLAY_FILE_NAME. Prints one line per
# problem, or one "pins: ... ok" line.
#
# Why: every committed replay mismatches the Windows recording at its first
# recorded check (retail_windows_replays_<game>.txt), the earliest frame at
# which a mismatch can be detected at all, so the first-mismatch baseline
# cannot catch a change of the native simulation before that check. The
# pinned CRCs can, in either direction: a regression and a fix both change
# them. When a change is meant to alter the simulation (a step towards the
# Windows CRCs, say), check that the new values are the same in every build
# (GCC and Clang, debug and -O2), then copy the observed file the Windows
# replay test writes (crc_pins_observed.txt in its output directory) over the
# committed one and say why in the commit.
set -u
pins=$1 name=$2 log=$3
lines=$(awk -v n="$name" '/^#/ || NF < 3 { next } { f = $1; c = $2; sub(/^[0-9]+ 0x[0-9A-Fa-f]+ /, ""); if ($0 == n) print f, c }' "$pins")
if [ -z "$lines" ]; then
	echo "pins: FAIL: '$name' has no pinned CRCs in $pins"
	exit 1
fi
# (No here-document: under macos_sandbox.sh Apple's /bin/sh cannot make one, the
# loop then ran zero times and the replay "passed"; batch 53b. The loop is a
# pipeline's last part, whose status is the pipeline's: 0 only when every pinned
# frame was compared.)
wanted=$(printf '%s\n' "$lines" | grep -c .)
printf '%s\n' "$lines" | {
	bad=0 compared=0
	while read -r frame crc; do
		compared=$((compared + 1))
		got=$(sed -n "s/^crc: frame $frame \\(0x[0-9A-Fa-f]*\\)\$/\\1/p" "$log" | head -n 1)
		if [ -z "$got" ]; then
			echo "pins: FAIL: '$name': no native CRC of frame $frame in the log (pinned $crc)"
			bad=1
		elif [ "$got" != "$crc" ]; then
			echo "pins: FAIL: '$name': the native CRC of frame $frame is $got, pinned $crc: the simulation before the first recorded check changed (a regression, or a fix: then see retail_crc_pins.sh to update the pins)"
			bad=1
		fi
	done
	[ $compared -gt 0 ] && [ $compared -eq "$wanted" ] || { echo "pins: FAIL: '$name': $compared of $wanted pinned frames compared"; bad=1; }
	[ $bad -eq 0 ]
} || exit 1
echo "pins: '$name': $(printf '%s\n' "$lines" | awk '{ printf "%s%s", (NR > 1 ? ", " : ""), $1 }') ok"
