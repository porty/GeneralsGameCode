#!/bin/sh
set -eu
build_dir="${1:-/tmp/generals-unicode-ci}"
cmake -S Tests/Unicode -B "$build_dir"
cmake --build "$build_dir" --parallel 2
ctest --test-dir "$build_dir" --output-on-failure
