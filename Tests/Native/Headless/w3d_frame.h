// The native W3D client's driver (engine_main.cpp built with
// RTS_NATIVE_W3D_CLIENT, batch 37): the application window before the engine,
// and the drawn frame checked after its frames. Compiled like the game engine.
#pragma once

#include <string>

namespace w3dframe
{

/// The shim's GL window as ApplicationHWnd (hidden; SDL's offscreen driver
/// and Mesa's llvmpipe through EGL unless RTS_W3D_ANY_DRIVER is set). False
/// (WHY) without a GL window or context: the run skips (77).
bool createWindow(std::string &why);
void destroyWindow();

/// The back buffer of the last frame W3DDisplay drew: written as
/// RUN_DIRECTORY/w3d_frame.png (the driver's run directory) and checked for
/// structure, not pixels: the GL device drew and presented without a GL
/// error or a refused draw, and the image is a scene (many colours, not
/// mostly black, detail across the screen, the control bar drawn). Returns
/// the failures.
int checkFrame();

} // namespace w3dframe
