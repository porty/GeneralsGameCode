// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/Thing.h"

#include <cstdlib>

// GeneralsMD Common/Thing/Thing.cpp. Player, Team and AcademyStats classify
// their objects; no Object exists natively.
const ThingTemplate *Thing::getTemplate() const
{
	DEBUG_CRASH(("Thing is not ported natively"));
	std::abort();
}

Bool Thing::isKindOf(KindOfType) const
{
	DEBUG_CRASH(("Thing is not ported natively"));
	std::abort();
}
