#!/bin/sh
# Compares the logic CRCs retail_coverage.sh left in several builds' output
# directories (one per build: GCC, Clang, sanitizers, -O2, ...): every case's
# CRC sequence must be the same in all of them.
#
#   retail_crc_compare.sh DIR1 DIR2 [DIR...]
set -u
[ $# -ge 2 ] || { echo "usage: retail_crc_compare.sh DIR1 DIR2 [DIR...]"; exit 2; }
ref=$1
shift
fail=0
compared=0
for crc in "$ref"/*.crc; do
	name=$(basename "$crc")
	case $name in *.again.crc) continue ;; esac
	for dir in "$@"; do
		if [ ! -f "$dir/$name" ]; then
			echo "retail_crc_compare.sh: $name missing in $dir"; fail=1; continue
		fi
		if cmp -s "$crc" "$dir/$name" && [ -s "$crc" ]; then
			compared=$((compared + 1))
		else
			echo "retail_crc_compare.sh: FAIL: $name differs between $ref and $dir"
			diff "$crc" "$dir/$name" | head -4
			fail=1
		fi
	done
	echo "retail_crc_compare.sh: $name: $(wc -l < "$crc") CRCs"
done
[ $compared -gt 0 ] || { echo "retail_crc_compare.sh: FAIL: nothing compared"; fail=1; }
[ $fail -eq 0 ] && echo "retail_crc_compare.sh: PASS: $compared comparison(s), all equal"
exit $fail
