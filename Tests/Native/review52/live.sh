#!/bin/sh
# live.sh GAME HOST NAME [more options]: the windows scenario against the VC6 build under Wine.
. /home/shorty/.t3/worktrees/GeneralsGameCode/t3-81dcb0e9-5da98558cf23f6dc/build/f52-runs/env.sh
game=$1 host=$2 name=$3; shift 3
case $game in
zh) eng=$W/build/f52-rel/Tests/Native/native_w3d_engine exe=$W/build/docker/GeneralsMD/generalszh.exe ;;
generals) eng=$W/build/f52-rel/Tests/Native/native_w3d_engine_generals exe=$W/build/docker/Generals/generalsv.exe ;;
esac
[ -n "${ENGINE:-}" ] && eng=$ENGINE
out=$W/build/f52-runs/live/$name
mkdir -p "$out"
export XDG_RUNTIME_DIR=$W/build/f52-runs/live/rt-$name
mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
export F52_PACKETS=$W/build/f52-runs/live/$name.packets.json
exec timeout ${TMO:-1500} python3 -I $W/build/f52-runs/scripts/f52_lan.py $game "$eng" "$out" ${SCN:-windows} exe="${EXE:-$exe}" host=$host "$@"
