#!/bin/sh
# scn.sh GAME SCENARIO [ENGINE]: one review scenario (f52_scn.py) or one of lan_test.py's, in its own namespaces.
. /home/shorty/.t3/worktrees/GeneralsGameCode/t3-81dcb0e9-5da98558cf23f6dc/build/f52-runs/env.sh
game=$1 scn=$2
case $game in
zh) eng=$W/build/f52-rel/Tests/Native/native_w3d_engine ;;
generals) eng=$W/build/f52-rel/Tests/Native/native_w3d_engine_generals ;;
esac
[ -n "${3:-}" ] && eng=$3
tag=${TAG:-$game-$scn}
out=$W/build/f52-runs/scn/$tag
mkdir -p "$out"
export XDG_RUNTIME_DIR=$W/build/f52-runs/scn/rt-$tag
mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
export F52_PACKETS=$W/build/f52-runs/scn/$tag.packets.json
timeout ${TMO:-900} python3 -I $W/build/f52-runs/scripts/f52_lan.py $game "$eng" "$out" $scn > $W/build/f52-runs/scn/$tag.log 2>&1
rc=$?
rm -rf "$out"
echo "$tag rc=$rc $(grep -c 'lan: ok' $W/build/f52-runs/scn/$tag.log) ok, $(grep -c 'lan: FAIL' $W/build/f52-runs/scn/$tag.log) FAIL"
