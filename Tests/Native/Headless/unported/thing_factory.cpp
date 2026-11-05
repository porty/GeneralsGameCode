// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"

#include <cstdlib>

// GeneralsMD Common/Thing/ThingFactory.cpp and ThingTemplate.cpp (the object
// templates, after the template stores). Player's build lists and production
// costs name templates.
ThingFactory *TheThingFactory = nullptr;

ThingTemplate *ThingFactory::findTemplateInternal(const AsciiString &, Bool)
{
	DEBUG_CRASH(("ThingFactory is not ported natively"));
	std::abort();
}

Int ThingTemplate::calcCostToBuild(const Player *) const
{
	DEBUG_CRASH(("ThingTemplate is not ported natively"));
	std::abort();
}
