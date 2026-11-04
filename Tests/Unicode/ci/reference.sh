#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
build=${1:-/tmp/generals-unicode-reference}
mkdir -p "$build/reference" "$build/current"
python3 "$root/Tests/Unicode/generate.py" "$build/reference/methods.inc" a45e163d0
python3 "$root/Tests/Unicode/generate.py" "$build/current/methods.inc"
i686-w64-mingw32-g++ -std=c++98 -static -DREFERENCE -DWIDTH=16 -I"$build/reference" -I"$root/Core/GameEngine/Include" "$root/Tests/Unicode/capture.cpp" -o "$build/reference.exe"
WINEDEBUG=-all timeout 60 wine "$build/reference.exe" | tr -d '\r' > "$build/reference.txt"
diff -u "$root/Tests/Unicode/windows-reference.txt" "$build/reference.txt"
for width in 16 32; do
 c++ -std=c++98 -DWIDTH=$width -I"$build/current" -I"$root/Core/GameEngine/Include" "$root/Tests/Unicode/capture.cpp" -o "$build/native$width"
 "$build/native$width" > "$build/native$width.txt"
 python3 "$root/Tests/Unicode/compare.py" "$build/reference.txt" "$build/native$width.txt"
done
