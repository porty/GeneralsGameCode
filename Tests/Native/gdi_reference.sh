#!/bin/sh
# The shim's GDI text metrics against a reference (batch 39b;
# tools/gdi_text_reference.cpp, tools/gdi_reference_compare.py):
#
#   gdi_reference.sh EXE PYTHON DIR selftest
#   gdi_reference.sh EXE PYTHON DIR windows REFERENCE
#
# EXE: gdi_text_reference built over the shim; its output is the shim's.
# selftest: the comparer finds no difference between the shim's output and
# itself (every comparable line compared), and exactly three in a copy with
# three values changed (Arial's and Courier New's 12 point 'A' advance, a
# Times New Roman string's width), where it fails without --expect-diff.
# windows: the shim against the Windows capture (77 without
# the file).
set -u
exe=$1 python=$2 dir=$3 mode=$4
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$dir" || exit 2
"$exe" > "$dir/shim.txt" || { echo "gdi_reference.sh: FAIL the capture tool failed over the shim"; exit 1; }
compare="$python -I $here/tools/gdi_reference_compare.py"
if [ "$mode" = selftest ]; then
	# Itself: no difference, and every comparable line compared.
	$compare "$dir/shim.txt" "$dir/shim.txt" > "$dir/self.log" || { cat "$dir/self.log"; exit 1; }
	cat "$dir/self.log"
	lines=$(grep -c -E '^(tm|adv|text) ' "$dir/shim.txt")
	grep -q "^gdi_reference_compare.py: $lines line(s) compared of the reference's $lines, 0 differ" "$dir/self.log" \
		|| { echo "gdi_reference.sh: FAIL not all $lines comparable lines were compared"; exit 1; }
	# Three values changed, each on a line of its own kind and face: Arial 12
	# point regular's 'A' advance (the 34th value: 0x41 - 0x20 + 1), Courier
	# New 12 point regular's 'A' advance and Times New Roman 12 point bold's
	# first string's width (faces with spaces in their names; batch 39c: the
	# comparer split those keys apart and passed such changes).
	awk '
		/^adv Arial\|12\|0\|0 / { $(2 + 34) = $(2 + 34) + 1 }
		/^adv Courier New\|12\|0\|0 / { $(3 + 34) = $(3 + 34) + 1 }
		/^text Times New Roman\|12\|1\|0 / && !t { $(NF - 1) = $(NF - 1) + 1; t = 1 }
		{ print }' "$dir/shim.txt" > "$dir/perturbed.txt"
	changed=$(diff "$dir/shim.txt" "$dir/perturbed.txt" | grep -c '^>')
	[ "$changed" -eq 3 ] || { echo "gdi_reference.sh: FAIL the perturbed copy has $changed changed lines, not 3"; exit 1; }
	$compare "$dir/perturbed.txt" "$dir/shim.txt" --expect-diff 3 || exit 1
	# Without --expect-diff the same comparison must fail, naming each line.
	if $compare "$dir/perturbed.txt" "$dir/shim.txt" > "$dir/perturbed.log"; then
		echo "gdi_reference.sh: FAIL the comparer passed a copy with three values changed"; exit 1
	fi
	for k in 'adv Arial|12|0|0' 'adv Courier New|12|0|0' 'text Times New Roman|12|1|0 '; do
		grep -qF "differs: $k" "$dir/perturbed.log" || { echo "gdi_reference.sh: FAIL the comparer did not name $k"; exit 1; }
	done
	echo "gdi_reference.sh: the perturbed copy fails, its three lines named"
	echo "gdi_reference.sh: PASS"
	exit 0
fi
$compare "$5" "$dir/shim.txt"
