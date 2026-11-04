#!/bin/sh
set -eu
build_dir="${1:-/tmp/generals-unicode-ci}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
cmake -S "$root/Tests/Unicode" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DUNICODE_SANITIZERS="${UNICODE_SANITIZERS:-OFF}"
cmake --build "$build_dir" --parallel 2
ctest --test-dir "$build_dir" --output-on-failure
