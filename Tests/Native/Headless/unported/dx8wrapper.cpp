// Null owner for the native headless slice: the global(s) below, as their owning
// production unit (named here) leaves them before it creates them. This file is
// one member of the native_unported_owners static library, so it is linked only
// when nothing else defines these symbols: a ported owner overrides it without a
// duplicate definition. Delete it when its owner joins every native target.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

// Core WW3D2/dx8wrapper.cpp. CommandLine's -headless clears IsWindowed as in
// production; -FPUPreserve (RTS_DEBUG) sets PreserveFPU.
bool DX8Wrapper_IsWindowed = true;
Int DX8Wrapper_PreserveFPU = 0;
