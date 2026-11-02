#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")/.."
[[ $(uname -s) == Linux && $(uname -m) == x86_64 ]] || { echo 'Requires Linux x86-64' >&2; exit 1; }
jobs=${JOBS:-2}
[[ $jobs =~ ^[1-9][0-9]?$ ]] && (( jobs <= 64 )) || { echo 'JOBS must be between 1 and 64' >&2; exit 1; }
build_dir=${BUILD_DIR:-build/linux-amd64-check}
cmake --preset linux-amd64-experimental -B "$build_dir"
# Check the compiler ABI selected by CMake, not merely the host architecture.
compiler_file=$(find "$build_dir/CMakeFiles" -maxdepth 2 -name CMakeCXXCompiler.cmake -print -quit)
[[ -n $compiler_file ]] && grep -Fq 'set(CMAKE_CXX_SIZEOF_DATA_PTR "8")' "$compiler_file" || { echo 'CMake compiler probe is not 64-bit' >&2; exit 1; }
probe=$(find "$build_dir/CMakeFiles" -maxdepth 2 -name CMakeDetermineCompilerABI_CXX.bin -print -quit)
[[ -n $probe ]] && grep -q 'ELF 64-bit.*x86-64' <<< "$(file "$probe")" || { echo 'Compiler probe is not Linux x86-64 ELF' >&2; exit 1; }
cmake --build "$build_dir" --target z_generals --parallel "$jobs"
# A compiler probe alone is insufficient: verify the linked game as well.
game="$build_dir/GeneralsMD/generalszh"
[[ -f $game ]] && grep -q 'ELF 64-bit.*x86-64' <<< "$(file "$game")" || { echo "Expected native game artifact missing or wrong architecture: $game" >&2; exit 1; }
echo "Built native Linux amd64 game: $game (runtime not tested)"
