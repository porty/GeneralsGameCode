// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/GameAudio.h"

// Core Common/Audio/GameAudio.cpp. Linked natively by native_startup_audio (with
// the headless AudioManagerDummy); this null global serves the tests that link
// only the lower slices, which reach TheAudio through
// BIGFileSystem::closeArchiveFile (music archive) and do not call it.
AudioManager *TheAudio = nullptr;
