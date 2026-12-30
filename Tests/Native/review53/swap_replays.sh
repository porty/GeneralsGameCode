#!/bin/sh
# swap_replays.sh MODE GAME [ONLY]: the Windows replays of GAME (zh|generals) with libm_swap's MODE under the engine.
set -u
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/build/runs/env.sh"
mode=$1 game=$2
case $game in
zh) engine=$top/build/review53/bin/native_headless_engine; reps=$top/GeneralsReplays/GeneralsZH/1.04 ;;
*) engine=$top/build/review53/bin/native_headless_engine_generals; reps=$top/GeneralsReplays/Generals/1.08 ;;
esac
out=$top/build/review53/replays/${RTS_LIBM_SWAP_TAG:-$mode}-$game
mkdir -p "$out"
export RTS_LIBM_SWAP=$mode RTS_LIBM_SWAP_LOG=$out/swap.log RTS_LIBM_SWAP_EXE=$engine RTS_LIBM_SWAP_DYLIB=$top/build/review53/${RTS_LIBM_SWAP_DYLIB_NAME:-libm_swap.dylib}
[ $# -lt 3 ] || export RTS_WINDOWS_REPLAY_ONLY=$3
cd "$out" && sh "$top/Tests/Native/tools/macos_sandbox.sh" "$top/build" sh "$top/Tests/Native/retail_windows_replays.sh" "$game" "$top/build/review53/libm_swap_run" "$out" "$reps" > "$out/test.out" 2>&1
echo "exit $?" >> "$out/test.out"
