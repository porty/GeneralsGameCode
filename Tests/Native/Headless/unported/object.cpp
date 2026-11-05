// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/Object.h"

#include <cstdlib>

// GeneralsMD GameLogic/Object/Object.cpp (simulation). AudioEventRTS asks an
// event's object for its player; no Object exists natively.
Player *Object::getControllingPlayer() const
{
	DEBUG_CRASH(("Object is not ported natively"));
	std::abort();
}
