// The D3D8 shim's SDL3 / OpenGL window (D3D8Shim/GLWindow.h): an
// SDL_WINDOW_OPENGL window with an HWND, CreateDevice for that HWND giving a
// GL device presenting into it, resizes both ways, a device reset to the new
// size, and a lost context recovered through TestCooperativeLevel / Reset (the
// path DX8Wrapper::End_Scene takes). Runs headless: SDL's offscreen video
// driver with Mesa's llvmpipe through EGL (set unless --any-driver), the
// window hidden; 77 without a GL 3.3 core context.
// docs/renderer-backend-design.md, section 12.

#include <windows.h>

#include "d3d8.h"
#include "D3D8Shim/GLWindow.h"
#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "RenderBackend/GL.h"

#include "macos_test_windows.h"
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <sys/wait.h>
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

struct TLVertex { float x, y, z, rhw; DWORD diffuse; };

/// Clears to CLEAR and draws a red triangle over the top-left of a W x H
/// target, pretransformed (D3D's pixel centres on integers: the edges at
/// .5 cover whole pixels), then presents. Returns whether every call
/// succeeded; PRESENT is Present's result.
bool drawFrame(IDirect3DDevice8 *dev, UINT w, UINT h, DWORD clear, HRESULT &present)
{
	bool ok = true;
	auto hr = [&ok](HRESULT x) { ok = ok && SUCCEEDED(x); };
	hr(dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, clear, 1.0f, 0));
	hr(dev->BeginScene());
	hr(dev->SetRenderState(D3DRS_LIGHTING, FALSE));
	hr(dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE));
	hr(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
	hr(dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE));
	hr(dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
	hr(dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE));
	hr(dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
	const float fw = float(w), fh = float(h);
	const TLVertex v[3] = { { -0.5f, -0.5f, 0.5f, 1, 0xffff0000 }, { fw * 0.5f - 0.5f, -0.5f, 0.5f, 1, 0xffff0000 },
		{ -0.5f, fh * 0.5f - 0.5f, 0.5f, 1, 0xffff0000 } };
	hr(dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, sizeof(TLVertex)));
	hr(dev->EndScene());
	present = dev->Present(nullptr, nullptr, nullptr, nullptr);
	return ok;
}

D3DPRESENT_PARAMETERS windowedParams(HWND window, UINT w, UINT h)
{
	D3DPRESENT_PARAMETERS p;
	std::memset(&p, 0, sizeof(p));
	p.BackBufferWidth = w;
	p.BackBufferHeight = h;
	p.BackBufferFormat = D3DFMT_A8R8G8B8;
	p.BackBufferCount = 1;
	p.SwapEffect = D3DSWAPEFFECT_DISCARD;
	p.hDeviceWindow = window;
	p.Windowed = TRUE;
	p.EnableAutoDepthStencil = TRUE;
	p.AutoDepthStencilFormat = D3DFMT_D24S8;
	return p;
}

/// The device's back buffer as RGBA.
std::vector<uint8_t> backBuffer(IDirect3DDevice8 *dev, UINT w, UINT h)
{
	std::vector<uint8_t> rgba(size_t(w) * h * 4);
	rb::Device *b = d3d8shim::backendOf(dev);
	if (!b || !b->readPixels(b->backBuffer(), rgba.data(), w, h))
		rgba.clear();
	return rgba;
}

uint32_t pixel(const std::vector<uint8_t> &rgba, int w, int x, int y)
{
	const uint8_t *p = &rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
	return uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2];
}

/// Whether the window (W x H) shows BACK (BW x BH) stretched: every window
/// pixel whose source footprint lies in a uniform 3x3 neighbourhood of the
/// back buffer equals that source pixel (the blit filters linearly), and
/// such pixels exist in both colours.
bool showsStretched(const std::vector<uint8_t> &win, int w, int h, const std::vector<uint8_t> &back, int bw, int bh, uint32_t &checked)
{
	checked = 0;
	if (win.size() != size_t(w) * h * 4 || back.size() != size_t(bw) * bh * 4)
		return false;
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			const int sx = int((float(x) + 0.5f) * float(bw) / float(w)), sy = int((float(y) + 0.5f) * float(bh) / float(h));
			if (sx < 1 || sy < 1 || sx >= bw - 1 || sy >= bh - 1)
				continue;
			const uint32_t c = pixel(back, bw, sx, sy);
			bool uniform = true;
			for (int dy = -1; dy <= 1 && uniform; ++dy)
				for (int dx = -1; dx <= 1 && uniform; ++dx)
					uniform = pixel(back, bw, sx + dx, sy + dy) == c;
			if (!uniform)
				continue;
			++checked;
			if (pixel(win, w, x, y) != c)
				return false;
		}
	return checked > 0;
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	bool anyDriver = false;
	for (int i = 1; i < argc; ++i)
		anyDriver = anyDriver || std::strcmp(argv[i], "--any-driver") == 0;
	if (!anyDriver && !macosTestWindows(false))
	{
		setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
		setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0);
		setenv("GALLIUM_DRIVER", "llvmpipe", 0);
		for (const char *vendor : { "/usr/share/glvnd/egl_vendor.d/50_mesa.json", "/etc/glvnd/egl_vendor.d/50_mesa.json" })
			if (access(vendor, R_OK) == 0)
			{
				setenv("__EGL_VENDOR_LIBRARY_FILENAMES", vendor, 0);
				break;
			}
	}
	// SDL's video subsystem and GL library held to the end (LeakSanitizer's
	// suppressions name Mesa's libraries).
	SDL_InitSubSystem(SDL_INIT_VIDEO);
	SDL_GL_LoadLibrary(nullptr);

	// --- The window ------------------------------------------------------------
	std::string why;
	d3d8shim::GLWindowOptions wo;
	wo.title = "d3d8_shim_gl_window";
	wo.width = 64;
	wo.height = 48;
	wo.hidden = true;
	wo.resizable = true;
#if defined(__APPLE__)
	wo.highDensity = false;	// the sizes below are SDL's and pixels alike: not on a Retina display's two pixels a unit
#endif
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
		std::printf("GL: %s (SDL video driver %s)\n", probe->renderer().c_str(), SDL_GetCurrentVideoDriver());
	}
	const HWND hwnd = window->hwnd();
	RECT rc = {};
	check(hwnd && GetClientRect(hwnd, &rc) && rc.right == 64 && rc.bottom == 48, "the window's HWND has its 64 x 48 client area");
	check(d3d8shim::glWindowFor(hwnd) == window->window() && d3d8shim::glWindowFor(nullptr) == nullptr, "the HWND names the SDL window");
	const SDL_WindowFlags flags = SDL_GetWindowFlags(window->window());
	check((flags & SDL_WINDOW_OPENGL) && (flags & SDL_WINDOW_HIDDEN), "an SDL_WINDOW_OPENGL window, hidden");

	// --- The factory: the adapter's device on its own window, CreateDevice's on this one
	struct Made
	{
		rb::GLDevice *device;
		bool onWindow;
		uint32_t width, height;
	};
	std::vector<Made> made;
	d3d8shim::GLFactoryOptions fo;
	fo.device.debug = true;
	fo.budget = uint64_t(256) << 20;
	fo.created = [&made](rb::GLDevice &d, const rb::PresentParams &p) {
		made.push_back({ &d, d3d8shim::glWindowFor(static_cast<HWND>(p.window)) != nullptr, p.backBufferWidth, p.backBufferHeight });
	};
	d3d8shim::Config cfg;
	cfg.factory = d3d8shim::glDeviceFactory(fo);
	cfg.adapterWidth = 64;
	cfg.adapterHeight = 48;
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	check(d3d != nullptr && made.size() == 1 && !made[0].onWindow, "Direct3DCreate8: the adapter's GL device, on a hidden window of its own");
	// The detail level's test hook (batch 41b): the GL adapter names the
	// test's renderer, hardwareRenderer takes it for a GPU; reset, its own.
	if (d3d)
	{
		D3DADAPTER_IDENTIFIER8 own, hooked, back;
		d3d->GetAdapterIdentifier(0, 0, &own);
		d3d8shim::setTestAdapterRenderer("NVIDIA GeForce RTX 3090/PCIe/SSE2");
		d3d->GetAdapterIdentifier(0, 0, &hooked);
		d3d8shim::setTestAdapterRenderer("");
		d3d->GetAdapterIdentifier(0, 0, &back);
		check(std::strcmp(hooked.Description, "Render backend OpenGL (NVIDIA GeForce RTX 3090/PCIe/SSE2)") == 0
				&& d3d8shim::hardwareRenderer(hooked.Driver, hooked.Description) && std::strcmp(back.Description, own.Description) == 0,
			fmt("setTestAdapterRenderer: the GL adapter named \"%s\", then its own \"%s\" again", hooked.Description, back.Description));
	}
	if (!d3d)
		return 1;
	D3DCAPS8 caps = {};
	const HRESULT capsResult = d3d->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps);
	check(capsResult == D3D_OK && caps.PixelShaderVersion == 0 && caps.MaxTextureWidth >= 2048,
		fmt("the adapter's caps are the GL device's (no shaders, textures to %lu)", (unsigned long)caps.MaxTextureWidth));
	D3DPRESENT_PARAMETERS pp = windowedParams(hwnd, 64, 48);
	IDirect3DDevice8 *dev = nullptr;
	const HRESULT created = d3d->CreateDevice(0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
	check(created == D3D_OK && dev, fmt("CreateDevice for the window's HWND (%08lx%s%s)", (unsigned long)created,
		d3d8shim::glFactoryError().empty() ? "" : ": ", d3d8shim::glFactoryError().c_str()));
	if (!dev)
		return 1;
	rb::GLDevice *gl = dynamic_cast<rb::GLDevice *>(d3d8shim::backendOf(dev));
	check(gl && made.size() == 2 && made[1].onWindow && made[1].device == gl, "its backend is a GL device presenting into the window");
	if (!gl)
		return 1;
	check(rb::glDevicesOnWindow(window->window()) == 1, "one GL device holds the window (GLWindow.h, \"Lifetime\")");

	// --- A frame, presented: the window shows the back buffer -------------------
	HRESULT present = E_FAIL;
	check(drawFrame(dev, 64, 48, 0xff000080, present) && present == D3D_OK, "a frame drawn and presented (D3D_OK)");
	std::vector<uint8_t> back = backBuffer(dev, 64, 48), front;
	int fw = 0, fh = 0;
	bool read = window->readFront(front, fw, fh);
	check(read && fw == 64 && fh == 48 && front == back,
		fmt("the window (%dx%d) shows the back buffer exactly, top row up", fw, fh));
	check(!back.empty() && pixel(back, 64, 2, 2) == 0xff0000 && pixel(back, 64, 60, 44) == 0x000080, "the triangle at the top left, the clear elsewhere");

	// --- The engine sizes the window (SetWindowPos): the SDL window follows -----
	check(SetWindowPos(hwnd, nullptr, 0, 0, 128, 96, SWP_NOZORDER | SWP_NOMOVE) == TRUE, "SetWindowPos to 128 x 96");
	int pw = 0, ph = 0;
	window->pixelSize(pw, ph);
	check(pw == 128 && ph == 96 && window->sdlResizes() == 1, fmt("the SDL window follows the HWND (%dx%d)", pw, ph));
	window->pumpEvents();
	BOOL client = GetClientRect(hwnd, &rc);
	check(client && rc.right == 128 && rc.bottom == 96 && window->hwndResizes() == 0, "its resize event leaves the HWND as SetWindowPos set it");

	// --- A resize of the SDL window (the user's): the HWND follows; the engine resets
	SDL_SetWindowSize(window->window(), 80, 60);
	SDL_SyncWindow(window->window());
	window->pumpEvents();
	client = GetClientRect(hwnd, &rc);
	check(client && rc.right == 80 && rc.bottom == 60 && window->hwndResizes() == 1,
		fmt("the HWND follows the SDL window's resize (%ldx%ld)", (long)rc.right, (long)rc.bottom));
	pp = windowedParams(hwnd, 80, 60);
	check(dev->Reset(&pp) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK, "Reset to the new client size");
	check(drawFrame(dev, 80, 60, 0xff004000, present) && present == D3D_OK, "a frame at 80 x 60, presented");
	back = backBuffer(dev, 80, 60);
	check(back.size() == 80 * 60 * 4 && pixel(back, 80, 2, 2) == 0xff0000 && pixel(back, 80, 76, 56) == 0x004000,
		"its back buffer: the triangle and the new clear colour");
	{
		// The window's GL surface: a display server resizes it with the window;
		// SDL 3.4's offscreen driver keeps the EGL pbuffer it made at the
		// creation size (measured: of the 80 x 60 window only the 64 x 48 the
		// pbuffer has show the frame, the rest reads black), so the presented
		// image of a window resized at run time is checked on other drivers
		// only. Before and after (the window at its creation size) it is.
		const std::string driver = SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "";
		if (driver != "offscreen")
		{
			read = window->readFront(front, fw, fh);
			check(read && fw == 80 && fh == 60 && front == back, "the resized window shows the new back buffer exactly");
		}
		else
			std::printf("     not checked on SDL's offscreen driver: the resized window's presented image (its EGL pbuffer keeps 64 x 48)\n");
	}

	// --- Back to the window's first size, as Set_Render_Device does it (the
	// window sized with SetWindowPos, the device reset)
	check(SetWindowPos(hwnd, nullptr, 0, 0, 64, 48, SWP_NOZORDER | SWP_NOMOVE) == TRUE, "SetWindowPos back to 64 x 48");
	window->pumpEvents();
	window->pixelSize(pw, ph);
	client = GetClientRect(hwnd, &rc);
	check(pw == 64 && ph == 48 && client && rc.right == 64 && rc.bottom == 48 && window->sdlResizes() == 2, "the SDL window and the HWND at 64 x 48");
	pp = windowedParams(hwnd, 64, 48);
	check(dev->Reset(&pp) == D3D_OK, "Reset to 64 x 48");
	check(drawFrame(dev, 64, 48, 0xff000080, present) && present == D3D_OK, "a frame at 64 x 48");
	back = backBuffer(dev, 64, 48);
	read = window->readFront(front, fw, fh);
	check(read && fw == 64 && fh == 48 && front == back, "the window shows it exactly");

	// --- A managed texture, then the context lost and recovered ------------------
	IDirect3DTexture8 *tex = nullptr;
	check(dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3D_OK && tex, "a managed 4 x 4 texture");
	if (tex)
	{
		D3DLOCKED_RECT lr = {};
		if (tex->LockRect(0, &lr, nullptr, 0) == D3D_OK)
		{
			for (int y = 0; y < 4; ++y)
				for (int x = 0; x < 4; ++x)
					reinterpret_cast<DWORD *>(static_cast<uint8_t *>(lr.pBits) + y * lr.Pitch)[x] = 0xff00ff00;
			tex->UnlockRect(0);
		}
	}
	// The back buffer made to differ from the window (a clear, not presented),
	// so that a present while lost would show.
	const std::vector<uint8_t> beforeLoss = front;
	const uint32_t lostDrawsBefore = gl->stats().lostDraws;
	check(dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff400040, 1.0f, 0) == D3D_OK && backBuffer(dev, 64, 48) != beforeLoss,
		"a clear not presented: the back buffer differs from the window");
	gl->loseContext();
	check(dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET, "after a driver reset: TestCooperativeLevel answers D3DERR_DEVICENOTRESET");
	check(drawFrame(dev, 64, 48, 0xff004000, present) && present == D3DERR_DEVICELOST, "and Present D3DERR_DEVICELOST (DX8Wrapper::End_Scene's cue)");
	// GL.h (batch 36c): while lost no GL call is made; the frame's clear and
	// draw are dropped (the draw counted in lostDraws) and nothing is
	// presented (the shim's Present answers D3DERR_DEVICELOST before the
	// device, whose present() and back buffer upload refuse too), so the
	// window still shows the frame before the loss.
	read = window->readFront(front, fw, fh);
	check(gl->stats().lostDraws == lostDrawsBefore + 1 && read && front == beforeLoss,
		fmt("the lost frame reaches neither GL nor the window (%u draw(s) dropped)", gl->stats().lostDraws - lostDrawsBefore));
	check(dev->Reset(&pp) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK && gl->stats().contextRecoveries == 1,
		"Reset replaces the context (one recovery), the device is usable");
	// The texture's texels came back from its CPU copy: drawn over the whole target.
	bool ok = tex != nullptr;
	auto hr = [&ok](HRESULT x) { ok = ok && SUCCEEDED(x); };
	hr(dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0));
	hr(dev->BeginScene());
	hr(dev->SetRenderState(D3DRS_LIGHTING, FALSE));
	hr(dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE));
	hr(dev->SetTexture(0, tex));
	hr(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
	hr(dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
	hr(dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1));
	struct TV { float x, y, z, rhw, u, v; };
	const TV q[4] = { { -0.5f, -0.5f, 0.5f, 1, 0, 0 }, { 63.5f, -0.5f, 0.5f, 1, 1, 0 }, { -0.5f, 47.5f, 0.5f, 1, 0, 1 }, { 63.5f, 47.5f, 0.5f, 1, 1, 1 } };
	hr(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(TV)));
	hr(dev->EndScene());
	hr(dev->SetTexture(0, nullptr));
	hr(dev->Present(nullptr, nullptr, nullptr, nullptr));
	back = backBuffer(dev, 64, 48);
	uint32_t green = 0;
	for (int y = 0; y < 48 && back.size() == 64 * 48 * 4; ++y)
		for (int x = 0; x < 64; ++x)
			green += pixel(back, 64, x, y) == 0x00ff00;
	check(ok && green == 64 * 48, fmt("the managed texture survives the lost context: the quad is its green (%u of 3072 pixels)", green));
	read = window->readFront(front, fw, fh);
	check(read && front == back, "and the window shows it");
	if (tex)
		tex->Release();

	const rb::GLStats &st = gl->stats();
	check(st.glErrors == 0 && st.debugMessages == 0 && st.shaderLogs == 0 && st.transferFailures == 0,
		fmt("no GL error, debug message or shader log (errors %u, messages %u, logs %u)", st.glErrors, st.debugMessages, st.shaderLogs));

	// --- A window larger than the back buffer: D3D8's windowed Present stretches
	check(dev->Release() == 0, "the device released");
	check(rb::glDevicesOnWindow(window->window()) == 0, "no GL device holds the window any more");
	{
		d3d8shim::GLWindowOptions bo = wo;
		bo.width = 128;
		bo.height = 96;
		std::unique_ptr<d3d8shim::GLWindow> big = d3d8shim::GLWindow::create(bo, &why);
		check(big != nullptr, "a second window, 128 x 96: " + why);
		IDirect3DDevice8 *small = nullptr;
		D3DPRESENT_PARAMETERS sp = big ? windowedParams(big->hwnd(), 64, 48) : pp;
		if (big)
			check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, big->hwnd(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &sp, &small) == D3D_OK && small,
				"a 64 x 48 device on it");
		if (small)
		{
			check(drawFrame(small, 64, 48, 0xff000080, present) && present == D3D_OK, "a frame presented");
			back = backBuffer(small, 64, 48);
			uint32_t compared = 0;
			read = big->readFront(front, fw, fh);
			const bool stretched = read && fw == 128 && fh == 96 && showsStretched(front, fw, fh, back, 64, 48, compared);
			check(stretched, fmt("the 64 x 48 back buffer is stretched over the 128 x 96 window (%u pixels compared)", compared));
			check(small->Release() == 0, "that device released");
		}
	}

	// --- The window destroyed before its device: refused (an abort, not a dangling window)
	{
		std::unique_ptr<d3d8shim::GLWindow> early = d3d8shim::GLWindow::create(wo, &why);
		rb::GLDeviceOptions eo;
		eo.window = early ? early->window() : nullptr;
		std::unique_ptr<rb::GLDevice> held = early ? rb::createGLDevice(16, 16, nullptr, rb::DEFAULT_MEMORY_BUDGET, eo, &why) : nullptr;
		check(early && held && rb::glDevicesOnWindow(early->window()) == 1, "a window with a GL device on it");
		if (early && held)
		{
			int err[2] = { -1, -1 };
			const bool piped = pipe(err) == 0;
			std::fflush(stdout);
			const pid_t child = piped ? fork() : -1;
			if (child == 0)
			{
				// The child destroys the window first: the destructor aborts
				// before it touches SDL.
				dup2(err[1], 2);
				early.reset();
				_exit(0);
			}
			std::string text;
			int status = 0;
			if (child > 0)
			{
				close(err[1]);
				char buf[512];
				ssize_t n;
				while ((n = ::read(err[0], buf, sizeof(buf))) > 0)
					text.append(buf, size_t(n));
				close(err[0]);
				waitpid(child, &status, 0);
			}
			check(child > 0 && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT
					&& text.find("destroyed while 1 GL device(s) still present into it") != std::string::npos,
				"destroying a window a GL device still presents into aborts with a message: " + text.substr(0, text.find('\n')));
			held.reset();
			check(rb::glDevicesOnWindow(early->window()) == 0, "the device released first, the window goes");
		}
		early.reset();
	}

	// --- The window's position follows SDL's (ScreenToClient), quit requests --------
	{
		int sx = -1, sy = -1;
		RECT wr = {};
		check(SDL_GetWindowPosition(window->window(), &sx, &sy) && GetWindowRect(hwnd, &wr) && wr.left == sx && wr.top == sy,
			fmt("the HWND starts at the SDL window's position (%d, %d)", sx, sy));
		d3d8shim::WindowState before;
		d3d8shim::windowState(hwnd, before);
		const uint32_t resizes = window->sdlResizes();
		SDL_SetWindowPosition(window->window(), 123, 45);
		SDL_SyncWindow(window->window());
		check(SDL_GetWindowPosition(window->window(), &sx, &sy) && sx == 123 && sy == 45,
			fmt("SDL moves the window to (123, 45) (it reports %d, %d)", sx, sy));
		POINT origin = { sx, sy };
		bool converted = ScreenToClient(hwnd, &origin) == TRUE;
		check(converted && origin.x == 0 && origin.y == 0,
			fmt("before any event is pumped, the window's SDL origin is the client's (0, 0) (got %ld, %ld)", (long)origin.x, (long)origin.y));
		window->pumpEvents();
		d3d8shim::WindowState after;
		d3d8shim::windowState(hwnd, after);
		check(GetWindowRect(hwnd, &wr) && wr.left == 123 && wr.top == 45,
			fmt("after the pump the HWND is at (123, 45) too (GetWindowRect: %ld, %ld)", (long)wr.left, (long)wr.top));
		check(after.setWindowPosCalls == before.setWindowPosCalls && window->sdlResizes() == resizes,
			"the move reached the HWND without SetWindowPos or the listener");
		origin = { 123 + 5, 45 + 7 };
		converted = ScreenToClient(hwnd, &origin) == TRUE;
		check(converted && origin.x == 5 && origin.y == 7, fmt("a point inside it converts to (5, 7) (got %ld, %ld)", (long)origin.x, (long)origin.y));
		// A shown window's moves come as SDL_EVENT_WINDOW_MOVED (a hidden one
		// on the offscreen driver gets none): handled, the HWND moves and
		// the SDL window is not moved back through the listener.
		SDL_Event moved = {};
		moved.type = SDL_EVENT_WINDOW_MOVED;
		moved.window.windowID = SDL_GetWindowID(window->window());
		moved.window.data1 = 200;
		moved.window.data2 = 100;
		const bool handled = window->handleEvent(moved);
		d3d8shim::windowState(hwnd, after);
		check(handled && after.x == 200 && after.y == 100 && after.setWindowPosCalls == before.setWindowPosCalls
				&& SDL_GetWindowPosition(window->window(), &sx, &sy) && sx == 123 && sy == 45,
			fmt("SDL_EVENT_WINDOW_MOVED to (200, 100) moves the HWND (%d, %d), not the SDL window back (%d, %d)", after.x, after.y, sx, sy));
		window->pumpEvents();
		check(window->quitRequests() == 0, "no quit requested by the events so far");
		SDL_Event quit = {};
		quit.type = SDL_EVENT_QUIT;
		check(SDL_PushEvent(&quit), "an SDL_EVENT_QUIT pushed");
		window->pumpEvents();
		check(window->quitRequests() == 1, "it is taken as a quit request");
		SDL_Event close = {};
		close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
		close.window.windowID = SDL_GetWindowID(window->window());
		SDL_Event other = close;
		other.window.windowID = close.window.windowID + 1000;
		check(SDL_PushEvent(&close) && SDL_PushEvent(&other), "a close request for the window and one for another window pushed");
		window->pumpEvents();
		check(window->quitRequests() == 2, "the window's close request counts, the other window's does not");
	}

	// --- The Win32 calls the shim leaves to the platform layer (WinPlatform.cpp) ---
	{
		static std::atomic<int> ran(0);
		struct Routine
		{
			static DWORD run(LPVOID p)
			{
				ran.fetch_add(*static_cast<int *>(p));
				return 0;
			}
		};
		static int seven = 7;
		const HANDLE thread = CreateThread(nullptr, 0, Routine::run, &seven, 0, nullptr);
		const HANDLE second = CreateThread(nullptr, 0, Routine::run, &seven, 0, nullptr);
		check(thread != nullptr && second != nullptr && thread != second, "CreateThread: two threads, two handles");
		for (int i = 0; i < 5000 && ran.load() != 14; ++i)
			SDL_Delay(1);
		check(ran.load() == 14, "each ran its routine with its parameter");
		check(CloseHandle(thread) == TRUE && CloseHandle(thread) == FALSE && CloseHandle(second) == TRUE,
			"CloseHandle releases a thread handle once; a closed one is refused");
		int dummy = 0;
		check(CloseHandle(&dummy) == FALSE && CloseHandle(nullptr) == FALSE, "a handle CreateThread did not make is refused");
		check(CreateThread(nullptr, 0, nullptr, nullptr, 0, nullptr) == nullptr
				&& CreateThread(nullptr, 0, Routine::run, &seven, 4 /* CREATE_SUSPENDED */, nullptr) == nullptr,
			"no routine, or a suspended thread (not supported): no thread");
		// A thread still running when its handle is closed (W3DScreenshot's
		// saving thread at shutdown) is joined by the entry point's teardown.
		static std::atomic<int> late(0);
		struct Slow
		{
			static DWORD run(LPVOID)
			{
				SDL_Delay(300);
				late.store(1);
				return 0;
			}
		};
		const HANDLE slow = CreateThread(nullptr, 0, Slow::run, nullptr, 0, nullptr);
		check(slow != nullptr && CloseHandle(slow) == TRUE && late.load() == 0 && d3d8shim::platformThreads() >= 1,
			fmt("a slow thread, its handle closed while it runs (%u thread(s) not joined)", d3d8shim::platformThreads()));
		d3d8shim::joinPlatformThreads();
		check(late.load() == 1 && d3d8shim::platformThreads() == 0, "joinPlatformThreads waits for it: it finished, none left");
		check(GetAsyncKeyState(VK_F12) == 0 && GetAsyncKeyState('Q') == 0 && GetAsyncKeyState(0x07) == 0, "GetAsyncKeyState: no key is down");
		POINT pt = { 100, 50 };
		const bool moved = SetWindowPos(hwnd, nullptr, 30, 20, 0, 0, SWP_NOZORDER | SWP_NOSIZE) == TRUE;
		const bool converted = ScreenToClient(hwnd, &pt) == TRUE;
		check(moved && converted && pt.x == 70 && pt.y == 30, fmt("ScreenToClient subtracts the window's position (%ld, %ld)", (long)pt.x, (long)pt.y));
		check(ScreenToClient(nullptr, &pt) == FALSE && ScreenToClient(hwnd, nullptr) == FALSE && GetCursorPos(nullptr) == FALSE && GetCursorPos(&pt) == TRUE,
			"ScreenToClient refuses an unknown window; GetCursorPos answers");
	}

	// --- Teardown -------------------------------------------------------------------
	d3d->Release();
	d3d8shim::setConfig(d3d8shim::Config());
	window.reset();
	check(d3d8shim::glWindowFor(hwnd) == nullptr && !GetClientRect(hwnd, &rc), "the window gone, its HWND forgotten");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
