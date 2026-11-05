// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/GameLogic.h"

#include <cstdlib>

// GeneralsMD GameLogic/System/GameLogic.cpp. FramePacer reads TheGameLogic and
// only calls into it when it exists; the member stops the process rather than
// answer for an unported subsystem if that ever changes.
GameLogic *TheGameLogic = nullptr;

Bool GameLogic::isGamePaused()
{
	DEBUG_CRASH(("GameLogic is not ported natively"));
	std::abort();
}
