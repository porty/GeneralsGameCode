#!/bin/sh
# Judges one Windows replay's native playback against the committed baseline
# of its first CRC mismatch (retail_windows_replays_<game>.txt):
#
#   retail_mismatch_baseline.sh BASELINE REPLAY_FILE_NAME LOG
#
# LOG: native_headless_engine's output for that replay. Exit 0 when the first
# mismatch ("replay: first CRC mismatch seen at logic frame N") is at the
# baseline's frame or later, or there is none (both reported); 1 when it comes
# earlier, or when BASELINE has no line for REPLAY_FILE_NAME. Prints one line.
set -u
baseline=$1 name=$2 log=$3
min=$(awk -v n="$name" '/^#/ || NF < 2 { next } { f = $1; sub(/^[0-9]+ /, ""); if ($0 == n) { print f; exit } }' "$baseline")
case $min in
''|*[!0-9]*) echo "baseline: FAIL: '$name' has no first-mismatch baseline in $baseline"; exit 1 ;;
esac
first=$(sed -n 's/^replay: first CRC mismatch seen at logic frame \([0-9]*\).*/\1/p' "$log" | head -n 1)
if [ -z "$first" ]; then
	echo "baseline: '$name': no CRC mismatch (baseline: first at $min); better than the baseline: update it"
	exit 0
fi
if [ "$first" -lt "$min" ]; then
	echo "baseline: FAIL: '$name': first CRC mismatch at frame $first, earlier than its baseline $min (a regression)"
	exit 1
fi
if [ "$first" -gt "$min" ]; then
	echo "baseline: '$name': first CRC mismatch at frame $first, later than its baseline $min: update it"
else
	echo "baseline: '$name': first CRC mismatch at frame $first (baseline $min)"
fi
exit 0
