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

// The native side of the shim's Win32 window and GDI calls (WinUser.h,
// WinGdi.h; Source/WinUser.cpp, Source/WinGdi.cpp, Source/BitmapFont.cpp):
// what a native entry point and the tests use. The engine never includes
// this. docs/renderer-backend-design.md, section 9, "The link of the
// renderer".
//
// Windows. Natively there is no Win32 window: an HWND the window calls
// answer for is one made here (the platform layer, SDL3Window, makes one
// for its window and follows its size). A window has no non-client area
// (decorations are the compositor's): AdjustWindowRect leaves a rectangle
// as it is, and the client area is the window. The desktop and its one
// monitor have the adapter's current display mode's size
// (Config::currentMode, else Config::modes[0], else the adapter device's
// size), at the origin; the work area is the monitor.
//
// GDI. Memory DCs, fonts and 24/32-bit DIB sections, with text drawn by a
// built-in bitmap font (5 x 9 cells scaled by whole pixels, binary
// coverage): deterministic on every platform and needing no font file. It
// is not the game's look (GDI's Arial antialiased): a TrueType rasterizer
// over a font file is a later step (section 9 says which).

#pragma once

#include "windows.h"

#include <cstdint>
#include <functional>

namespace d3d8shim
{

/// A window of WIDTH x HEIGHT client pixels at the origin with STYLE
/// (GetWindowLong's GWL_STYLE); null when WIDTH or HEIGHT is not positive.
HWND createWindow(int width, int height, DWORD style = WS_POPUP | WS_VISIBLE);
/// Forgets WINDOW (false when it is not one createWindow made).
bool destroyWindow(HWND window);

struct WindowState
{
	int x = 0, y = 0;			///< screen position (no frame: the client area's origin)
	int width = 0, height = 0;	///< client size
	DWORD style = 0;
	bool topmost = false;		///< last placed with HWND_TOPMOST
	bool minimized = false;		///< the platform layer's window is minimised (IsIconic)
	uint32_t setWindowPosCalls = 0;
};
/// WINDOW's state (false when it is not one createWindow made).
bool windowState(HWND window, WindowState &out);

/// The platform layer's window behind WINDOW changed: its client area is
/// now WIDTH x HEIGHT (a user's resize, a fullscreen switch). Changes the
/// state GetClientRect and GetWindowRect answer; no listener is called.
/// False when WINDOW is not one createWindow made or the size is negative.
bool setClientSize(HWND window, int width, int height);

/// The platform layer's window behind WINDOW is minimised (or not any more):
/// IsIconic answers it (the native client's event loop sets it from
/// SDL3Window::isMinimized after each pump). False when WINDOW is not one
/// createWindow made.
bool setMinimized(HWND window, bool minimized);

/// The platform layer's window behind WINDOW moved: its client area's origin
/// is now (X, Y) on the screen (its creation, a user's move). Changes the
/// state GetWindowRect and ScreenToClient answer; no listener is called.
/// False when WINDOW is not one createWindow made.
bool setWindowPosition(HWND window, int x, int y);

/// Called after SetWindowPos changed WINDOW's position or size (the engine
/// sizing its window to the resolution: DX8Wrapper::Set_Render_Device), with
/// the new state, outside the shim's lock: the platform layer moves and
/// sizes its real window to follow. One listener per window; an empty one
/// removes it. False when WINDOW is not one createWindow made.
using WindowListener = std::function<void(HWND window, const WindowState &state)>;
bool setWindowListener(HWND window, WindowListener listener);

/// The desktop's (and its monitor's) size: the adapter's current mode.
void desktopSize(int &width, int &height);

/// The ramp SetDeviceGammaRamp last set (red, green, blue; 256 WORDs each),
/// the identity (i * 257) until then. SETCOUNT counts the successful calls.
void deviceGammaRamp(uint16_t out[3][256], uint32_t *setCount = nullptr);

/// GDI objects alive (fonts, bitmaps, DCs made by CreateFont,
/// CreateDIBSection, CreateCompatibleDC and GetDC, not yet deleted or
/// released): a test's leak check.
uint32_t gdiObjectCount();
/// Whether the built-in font's glyph of CH sets the pixel at COL (0-4), ROW
/// (0-8) (tests: the glyph table against a reference; the drawn glyph is
/// area-scaled into Arial's advance, batch 39).
bool glyphPixel(uint32_t ch, int col, int row);
/// The TrueType file FONT (an HFONT) draws with, null for the bitmap font
/// or a handle that is no font (batch 41; tests and reports).
const char *gdiFontFile(void *font);
/// The scales FONT's TrueType glyphs are drawn at (pixels per font unit,
/// horizontal SX and vertical SY) and whether its bold is simulated; false
/// for the bitmap font or a handle that is no font (batch 41c; tests).
bool gdiFontScale(void *font, double *sx, double *sy, bool *simBold);
/// Forgets the font files found (RTS_NATIVE_FONT_DIR and RTS_NATIVE_FONT are
/// read again by the next CreateFont); fonts made before keep theirs. Tests.
void gdiFontSearchReset();

/// The largest AVI file AVIStreamWrite makes (4 GiB - 1, RIFF's 32-bit
/// sizes, and never more): a test lowers it to check the refusal without
/// writing gigabytes. Returns the previous limit.
uint64_t setAviSizeLimit(uint64_t bytes);

} // namespace d3d8shim
