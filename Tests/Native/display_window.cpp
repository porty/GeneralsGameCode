// The native client's window state over SDL's own drivers (batch 43;
// D3D8Shim/DisplayModes.h, GLWindow.h): what SDL really does when the
// presenter asks for full screen, windowed sizes and exclusive modes. No
// window reaches a display: SDL's offscreen and dummy drivers only (the
// driver is set here, the display variables unset by ctest).
//
//   native_display_window_test offscreen   the shim's GL window shown on
//       SDL's offscreen driver (llvmpipe through EGL), a GL device made and
//       reset through IDirect3D8 with the presenter's hook (as the native
//       client's): windowed at the back buffer's size, full screen over the
//       display's 1024 x 768 with the back buffer stretched, SetWindowPos
//       ignored while full screen, windowed again, exclusive without a mode
//       (desktop instead), a refusing platform (windowed, refused, the device
//       presenting), the HWND's client size the window's pixels throughout;
//       77 without a GL 3.3 core context
//   native_display_window_test dummy       an SDL window of the dummy driver
//       (no GL) through sdlWindowBackend and a WindowPresenter

#include <windows.h>

#include "d3d8.h"
#include "D3D8Shim/DisplayModes.h"
#include "D3D8Shim/GLWindow.h"
#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "RenderBackend/GL.h"

#include <SDL3/SDL.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
	char b[512];
	va_list a;
	va_start(a, f);
	std::vsnprintf(b, sizeof(b), f, a);
	va_end(a);
	return b;
}

bool hasNote(const std::vector<std::string> &notes, const char *text)
{
	for (const std::string &n : notes)
		if (n.find(text) != std::string::npos)
			return true;
	return false;
}

void drain()
{
	SDL_Event e;
	while (SDL_PollEvent(&e))
	{
	}
}

D3DPRESENT_PARAMETERS params(HWND hwnd, UINT w, UINT h, bool windowed)
{
	D3DPRESENT_PARAMETERS p = {};
	p.BackBufferWidth = w;
	p.BackBufferHeight = h;
	p.BackBufferFormat = windowed ? D3DFMT_UNKNOWN : D3DFMT_X8R8G8B8;
	p.BackBufferCount = windowed ? 1 : 2;
	p.SwapEffect = D3DSWAPEFFECT_DISCARD;
	p.hDeviceWindow = hwnd;
	p.Windowed = windowed;
	p.EnableAutoDepthStencil = TRUE;
	p.AutoDepthStencilFormat = D3DFMT_D24S8;
	return p;
}

/// The HWND's client size, the SDL window's pixels and flags.
struct Seen
{
	int clientW = 0, clientH = 0, pixelW = 0, pixelH = 0;
	bool fullscreen = false;
};

Seen seen(d3d8shim::GLWindow &w)
{
	Seen s;
	RECT rc = {};
	if (GetClientRect(w.hwnd(), &rc))
		s.clientW = rc.right, s.clientH = rc.bottom;
	w.pixelSize(s.pixelW, s.pixelH);
	s.fullscreen = w.sdlFullscreen();
	return s;
}

std::string text(const Seen &s)
{
	return fmt("client %dx%d, window %dx%d pixels, SDL %s", s.clientW, s.clientH, s.pixelW, s.pixelH, s.fullscreen ? "full screen" : "windowed");
}

int offscreen()
{
	setenv("SDL_VIDEO_DRIVER", "offscreen", 1);
	setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
	setenv("GALLIUM_DRIVER", "llvmpipe", 1);
	for (const char *vendor : { "/usr/share/glvnd/egl_vendor.d/50_mesa.json", "/etc/glvnd/egl_vendor.d/50_mesa.json" })
		if (access(vendor, R_OK) == 0)
		{
			setenv("__EGL_VENDOR_LIBRARY_FILENAMES", vendor, 1);
			break;
		}
	SDL_InitSubSystem(SDL_INIT_VIDEO);
	SDL_GL_LoadLibrary(nullptr);
	std::string why;
	d3d8shim::GLWindowOptions wo;
	wo.title = "display_window";
	wo.width = 320;
	wo.height = 240;
	wo.hidden = false;	// SDL's offscreen driver: shown, on no display
	std::unique_ptr<d3d8shim::GLWindow> window = d3d8shim::GLWindow::create(wo, &why);
	if (!window)
	{
		std::printf("SKIP: no SDL GL window: %s\n", why.c_str());
		return 77;
	}
	{
		std::unique_ptr<rb::GLDevice> probe = rb::createGLDevice(16, 16, nullptr, rb::DEFAULT_MEMORY_BUDGET, rb::GLDeviceOptions(), &why);
		if (!probe)
		{
			std::printf("SKIP: no OpenGL 3.3 core context: %s\n", why.c_str());
			return 77;
		}
	}
	check((SDL_GetWindowFlags(window->window()) & SDL_WINDOW_HIGH_PIXEL_DENSITY) != 0, "the window asks for SDL's high pixel density");
	d3d8shim::ScreenMode desktop;
	std::vector<d3d8shim::ScreenMode> sdlModes;
	const bool listed = window->screenModes(desktop, sdlModes);
	check(listed && desktop.width == 1024 && desktop.height == 768 && desktop.density == 1.0f && sdlModes.empty(),
		fmt("SDL's offscreen display: the desktop %d x %d at %g, %d full-screen mode(s)", desktop.width, desktop.height, double(desktop.density),
			int(sdlModes.size())));
	// The client's list: the desktop's and two more (the test's, as the W3D
	// driver's RTS_W3D_TEST_DISPLAY_MODES), so a full-screen 800 x 600 is a mode.
	std::vector<d3d8shim::ScreenMode> modes;
	d3d8shim::parseScreenModes("800x600,1280x1024", modes);
	const d3d8shim::ModeList list = d3d8shim::buildModeList(desktop, modes);
	d3d8shim::Config cfg;
	d3d8shim::GLFactoryOptions fo;
	fo.budget = uint64_t(512) << 20;
	cfg.factory = d3d8shim::glDeviceFactory(fo);
	cfg.adapterWidth = cfg.adapterHeight = 16;
	cfg.modes = list.modes;
	cfg.currentMode = list.desktop;
	d3d8shim::GLWindow *w = window.get();
	cfg.presented = [w](const rb::PresentParams &p) { w->present(p); };
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	if (!d3d)
	{
		check(false, "Direct3DCreate8");
		return 1;
	}
	const HWND hwnd = window->hwnd();
	D3DPRESENT_PARAMETERS pp = params(hwnd, 640, 480, true);
	IDirect3DDevice8 *dev = nullptr;
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev) == D3D_OK && dev, "CreateDevice, windowed 640 x 480");
	if (!dev)
		return 1;
	drain();
	Seen s = seen(*window);
	check(s.clientW == 640 && s.clientH == 480 && s.pixelW == 640 && s.pixelH == 480 && !s.fullscreen
			&& window->presenter().state() == d3d8shim::ScreenState::Windowed,
		"windowed: the window sized to the back buffer (" + text(s) + ")");
	// Full screen (desktop): the window over the display, the back buffer stretched.
	pp = params(hwnd, 800, 600, false);
	check(dev->Reset(&pp) == D3D_OK, "Reset to full screen 800 x 600 (a listed mode)");
	drain();
	s = seen(*window);
	check(s.fullscreen && s.pixelW == 1024 && s.pixelH == 768 && s.clientW == 1024 && s.clientH == 768
			&& window->presenter().state() == d3d8shim::ScreenState::FullscreenDesktop,
		"desktop full screen: the window covers the 1024 x 768 display, the HWND's client too (" + text(s) + ")");
	rb::Device *backend = d3d8shim::backendOf(dev);
	const rb::TextureDesc bb = backend->textureDesc(backend->backBuffer());
	check(bb.width == 800 && bb.height == 600 && dev->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK,
		"the back buffer stays 800 x 600 (stretched over the display) and presents");
	// The engine's Resize_And_Position_Window while full screen.
	SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 800, 600, 0);
	drain();
	s = seen(*window);
	check(s.fullscreen && s.pixelW == 1024 && s.clientW == 1024 && s.clientH == 768,
		"SetWindowPos while full screen: neither sized nor moved, the client still the window's (" + text(s) + ")");
	// Another full-screen size.
	pp = params(hwnd, 1280, 1024, false);
	check(dev->Reset(&pp) == D3D_OK && seen(*window).fullscreen && seen(*window).pixelW == 1024, "full screen 1280 x 1024: still over the display");
	// Windowed again.
	pp = params(hwnd, 700, 500, true);
	check(dev->Reset(&pp) == D3D_OK, "Reset to windowed 700 x 500");
	drain();
	s = seen(*window);
	check(!s.fullscreen && s.pixelW == 700 && s.pixelH == 500 && s.clientW == 700 && s.clientH == 500
			&& window->presenter().state() == d3d8shim::ScreenState::Windowed,
		"windowed again: out of full screen at the back buffer's size (" + text(s) + ")");
	(void)window->presenter().takeNotes();
	// Exclusive: SDL's offscreen display has no full-screen mode.
	window->presenter().setKind(d3d8shim::FullscreenKind::Exclusive);
	pp = params(hwnd, 800, 600, false);
	check(dev->Reset(&pp) == D3D_OK, "Reset to full screen 800 x 600, exclusive asked");
	std::vector<std::string> notes = window->presenter().takeNotes();
	s = seen(*window);
	check(s.fullscreen && window->presenter().state() == d3d8shim::ScreenState::FullscreenDesktop
			&& hasNote(notes, "has no mode of 800 x 600 pixels for exclusive full screen: desktop full screen"),
		"exclusive without the display's mode: desktop full screen, noted (" + text(s) + ")");
	window->presenter().setKind(d3d8shim::FullscreenKind::Desktop);
	pp = params(hwnd, 640, 480, true);
	dev->Reset(&pp);
	// A platform refusing full screen: windowed, the device still presenting.
	window->setRefuseFullscreen(true);
	(void)window->presenter().takeNotes();
	pp = params(hwnd, 800, 600, false);
	check(dev->Reset(&pp) == D3D_OK, "Reset to full screen 800 x 600 with full screen refused: the device is reset");
	notes = window->presenter().takeNotes();
	drain();
	s = seen(*window);
	check(!s.fullscreen && window->presenter().refused() && window->presenter().state() == d3d8shim::ScreenState::Windowed && s.pixelW == 800
			&& s.pixelH == 600 && s.clientW == 800 && hasNote(notes, "full screen was refused by the video driver"),
		"refused: windowed at the back buffer's 800 x 600, refused(), noted (" + text(s) + ")");
	check(dev->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK, "and the device presents");
	window->setRefuseFullscreen(false);
	check(dev->Reset(&pp) == D3D_OK && seen(*window).fullscreen && !window->presenter().refused(), "accepted again: full screen");
	pp = params(hwnd, 640, 480, true);
	dev->Reset(&pp);
	dev->Release();
	d3d->Release();
	d3d8shim::setConfig(d3d8shim::Config());
	window.reset();
	return 0;
}

int dummy()
{
	setenv("SDL_VIDEO_DRIVER", "dummy", 1);
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
	{
		std::printf("SKIP: SDL's dummy driver: %s\n", SDL_GetError());
		return 77;
	}
	SDL_Window *window = SDL_CreateWindow("display_window", 320, 240, SDL_WINDOW_HIGH_PIXEL_DENSITY);
	check(window != nullptr && std::strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0, "an SDL window of the dummy driver");
	if (!window)
		return 1;
	std::unique_ptr<d3d8shim::WindowBackend> backend = d3d8shim::sdlWindowBackend(window);
	d3d8shim::WindowPresenter p(*backend);
	auto state = [window]() {
		int w = 0, h = 0, pw = 0, ph = 0;
		SDL_GetWindowSize(window, &w, &h);
		SDL_GetWindowSizeInPixels(window, &pw, &ph);
		return fmt("%dx%d (%dx%d pixels) %s", w, h, pw, ph, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) ? "full screen" : "windowed");
	};
	p.present(true, 640, 480);
	drain();
	check(p.state() == d3d8shim::ScreenState::Windowed && state() == "640x480 (640x480 pixels) windowed", "windowed 640 x 480: " + state());
	p.present(false, 800, 600);
	drain();
	check(p.state() == d3d8shim::ScreenState::FullscreenDesktop && state() == "1024x768 (1024x768 pixels) full screen",
		"desktop full screen: the dummy display's 1024 x 768: " + state());
	p.present(true, 800, 600);
	drain();
	check(p.state() == d3d8shim::ScreenState::Windowed && state() == "800x600 (800x600 pixels) windowed", "windowed again at 800 x 600: " + state());
	d3d8shim::ScreenMode m;
	check(!backend->findMode(1024, 768, m), "the dummy display lists no full-screen mode (not even the desktop's)");
	p.setKind(d3d8shim::FullscreenKind::Exclusive);
	p.present(false, 1024, 768);
	std::vector<std::string> notes = p.takeNotes();
	check(p.state() == d3d8shim::ScreenState::FullscreenDesktop && hasNote(notes, "has no mode of 1024 x 768"),
		"exclusive without a mode: desktop full screen, noted");
	p.present(true, 640, 480);
	std::unique_ptr<d3d8shim::WindowBackend> refusing = d3d8shim::sdlWindowBackend(window, true);
	d3d8shim::WindowPresenter r(*refusing);
	r.present(false, 800, 600);
	drain();
	notes = r.takeNotes();
	check(r.state() == d3d8shim::ScreenState::Windowed && r.refused() && state() == "800x600 (800x600 pixels) windowed"
			&& hasNote(notes, "full screen was refused by the video driver (refused by the test's video driver"),
		"a refusing platform: windowed at 800 x 600, noted: " + state());
	SDL_DestroyWindow(window);
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	return 0;
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	const std::string driver = argc > 1 ? argv[1] : "";
	int r = 2;
	if (driver == "offscreen")
		r = offscreen();
	else if (driver == "dummy")
		r = dummy();
	else
	{
		std::fprintf(stderr, "usage: native_display_window_test offscreen|dummy\n");
		return 2;
	}
	if (r != 0)
		return r;
	std::printf("%s: %d failure(s)\n", s_failures ? "FAIL" : "PASS", s_failures);
	return s_failures ? 1 : 0;
}
