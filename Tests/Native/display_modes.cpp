// The native client's display modes and full-screen state (batch 43;
// D3D8Shim/DisplayModes.h): the mode list built from what SDL reports (this
// machine's Wayland and X11 answers, measured 2026-11-22, SDL 3.4.18: a 3840
// x 2160 panel at a scale of 1.5; SDL's offscreen and dummy drivers), bad
// modes left out, a stored resolution replaced when it cannot be used, the
// bit depth, the test hook's mode syntax, the full-screen kind, the
// presenter's state machine over a fake platform that accepts or refuses
// each request (a refusal never aborts and leaves the window windowed), and
// the shim's side: the current mode apart from the list, the presented hook
// after each CreateDevice and Reset (software devices). Pure: no window, no
// SDL (display_window.cpp drives SDL's drivers).

#include <windows.h>

#include "D3D8Shim/DisplayModes.h"
#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace
{

using namespace d3d8shim;

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

ScreenMode mode(int w, int h, float density = 1.0f, float rate = 60.0f, int bits = 32)
{
	ScreenMode m;
	m.width = w;
	m.height = h;
	m.density = density;
	m.refreshRate = rate;
	m.bitsPerPixel = bits;
	return m;
}

std::string sizes(const ModeList &l)
{
	std::string s;
	for (const D3DDISPLAYMODE &m : l.modes)
		s += (s.empty() ? "" : ",") + std::to_string(m.Width) + "x" + std::to_string(m.Height);
	return s;
}

bool hasNote(const std::vector<std::string> &notes, const char *text)
{
	for (const std::string &n : notes)
		if (n.find(text) != std::string::npos)
			return true;
	return false;
}

void pixels()
{
	int w = 0, h = 0;
	check(modePixels(mode(2560, 1440, 1.5f), w, h) && w == 3840 && h == 2160, "a 2560 x 1440 mode at density 1.5 is 3840 x 2160 pixels");
	check(modePixels(mode(1707, 960, 1.5f), w, h) && w == 2561 && h == 1440, "pixels are rounded to the nearest (1707 x 1.5 = 2560.5: 2561)");
	check(!modePixels(mode(800, 600, 0.0f), w, h) && !modePixels(mode(800, 600, -1.0f), w, h)
			&& !modePixels(mode(800, 600, std::numeric_limits<float>::quiet_NaN()), w, h)
			&& !modePixels(mode(800, 600, std::numeric_limits<float>::infinity()), w, h),
		"a density that is not a positive finite number gives no pixels");
	check(!modePixels(mode(0, 600), w, h) && !modePixels(mode(800, -1), w, h) && !modePixels(mode(16385, 600), w, h)
			&& modePixels(mode(16384, 16384), w, h) && !modePixels(mode(10923, 600, 1.5f), w, h),
		"pixels within 1..16384 a side (16384 kept; 10923 x 1.5 = 16384.5 is not)");
}

void lists()
{
	// This machine's Wayland answer (SDL 3.4.18, Hyprland, 3840 x 2160 at a
	// scale of 1.5): the desktop 2560 x 1440 at 1.5, the full-screen modes in
	// pixels at 1.0, the desktop's size at 1.0 too and at 1.5 (abridged).
	const ScreenMode desktop = mode(2560, 1440, 1.5f, 60.0f);
	const std::vector<ScreenMode> wayland = { mode(3840, 2160), mode(3200, 1800), mode(2560, 1440), mode(2560, 1440, 1.5f),
		mode(1920, 1080), mode(1280, 1024), mode(1024, 768), mode(864, 486), mode(800, 600), mode(640, 480) };
	ModeList l = buildModeList(desktop, wayland);
	check(sizes(l) == "640x480,800x600,864x486,1024x768,1280x1024,1920x1080,2560x1440,3200x1800,3840x2160",
		"Wayland: each size once, in pixels, ascending (" + sizes(l) + ")");
	check(l.desktop.Width == 3840 && l.desktop.Height == 2160 && l.desktop.Format == D3DFMT_X8R8G8B8 && l.desktop.RefreshRate == 60,
		"Wayland: the desktop's mode in pixels (3840 x 2160, 60 Hz) is the current one");
	bool formats = true;
	for (const D3DDISPLAYMODE &m : l.modes)
		formats = formats && m.Format == D3DFMT_X8R8G8B8;
	check(formats && l.notes.empty(), "every mode X8R8G8B8, nothing left out");
	// X11 on the same machine: density 1, the desktop 3840 x 2160.
	l = buildModeList(mode(3840, 2160, 1.0f, 59.98f), { mode(3840, 2160, 1.0f, 59.98f), mode(1920, 1080, 1.0f, 59.96f), mode(960, 600, 1.0f, 59.63f) });
	check(sizes(l) == "960x600,1920x1080,3840x2160" && l.desktop.Width == 3840 && l.desktop.RefreshRate == 60,
		"X11: the modes as listed, the desktop 3840 x 2160 (59.98 Hz rounds to 60)");
	// SDL's offscreen and dummy drivers: a 1024 x 768 desktop, no full-screen mode.
	l = buildModeList(mode(1024, 768, 1.0f, 0.0f), {});
	check(sizes(l) == "1024x768" && l.desktop.Width == 1024 && l.desktop.RefreshRate == 0 && l.notes.empty(),
		"offscreen / dummy: the desktop's mode alone (refresh unknown: 0)");
	// Refresh rates: the highest of a size kept.
	l = buildModeList(mode(1920, 1080, 1.0f, 60.0f), { mode(1920, 1080, 1.0f, 144.0f), mode(1920, 1080, 1.0f, 59.94f), mode(1280, 720, 1.0f, 50.0f),
		mode(1280, 720, 1.0f, 100.0f), mode(1280, 720, 1.0f, std::numeric_limits<float>::quiet_NaN()) });
	check(sizes(l) == "1280x720,1920x1080" && l.modes[0].RefreshRate == 100 && l.modes[1].RefreshRate == 144 && l.desktop.RefreshRate == 144,
		"a size listed at several rates: once, at the highest (NaN is unknown)");
	// What is left out, each with a note.
	l = buildModeList(mode(1024, 768), { mode(1024, 768, 1.0f, 60.0f, 16), mode(800, 600, 1.0f, 60.0f, 15), mode(0, 0), mode(-800, 600),
		mode(800, 600, std::numeric_limits<float>::quiet_NaN()), mode(99999, 99999), mode(1280, 1024, 1.0f, 60.0f, 24) });
	check(sizes(l) == "1024x768,1280x1024" && l.notes.size() == 6 && hasNote(l.notes, "16 bits per pixel") && hasNote(l.notes, "15 bits per pixel")
			&& hasNote(l.notes, "a display mode 0 x 0") && hasNote(l.notes, "99999 x 99999") && hasNote(l.notes, "at density nan"),
		"modes of fewer than 24 bits, empty, negative, huge or without a density are left out, each noted (" + std::to_string(l.notes.size())
			+ " notes); 24 bits kept");
	// No usable mode at all: a window must still be possible.
	l = buildModeList(mode(0, 0), {});
	check(sizes(l) == "800x600" && l.desktop.Width == 800 && hasNote(l.notes, "no usable display mode: 800 x 600 assumed"),
		"no usable mode: 800 x 600 assumed, noted");
	l = buildModeList(mode(1024, 768, 1.0f, 60.0f, 16), { mode(1280, 1024), mode(1600, 1200) });
	check(sizes(l) == "1280x1024,1600x1200" && l.desktop.Width == 1600 && hasNote(l.notes, "the desktop's mode 1024 x 768: left out (16 bits")
			&& hasNote(l.notes, "the desktop's mode is not usable"),
		"a 16-bit desktop: not listed, the largest mode stands for it, noted");
	l = buildModeList(mode(1024, 768, 0.0f), { mode(1280, 1024), mode(1600, 1200) });
	check(sizes(l) == "1280x1024,1600x1200" && l.desktop.Width == 1600 && hasNote(l.notes, "the desktop's mode is not usable"),
		"the desktop's mode unusable: the largest mode stands for it, noted");
}

void resolutions()
{
	const ModeList l = buildModeList(mode(1920, 1080), { mode(640, 480), mode(800, 600), mode(1024, 768), mode(1920, 1080) });
	ResolutionChoice c = chooseResolution(1024, 768, true, l);
	check(!c.replaced && c.width == 1024 && c.height == 768 && c.why.empty(), "windowed 1024 x 768: kept");
	c = chooseResolution(1000, 700, true, l);
	check(!c.replaced && c.width == 1000, "windowed, a size the display does not list: kept (a window can have any size)");
	c = chooseResolution(1000, 700, false, l);
	check(c.replaced && c.width == 800 && c.height == 600 && c.why.find("not one of the display's modes") != std::string::npos,
		"full screen, a size the display does not list: the first mode of at least 800 x 600 (" + c.why + ")");
	c = chooseResolution(1920, 1080, false, l);
	check(!c.replaced && c.width == 1920, "full screen, a listed mode: kept");
	for (const auto &bad : std::vector<std::pair<long long, long long>>{ { 0, 0 }, { 99999, 99999 }, { -5, -5 }, { 800, 0 }, { 319, 600 },
			 { 16385, 600 }, { 4294967295LL, 600 }, { std::numeric_limits<long long>::min(), 1 } })
		for (bool windowed : { true, false })
		{
			c = chooseResolution(bad.first, bad.second, windowed, l);
			check(c.replaced && c.width == 800 && c.height == 600 && c.why.find("has a side outside 320..16384") != std::string::npos
					&& c.why.find(": 800 x 600 instead") != std::string::npos,
				"the stored resolution " + std::to_string(bad.first) + " x " + std::to_string(bad.second) + (windowed ? " windowed" : " full screen")
					+ ": 800 x 600 instead (" + c.why + ")");
		}
	c = chooseResolution(320, 320, true, l);
	check(!c.replaced && c.width == 320, "320 x 320 windowed: kept (the smallest accepted)");
	// No mode of 800 x 600 or more: the desktop's.
	const ModeList small = buildModeList(mode(640, 480), { mode(640, 480), mode(720, 400) });
	c = chooseResolution(0, 0, true, small);
	check(c.replaced && c.width == 640 && c.height == 480, "no mode of at least 800 x 600: the desktop's (640 x 480)");
	// Bit depths.
	std::string note;
	check(chooseBitDepth(16, &note) == 16 && note.empty() && chooseBitDepth(24, &note) == 24 && chooseBitDepth(32, &note) == 32 && note.empty(),
		"bit depths 16, 24, 32: kept");
	for (long long bits : { 0LL, 7LL, -1LL, 33LL, 64LL, 1LL << 40 })
	{
		note.clear();
		check(chooseBitDepth(bits, &note) == 32 && note.find("32 instead") != std::string::npos,
			"a bit depth of " + std::to_string(bits) + ": 32, noted (" + note + ")");
	}
}

void syntax()
{
	std::vector<ScreenMode> m;
	check(parseScreenModes("800x600,1024x768@1.5,1280x1024:16", m) && m.size() == 3 && m[0].width == 800 && m[0].height == 600 && m[0].density == 1.0f
			&& m[1].density == 1.5f && m[2].bitsPerPixel == 16 && m[0].bitsPerPixel == 32,
		"the test hook's modes: WxH[@DENSITY][:BITS],...");
	for (const char *bad : { "", "800", "800x", "x600", "800x600,", "800x600;1024x768", "800x600@", "800x600:", "800 x 600", "800x600 " })
		check(!parseScreenModes(bad, m), std::string("malformed modes refused: \"") + bad + "\"");
	check(!parseScreenModes(nullptr, m), "no text refused");
	check(fullscreenKindFrom("exclusive") == FullscreenKind::Exclusive && fullscreenKindFrom("EXCLUSIVE") == FullscreenKind::Exclusive
			&& fullscreenKindFrom("Exclusive") == FullscreenKind::Exclusive,
		"RTS_NATIVE_FULLSCREEN=exclusive (any case): exclusive");
	check(fullscreenKindFrom(nullptr) == FullscreenKind::Desktop && fullscreenKindFrom("") == FullscreenKind::Desktop
			&& fullscreenKindFrom("desktop") == FullscreenKind::Desktop && fullscreenKindFrom("exclusiv") == FullscreenKind::Desktop
			&& fullscreenKindFrom("exclusive2") == FullscreenKind::Desktop,
		"anything else: desktop full screen");
}

/// The platform as the presenter sees it: what it was asked, and whether it
/// accepts full screen, an exclusive mode, leaving full screen.
class FakeBackend final : public WindowBackend
{
public:
	bool acceptDesktop = true, acceptExclusive = true, acceptLeave = true;
	std::vector<ScreenMode> modes;
	std::vector<std::string> calls;
	bool fullscreen = false;
	int width = 0, height = 0;

	bool setFullscreen(bool on, const ScreenMode *m, std::string &why) override
	{
		calls.push_back(on ? (m ? "exclusive " + std::to_string(m->width) + "x" + std::to_string(m->height) : std::string("desktop")) : "leave");
		const bool ok = on ? (m ? acceptExclusive : acceptDesktop) : acceptLeave;
		if (!ok)
		{
			why = "the fake's refusal";
			return false;
		}
		fullscreen = on;
		return true;
	}
	bool findMode(int w, int h, ScreenMode &out) override
	{
		for (const ScreenMode &m : modes)
		{
			int pw = 0, ph = 0;
			if (modePixels(m, pw, ph) && pw == w && ph == h)
			{
				out = m;
				return true;
			}
		}
		return false;
	}
	void setClientPixels(int w, int h, bool centre) override
	{
		calls.push_back("size " + std::to_string(w) + "x" + std::to_string(h) + (centre ? " centred" : ""));
		width = w;
		height = h;
	}
	std::string take()
	{
		std::string s;
		for (const std::string &c : calls)
			s += (s.empty() ? "" : "; ") + c;
		calls.clear();
		return s;
	}
};

void presenter()
{
	FakeBackend b;
	b.modes = { mode(800, 600), mode(1280, 720, 1.5f) };
	WindowPresenter p(b);
	check(p.state() == ScreenState::Windowed && !p.refused() && p.kind() == FullscreenKind::Desktop, "a new presenter: windowed, desktop kind");
	p.present(true, 800, 600);
	check(p.state() == ScreenState::Windowed && b.take() == "size 800x600" && p.takeNotes().empty(), "windowed: the client sized to the back buffer");
	p.present(false, 800, 600);
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "desktop" && !p.refused() && p.takeNotes().empty(),
		"full screen: desktop full screen, the window not sized");
	p.present(false, 1024, 768);
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "desktop", "another full-screen size: desktop full screen still (stretched)");
	p.present(true, 1024, 768);
	check(p.state() == ScreenState::Windowed && b.take() == "leave; size 1024x768 centred" && !b.fullscreen,
		"windowed again: out of full screen, sized and centred");

	// Refused: the window stays usable, windowed at the back buffer's size.
	b.acceptDesktop = false;
	p.present(false, 800, 600);
	std::vector<std::string> notes = p.takeNotes();
	check(p.state() == ScreenState::Windowed && p.refused() && p.refusals() == 1 && b.take() == "desktop; leave; size 800x600 centred"
			&& notes.size() == 1 && hasNote(notes, "full screen was refused by the video driver (the fake's refusal): windowed at 800 x 600"),
		"a refused full screen: windowed at 800 x 600, refused(), one note" + (notes.empty() ? std::string() : " (" + notes[0] + ")"));
	b.acceptDesktop = true;
	p.present(false, 800, 600);
	check(p.state() == ScreenState::FullscreenDesktop && !p.refused(), "accepted later: full screen, refused() cleared");

	// Exclusive.
	p.setKind(FullscreenKind::Exclusive);
	p.present(false, 1920, 1080);
	check(p.state() == ScreenState::FullscreenExclusive && b.take() == "desktop; exclusive 1280x720" && p.takeNotes().empty(),
		"exclusive: the mode whose pixels are the back buffer's (1280 x 720 at 1.5 for 1920 x 1080)");
	p.present(false, 1024, 768);
	notes = p.takeNotes();
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "desktop" && hasNote(notes, "has no mode of 1024 x 768 pixels"),
		"exclusive without such a mode: desktop full screen, noted");
	b.acceptExclusive = false;
	p.present(false, 800, 600);
	notes = p.takeNotes();
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "exclusive 800x600; desktop"
			&& hasNote(notes, "the display mode 800 x 600 was refused by the video driver"),
		"exclusive refused: desktop full screen, noted");
	b.acceptDesktop = false;
	p.present(false, 800, 600);
	notes = p.takeNotes();
	check(p.state() == ScreenState::Windowed && p.refused() && b.take() == "exclusive 800x600; desktop; leave; size 800x600 centred"
			&& notes.size() == 2,
		"exclusive and desktop refused: windowed, two notes");
	b.acceptDesktop = b.acceptExclusive = true;

	// Leaving full screen refused: the state says so, nothing sized.
	p.setKind(FullscreenKind::Desktop);
	p.present(false, 800, 600);
	b.take();
	b.acceptLeave = false;
	p.present(true, 640, 480);
	notes = p.takeNotes();
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "leave" && hasNote(notes, "leaving full screen was refused"),
		"leaving full screen refused: still full screen, not sized, noted");
	b.acceptLeave = true;
	p.present(true, 640, 480);
	check(p.state() == ScreenState::Windowed && b.take() == "leave; size 640x480 centred", "then accepted: windowed, sized");
	check(p.presents() == 13, "every request counted (" + std::to_string(p.presents()) + ")");
}

/// The shim with the presenter's hook: software devices.
void shim()
{
	std::vector<rb::PresentParams> seen;
	Config c;
	c.modes = { D3DDISPLAYMODE{ 800, 600, 60, D3DFMT_X8R8G8B8 }, D3DDISPLAYMODE{ 1024, 768, 75, D3DFMT_X8R8G8B8 },
		D3DDISPLAYMODE{ 1920, 1080, 60, D3DFMT_X8R8G8B8 } };
	c.currentMode = D3DDISPLAYMODE{ 1920, 1080, 60, D3DFMT_X8R8G8B8 };
	c.adapterWidth = c.adapterHeight = 16;
	c.presented = [&seen](const rb::PresentParams &p) { seen.push_back(p); };
	setConfig(c);
	int dw = 0, dh = 0;
	desktopSize(dw, dh);
	check(dw == 1920 && dh == 1080 && GetSystemMetrics(SM_CXSCREEN) == 1920, "the desktop's size is the current mode's (not the list's first)");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	check(d3d != nullptr, "Direct3DCreate8");
	if (!d3d)
		return;
	D3DDISPLAYMODE m = {};
	check(d3d->GetAdapterModeCount(0) == 3 && d3d->EnumAdapterModes(0, 0, &m) == D3D_OK && m.Width == 800
			&& d3d->GetAdapterDisplayMode(0, &m) == D3D_OK && m.Width == 1920 && m.Height == 1080,
		"EnumAdapterModes: the list in its order; GetAdapterDisplayMode: the current mode");
	const HWND w = createWindow(640, 480);
	D3DPRESENT_PARAMETERS p = {};
	p.BackBufferWidth = 640;
	p.BackBufferHeight = 480;
	p.BackBufferFormat = D3DFMT_UNKNOWN;
	p.SwapEffect = D3DSWAPEFFECT_DISCARD;
	p.hDeviceWindow = w;
	p.Windowed = TRUE;
	p.EnableAutoDepthStencil = TRUE;
	p.AutoDepthStencilFormat = D3DFMT_D24S8;
	IDirect3DDevice8 *dev = nullptr;
	HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev);
	check(hr == D3D_OK && dev && p.BackBufferFormat == D3DFMT_X8R8G8B8 && seen.size() == 1 && seen[0].windowed && seen[0].backBufferWidth == 640
			&& seen[0].window == static_cast<void *>(w),
		"a windowed device: the current mode's format; the hook told once (640 x 480 windowed, the window)");
	if (dev)
	{
		D3DDISPLAYMODE dm = {};
		check(dev->GetDisplayMode(&dm) == D3D_OK && dm.Width == 1920, "a windowed device's GetDisplayMode: the current mode");
		D3DPRESENT_PARAMETERS f = p;
		f.Windowed = FALSE;
		f.BackBufferWidth = 1000;
		f.BackBufferHeight = 700;
		f.BackBufferFormat = D3DFMT_X8R8G8B8;
		check(dev->Reset(&f) == D3DERR_INVALIDCALL && seen.size() == 1, "a full-screen reset to a size that is no mode: refused, the hook not told");
		f.BackBufferWidth = 1024;
		f.BackBufferHeight = 768;
		hr = dev->Reset(&f);
		check(hr == D3D_OK && seen.size() == 2 && !seen[1].windowed && seen[1].backBufferWidth == 1024 && seen[1].backBufferHeight == 768,
			"a full-screen reset to a mode: the hook told (1024 x 768 full screen)");
		check(dev->GetDisplayMode(&dm) == D3D_OK && dm.Width == 1024 && dm.RefreshRate == 75, "a full-screen device's GetDisplayMode: its mode");
		check(dev->Reset(&p) == D3D_OK && seen.size() == 3 && seen[2].windowed, "windowed again: the hook told");
		dev->Release();
	}
	D3DPRESENT_PARAMETERS f = p;
	f.Windowed = FALSE;
	f.BackBufferWidth = 1000;
	f.BackBufferFormat = D3DFMT_X8R8G8B8;
	dev = nullptr;
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &f, &dev) == D3DERR_INVALIDCALL && !dev && seen.size() == 3,
		"a full-screen device of a size that is no mode: refused, the hook not told");
	// A throwing hook: the device is made all the same.
	c.presented = [](const rb::PresentParams &) { throw std::runtime_error("the hook's failure"); };
	setConfig(c);
	IDirect3D8 *d3d2 = Direct3DCreate8(D3D_SDK_VERSION);
	dev = nullptr;
	p.BackBufferFormat = D3DFMT_UNKNOWN;
	check(d3d2 && d3d2->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev) == D3D_OK && dev,
		"a hook that throws: the device is made all the same");
	if (dev)
		dev->Release();
	if (d3d2)
		d3d2->Release();
	// Without currentMode: the list's first is the current one, as before.
	c = Config();
	c.modes = { D3DDISPLAYMODE{ 1280, 1024, 60, D3DFMT_X8R8G8B8 }, D3DDISPLAYMODE{ 800, 600, 60, D3DFMT_X8R8G8B8 } };
	setConfig(c);
	IDirect3D8 *d3d3 = Direct3DCreate8(D3D_SDK_VERSION);
	check(d3d3 && d3d3->GetAdapterDisplayMode(0, &m) == D3D_OK && m.Width == 1280 && (desktopSize(dw, dh), dw == 1280),
		"without currentMode: the list's first (as before batch 43)");
	if (d3d3)
		d3d3->Release();
	destroyWindow(w);
	d3d->Release();
	setConfig(Config());
}

} // namespace

int main()
{
	pixels();
	lists();
	resolutions();
	syntax();
	presenter();
	shim();
	std::printf("%s: %d failure(s)\n", s_failures ? "FAIL" : "PASS", s_failures);
	return s_failures ? 1 : 0;
}
