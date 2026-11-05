// ModuleFactory::init for the native headless engine. The engine's init
// (ModuleFactoryRegistry.cpp) registers every behavior, update, body, draw and
// client module class, which names the whole object simulation and the W3D draw
// modules; none of them is ported, so this registry is empty and the production
// factory (ModuleFactory.cpp) reports every module name as unknown, as it does
// for a name missing from the engine's list. Add a module here, with addModule as
// the engine's list does, when its class is ported.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/ModuleFactory.h"

void ModuleFactory::init()
{
}
