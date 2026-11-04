// AudioEventRTS's key function, the out-of-line virtual destructor, copied from
// Core Common/Audio/AudioEventRTS.cpp (where it is also empty), so the class's
// vtable and typeinfo exist in native builds.
//
// Every unit that includes PreRTSPortable.h sees inline AudioEventRTS member code
// (through GlobalData.h/Thing.h). UBSan's vptr check describes that code with type
// descriptors naming `typeinfo for AudioEventRTS`, and GCC's ASan global metadata
// keeps those descriptors alive past --gc-sections, so instrumented links need
// the typeinfo even though no AudioEventRTS is constructed. The rest of
// AudioEventRTS.cpp needs Player/GameLogic/Drawable (the client closure).
// Delete this file when AudioEventRTS.cpp joins the native build.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Common/AudioEventRTS.h"

AudioEventRTS::~AudioEventRTS()
{
}
