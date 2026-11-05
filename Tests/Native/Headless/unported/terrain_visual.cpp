// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/TerrainVisual.h"

// Core GameClient/Terrain/TerrainVisual.cpp (W3D terrain). GameLODManager applies
// shoreline and track detail through it only when it exists.
TerrainVisual *TheTerrainVisual = nullptr;
