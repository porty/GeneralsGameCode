// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameNetwork/GameInfo.h"

#include <cstdlib>

// Core GameNetwork/GameInfo.cpp (the multiplayer game setup). PlayerList and
// Player read the slots only when TheGameInfo exists (a network or skirmish game).
GameInfo *TheGameInfo = nullptr;

const GameSlot *GameInfo::getConstSlot(Int) const
{
	DEBUG_CRASH(("GameInfo is not ported natively"));
	std::abort();
}

Bool GameSlot::isOccupied() const
{
	DEBUG_CRASH(("GameInfo is not ported natively"));
	std::abort();
}
