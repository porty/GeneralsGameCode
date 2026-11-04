// Key functions (the out-of-line virtual destructors) of classes whose owning
// translation units are not native yet, copied verbatim from production, where
// they are also empty. Defining them emits the classes' typeinfo natively.
//
// Why typeinfo is needed although nothing constructs these classes: units that
// include PreRTSPortable.h see inline AudioEventRTS code (through GlobalData.h and
// Thing.h), and INI::readLine calls Xfer::xferUser. UBSan's vptr check describes
// those calls with type descriptors naming `typeinfo for AudioEventRTS` / `Xfer`,
// and GCC's ASan global metadata keeps the descriptors alive past --gc-sections,
// so instrumented links need the typeinfo. The vtables emitted here are collected:
// the constructors that would reference them are not linked.
//
// - AudioEventRTS.cpp needs Player/GameLogic/Drawable (the client closure).
// - Xfer.cpp's virtual xferScienceType/xferUpgradeMask/xferMapName need
//   ScienceStore, UpgradeCenter and GameState.
// Delete an entry when its owner joins the native build.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/AudioEventRTS.h"
#include "Common/Xfer.h"

AudioEventRTS::~AudioEventRTS() // Core Common/Audio/AudioEventRTS.cpp
{
}

Xfer::~Xfer() // Core Common/System/Xfer.cpp
{

}
