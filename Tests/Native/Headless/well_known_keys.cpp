// The well-known Dict keys (TheKey_playerName, TheKey_teamOwner, ...). The engine
// instantiates them in the W3D device's WorldHeightMap.cpp, which a headless
// process does not link; this unit instantiates the same header the same way.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#define INSTANTIATE_WELL_KNOWN_KEYS
#include "Common/WellKnownKeys.h"
