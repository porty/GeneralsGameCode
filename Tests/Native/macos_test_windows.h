#pragma once
// The tests' GL windows on macOS (batch 53). SDL's offscreen driver makes its
// contexts through EGL, which macOS has none of: the tests' windows there are
// hidden ones of the Cocoa driver (never on the screen; as a background app,
// no Dock icon and no focus taken), their contexts the system's OpenGL 4.1 on
// the machine's GPU. Mesa's llvmpipe does not exist there either: the checks
// against software images use their tolerances for other drivers.
//
// macosTestWindows(FORCE) chooses that and answers true on macOS; false
// elsewhere, where the caller chooses SDL's offscreen driver and llvmpipe.
#include <cstdlib>

inline bool macosTestWindows(bool force)
{
#if defined(__APPLE__)
	setenv("SDL_VIDEO_DRIVER", "cocoa", force ? 1 : 0);
	setenv("SDL_MAC_BACKGROUND_APP", "1", force ? 1 : 0);
	return true;
#else
	(void)force;
	return false;
#endif
}
