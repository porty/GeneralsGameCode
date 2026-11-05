#!/bin/sh
# Rebuild the Windows reference for the INI CRC from the original EA source and
# compare it with the committed xfer_crc_windows.txt.
#   Tests/Native/Reference/reference.sh [BUILD_DIR]
# Needs git, python3, i686-w64-mingw32-g++ and wine.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build=${1:-/tmp/generals-xfer-crc-reference}
mkdir -p "$build"
python3 "$here/extract_original.py" "$build/original.inc"
i686-w64-mingw32-g++ -std=c++98 -static -O0 -I"$build" -I"$here" "$here/xfer_crc_capture.cpp" -o "$build/xfer_crc_capture.exe" -lws2_32
WINEDEBUG=-all timeout 60 wine "$build/xfer_crc_capture.exe" | tr -d '\r' > "$build/xfer_crc_windows.txt"
diff -u "$here/xfer_crc_windows.txt" "$build/xfer_crc_windows.txt"
echo "xfer CRC reference matches"
