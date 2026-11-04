// Globals whose owning production translation unit is not part of the native
// headless closure yet. Each stays null, as it is in production before its owner
// creates it; nothing here substitutes behavior. Delete an entry when its owner
// (named alongside) joins the native build.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/GameAudio.h"
#include "Common/GlobalData.h"
#include "Common/SubsystemInterface.h"

SubsystemInterfaceList *TheSubsystemList = nullptr; // GeneralsMD GameEngine.cpp
// Only reached through BIGFileSystem::closeArchiveFile (music archive) and
// BIGFileSystem::loadMods; the headless slice calls neither.
AudioManager *TheAudio = nullptr; // Core Audio/GameAudio.cpp (client audio closure)
GlobalData *TheWritableGlobalData = nullptr; // GeneralsMD GlobalData.cpp (needs INI.cpp)
