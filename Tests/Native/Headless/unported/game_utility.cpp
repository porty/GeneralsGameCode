// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/GameUtility.h"

#include <cstdlib>

// Core Common/GameUtility.cpp (player and observer helpers over ThePlayerList and
// the control bar). SoundManager names it for shrouded positional sounds.
namespace rts
{
Player *getObservedOrLocalPlayer()
{
	DEBUG_CRASH(("GameUtility is not ported natively"));
	std::abort();
}
}
