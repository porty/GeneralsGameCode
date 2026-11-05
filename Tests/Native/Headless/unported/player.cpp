// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/Player.h"

#include <cstdlib>

// GeneralsMD Common/RTS/Player.cpp (simulation). AudioManager::shouldPlayLocally
// names these; no Player exists natively (see player_list.cpp).
Bool Player::isPlayerActive() const
{
	DEBUG_CRASH(("Player is not ported natively"));
	std::abort();
}

Relationship Player::getRelationship(const Team *) const
{
	DEBUG_CRASH(("Player is not ported natively"));
	std::abort();
}
