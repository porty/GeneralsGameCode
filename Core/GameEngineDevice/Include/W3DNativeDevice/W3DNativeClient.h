/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// The native W3D client (batch 37; docs/renderer-backend-design.md, section
// 12): the W3D device layer (W3DGameClient, W3DDisplay, the W3D terrain,
// models, particles, radar, shadows) over the linked renderer (WW3D2), the
// D3D8 shim and the OpenGL backend, in the shim's SDL3 / OpenGL window.
// W3DNativeGameEngine.cpp is the engine's factory (WinMain's
// CreateGameEngine, Win32GameEngine's factories with the native devices:
// StdLocalFileSystem, the SDL3 keyboard and mouse through W3DGameClient's
// native shadow, the device-free audio manager); this header is what an
// entry point (WinMain's role) calls around it. Free of D3D8 and SDL types:
// the engine's entry point compiles like the game engine.
//
// Not natively: the embedded browser (W3DWebBrowser), Miles (MilesAudioManager;
// OpenAL is the platform layer's), W3DMouse (its base, Win32Mouse, is the
// Windows device: cursors are SDL3Mouse's), the Win32 devices.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace w3dnative
{

/// WinMain's initializeAppWindows: the application window (the shim's GL
/// window; HIDDEN for tests, which run on SDL's offscreen video driver) of
/// WIDTH x HEIGHT as ApplicationHWnd, and the D3D8 shim configured so that
/// CreateDevice for it gives a GL device presenting into it (W3DDisplay::init
/// creates the device; Set_Render_Device sizes the window to the resolution).
/// False, WHY saying what failed, when no GL window or context can be made.
/// DEBUGDEVICE: GL errors checked after every call, KHR_debug messages
/// counted (tests).
bool createAppWindow(int width, int height, bool hidden, bool debugDevice = false, std::string *why = nullptr);
/// Forgets ApplicationHWnd and destroys the window (after the engine's
/// teardown released the device).
void destroyAppWindow();
/// SDL's events for the window (WinMain's message loop): resizes followed.
/// Returns the events taken.
int pumpEvents();

/// The back buffer of the device W3DDisplay made, as 8-bit RGBA rows (top
/// row first). False when there is no device.
bool readBackBuffer(std::vector<uint8_t> &rgba, int &width, int &height);

struct DeviceReport
{
	bool haveDevice = false;
	std::string renderer;				///< GL_RENDERER
	uint32_t frames = 0;				///< presented
	uint32_t draws = 0, drawsIssued = 0, invalidDraws = 0, unsupportedDraws = 0, unsupportedStates = 0;
	uint32_t lostDraws = 0;				///< dropped on a lost device (GL.h)
	uint32_t lockedTargetDraws = 0;		///< draws and clears refused into a locked render target (Device.h)
	uint32_t programs = 0, programFailures = 0, glErrors = 0, debugMessages = 0, shaderLogs = 0, transferFailures = 0;
	uint32_t textures = 0;				///< texture uploads
	uint64_t memoryUsed = 0;
};
/// What the GL device did so far.
DeviceReport deviceReport();

} // namespace w3dnative
