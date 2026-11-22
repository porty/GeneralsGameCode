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

// The shim's window on SDL3 with OpenGL (native builds with
// RTS_BUILD_RENDER_BACKEND_GL; library rts_d3d8_shim_gl): an SDL window
// created with SDL_WINDOW_OPENGL and the HWND the shim's Win32 window calls
// answer for it (Window.h), and a device factory (Config::factory) that gives
// CreateDevice for that HWND a GL device presenting into the window
// (rb::GLDeviceOptions::window: Present blits the back buffer to the window's
// pixels, stretched as D3D8 stretches a windowed back buffer to the client
// area, and calls SDL_GL_SwapWindow). docs/renderer-backend-design.md,
// section 12.
//
// Size, both ways: SetWindowPos on the HWND (DX8Wrapper::Set_Render_Device
// sizing the window to the resolution) moves and sizes the SDL window; the
// SDL window's own size changes (a user's resize, a fullscreen switch), fed
// to handleEvent, change the HWND's client size (GetClientRect). The back
// buffer keeps its size until the engine resets the device with another one
// (D3D8: a windowed back buffer is stretched to the client area).
// Position: the HWND starts at the SDL window's position, and the SDL
// window's moves (SDL_EVENT_WINDOW_MOVED, fed to handleEvent; and what SDL
// answers at each pumpEvents: a hidden window gets no event) move the HWND
// without calling its listener (GetWindowRect follows). ScreenToClient for
// a GLWindow's HWND asks SDL for the window's position at the call
// (WinPlatform.cpp).
//
// Quit: SDL_EVENT_QUIT and the window's close request are counted
// (quitRequests). No other input is taken here: the native W3D client's
// event loop is the platform layer's SDL3Window (W3DNativeGameEngine.cpp),
// which hands every event to handleEvent too and does WndProc's WM_CLOSE.
//
// Lifetime: a GL device presenting into the window keeps the SDL_Window
// pointer without owning it: every such device must be released before the
// GLWindow is destroyed (the engine's teardown releases its device before
// WinMain's window goes). The destructor checks it (rb::glDevicesOnWindow)
// and aborts with a message rather than leave a device with a dangling window.
//
// Context loss: the GL device asks for reset notification (GL.h); after a
// driver reset the shim's TestCooperativeLevel answers D3DERR_DEVICENOTRESET
// and Present D3DERR_DEVICELOST, and DX8Wrapper's own recovery
// (End_Scene -> TestCooperativeLevel -> Reset_Device -> Reset) replaces the
// context and rebuilds every resource from its CPU copy.
//
// Display modes and full screen (batch 43; DisplayModes.h): the window is
// made with SDL's high pixel density (its drawable the display's pixels; the
// shim's sizes are pixels, SDL's sizes and positions its own units: divided
// by the window's density), screenModes() answers the display's modes as
// SDL reports them, and present() (Config::presented: each device made or
// reset for this HWND) has the window's WindowPresenter follow the device:
// windowed at the back buffer's pixels, or desktop / exclusive full screen.
// While full screen, SetWindowPos (the engine's Resize_And_Position_Window)
// neither sizes nor moves the window, and the HWND's client size is the
// window's pixels (the display's). Batch 43b: the GL devices of the window
// show the back buffer where the presenter says (presentArea: the aspect
// kept in full screen, 1:1 when a fractional density leaves the window a
// pixel larger, the HWND's client then the back buffer's size); SDL's
// full-screen events (the window entering or leaving full screen by itself)
// set the presenter's state; display events are counted (displayChanges:
// the client rebuilds its mode list).
//
// Headless: with SDL's offscreen video driver (SDL_VIDEO_DRIVER=offscreen,
// EGL pbuffers) and options.hidden the window is never shown; the tests run
// so under ctest. SDL's dummy driver has no GL.

#pragma once

#include "D3D8Shim/DisplayModes.h"
#include "D3D8Shim/Shim.h"
#include "RenderBackend/GL.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct SDL_Window;
union SDL_Event;

namespace d3d8shim
{

struct GLWindowOptions
{
	std::string title = "Command & Conquer Generals";
	int width = 800, height = 600;	///< client pixels
	bool hidden = false;			///< never shown (tests, offscreen)
	bool resizable = false;
	/// SDL_WINDOW_HIGH_PIXEL_DENSITY: the drawable is the display's pixels
	/// (a scaled Wayland output, a Retina display); off: SDL's units, the
	/// compositor scaling the window (batch 43).
	bool highDensity = true;
	/// The full-screen kind present() uses (DisplayModes.h).
	FullscreenKind fullscreen = FullscreenKind::Desktop;
	/// How full screen shows the back buffer (DisplayModes.h, presentArea).
	PresentFit fullscreenFit = PresentFit::Aspect;
};

class SdlWindowBackend;

class GLWindow
{
public:
	/// SDL's video subsystem (held for the window's lifetime), the window and
	/// its HWND; null (WHY says what failed) when SDL has no GL window here.
	static std::unique_ptr<GLWindow> create(const GLWindowOptions &options, std::string *why = nullptr);
	~GLWindow();
	GLWindow(const GLWindow &) = delete;
	GLWindow &operator=(const GLWindow &) = delete;

	HWND hwnd() const { return m_hwnd; }
	SDL_Window *window() const { return m_window; }

	/// An SDL event: this window's pixel size changes set the HWND's client
	/// size, its moves the HWND's position; a quit or this window's close
	/// request is counted. True when EVENT was one of them.
	bool handleEvent(const SDL_Event &event);
	/// Drains SDL's event queue through handleEvent; returns the events taken.
	/// (A client with its own event loop, SDL3Window, calls handleEvent for
	/// each event and syncPosition after its pump.)
	int pumpEvents();
	/// The HWND's position from SDL's answer for the window (a hidden window
	/// moved gets no SDL_EVENT_WINDOW_MOVED); pumpEvents calls it.
	void syncPosition();

	/// The window's size in pixels as SDL has it now.
	void pixelSize(int &width, int &height) const;

	/// The display the window is on: its desktop mode and full-screen modes
	/// as SDL reports them (sizes in SDL's units with their densities);
	/// false without a display.
	bool screenModes(ScreenMode &desktop, std::vector<ScreenMode> &modes) const;
	/// A device presenting into this window was made or reset with PARAMS
	/// (Config::presented): the presenter follows it, then the HWND's client
	/// size is the window's pixels. Other windows' devices are ignored.
	void present(const rb::PresentParams &params);
	WindowPresenter &presenter() { return *m_presenter; }
	const WindowPresenter &presenter() const { return *m_presenter; }
	/// Tests (the W3D test driver's RTS_W3D_TEST_REFUSE_FULLSCREEN): the
	/// window's platform refuses full screen, as a video driver without it.
	void setRefuseFullscreen(bool refuse);
	/// Tests: entering full screen refused ENTER times (negative: always, 0:
	/// never), leaving it refused (LEAVE).
	void setFullscreenRefusal(int enter, bool leave);
	/// Where a GL device shows an image of IMAGE_W x IMAGE_H on the window of
	/// WINDOW_W x WINDOW_H pixels (rb::GLDeviceOptions::presentArea: the
	/// presenter's fit); AREA = { x, y, width, height } in window pixels.
	bool presentArea(uint32_t imageWidth, uint32_t imageHeight, int windowWidth, int windowHeight, int area[4]) const;
	/// SDL's display events and this window's display changes (another
	/// display, another scale) taken by handleEvent so far.
	uint32_t displayChanges() const { return m_displayChanges; }
	/// SDL's own full-screen flag for the window now.
	bool sdlFullscreen() const;
	/// Resizes followed each way: SDL window resized for the HWND
	/// (SetWindowPos), HWND resized for the SDL window (handleEvent).
	uint32_t sdlResizes() const { return m_sdlResizes; }
	uint32_t hwndResizes() const { return m_hwndResizes; }
	/// SDL_EVENT_QUIT and this window's SDL_EVENT_WINDOW_CLOSE_REQUESTED
	/// taken by handleEvent so far (SDL follows the last window's close
	/// request with a quit: one request may count twice).
	uint32_t quitRequests() const { return m_quitRequests; }

	/// Test helper: the window's front buffer (the frame last presented) as
	/// 8-bit RGBA rows, top row first, of the window's pixel size. (SDL 3.4's
	/// offscreen driver keeps a window's EGL pbuffer at its creation size when
	/// the window is resized: what lies beyond it reads as black there.) The context of the GL device presenting
	/// into this window must be current on the calling thread (it is after
	/// that device's present() on this thread).
	bool readFront(std::vector<uint8_t> &rgba, int &width, int &height) const;

private:
	GLWindow();
	void followHwnd(int x, int y, int width, int height);
	/// The HWND's client size from the window's pixels (the presenter's
	/// clientSize).
	void followPixels();
	/// The HWND's screen position (pixels from the display's origin) and
	/// SDL's position of the window (its units, global) each way.
	void toSdlPosition(int x, int y, int &sx, int &sy) const;
	void fromSdlPosition(int sx, int sy, int &x, int &y) const;

	std::unique_ptr<SdlWindowBackend> m_backend;
	std::unique_ptr<WindowPresenter> m_presenter;
	SDL_Window *m_window = nullptr;
	HWND m_hwnd = nullptr;
	bool m_videoInit = false;
	uint32_t m_sdlResizes = 0, m_hwndResizes = 0, m_quitRequests = 0, m_displayChanges = 0;
};

/// The WindowBackend a GLWindow's presenter uses (SDL's full screen, modes
/// and window size) for WINDOW, any SDL window (tests: SDL's dummy driver,
/// which has no GL); REFUSE: full screen refused, as setRefuseFullscreen.
std::unique_ptr<WindowBackend> sdlWindowBackend(SDL_Window *window, bool refuse = false);

/// The SDL window of the GLWindow whose HWND is WINDOW (null when none).
SDL_Window *glWindowFor(HWND window);

/// The threads CreateThread started (Source/WinPlatform.cpp; W3DScreenshot's
/// saving thread) not joined yet, finished or not.
uint32_t platformThreads();
/// Waits for every thread CreateThread started and joins it. An entry point
/// calls it at its teardown, before the engine's allocator goes (a thread
/// may still be writing a screenshot); an atexit handler calls it too.
void joinPlatformThreads();

struct GLFactoryOptions
{
	/// The devices' options (window: ignored, it is the HWND's).
	rb::GLDeviceOptions device;
	/// The devices' memory budget; 0: the shim's software policy at each
	/// creation (softwareBudgetNow with the configuration then current).
	uint64_t budget = 0;
	/// Called with each device made (tests; may be empty).
	std::function<void(rb::GLDevice &device, const rb::PresentParams &params)> created;
};

/// A Config::factory making GL devices: CreateDevice for a GLWindow's HWND
/// (D3DPRESENT_PARAMETERS::hDeviceWindow) gets a device presenting into that
/// window; any other request (Direct3DCreate8's adapter device, a window the
/// factory does not know) a device on a hidden window of its own. Null (the
/// shim's D3DERR_NOTAVAILABLE) when no GL 3.3 core context can be made.
DeviceFactory glDeviceFactory(const GLFactoryOptions &options);
/// Why the last device a glDeviceFactory was asked for was not made (empty
/// after one that was).
std::string glFactoryError();

} // namespace d3d8shim
