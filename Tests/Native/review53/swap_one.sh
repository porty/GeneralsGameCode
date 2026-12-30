#!/bin/sh
# swap_one.sh MODE GAME REPLAY_FILE TAG [LO HI [TRACE]]: one Windows replay with libm_swap's MODE (the engines copied to
# bin/, ${RTS_LIBM_SWAP_DYLIB_NAME:-libm_swap2.dylib}); prints "ok" or "differ: <first differing check>" and the atan2 calls counted.
set -u
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/build/runs/env.sh"
mode=$1 game=$2 only=$3 tag=$4
case $game in
zh) engine=$top/build/review53/bin/native_headless_engine; reps=$top/GeneralsReplays/GeneralsZH/1.04 ;;
*) engine=$top/build/review53/bin/native_headless_engine_generals; reps=$top/GeneralsReplays/Generals/1.08 ;;
esac
out=$top/build/review53/one/$tag
rm -rf "$out"; mkdir -p "$out"
export RTS_LIBM_SWAP=$mode RTS_LIBM_SWAP_LOG=$out/swap.log RTS_LIBM_SWAP_EXE=$engine RTS_LIBM_SWAP_DYLIB=$top/build/review53/${RTS_LIBM_SWAP_DYLIB_NAME:-libm_swap2.dylib}
export RTS_WINDOWS_REPLAY_ONLY=$only
[ $# -lt 6 ] || export RTS_LIBM_SWAP_RANGE="$5 $6"
[ $# -lt 7 ] || export RTS_LIBM_SWAP_TRACE=$7
(cd "$out" && sh "$top/Tests/Native/tools/macos_sandbox.sh" "$top/build" sh "$top/Tests/Native/retail_windows_replays.sh" "$game" "$top/build/review53/libm_swap_run" "$out" "$reps" > "$out/test.out" 2>&1)
calls=$(sed -n 's/.* atan2 \([0-9]*\) calls.*/\1/p' "$out/swap.log" | sort -n | tail -1)
if grep -q "checks: FAIL" "$out/test.out"; then
	echo "differ ($calls atan2 calls): $(grep -o 'first the CRC of the check at frame [0-9]* is [0-9A-F]*' "$out/test.out" | head -1)"
elif grep -q "retail_windows_replays.sh: PASS" "$out/test.out"; then
	echo "ok ($calls atan2 calls)"
else
	echo "other ($calls): $(tail -1 "$out/test.out" | cut -c1-200)"
fi
