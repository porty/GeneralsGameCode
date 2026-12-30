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

// The shim's SDL3 / OpenGL window and its GL device factory (GLWindow.h).

#include "D3D8Shim/GLWindow.h"
#include "D3D8Shim/Window.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <new>

namespace
{

std::mutex g_registryMutex;
std::map<HWND, SDL_Window *> g_registry;
/// The GLWindow of each HWND (the factory's devices ask it where to present).
std::map<HWND, d3d8shim::GLWindow *> g_glWindows;
std::string g_factoryError;

void setFactoryError(const std::string &why)
{
	std::lock_guard<std::mutex> lock(g_registryMutex);
	try
	{
		g_factoryError = why;
	}
	catch (const std::bad_alloc &)
	{
		g_factoryError.clear();
	}
}

} // namespace

namespace d3d8shim
{

/// The presenter's platform: SDL's full screen and window size for one
/// window (DisplayModes.h, WindowBackend).
class SdlWindowBackend final : public WindowBackend
{
public:
	SDL_Window *window = nullptr;
	/// Tests (setFullscreenRefusal): entering full screen refused (the next
	/// refuseEnter requests; negative: every one), leaving it refused.
	int refuseEnter = 0;
	bool refuseLeave = false;

	bool setFullscreen(bool on, const ScreenMode *mode, std::string &why) override
	{
		if (!window)
		{
			why = "no window";
			return false;
		}
		if (on && refuseEnter != 0)
		{
			if (refuseEnter > 0)
				--refuseEnter;
			why = "refused by the test's video driver (RTS_W3D_TEST_REFUSE_FULLSCREEN)";
			return false;
		}
		if (!on && refuseLeave && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0)
		{
			why = "refused by the test's video driver (RTS_W3D_TEST_REFUSE_FULLSCREEN=leave)";
			return false;
		}
		if (on && !SDL_SetWindowFullscreenMode(window, mode ? &m_found : nullptr))
		{
			why = std::string("SDL_SetWindowFullscreenMode: ") + SDL_GetError();
			return false;
		}
		if (!SDL_SetWindowFullscreen(window, on))
		{
			why = std::string("SDL_SetWindowFullscreen: ") + SDL_GetError();
			return false;
		}
		// The compositor's answer (SDL_SyncWindow waits for it, within SDL's
		// own limit): the state the window has afterwards.
		SDL_SyncWindow(window);
		const bool now = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
		if (now != on)
		{
			why = on ? "the window did not become full screen" : "the window stayed full screen";
			return false;
		}
		return true;
	}

	bool findMode(int width, int height, ScreenMode &out) override
	{
		const SDL_DisplayID display = window ? SDL_GetDisplayForWindow(window) : 0;
		int count = 0;
		SDL_DisplayMode **modes = display ? SDL_GetFullscreenDisplayModes(display, &count) : nullptr;
		bool found = false;
		for (int i = 0; modes && i < count; ++i)
		{
			ScreenMode m;
			m.width = modes[i]->w;
			m.height = modes[i]->h;
			m.density = modes[i]->pixel_density;
			m.refreshRate = modes[i]->refresh_rate;
			int pw = 0, ph = 0;
			if (!modePixels(m, pw, ph) || pw != width || ph != height || SDL_BITSPERPIXEL(modes[i]->format) < 24)
				continue;
			if (!found || m.refreshRate > out.refreshRate)
			{
				out = m;
				m_found = *modes[i];
				found = true;
			}
		}
		SDL_free(modes);
		return found;
	}

	float density() override
	{
		return window ? SDL_GetWindowPixelDensity(window) : 1.0f;
	}

	void setWindowUnits(int width, int height) override
	{
		if (!window || width <= 0 || height <= 0)
			return;
		int cw = 0, ch = 0;
		SDL_GetWindowSize(window, &cw, &ch);
		if (cw != width || ch != height)
			SDL_SetWindowSize(window, width, height);
		SDL_SyncWindow(window);
	}

	void windowPixels(int &width, int &height) override
	{
		width = height = 0;
		if (window)
			SDL_GetWindowSizeInPixels(window, &width, &height);
	}

	void centre() override
	{
		if (!window)
			return;
		SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(window)),
			SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(window)));
		SDL_SyncWindow(window);
	}

private:
	SDL_DisplayMode m_found = {};	///< findMode's last answer
};

GLWindow::GLWindow() : m_backend(new SdlWindowBackend), m_presenter(new WindowPresenter(*m_backend))
{
}

std::unique_ptr<WindowBackend> sdlWindowBackend(SDL_Window *window, bool refuse)
{
	std::unique_ptr<SdlWindowBackend> b(new SdlWindowBackend);
	b->window = window;
	b->refuseEnter = refuse ? -1 : 0;
	return std::unique_ptr<WindowBackend>(std::move(b));
}

std::unique_ptr<GLWindow> GLWindow::create(const GLWindowOptions &options, std::string *why)
{
	auto fail = [why](const std::string &text) -> std::unique_ptr<GLWindow> {
		if (why)
			*why = text;
		return nullptr;
	};
	if (options.width <= 0 || options.height <= 0)
		return fail("the window's size must be positive");
	std::unique_ptr<GLWindow> w;
	try
	{
		w.reset(new GLWindow);
	}
	catch (const std::bad_alloc &)
	{
		return fail("out of memory");
	}
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
		return fail(std::string("SDL video subsystem: ") + SDL_GetError());
	w->m_videoInit = true;
	// The framebuffer configuration is chosen when the window is made (EGL,
	// GLX): the attributes GLDevice asks for its contexts (GL 3.3 core,
	// double-buffered; no depth or stencil in the window: the device renders
	// to framebuffer objects).
	SDL_GL_ResetAttributes();
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#if defined(__APPLE__)
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);	// (GLDevice's; macOS has no other core context)
#endif
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
	SDL_WindowFlags flags = SDL_WINDOW_OPENGL;
	if (options.hidden)
		flags |= SDL_WINDOW_HIDDEN;
	if (options.resizable)
		flags |= SDL_WINDOW_RESIZABLE;
	if (options.highDensity)
		flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
	w->m_window = SDL_CreateWindow(options.title.c_str(), options.width, options.height, flags);
	if (!w->m_window)
		return fail(std::string("SDL_WINDOW_OPENGL window (video driver ") + (SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "none")
			+ "): " + SDL_GetError());
	w->m_backend->window = w->m_window;
	w->m_presenter->setKind(options.fullscreen);
	w->m_presenter->setFullscreenFit(options.fullscreenFit);
	int pw = 0, ph = 0;
	SDL_GetWindowSizeInPixels(w->m_window, &pw, &ph);
	w->m_hwnd = createWindow(pw > 0 ? pw : options.width, ph > 0 ? ph : options.height,
		options.hidden ? DWORD(WS_POPUP) : DWORD(WS_POPUP | WS_VISIBLE));
	if (!w->m_hwnd)
		return fail("the shim's window");
	// The HWND's screen position is the SDL window's (GetWindowRect).
	w->syncPosition();
	GLWindow *raw = w.get();
	if (!setWindowListener(w->m_hwnd, [raw](HWND, const WindowState &s) { raw->followHwnd(s.x, s.y, s.width, s.height); }))
		return fail("the shim's window listener");
	try
	{
		std::lock_guard<std::mutex> lock(g_registryMutex);
		g_registry[w->m_hwnd] = w->m_window;
		g_glWindows[w->m_hwnd] = w.get();
	}
	catch (const std::bad_alloc &)
	{
		return fail("out of memory");
	}
	return w;
}

GLWindow::~GLWindow()
{
	// A GL device presenting here keeps this SDL_Window (GLWindow.h, "Lifetime").
	if (m_window && rb::glDevicesOnWindow(m_window) != 0)
	{
		std::fprintf(stderr, "d3d8shim::GLWindow: destroyed while %u GL device(s) still present into it (release the device first)\n",
			rb::glDevicesOnWindow(m_window));
		std::abort();
	}
	if (m_hwnd)
	{
		{
			std::lock_guard<std::mutex> lock(g_registryMutex);
			g_registry.erase(m_hwnd);
			g_glWindows.erase(m_hwnd);
		}
		setWindowListener(m_hwnd, WindowListener());
		destroyWindow(m_hwnd);
	}
	if (m_window)
		SDL_DestroyWindow(m_window);
	if (m_videoInit)
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void GLWindow::toSdlPosition(int x, int y, int &sx, int &sy) const
{
	const float density = m_window ? SDL_GetWindowPixelDensity(m_window) : 1.0f;
	SDL_Rect bounds = {};
	if (!m_window || !SDL_GetDisplayBounds(SDL_GetDisplayForWindow(m_window), &bounds))
		bounds.x = bounds.y = 0;
	sx = bounds.x + (density > 0.0f ? int(std::floor(float(x) / density + 0.5f)) : x);
	sy = bounds.y + (density > 0.0f ? int(std::floor(float(y) / density + 0.5f)) : y);
}

void GLWindow::fromSdlPosition(int sx, int sy, int &x, int &y) const
{
	const float density = m_window ? SDL_GetWindowPixelDensity(m_window) : 1.0f;
	SDL_Rect bounds = {};
	if (!m_window || !SDL_GetDisplayBounds(SDL_GetDisplayForWindow(m_window), &bounds))
		bounds.x = bounds.y = 0;
	x = density > 0.0f ? int(std::floor(float(sx - bounds.x) * density + 0.5f)) : sx - bounds.x;
	y = density > 0.0f ? int(std::floor(float(sy - bounds.y) * density + 0.5f)) : sy - bounds.y;
}

void GLWindow::followHwnd(int x, int y, int width, int height)
{
	if (!m_window || width <= 0 || height <= 0)
		return;
	// Full screen: the window covers the display whatever the engine asks
	// (its Resize_And_Position_Window); the HWND keeps the window's pixels.
	if (sdlFullscreen())
	{
		int pw = 0, ph = 0;
		SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
		if (pw > 0 && ph > 0)
			setClientSize(m_hwnd, pw, ph);
		return;
	}
	int pw = 0, ph = 0;
	SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
	int sx = 0, sy = 0;
	toSdlPosition(x, y, sx, sy);
	SDL_SetWindowPosition(m_window, sx, sy);
	int cw = 0, ch = 0;
	m_presenter->clientSize(pw, ph, cw, ch);
	if (cw != width || ch != height)
	{
		// The shim's sizes are pixels; SDL sizes windows in its own units
		// (equal but on high-density displays: the presenter finds the units
		// that give the pixels, or the smallest larger: shown 1:1).
		m_presenter->sizeWindow(width, height, false);
		SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
		m_presenter->clientSize(pw, ph, cw, ch);
		// (The HWND keeps the size asked when the image is shown 1:1 in it.)
		if (cw != width || ch != height)
			setClientSize(m_hwnd, cw, ch);
		++m_sdlResizes;
	}
	SDL_SyncWindow(m_window);
}

void GLWindow::followPixels()
{
	int pw = 0, ph = 0, cw = 0, ch = 0;
	SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
	m_presenter->clientSize(pw, ph, cw, ch);
	WindowState s;
	if (cw > 0 && ch > 0 && windowState(m_hwnd, s) && (s.width != cw || s.height != ch))
	{
		setClientSize(m_hwnd, cw, ch);
		++m_hwndResizes;
	}
}

bool GLWindow::presentArea(uint32_t imageWidth, uint32_t imageHeight, int windowWidth, int windowHeight, int area[4]) const
{
	const PresentArea a = m_presenter->area(int(imageWidth), int(imageHeight), windowWidth, windowHeight);
	area[0] = a.x;
	area[1] = a.y;
	area[2] = a.width;
	area[3] = a.height;
	return a.width > 0 && a.height > 0;
}

bool GLWindow::handleEvent(const SDL_Event &event)
{
	if (!m_window)
		return false;
	if (event.type == SDL_EVENT_QUIT)
	{
		++m_quitRequests;
		return true;
	}
	// The displays changed (one added, removed, its modes, its scale): the
	// client's mode list is rebuilt (displayChanges).
	if (event.type >= SDL_EVENT_DISPLAY_FIRST && event.type <= SDL_EVENT_DISPLAY_LAST)
	{
		++m_displayChanges;
		return true;
	}
	if (event.type < SDL_EVENT_WINDOW_FIRST || event.type > SDL_EVENT_WINDOW_LAST || event.window.windowID != SDL_GetWindowID(m_window))
		return false;
	if (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED)
	{
		++m_displayChanges;
		return true;
	}
	if (event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || event.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)
	{
		// The window's real state (batch 43b): SDL's flag now, not the
		// event's kind (an event of an earlier request may come after a later
		// one); a change the presenter did not ask for is the platform's own
		// (a compositor's or the OS's key).
		m_presenter->platformState(sdlFullscreen());
		followPixels();
		return true;
	}
	if (event.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && event.type != SDL_EVENT_WINDOW_MOVED
		&& event.type != SDL_EVENT_WINDOW_CLOSE_REQUESTED)
		return false;
	if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
	{
		++m_quitRequests;
		return true;
	}
	if (event.type == SDL_EVENT_WINDOW_MOVED)
	{
		// The listener is not called: the HWND follows the window.
		int x = 0, y = 0;
		fromSdlPosition(event.window.data1, event.window.data2, x, y);
		setWindowPosition(m_hwnd, x, y);
		return true;
	}
	// The HWND's client: the window's pixels (the presenter's answer: the
	// back buffer's when it is shown 1:1 in a window a pixel larger).
	m_presenter->platformState(sdlFullscreen());
	int cw = 0, ch = 0;
	m_presenter->clientSize(event.window.data1, event.window.data2, cw, ch);
	WindowState s;
	if (cw > 0 && ch > 0 && windowState(m_hwnd, s) && (s.width != cw || s.height != ch))
	{
		setClientSize(m_hwnd, cw, ch);
		++m_hwndResizes;
	}
	return true;
}

int GLWindow::pumpEvents()
{
	int n = 0;
	SDL_Event e;
	while (SDL_PollEvent(&e))
	{
		handleEvent(e);
		++n;
	}
	// A hidden window moved gets no SDL_EVENT_WINDOW_MOVED (SDL 3.4 keeps
	// its position pending until it is shown) but answers it: the HWND
	// follows what SDL answers too.
	syncPosition();
	return n;
}

void GLWindow::syncPosition()
{
	int sx = 0, sy = 0, x = 0, y = 0;
	WindowState s;
	if (m_window && SDL_GetWindowPosition(m_window, &sx, &sy) && windowState(m_hwnd, s))
	{
		fromSdlPosition(sx, sy, x, y);
		if (s.x != x || s.y != y)
			setWindowPosition(m_hwnd, x, y);
	}
}

bool GLWindow::sdlFullscreen() const
{
	return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void GLWindow::setRefuseFullscreen(bool refuse)
{
	m_backend->refuseEnter = refuse ? -1 : 0;
}

void GLWindow::setFullscreenRefusal(int enter, bool leave)
{
	m_backend->refuseEnter = enter;
	m_backend->refuseLeave = leave;
}

bool GLWindow::screenModes(ScreenMode &desktop, std::vector<ScreenMode> &modes) const
{
	modes.clear();
	const SDL_DisplayID display = m_window ? SDL_GetDisplayForWindow(m_window) : SDL_GetPrimaryDisplay();
	const SDL_DisplayMode *d = display ? SDL_GetDesktopDisplayMode(display) : nullptr;
	if (!d)
		return false;
	desktop.width = d->w;
	desktop.height = d->h;
	desktop.density = d->pixel_density;
	desktop.refreshRate = d->refresh_rate;
	desktop.bitsPerPixel = int(SDL_BITSPERPIXEL(d->format));
	int count = 0;
	SDL_DisplayMode **list = SDL_GetFullscreenDisplayModes(display, &count);
	try
	{
		for (int i = 0; list && i < count; ++i)
		{
			ScreenMode m;
			m.width = list[i]->w;
			m.height = list[i]->h;
			m.density = list[i]->pixel_density;
			m.refreshRate = list[i]->refresh_rate;
			m.bitsPerPixel = int(SDL_BITSPERPIXEL(list[i]->format));
			modes.push_back(m);
		}
	}
	catch (const std::bad_alloc &)
	{
		modes.clear();
	}
	SDL_free(list);
	return true;
}

void GLWindow::present(const rb::PresentParams &params)
{
	if (!m_window || static_cast<HWND>(params.window) != m_hwnd)
		return;
	m_presenter->present(params.windowed, int(params.backBufferWidth), int(params.backBufferHeight));
	// The HWND's client area is the window's pixels now (GetClientRect: the
	// engine's Resize_And_Position_Window compares it with the resolution),
	// or the back buffer's when it is shown 1:1 in a window a pixel larger.
	followPixels();
	syncPosition();
}

void GLWindow::pixelSize(int &width, int &height) const
{
	width = height = 0;
	if (m_window)
		SDL_GetWindowSizeInPixels(m_window, &width, &height);
}

bool GLWindow::readFront(std::vector<uint8_t> &rgba, int &width, int &height) const
{
	typedef void (*ReadPixels)(int, int, int, int, unsigned, unsigned, void *);
	typedef void (*BindFramebuffer)(unsigned, unsigned);
	typedef void (*ReadBuffer)(unsigned);
	typedef void (*PixelStorei)(unsigned, int);
	pixelSize(width, height);
	if (!SDL_GL_GetCurrentContext() || SDL_GL_GetCurrentWindow() != m_window || width <= 0 || height <= 0)
		return false;
	auto bind = reinterpret_cast<BindFramebuffer>(SDL_GL_GetProcAddress("glBindFramebuffer"));
	auto readBuffer = reinterpret_cast<ReadBuffer>(SDL_GL_GetProcAddress("glReadBuffer"));
	auto readPixels = reinterpret_cast<ReadPixels>(SDL_GL_GetProcAddress("glReadPixels"));
	auto pixelStore = reinterpret_cast<PixelStorei>(SDL_GL_GetProcAddress("glPixelStorei"));
	if (!bind || !readBuffer || !readPixels || !pixelStore)
		return false;
	std::vector<uint8_t> rows;
	try
	{
		rows.resize(size_t(width) * size_t(height) * 4);
		rgba.resize(rows.size());
	}
	catch (const std::bad_alloc &)
	{
		return false;
	}
	bind(0x8CA8 /* GL_READ_FRAMEBUFFER */, 0);
	readBuffer(0x0404 /* GL_FRONT */);
	pixelStore(0x0D05 /* GL_PACK_ALIGNMENT */, 1);
	readPixels(0, 0, width, height, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, rows.data());
	readBuffer(0x0405 /* GL_BACK */);
	// GL's row 0 is the bottom one.
	for (int y = 0; y < height; ++y)
		std::copy(rows.begin() + ptrdiff_t(size_t(height - 1 - y) * size_t(width) * 4),
			rows.begin() + ptrdiff_t(size_t(height - y) * size_t(width) * 4), rgba.begin() + ptrdiff_t(size_t(y) * size_t(width) * 4));
	return true;
}

std::string glFactoryError()
{
	std::lock_guard<std::mutex> lock(g_registryMutex);
	return g_factoryError;
}

SDL_Window *glWindowFor(HWND window)
{
	std::lock_guard<std::mutex> lock(g_registryMutex);
	const auto it = g_registry.find(window);
	return it == g_registry.end() ? nullptr : it->second;
}

DeviceFactory glDeviceFactory(const GLFactoryOptions &options)
{
	return [options](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
		rb::GLDeviceOptions o = options.device;
		o.window = glWindowFor(static_cast<HWND>(params.window));
		// Where the image goes on the window: its GLWindow's presenter says
		// (DisplayModes.h, presentArea), asked at each present.
		if (o.window)
		{
			const HWND hwnd = static_cast<HWND>(params.window);
			o.presentArea = [hwnd](uint32_t iw, uint32_t ih, int ww, int wh, int area[4]) -> bool {
				std::lock_guard<std::mutex> lock(g_registryMutex);
				const auto it = g_glWindows.find(hwnd);
				return it != g_glWindows.end() && it->second->presentArea(iw, ih, ww, wh, area);
			};
		}
		const uint64_t budget = options.budget ? options.budget : softwareBudgetNow(config());
		std::string why;
		std::unique_ptr<rb::GLDevice> device = rb::createGLDevice(params.backBufferWidth, params.backBufferHeight, nullptr, budget, o, &why);
		if (!device)
		{
			setFactoryError(why);
			return nullptr;
		}
		// createGLDevice presents A8R8G8B8 with D24S8, windowed, without vsync
		// (as createSoftwareDevice): other buffers by a reset, as
		// softwareBackend does, so that handle numbers stay the software
		// device's.
		if (params.backBufferFormat != rb::FMT_A8R8G8B8 || params.depthFormat != rb::ZFMT_D24S8 || !params.windowed
			|| params.swapInterval != 0)
			if (!device->reset(params))
			{
				setFactoryError("the device's reset to the requested buffers");
				return nullptr;
			}
		setFactoryError(std::string());
		if (options.created)
			options.created(*device, params);
		return device;
	};
}

} // namespace d3d8shim
