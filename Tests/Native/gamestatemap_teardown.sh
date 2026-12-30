#!/bin/sh
# GameStateMap's destructor runs after GameState's (the subsystems end in the
# reverse order of their start) and clears the save folder's scratch maps:
# clearScratchPadMaps must not use TheGameState natively, unless what it calls
# is a static member (Zero Hour's getSaveDirectory). Only UBSan sees such a
# call run (on macOS; batch 53): it reads nothing of the object today, so
# a release tree passes with it. Hence the source is read (batch 53b).
#
#   gamestatemap_teardown.sh SOURCE_ROOT
set -u
root=$1
fail() { echo "gamestatemap_teardown: FAIL: $*"; exit 1; }
for game in Generals GeneralsMD; do
	source=$root/$game/Code/GameEngine/Source/Common/System/SaveGame/GameStateMap.cpp
	header=$root/$game/Code/GameEngine/Include/Common/GameState.h
	[ -f "$source" ] && [ -f "$header" ] || fail "$game: no $source or $header"
	# The function's branch for native builds, without comments.
	native=$(awk '/^void GameStateMap::clearScratchPadMaps\(\)/ { f = 1 } f && /^#ifndef _WIN32/ { n = 1; next } f && /^#else/ { exit } n' "$source" | sed 's,//.*,,')
	printf '%s\n' "$native" | grep -q getFileListInDirectory || fail "$game: clearScratchPadMaps' native branch was not found"
	uses=$(printf '%s\n' "$native" | grep -o 'TheGameState *->[^(]*' | sed 's/.*> *//' | sort -u)
	for f in $uses; do
		grep -qE "^[[:space:]]*static .*[^A-Za-z0-9_]$f *\(" "$header" || fail "$game: clearScratchPadMaps calls TheGameState->$f, after TheGameState is gone"
	done
	echo "gamestatemap_teardown: $game: ${uses:+static }${uses:-no use of TheGameState}"
done
