// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/Drawable.h"

#include <cstdlib>

// GeneralsMD GameClient/Drawable.cpp. Player and Team recolor or hide their
// objects' drawables; no Object (and so no Drawable) exists natively.
void Drawable::setIndicatorColor(Color)
{
	DEBUG_CRASH(("Drawable is not ported natively"));
	std::abort();
}

void Drawable::setDrawableHidden(Bool)
{
	DEBUG_CRASH(("Drawable is not ported natively"));
	std::abort();
}
