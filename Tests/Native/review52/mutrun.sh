#!/bin/sh
# mutrun.sh GAME SCENARIO PARALLEL NAME...: each mutant engine through SCENARIO; one line each.
W=/home/shorty/.t3/worktrees/GeneralsGameCode/t3-81dcb0e9-5da98558cf23f6dc
game=$1 scn=$2 par=$3; shift 3
printf '%s\n' "$@" | xargs -r -P "$par" -I{} sh -c 'TAG=mut-'"$scn"'-{}-'"$game"' '"$W"'/build/f52-runs/scripts/scn.sh '"$game"' '"$scn"' '"$W"'/build/f52-runs/mut/{}-'"$game"
