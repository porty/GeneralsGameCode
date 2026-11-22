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
// the platform layer's OpenAL Soft manager with RTS_NATIVE_AUDIO=openal),
// W3DMouse (its base, Win32Mouse, is the Windows device: W3DNativeMouse.h
// keeps its retail cursors), the Win32 devices. The entry point:
// W3DNativeMain.cpp (WinMain's role).

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

class SDL3Window;
class VideoPlayerInterface;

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

/// The application window's options (batch 43: display modes and full
/// screen; D3D8Shim/DisplayModes.h has the rules).
struct AppWindowOptions
{
	int width = 800, height = 600;	///< the window's size until the device sizes it
	bool hidden = false;
	bool debugDevice = false;
	/// Full screen's kind: "exclusive" (the display switched to the
	/// resolution's mode when it has one), anything else or null: desktop
	/// full screen (borderless over the display). The client's and the test
	/// driver's RTS_NATIVE_FULLSCREEN (a mistyped value is logged).
	const char *fullscreen = nullptr;
	/// How full screen shows the back buffer: "stretch" over the display,
	/// anything else or null: its aspect kept (black bars; batch 43b). The
	/// client's and the test driver's RTS_NATIVE_FULLSCREEN_SCALE.
	const char *fullscreenScale = nullptr;
	/// Tests only (the W3D test driver's RTS_W3D_TEST_DISPLAY_MODES): the
	/// display's full-screen modes as "WxH[@DENSITY][:BITS],..." in place of
	/// SDL's (SDL's offscreen and dummy drivers have none); the desktop's
	/// mode stays SDL's. Empty: SDL's.
	std::string testModes;
	/// Tests only (RTS_W3D_TEST_DESKTOP_MODE, batch 43b): the desktop's mode
	/// as "WxH[@DENSITY][:BITS]" in place of SDL's. Empty: SDL's.
	std::string testDesktop;
	/// Tests only (RTS_W3D_TEST_REFUSE_FULLSCREEN): the window's platform
	/// refuses full screen, as a video driver without it: "" none, "once"
	/// the first request, "leave" leaving full screen, anything else every
	/// request (setTestFullscreenRefusal).
	std::string testRefuseFullscreen;
};
/// createAppWindow with OPTIONS: the shim's modes are the display's
/// (EnumAdapterModes: its full-screen modes and the desktop's, in pixels,
/// ascending; the desktop's the current one), and each device made or reset
/// for the window has the window follow it, windowed at the back buffer's
/// size or full screen ("display: ..." lines on stdout and the engine's log
/// say what was done or refused).
bool createAppWindow(const AppWindowOptions &options, std::string *why = nullptr);

/// The application window's display state now (tests, reports).
struct DisplayState
{
	bool haveWindow = false;
	bool fullscreen = false;		///< the window's presenter: full screen (desktop or exclusive)
	bool exclusive = false;
	bool refused = false;			///< the last full-screen request was refused: windowed
	bool sdlFullscreen = false;		///< SDL's own flag
	int areaX = 0, areaY = 0, areaWidth = 0, areaHeight = 0;	///< where the back buffer is shown on the window's pixels
	std::string fit;				///< "stretched", "aspect kept", "1:1" (DisplayModes.h, presentArea)
	uint32_t changes = 0, outsideChanges = 0;	///< the presenter's state changes, those the platform made by itself
	uint32_t displayChanges = 0, modeRebuilds = 0;	///< SDL's display events taken, mode lists rebuilt for them
	int maxSide = 0;				///< the device's largest back buffer side
	bool deviceWindowed = false;	///< what the device presents (DX8Wrapper's state)
	int deviceBits = 0;				///< DX8Wrapper's bit depth
	bool mouseGrabbed = false;		///< SDL's mouse grab of the window (the engine's cursor capture)
	int pixelWidth = 0, pixelHeight = 0;	///< the window's drawable
	int width = 0, height = 0;		///< the window's size in SDL's units
	float density = 1.0f;
	uint32_t presents = 0, refusals = 0;
	std::string state;				///< "windowed", "desktop full screen", "exclusive full screen"
};
DisplayState displayState();
/// The display's modes (the shim answers them, EnumAdapterModes, with the
/// desktop full-screen sizes in use) and its current (desktop) mode, as built
/// at createAppWindow or rebuilt when the display changed.
void displayModes(std::vector<std::pair<int, int>> &modes, int &desktopWidth, int &desktopHeight);
/// A stored or asked-for resolution against the display's modes and the
/// device's limit (DisplayModes.h, chooseResolution, with the full-screen
/// kind): true when it is replaced, by OUTWIDTH x OUTHEIGHT, WHY saying why
/// ("W x H has a side outside ...: ... instead").
bool replaceResolution(long long width, long long height, bool windowed, int &outWidth, int &outHeight, std::string *why);
/// A desktop full-screen back buffer of WIDTH x HEIGHT about to be made
/// (W3DNativeDisplay, batch 43b): when it is no display mode, the shim lists
/// it too (the engine's full-screen device needs its size among the modes:
/// DX8Wrapper::Find_Color_Mode, D3D8's rule), with a line.
void allowFullscreenSize(int width, int height);
/// The engine's resolution list (W3DDisplay::getDisplayModeCount's filter
/// over the display's modes; W3DNativeDisplay answers it): its count and
/// entry INDEX (false out of range).
int engineModeCount();
bool engineMode(int index, int &width, int &height, int &bits);
/// Called after the events whenever the window's state changed (full
/// screen entered or left, by a request or by the platform itself;
/// W3DNativeDisplay's: the engine's windowed flag follows). Empty: none.
void setDisplayListener(std::function<void()> listener);
/// Tests only: the display's full-screen modes used at the next rebuild of
/// the list (a display change), as AppWindowOptions::testModes.
void setTestDisplayModes(const std::string &modes);
/// Tests only: the platform's refusals from now (AppWindowOptions::
/// testRefuseFullscreen's values).
void setTestFullscreenRefusal(const std::string &refusal);
/// Tests only: the next COUNT device resets fail (d3d8shim::setTestFailResets).
void setTestFailResets(unsigned count);
/// The bit depth asked for, 32 when it is not 16, 24 or 32 (WHY says so then).
int chooseBitDepth(long long bits, std::string *why);
/// "display: TEXT" on stdout (line-buffered) and in the engine's debug log.
void displayLog(const std::string &text);
/// The display lines logged so far (the last 256; tests).
std::vector<std::string> displayLogLines();
/// Forgets ApplicationHWnd and destroys the window (after the engine's
/// teardown released the device).
void destroyAppWindow();
/// SDL's events for the window (WinMain's message loop and WndProc), through
/// the platform layer's SDL3Window (SDL3Window.h): keys, mouse, text and
/// focus to the engine's SDL3 keyboard and mouse (bound at each engine
/// serviceWindowsOS), a quit or close request as WM_CLOSE; each event to the
/// GL window too (resizes and moves followed, quit and close requests
/// counted). Returns the events taken.
int pumpEvents();
/// The event loop (null without an application window).
SDL3Window *inputWindow();
/// The application HWND's client size (GetClientRect); false without one.
bool appClientSize(int &width, int &height);
/// A close request for the application window queued (SDL_EVENT_WINDOW_CLOSE_
/// REQUESTED, as the window's close button): the next pump takes it as
/// WM_CLOSE. False without a window.
bool requestClose();
/// SDL's video driver ("wayland", "x11", "offscreen", ...; "" before any).
const char *videoDriver();
/// W3DGameClient's video player (its native shadow, batch 42): the native
/// one (NativeVideoDevice/NativeVideoPlayer.h) in a build with
/// RTS_BUILD_FFMPEG_VIDEO unless RTS_NATIVE_VIDEO=off, else BinkVideoPlayer
/// (no binkw32 natively: no movie opens).
VideoPlayerInterface *createVideoPlayer();
/// Whether the build plays movies (RTS_BUILD_FFMPEG_VIDEO).
bool hasMoviePlayer();
/// Whether the engine's audio manager is the OpenAL Soft one
/// (RTS_NATIVE_AUDIO=openal in a build with RTS_BUILD_OPENAL_AUDIO).
bool usingOpenAL();
/// SDL_EVENT_QUIT and close requests of the window taken so far; the
/// engine's serviceWindowsOS turns each new one into WM_CLOSE's exit request.
uint32_t quitRequests();
/// Threads the shim's CreateThread started (W3DScreenshot's saving thread)
/// not joined yet; destroyAppWindow joins them all first.
uint32_t platformThreads();
/// Called at the start of every serviceWindowsOS (each engine frame, and
/// each step of a loading screen: LoadScreen::update); empty: none. Tests.
void setServiceHook(std::function<void()> hook);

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
	uint32_t budgetRefusals = 0, allocationFailures = 0;	///< creations refused for the budget, failed allocations
	uint32_t windowDevices = 0;			///< GL devices made for the application window
	uint32_t otherDevices = 0;			///< others (Direct3DCreate8's adapter device)
	uint32_t otherWidth = 0, otherHeight = 0;	///< the last of those's back buffer
};
/// What the GL device did so far.
DeviceReport deviceReport();

} // namespace w3dnative
