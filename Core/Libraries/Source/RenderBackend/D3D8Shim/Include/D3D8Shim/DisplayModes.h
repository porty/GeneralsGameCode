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

// Display modes and the window's full-screen state for the native client
// (batch 43; docs/headless-milestone.md, batch 43). Pure: no SDL here (the
// SDL side is GLWindow.cpp's), so the rules are unit-tested
// (Tests/Native/display_modes.cpp).
//
// Units. The engine's sizes are pixels: upstream's executables are per-
// monitor DPI aware (Main/app.manifest: PerMonitorV2), so on Windows a
// resolution, a window's client size and the desktop's mode are physical
// pixels. SDL reports a display mode as a size in its own units and a pixel
// density (Wayland's scaled output: the desktop 2560 x 1440 at 1.5 for a
// 3840 x 2160 panel); a mode's pixels are its size times its density. The
// native window is made with SDL's high pixel density (GLWindowOptions), so
// its drawable is the display's pixels and a back buffer the size of the
// resolution is shown pixel for pixel in a window; full screen stretches it
// over the display's pixels (D3D8's windowed rule, the GL device's present).
//
// The mode list (buildModeList): what EnumAdapterModes answers (the engine's
// resolution list, W3DDisplay::getDisplayModeCount: 24 bits or more, 800 or
// more wide): the display's full-screen modes and the desktop's, in pixels,
// each size once (the highest refresh rate kept: DX8Wrapper::Find_Color_Mode
// takes the highest), X8R8G8B8, in ascending order (width, then height) as
// Windows drivers list them, so the engine's fallback (W3DDisplay::init's
// third attempt: the first mode of at least 800 x 600 pixels) is the
// smallest such mode, as on Windows. Modes of fewer than 24 bits, of a size
// outside 1..MAX_RESOLUTION or with a density that is not a positive finite
// number are left out, each with a note. The desktop's mode is the current
// one (GetAdapterDisplayMode: Config::currentMode).
//
// A stored resolution (chooseResolution): Options.ini's "Resolution = W H"
// (or -xres / -yres) is used when it is usable: each side within
// MIN_RESOLUTION..MAX_RESOLUTION and, full screen, one of the modes (D3D8:
// a full-screen back buffer is a display mode). Otherwise it is replaced,
// with a note: by the first listed mode of at least 800 x 600 pixels (the
// engine's own fallback), else the desktop's. A bit depth other than 16, 24
// or 32 is 32 (chooseBitDepth).
//
// The window's state (WindowPresenter): each device made or reset
// (Config::presented) presents its back buffer windowed or full screen.
// Windowed: out of full screen, the window's client sized to the back
// buffer's pixels (as DX8Wrapper::Resize_And_Position_Window sizes it on
// Windows, which natively it does only for a run-time resolution change:
// its call in Set_Render_Device is _WIN32's). Full screen: SDL's desktop
// full screen (a borderless window over the display at the desktop's mode;
// the safe default, as Wayland compositors do not let clients change modes)
// or, when asked (FullscreenKind::Exclusive), the display mode of the back
// buffer's pixels (SDL's exclusive full screen; on Wayland SDL emulates it
// by scaling). A refused or unavailable exclusive mode falls back to desktop
// full screen; a refused full screen leaves the window windowed at the back
// buffer's size (refused() says so; the native client tells the engine's
// display it is windowed, so the cursor capture rules follow), each with a
// note: never an abort.

#pragma once

#include "d3d8.h"

#include <cstdint>
#include <string>
#include <vector>

namespace d3d8shim
{

/// The sizes the native client accepts for a back buffer (each side).
constexpr int MIN_RESOLUTION = 320;
constexpr int MAX_RESOLUTION = 16384;
/// The engine's smallest listed resolution and its fallback's area
/// (DEFAULT_DISPLAY_WIDTH x DEFAULT_DISPLAY_HEIGHT).
constexpr int ENGINE_MIN_WIDTH = 800, ENGINE_MIN_HEIGHT = 600;

/// A display mode as the platform reports it (SDL_DisplayMode): a size in
/// its units, the density that turns it into pixels, the refresh rate (0:
/// unknown), the bits per pixel of its format.
struct ScreenMode
{
	int width = 0, height = 0;
	float density = 1.0f;
	float refreshRate = 0.0f;
	int bitsPerPixel = 32;
};

/// A mode's pixels (width x density, rounded); false when the density is
/// not a positive finite number or a side is not within 1..MAX_RESOLUTION.
bool modePixels(const ScreenMode &mode, int &width, int &height);

struct ModeList
{
	std::vector<D3DDISPLAYMODE> modes;	///< ascending, each size once
	D3DDISPLAYMODE desktop = {};		///< the current mode (Width 0: none usable)
	std::vector<std::string> notes;		///< what was left out, and why
};

/// The engine's mode list from the platform's desktop mode and full-screen
/// modes (the rules above). The desktop's mode is always listed when it is
/// usable; without any usable mode, FALLBACK_WIDTH x FALLBACK_HEIGHT is the
/// desktop and the list (a window must still be possible), with a note.
ModeList buildModeList(const ScreenMode &desktop, const std::vector<ScreenMode> &fullscreen, int fallbackWidth = ENGINE_MIN_WIDTH,
	int fallbackHeight = ENGINE_MIN_HEIGHT);

struct ResolutionChoice
{
	int width = 0, height = 0;
	bool replaced = false;
	std::string why;	///< set when replaced
};

/// What a stored resolution becomes (the rules above).
ResolutionChoice chooseResolution(long long width, long long height, bool windowed, const ModeList &list);

/// The bit depth the engine asks for, 32 when it is not 16, 24 or 32 (NOTE
/// says so then).
int chooseBitDepth(long long bits, std::string *note);

/// A list of modes as "WxH[@DENSITY][:BITS],..." (tests: a display's modes
/// where the video driver has none, SDL's offscreen and dummy drivers);
/// false on a malformed entry.
bool parseScreenModes(const char *text, std::vector<ScreenMode> &out);

enum class FullscreenKind
{
	Desktop,	///< borderless over the display at the desktop's mode
	Exclusive,	///< the display switched to the back buffer's mode
};

/// FullscreenKind from RTS_NATIVE_FULLSCREEN's text: "exclusive" (any case);
/// anything else, unset included, is Desktop.
FullscreenKind fullscreenKindFrom(const char *text);

enum class ScreenState
{
	Windowed,
	FullscreenDesktop,
	FullscreenExclusive,
};
const char *screenStateName(ScreenState state);

/// What a WindowPresenter asks the platform (GLWindow.cpp: SDL; tests: a
/// fake that may refuse).
class WindowBackend
{
public:
	virtual ~WindowBackend() = default;
	/// Full screen on (MODE: the exclusive mode, null: desktop full screen)
	/// or off; true when the platform accepted it and the window is in that
	/// state afterwards. WHY: the platform's error on failure.
	virtual bool setFullscreen(bool on, const ScreenMode *mode, std::string &why) = 0;
	/// The platform's full-screen mode whose pixels are WIDTH x HEIGHT
	/// (the highest refresh rate); false when there is none.
	virtual bool findMode(int width, int height, ScreenMode &out) = 0;
	/// The windowed window's client size in pixels (and centred on its
	/// display when CENTRE).
	virtual void setClientPixels(int width, int height, bool centre) = 0;
};

class WindowPresenter
{
public:
	explicit WindowPresenter(WindowBackend &backend, FullscreenKind kind = FullscreenKind::Desktop) : m_backend(backend), m_kind(kind) {}

	/// A device presenting a WIDTH x HEIGHT back buffer windowed or full
	/// screen was made or reset: the window follows (the rules above).
	void present(bool windowed, int width, int height);

	ScreenState state() const { return m_state; }
	FullscreenKind kind() const { return m_kind; }
	void setKind(FullscreenKind kind) { m_kind = kind; }
	/// The last full-screen request was refused: the window is windowed.
	bool refused() const { return m_refused; }
	/// Requests seen, and how many the platform refused (full screen on or
	/// off, an exclusive mode).
	uint32_t presents() const { return m_presents; }
	uint32_t refusals() const { return m_refusals; }
	/// Notes since the last call (each a line for the log), then forgotten.
	std::vector<std::string> takeNotes();

private:
	void note(const std::string &text);

	WindowBackend &m_backend;
	FullscreenKind m_kind;
	ScreenState m_state = ScreenState::Windowed;
	bool m_refused = false;
	uint32_t m_presents = 0, m_refusals = 0;
	std::vector<std::string> m_notes;
};

} // namespace d3d8shim
