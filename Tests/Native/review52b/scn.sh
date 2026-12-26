#!/bin/sh
# scn.sh GAME SCENARIO [KEY=VALUE...]: one scenario in its own namespaces; ENGINE, TAG, TMO from the environment.
. /home/shorty/.t3/worktrees/GeneralsGameCode/t3-174b14dc-90d1c70a3131af12/build/f52b-runs/env.sh
game=$1 scn=$2; shift 2
case $game in
zh) eng=$W/build/f52b-rel/Tests/Native/native_w3d_engine ;;
generals) eng=$W/build/f52b-rel/Tests/Native/native_w3d_engine_generals ;;
esac
[ -n "${ENGINE:-}" ] && eng=$ENGINE
tag=${TAG:-$game-$scn}
[ -n "$tag" ] || exit 2
S=$W/build/f52b-runs/scn
out=$S/$tag
mkdir -p "$out"
export XDG_RUNTIME_DIR=$S/rt-$tag
mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
export F52_PACKETS=$S/$tag.packets.json
timeout ${TMO:-900} python3 -I $W/Tests/Native/review52b/f52b_lan.py $game "$eng" "$out" $scn "$@" > $S/$tag.log 2>&1
rc=$?
[ -n "${KEEP:-}" ] || case "$out" in */build/f52b-runs/scn/?*) rm -rf "$out" ;; esac
echo "$tag rc=$rc $(grep -c 'lan: ok' $S/$tag.log) ok, $(grep -c 'lan: FAIL' $S/$tag.log) FAIL"
