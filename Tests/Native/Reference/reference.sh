#!/bin/sh
# Rebuild the Windows references from the original EA source and compare them
# with the committed files:
#   xfer_crc_windows.txt  INI/XferCRC (xfer_crc_capture.cpp)
#   random_windows.txt    RandomValue (random_capture.cpp), built at -O0 and -O2
#                         to show the x87 results do not depend on spilling
#   wide_wire_windows.txt WideChar wire bytes (wide_wire_capture.cpp): chat text,
#                         WIDECHAR arguments and replay header strings as the
#                         original code writes them with the 2-byte wchar_t
#   quoted_printable_windows.txt QuotedPrintable encode/decode (quoted_printable_capture.cpp)
#   Tests/Native/Reference/reference.sh [BUILD_DIR]
# Needs git, python3, i686-w64-mingw32-g++ and wine.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build=${1:-/tmp/generals-native-reference}
mkdir -p "$build"
cxx="i686-w64-mingw32-g++ -std=c++98 -static -I$build -I$here"
run() { WINEDEBUG=-all timeout 120 wine "$1" | tr -d '\r'; }

python3 "$here/extract_original.py" xfer "$build/original.inc"
$cxx -O0 "$here/xfer_crc_capture.cpp" -o "$build/xfer_crc_capture.exe" -lws2_32
run "$build/xfer_crc_capture.exe" > "$build/xfer_crc_windows.txt"
diff -u "$here/xfer_crc_windows.txt" "$build/xfer_crc_windows.txt"
echo "xfer CRC reference matches"

python3 "$here/extract_original.py" random "$build/original_random.inc"
for opt in O0 O2; do
	$cxx -$opt -mfpmath=387 "$here/random_capture.cpp" -o "$build/random_capture_$opt.exe"
	run "$build/random_capture_$opt.exe" > "$build/random_windows_$opt.txt"
	diff -u "$here/random_windows.txt" "$build/random_windows_$opt.txt"
done
echo "random value reference matches (-O0 and -O2)"

# C++11 for <cstdint> (VC6 takes stdint_subset.h); wchar_t is 2 bytes either way.
i686-w64-mingw32-g++ -std=c++11 -static -O0 -I"$here/../../../Core/GameEngine/Include" \
	-I"$here/../../../Dependencies/Precompiled" -I"$here" \
	"$here/wide_wire_capture.cpp" -o "$build/wide_wire_capture.exe"
run "$build/wide_wire_capture.exe" > "$build/wide_wire_windows.txt"
diff -u "$here/wide_wire_windows.txt" "$build/wide_wire_windows.txt"
! grep -q DIFFERENT "$build/wide_wire_windows.txt"
echo "wide char wire reference matches (WideCharWire.h writes the original bytes on Windows)"

# QuotedPrintable as Windows runs it before the native rewrite (c6be01695: the
# upstream code with unsigned byte reads, which the rewrite keeps on Windows).
# The checked-out code's Windows branch must write the same (the "windows:" line).
python3 "$here/extract_original.py" quoted "$build/original_quoted.inc" c6be01695
python3 "$here/extract_original.py" quoted "$build/rewritten_quoted.inc" worktree
i686-w64-mingw32-g++ -std=c++11 -static -O0 -I"$build" -I"$here/../../../Core/GameEngine/Include" \
	-I"$here/../../../Dependencies/Precompiled" -I"$here" \
	"$here/quoted_printable_capture.cpp" -o "$build/quoted_printable_capture.exe"
run "$build/quoted_printable_capture.exe" > "$build/quoted_printable_windows.txt"
diff -u "$here/quoted_printable_windows.txt" "$build/quoted_printable_windows.txt"
! grep -q DIFFERENT "$build/quoted_printable_windows.txt"
echo "quoted-printable reference matches (the rewrite writes the original output on Windows)"
