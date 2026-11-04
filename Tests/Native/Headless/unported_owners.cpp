// Globals whose owning production translation unit is not part of the native
// headless closure yet. Each stays null, as it is in production before its owner
// creates it; nothing here substitutes behavior. Delete an entry when its owner
// (named alongside) joins the native build.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/GameAudio.h"
#include "Common/GlobalData.h"
#include "Common/SubsystemInterface.h"

#include <cstdlib>

SubsystemInterfaceList *TheSubsystemList = nullptr; // GeneralsMD GameEngine.cpp
// Only reached through BIGFileSystem::closeArchiveFile (music archive) and
// BIGFileSystem::loadMods; the headless slice calls neither.
AudioManager *TheAudio = nullptr; // Core Audio/GameAudio.cpp (client audio closure)

// AudioManager's key function (GameAudio.cpp), defined only so its typeinfo exists:
// UBSan's vptr check on the TheAudio calls above names `typeinfo for AudioManager`,
// and GCC's ASan global metadata keeps that reference alive past --gc-sections.
// The vtable this emits is collected (nothing constructs an AudioManager). If a
// native AudioManager is ever destroyed before GameAudio.cpp is ported, stop
// rather than skip the production cleanup.
AudioManager::~AudioManager()
{
	DEBUG_CRASH(("AudioManager is not ported natively (GameAudio.cpp)"));
	std::abort();
}
GlobalData *TheWritableGlobalData = nullptr; // GeneralsMD GlobalData.cpp (needs INI.cpp)
