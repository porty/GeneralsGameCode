#!/bin/sh
# The shim's GDI text metrics against a reference (batch 39b;
# tools/gdi_text_reference.cpp, tools/gdi_reference_compare.py):
#
#   gdi_reference.sh EXE PYTHON DIR selftest
#   gdi_reference.sh EXE PYTHON DIR windows REFERENCE
#
# EXE: gdi_text_reference built over the shim; its output is the shim's.
# selftest: the comparer finds no difference between the shim's output and
# itself, and exactly one in a copy with one advance changed (Arial 12 point
# regular's 'A'). windows: the shim against the Windows capture (77 without
# the file).
set -u
exe=$1 python=$2 dir=$3 mode=$4
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$dir" || exit 2
"$exe" > "$dir/shim.txt" || { echo "gdi_reference.sh: FAIL the capture tool failed over the shim"; exit 1; }
compare="$python -I $here/tools/gdi_reference_compare.py"
if [ "$mode" = selftest ]; then
	$compare "$dir/shim.txt" "$dir/shim.txt" || exit 1
	# 'A' is the 34th advance (0x41 - 0x20 + 1) after "adv KEY".
	awk '$1 == "adv" && $2 == "Arial|12|0|0" { $(2 + 34) = $(2 + 34) + 1 } { print }' "$dir/shim.txt" > "$dir/perturbed.txt"
	$compare "$dir/perturbed.txt" "$dir/shim.txt" --expect-diff 1 || exit 1
	echo "gdi_reference.sh: PASS"
	exit 0
fi
$compare "$5" "$dir/shim.txt"
