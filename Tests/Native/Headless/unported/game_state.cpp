// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/GameState.h"

#include <cstdlib>

// GeneralsMD Common/System/SaveGame/GameState.cpp (save games, map cache). Xfer's
// virtual xferMapName translates map paths through these; only save/load reach
// it, never the INI CRC, so the members stop the process rather than guess.
GameState *TheGameState = nullptr;

AsciiString GameState::realMapPathToPortableMapPath(const AsciiString&) const
{
	DEBUG_CRASH(("GameState is not ported natively"));
	std::abort();
}

AsciiString GameState::portableMapPathToRealMapPath(const AsciiString&) const
{
	DEBUG_CRASH(("GameState is not ported natively"));
	std::abort();
}
