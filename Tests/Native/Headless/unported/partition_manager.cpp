// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameLogic/PartitionManager.h"

#include <cstdlib>

// GeneralsMD GameLogic/Object/PartitionManager.cpp (simulation). SoundManager
// culls shrouded positional sounds through it; positional sounds need an
// object or a position in a map, which the headless slice does not have.
PartitionManager *ThePartitionManager = nullptr;

CellShroudStatus PartitionManager::getShroudStatusForPlayer(Int, const Coord3D *) const
{
	DEBUG_CRASH(("PartitionManager is not ported natively"));
	std::abort();
}

SimpleObjectIterator *PartitionManager::iterateAllObjects(PartitionFilter **)
{
	DEBUG_CRASH(("PartitionManager is not ported natively"));
	std::abort();
}

void PartitionManager::unRegisterObject(Object *)
{
	DEBUG_CRASH(("PartitionManager is not ported natively"));
	std::abort();
}
