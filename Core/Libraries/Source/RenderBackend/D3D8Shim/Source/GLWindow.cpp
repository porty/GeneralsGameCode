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
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <new>

namespace
{

std::mutex g_registryMutex;
std::map<HWND, SDL_Window *> g_registry;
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
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
	SDL_WindowFlags flags = SDL_WINDOW_OPENGL;
	if (options.hidden)
		flags |= SDL_WINDOW_HIDDEN;
	if (options.resizable)
		flags |= SDL_WINDOW_RESIZABLE;
	w->m_window = SDL_CreateWindow(options.title.c_str(), options.width, options.height, flags);
	if (!w->m_window)
		return fail(std::string("SDL_WINDOW_OPENGL window (video driver ") + (SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "none")
			+ "): " + SDL_GetError());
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
		}
		setWindowListener(m_hwnd, WindowListener());
		destroyWindow(m_hwnd);
	}
	if (m_window)
		SDL_DestroyWindow(m_window);
	if (m_videoInit)
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void GLWindow::followHwnd(int x, int y, int width, int height)
{
	if (!m_window || width <= 0 || height <= 0)
		return;
	int pw = 0, ph = 0;
	SDL_GetWindowSizeInPixels(m_window, &pw, &ph);
	SDL_SetWindowPosition(m_window, x, y);
	if (pw != width || ph != height)
	{
		// The shim's sizes are pixels; SDL sizes windows in its own units
		// (equal but on high-density displays: scaled by the window's
		// density there).
		const float density = SDL_GetWindowPixelDensity(m_window);
		const int sw = density > 0.0f ? int(float(width) / density + 0.5f) : width;
		const int sh = density > 0.0f ? int(float(height) / density + 0.5f) : height;
		SDL_SetWindowSize(m_window, sw, sh);
		++m_sdlResizes;
	}
	SDL_SyncWindow(m_window);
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
	if ((event.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && event.type != SDL_EVENT_WINDOW_MOVED
			&& event.type != SDL_EVENT_WINDOW_CLOSE_REQUESTED)
		|| event.window.windowID != SDL_GetWindowID(m_window))
		return false;
	if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
	{
		++m_quitRequests;
		return true;
	}
	if (event.type == SDL_EVENT_WINDOW_MOVED)
	{
		// The listener is not called: the HWND follows the window.
		setWindowPosition(m_hwnd, event.window.data1, event.window.data2);
		return true;
	}
	WindowState s;
	if (windowState(m_hwnd, s) && (s.width != event.window.data1 || s.height != event.window.data2))
	{
		setClientSize(m_hwnd, event.window.data1, event.window.data2);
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
	int x = 0, y = 0;
	WindowState s;
	if (m_window && SDL_GetWindowPosition(m_window, &x, &y) && windowState(m_hwnd, s) && (s.x != x || s.y != y))
		setWindowPosition(m_hwnd, x, y);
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
