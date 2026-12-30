#!/bin/sh
# GameStateMap's destructor runs after GameState's (the subsystems end in the
# reverse order of their start) and clears the save folder's scratch maps:
# clearScratchPadMaps must not use TheGameState natively, unless what it calls
# is a static member (Zero Hour's getSaveDirectory). Only UBSan sees such a
# call run (on macOS; batch 53): it reads nothing of the object today, so
# a release tree passes with it. Hence the source is read (batch 53b): the only
# form of the name allowed in the function's native branch and in the destructor
# is "TheGameState->STATIC(" (batch 53c: not a copy of the pointer, nor
# "(*TheGameState)").
#
#   gamestatemap_teardown.sh SOURCE_ROOT              checks the sources
#   gamestatemap_teardown.sh --self-test SOURCE_ROOT SCRATCH
#      checks that the check fails on copies of them with such uses added
set -u
fail() { echo "gamestatemap_teardown: FAIL: $*"; exit 1; }
check() {	# check SOURCE_ROOT
	for game in Generals GeneralsMD; do
		source=$1/$game/Code/GameEngine/Source/Common/System/SaveGame/GameStateMap.cpp
		header=$1/$game/Code/GameEngine/Include/Common/GameState.h
		[ -f "$source" ] && [ -f "$header" ] || fail "$game: no $source or $header"
		# The function's branch for native builds and the destructor, without comments.
		native=$(awk '/^void GameStateMap::clearScratchPadMaps\(\)/ { f = 1 } f && /^#ifndef _WIN32/ { n = 1; next } f && /^#else/ { exit } n' "$source" | sed 's,//.*,,')
		destructor=$(awk '/^GameStateMap::~GameStateMap\(\)/ { f = 1 } f { print } f && /^}/ { exit }' "$source" | sed 's,//.*,,')
		printf '%s\n' "$native" | grep -q getFileListInDirectory || fail "$game: clearScratchPadMaps' native branch was not found"
		printf '%s\n' "$destructor" | grep -q clearScratchPadMaps || fail "$game: the destructor does not clear the maps"
		uses=$(printf '%s\n%s\n' "$native" "$destructor" | grep -oE 'TheGameState([^A-Za-z0-9_][^;]*|$)' | sed -E 's/ *-> */->/g')
		# (A pipe, not a here-document: macOS's sandbox has no place for one's temporary file.)
		called=$(printf '%s\n' "$uses" | while IFS= read -r use; do
			[ -n "$use" ] || continue
			f=$(printf '%s\n' "$use" | sed -nE 's/^TheGameState->([A-Za-z0-9_]+) *\(.*/\1/p')
			[ -n "$f" ] || fail "$game: clearScratchPadMaps uses TheGameState, after it is gone: $use"
			case ${use#TheGameState} in *TheGameState*) fail "$game: clearScratchPadMaps uses TheGameState twice in one statement: $use" ;; esac
			grep -qE "^[[:space:]]*static .*[^A-Za-z0-9_]$f *\(" "$header" || fail "$game: clearScratchPadMaps calls TheGameState->$f, after TheGameState is gone"
			printf 'static %s ' "$f"
		done) || { echo "$called"; exit 1; }
		echo "gamestatemap_teardown: $game: ${called:-no use of TheGameState}"
	done
}
if [ "${1:-}" != --self-test ]; then
	check "$1"
	exit 0
fi
root=$2
mkdir -p "$3" || exit 2
t=$(mktemp -d "$3/gamestatemap_teardown.XXXXXX") || exit 2
trap 'rm -rf "$t"' EXIT
bad=0
files="Code/GameEngine/Source/Common/System/SaveGame/GameStateMap.cpp Code/GameEngine/Include/Common/GameState.h"
try() {	# try GAME passes|fails LINE: LINE before the native branch's first statement
	for g in Generals GeneralsMD; do
		for f in $files; do mkdir -p "$t/$g/$(dirname "$f")" && cp "$root/$g/$f" "$t/$g/$f" || exit 2; done
	done
	awk -v line="$3" '{ print } /^void GameStateMap::clearScratchPadMaps\(\)/ { f = 1 } f && /^#ifndef _WIN32/ { print line; f = 0 }' \
		"$root/$1/${files%% *}" > "$t/$1/${files%% *}"
	out=$( (check "$t") 2>&1)
	rc=$?
	if [ "$2" = passes ]; then [ $rc -eq 0 ]; else [ $rc -eq 1 ]; fi && return
	echo "gamestatemap_teardown: self-test: FAIL: '$3' in $1 should have been one that $2: $out"
	bad=1
}
try Generals passes ""
try Generals passes "// TheGameState->getSaveDirectory() in a comment"
try Generals passes "TheGameStateMap->clearScratchPadMaps();"
try GeneralsMD passes "AsciiString d = TheGameState->getSaveDirectory();"
try Generals fails "AsciiString d = TheGameState->getSaveDirectory();"
try Generals fails "AsciiString d = TheGameState -> getSaveDirectory();"
try GeneralsMD fails "TheGameState->friend_xferSaveDataForCRC( nullptr, SNAPSHOT_SAVELOAD );"
for g in Generals GeneralsMD; do
	try $g fails "AsciiString d = (*TheGameState).getSaveDirectory();"
	try $g fails "GameState *gone = TheGameState;"
	try $g fails "GameState &gone = *TheGameState;"
	try $g fails "use( TheGameState );"
	try $g fails "if( TheGameState"
done
[ $bad -eq 0 ] && echo "gamestatemap_teardown: self-test: ok"
exit $bad
