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
// (batch 43, its review fixes batch 43b; docs/headless-milestone.md, batches
// 43 and 43b). Pure: no SDL here (the SDL side is GLWindow.cpp's), so the
// rules are unit-tested (Tests/Native/display_modes.cpp).
//
// Units. The engine's sizes are pixels: upstream's executables are per-
// monitor DPI aware (Main/app.manifest: PerMonitorV2), so on Windows a
// resolution, a window's client size and the desktop's mode are physical
// pixels. SDL reports a display mode as a size in its own units and a pixel
// density (Wayland's scaled output: the desktop 2560 x 1440 at 1.5 for a
// 3840 x 2160 panel); a mode's pixels are its size times its density. The
// native window is made with SDL's high pixel density (GLWindowOptions), so
// its drawable is the display's pixels and a back buffer the size of the
// resolution is shown pixel for pixel in a window.
//
// The device's limit (batch 43b). A back buffer is a render target texture:
// no side beyond the device's largest texture (rb::Caps::maxTextureWidth /
// Height: the software device's SOFTWARE_MAX_TEXTURE_SIDE, 4096, which the GL
// device lowers to its driver's). ModeList::maxSide is that limit (the native
// client asks the device it will use, IDirect3D8::GetDeviceCaps); the list,
// the stored resolution's check and the shim's EnumAdapterModes all use it.
//
// The mode list (buildModeList): what EnumAdapterModes answers: the
// display's full-screen modes and the desktop's, in pixels, each size once
// (the highest refresh rate kept: DX8Wrapper::Find_Color_Mode takes the
// highest; the desktop's own rate is the current mode's), X8R8G8B8, in
// ascending order (width, then height) as Windows drivers list them. Modes
// of fewer than 24 bits, of a size outside 1..MAX_SCREEN_SIDE (a bogus
// report) or with a density that is not a positive finite number are left
// out, each with a note. A mode beyond the device's limit is listed scaled
// down to fit it, its aspect kept (a 5120 x 1440 display at 4096 a side:
// 4096 x 1152; desktop full screen shows it over the whole display), with a
// note; it is no display mode (ModeList::exact false: exclusive full screen
// cannot switch to it). The desktop's mode is the current one
// (GetAdapterDisplayMode: Config::currentMode), in its real pixels.
//
// The engine's list (engineModes): W3DDisplay::getDisplayModeCount's filter
// (24 bits or more, at least ENGINE_MIN_WIDTH wide) over the mode list: the
// options menu's resolution box; the engine's fallback (engineFallback,
// W3DDisplay::init's third attempt: the first of those of at least 800 x 600
// pixels, else the last of them, else 800 x 600).
//
// A stored or asked-for resolution (chooseResolution): Options.ini's
// "Resolution = W H" (or -xres / -yres), or a setDisplayMode request, is used
// when each side is within MIN_RESOLUTION..maxSide and: windowed, any such
// size (a window can have any size); desktop full screen, any such size too
// (the back buffer is shown over the display, batch 43b: the native client
// lists it for the shim while it is used, so the engine's full-screen device
// accepts it); exclusive full screen, a display mode (exact). Otherwise it is
// replaced by engineFallback, with a note. A bit depth other than 16, 24 or
// 32 is 32 (chooseBitDepth).
//
// The image on the window (presentArea; the GL device's present, the
// mouse's mapping and the text input area all use it): full screen, the back
// buffer over the display with its aspect kept (PresentFit::Aspect: centred,
// black bars where the aspects differ; the default) or stretched over it
// (PresentFit::Stretch, RTS_NATIVE_FULLSCREEN_SCALE=stretch: D3D8's windowed
// rule, what batch 43 did); windowed, 1:1 (PresentFit::Exact) when the
// window's pixels are the back buffer's or at most EXACT_SLACK more each way
// (a fractional density can make no whole size in SDL's units give the
// pixels asked: 1024 at 1.5 is 683 units, 1025 pixels on Wayland; the image
// at the top left, the rest black, the HWND's client the back buffer's
// size), else stretched over the window (a user's or compositor's resize:
// D3D8's windowed rule).
//
// The window's state (WindowPresenter): each device made or reset
// (Config::presented) presents its back buffer windowed or full screen.
// Windowed: out of full screen, the window's client sized to the back
// buffer's pixels (in SDL's units over the density, the nearest units tried
// so that the pixels are exact, else the smallest larger: sizeWindow) as
// DX8Wrapper::Resize_And_Position_Window sizes it on Windows (which natively
// it does only for a run-time resolution change: its call in
// Set_Render_Device is _WIN32's). Full screen: SDL's desktop full screen (a
// borderless window over the display at the desktop's mode; the safe
// default, as Wayland compositors do not let clients change modes) or, when
// asked (FullscreenKind::Exclusive), the display mode of the back buffer's
// pixels (SDL's exclusive full screen; on Wayland SDL emulates it by
// scaling). A refused or unavailable exclusive mode falls back to desktop
// full screen; a refused full screen leaves the window windowed at the back
// buffer's size, a refused leave leaves it full screen, each with a note:
// never an abort. The state is the window's real one (batch 43b): what the
// platform did after each request, and what it reports when the window
// enters or leaves full screen by itself (a compositor's or the OS's key:
// platformState); changes() counts every change, so the native client's
// display follows it (the engine's windowed flag, the cursor capture rules).

#pragma once

#include "d3d8.h"
#include "RenderBackend/Software.h"

#include <cstdint>
#include <string>
#include <vector>

namespace d3d8shim
{

/// The smallest side the native client accepts for a back buffer.
constexpr int MIN_RESOLUTION = 320;
/// A display mode with a side beyond this is taken as a bogus report.
constexpr int MAX_SCREEN_SIDE = 16384;
/// The device's largest back buffer side unless the device says otherwise
/// (rb::SOFTWARE_MAX_TEXTURE_SIDE: the software device's, and the GL
/// device's at most).
constexpr int DEFAULT_MAX_SIDE = int(rb::SOFTWARE_MAX_TEXTURE_SIDE);
/// The engine's smallest listed width and its fallback's area
/// (DEFAULT_DISPLAY_WIDTH x DEFAULT_DISPLAY_HEIGHT; W3DDisplay.cpp's
/// isResolutionSupported and init's third attempt).
constexpr int ENGINE_MIN_WIDTH = 800, ENGINE_MIN_HEIGHT = 600;
/// Windowed: the pixels a window may have beyond the back buffer's each way
/// and still show it 1:1 (a fractional density's rounding).
constexpr int EXACT_SLACK = 2;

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
/// not a positive finite number or a side is not within 1..MAX_SCREEN_SIDE.
bool modePixels(const ScreenMode &mode, int &width, int &height);

struct ModeList
{
	std::vector<D3DDISPLAYMODE> modes;	///< ascending, each size once, no side beyond maxSide
	std::vector<bool> exact;			///< per mode: a display mode of those pixels (not one scaled down to maxSide)
	D3DDISPLAYMODE desktop = {};		///< the current mode, its real pixels (Width 0: none usable)
	int maxSide = DEFAULT_MAX_SIDE;		///< the device's largest back buffer side
	std::vector<std::string> notes;		///< what was left out or scaled, and why
};

/// The engine's mode list from the platform's desktop mode and full-screen
/// modes (the rules above), MAXSIDE the device's limit (clamped to
/// MIN_RESOLUTION..MAX_SCREEN_SIDE). The desktop's mode is always listed when
/// it is usable; without any usable mode, FALLBACK_WIDTH x FALLBACK_HEIGHT is
/// the desktop and the list (a window must still be possible), with a note.
ModeList buildModeList(const ScreenMode &desktop, const std::vector<ScreenMode> &fullscreen, int maxSide = DEFAULT_MAX_SIDE,
	int fallbackWidth = ENGINE_MIN_WIDTH, int fallbackHeight = ENGINE_MIN_HEIGHT);

/// The modes the engine lists (W3DDisplay::getDisplayModeCount's filter).
std::vector<D3DDISPLAYMODE> engineModes(const ModeList &list);
/// W3DDisplay::init's third attempt over engineModes(LIST).
void engineFallback(const ModeList &list, int &width, int &height);
/// Whether WIDTH x HEIGHT is listed, and a display mode (EXACT).
bool listedMode(const ModeList &list, long long width, long long height, bool *exact = nullptr);

enum class FullscreenKind
{
	Desktop,	///< borderless over the display at the desktop's mode
	Exclusive,	///< the display switched to the back buffer's mode
};

struct ResolutionChoice
{
	int width = 0, height = 0;
	bool replaced = false;
	/// Set when replaced: "W x H has a side outside 320..4096 (...): 800 x
	/// 600 instead" (the caller says whose resolution it was).
	std::string why;
};

/// What a stored or asked-for resolution becomes (the rules above).
ResolutionChoice chooseResolution(long long width, long long height, bool windowed, const ModeList &list,
	FullscreenKind kind = FullscreenKind::Desktop);

/// The bit depth the engine asks for, 32 when it is not 16, 24 or 32 (NOTE
/// says so then).
int chooseBitDepth(long long bits, std::string *note);

/// A list of modes as "WxH[@DENSITY][:BITS],..." (tests: a display's modes
/// where the video driver has none, SDL's offscreen and dummy drivers);
/// false on a malformed entry.
bool parseScreenModes(const char *text, std::vector<ScreenMode> &out);

/// FullscreenKind from RTS_NATIVE_FULLSCREEN's text: "exclusive" (any case);
/// anything else, unset included, is Desktop. NOTE (when given) says so for
/// a text that is neither "exclusive" nor "desktop" (a mistyped value).
FullscreenKind fullscreenKindFrom(const char *text, std::string *note = nullptr);

enum class PresentFit
{
	Stretch,	///< over the whole window
	Aspect,		///< over the window with the image's aspect kept, centred
	Exact,		///< 1:1 at the top left when the window has room (EXACT_SLACK), else Stretch
};
const char *presentFitName(PresentFit fit);
/// The full-screen fit from RTS_NATIVE_FULLSCREEN_SCALE's text: "stretch"
/// (any case) Stretch, anything else Aspect; NOTE as fullscreenKindFrom's.
PresentFit fullscreenFitFrom(const char *text, std::string *note = nullptr);

/// Where an image of IMAGE_W x IMAGE_H pixels is shown on a window of
/// WINDOW_W x WINDOW_H pixels (window pixels, top left origin).
struct PresentArea
{
	int x = 0, y = 0, width = 0, height = 0;
	bool whole(int windowWidth, int windowHeight) const { return x == 0 && y == 0 && width == windowWidth && height == windowHeight; }
};
PresentArea presentArea(PresentFit fit, int imageWidth, int imageHeight, int windowWidth, int windowHeight);

enum class ScreenState
{
	Windowed,
	FullscreenDesktop,
	FullscreenExclusive,
};
const char *screenStateName(ScreenState state);

/// What a WindowPresenter asks the platform (GLWindow.cpp: SDL; tests: a
/// fake that may refuse, and a fake density).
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
	/// The window's pixel density (pixels per unit of its size).
	virtual float density() = 0;
	/// The windowed window's size in the platform's units (and the state
	/// reached: windowPixels answers afterwards).
	virtual void setWindowUnits(int width, int height) = 0;
	/// The window's size in pixels now.
	virtual void windowPixels(int &width, int &height) = 0;
	/// The window centred on its display.
	virtual void centre() = 0;
};

class WindowPresenter
{
public:
	explicit WindowPresenter(WindowBackend &backend, FullscreenKind kind = FullscreenKind::Desktop) : m_backend(backend), m_kind(kind) {}

	/// A device presenting a WIDTH x HEIGHT back buffer windowed or full
	/// screen was made or reset: the window follows (the rules above).
	void present(bool windowed, int width, int height);
	/// The windowed window sized to WIDTH x HEIGHT pixels (the nearest units
	/// first; when no whole size in units gives them, the smallest larger:
	/// presentArea's Exact then shows the image 1:1), centred when CENTRE or
	/// when its size changed; true when the pixels are exact. (present calls
	/// it; GLWindow's SetWindowPos listener too.)
	bool sizeWindow(int width, int height, bool centre);
	/// The platform says the window is FULLSCREEN or not (its own events: a
	/// compositor's or the OS's key, or the answer to a request): the state
	/// follows; true (and a note) when it changed.
	bool platformState(bool fullscreen);

	ScreenState state() const { return m_state; }
	FullscreenKind kind() const { return m_kind; }
	void setKind(FullscreenKind kind) { m_kind = kind; }
	/// The full-screen fit (Aspect by default); windowed is always Exact.
	PresentFit fullscreenFit() const { return m_fullscreenFit; }
	void setFullscreenFit(PresentFit fit) { m_fullscreenFit = fit; }
	PresentFit fit() const { return m_state == ScreenState::Windowed ? PresentFit::Exact : m_fullscreenFit; }
	/// The last presented back buffer's size (0 x 0 before any).
	int imageWidth() const { return m_imageWidth; }
	int imageHeight() const { return m_imageHeight; }
	/// Where an image of IMAGE_W x IMAGE_H is shown on a window of WINDOW_W x
	/// WINDOW_H pixels now (presentArea with fit()).
	PresentArea area(int imageWidth, int imageHeight, int windowWidth, int windowHeight) const;
	/// The HWND's client size for a window of WINDOW_W x WINDOW_H pixels: the
	/// back buffer's when it is shown 1:1 in a window a little larger
	/// (Exact), else the window's.
	void clientSize(int windowWidth, int windowHeight, int &width, int &height) const;
	/// The last full-screen request was refused: the window is windowed.
	bool refused() const { return m_refused; }
	/// Requests seen, and how many the platform refused (full screen on or
	/// off, an exclusive mode).
	uint32_t presents() const { return m_presents; }
	uint32_t refusals() const { return m_refusals; }
	/// Changes of state() (requests or the platform's own), and those the
	/// platform made by itself.
	uint32_t changes() const { return m_changes; }
	uint32_t outsideChanges() const { return m_outsideChanges; }
	/// Notes since the last call (each a line for the log), then forgotten.
	std::vector<std::string> takeNotes();

private:
	void note(const std::string &text);
	void setState(ScreenState state);

	WindowBackend &m_backend;
	FullscreenKind m_kind;
	PresentFit m_fullscreenFit = PresentFit::Aspect;
	ScreenState m_state = ScreenState::Windowed;
	bool m_refused = false;
	int m_imageWidth = 0, m_imageHeight = 0;
	int m_wantWidth = 0, m_wantHeight = 0, m_gotWidth = 0, m_gotHeight = 0;	///< sizeWindow's last request and answer
	uint32_t m_presents = 0, m_refusals = 0, m_changes = 0, m_outsideChanges = 0;
	std::vector<std::string> m_notes;
};

} // namespace d3d8shim
