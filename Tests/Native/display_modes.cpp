// The native client's display modes and full-screen state (batch 43, its
// review fixes batch 43b; D3D8Shim/DisplayModes.h): the mode list built from
// what SDL reports (this
// machine's Wayland and X11 answers, measured 2026-11-22, SDL 3.4.18: a 3840
// x 2160 panel at a scale of 1.5; SDL's offscreen and dummy drivers), bad
// modes left out, a stored resolution replaced when it cannot be used, the
// bit depth, the test hook's mode syntax, the full-screen kind, the
// presenter's state machine over a fake platform that accepts or refuses
// each request (a refusal never aborts and leaves the window windowed), and
// the shim's side: the current mode apart from the list, the presented hook
// after each CreateDevice and Reset (software devices). Batch 43b: the
// device's limit (4096 a side: modes beyond it listed scaled down, stored
// sizes beyond it replaced), the engine's own filters in the fallback,
// desktop full screen keeping the stored size, where the image is shown
// (presentArea: the aspect kept, 1:1 at a fractional density), the
// presenter's exact window sizes over a fake density (Wayland's rounding),
// its state following the platform's own changes, the shim's live mode list,
// the focus window and a failing reset. Pure: no window, no SDL
// (display_window.cpp drives SDL's drivers).

#include <windows.h>

#include "D3D8Shim/DisplayModes.h"
#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "RenderBackend/Software.h"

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

std::string fmtDensity(float d)
{
	char b[32];
	std::snprintf(b, sizeof(b), "%g", double(d));
	return b;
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
		"pixels within 1..16384 a side (a bogus report beyond; 16384 kept; 10923 x 1.5 = 16384.5 is not)");
}

/// Batch 43b, finding 1: the device's limit (4096 a side, the software
/// device's and the GL device's at most) in the list.
void limits()
{
	check(DEFAULT_MAX_SIDE == 4096 && DEFAULT_MAX_SIDE == int(rb::softwareDefaultCaps().maxTextureWidth)
			&& DEFAULT_MAX_SIDE == int(rb::softwareDefaultCaps().maxTextureHeight),
		"the list's default limit is the software device's largest texture (4096)");
	// A 5120 x 1440 display mode: listed at 4096 x 1152, not exact, noted.
	ModeList l = buildModeList(mode(2560, 1440), { mode(5120, 1440), mode(3840, 2160), mode(1920, 1080) });
	bool exact = true;
	check(sizes(l) == "1920x1080,2560x1440,3840x2160,4096x1152" && listedMode(l, 4096, 1152, &exact) && !exact && !listedMode(l, 5120, 1440)
			&& hasNote(l.notes, "a display mode 5120 x 1440 pixels: larger than the device's 4096 a side, listed as 4096 x 1152"),
		"a 5120 x 1440 mode: listed as 4096 x 1152 (the aspect kept), no display mode, noted (" + sizes(l) + ")");
	listedMode(l, 3840, 2160, &exact);
	check(exact, "3840 x 2160: a display mode (exact)");
	// A display whose only mode is wider than the limit (an 8K desktop).
	l = buildModeList(mode(7680, 4320, 1.0f, 60.0f), {});
	check(sizes(l) == "4096x2304" && l.desktop.Width == 7680 && l.desktop.Height == 4320 && l.exact.size() == 1 && !l.exact[0],
		"a one-mode 7680 x 4320 display: 4096 x 2304 listed, the desktop its real 7680 x 4320 (" + sizes(l) + ")");
	int fw = 0, fh = 0;
	engineFallback(l, fw, fh);
	check(fw == 4096 && fh == 2304 && engineModes(l).size() == 1, "its engine list and fallback: 4096 x 2304 (never no usable mode)");
	l = buildModeList(mode(16384, 16384), { mode(16384, 1024), mode(16385, 600) });
	check(sizes(l) == "4096x256,4096x4096" && hasNote(l.notes, "16385 x 600 at density 1: left out"),
		"16384 a side: scaled to 4096; 16385: a bogus report, left out (" + sizes(l) + ")");
	// A device with another limit (GetDeviceCaps' answer).
	l = buildModeList(mode(2560, 1440), { mode(5120, 1440) }, 8192);
	check(sizes(l) == "2560x1440,5120x1440" && l.maxSide == 8192 && l.notes.empty(), "a device of 8192 a side: 5120 x 1440 listed as it is");
	l = buildModeList(mode(2560, 1440), { mode(1920, 1080) }, 1000);
	check(sizes(l) == "1000x562" && l.maxSide == 1000,
		"a device of 1000 a side: 2560 x 1440 and 1920 x 1080 both 1000 x 562 (" + sizes(l) + ")");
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
	check(sizes(l) == "1280x720,1920x1080" && l.modes[0].RefreshRate == 100 && l.modes[1].RefreshRate == 144 && l.desktop.RefreshRate == 60,
		"a size listed at several rates: once, at the highest (NaN is unknown); the desktop's rate its own (60, not the 144 listed) ("
			+ std::to_string(l.desktop.RefreshRate) + ")");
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
	c = chooseResolution(1000, 700, true, l, FullscreenKind::Exclusive);
	check(!c.replaced && c.width == 1000, "windowed with the exclusive kind: kept too");
	// Batch 43b, finding 3: desktop full screen keeps any size the device can
	// make (shown over the display); exclusive needs a display mode.
	c = chooseResolution(1000, 700, false, l, FullscreenKind::Desktop);
	check(!c.replaced && c.width == 1000 && c.height == 700, "desktop full screen, a size the display does not list: kept");
	c = chooseResolution(1000, 700, false, l, FullscreenKind::Exclusive);
	check(c.replaced && c.width == 800 && c.height == 600 && c.why == "1000 x 700 is not one of the display's modes (exclusive full screen): 800 x 600 instead",
		"exclusive full screen, a size the display does not list: the engine's fallback (" + c.why + ")");
	c = chooseResolution(1920, 1080, false, l, FullscreenKind::Exclusive);
	check(!c.replaced && c.width == 1920, "exclusive full screen, a listed mode: kept");
	// This machine's X11 list: 800 x 600, 1024 x 768, 1280 x 720 and 2560 x
	// 1440 full screen were all 960 x 600 (16:10 stretched on 16:9) in batch 43.
	const ModeList x11 = buildModeList(mode(3840, 2160), { mode(3840, 2160), mode(1920, 1080), mode(960, 600) });
	for (const auto &wh : std::vector<std::pair<int, int>>{ { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 2560, 1440 } })
	{
		c = chooseResolution(wh.first, wh.second, false, x11);
		check(!c.replaced && c.width == wh.first && c.height == wh.second,
			"X11, desktop full screen " + std::to_string(wh.first) + " x " + std::to_string(wh.second) + ": kept (" + c.why + ")");
	}
	const ModeList panel = buildModeList(mode(2560, 1600), {});
	c = chooseResolution(1280, 800, false, panel);
	check(!c.replaced && c.width == 1280, "a one-mode 2560 x 1600 panel, desktop full screen 1280 x 800: kept (not the panel's size)");
	// Sides outside 320 .. the device's limit (finding 1: 4097 .. 16384 too).
	for (const auto &bad : std::vector<std::pair<long long, long long>>{ { 0, 0 }, { 99999, 99999 }, { -5, -5 }, { 800, 0 }, { 319, 600 },
			 { 4097, 600 }, { 5120, 1440 }, { 7680, 4320 }, { 16384, 16384 }, { 16385, 600 }, { 4294967295LL, 600 },
			 { std::numeric_limits<long long>::min(), 1 } })
		for (int k = 0; k < 3; ++k)
		{
			const bool windowed = k == 0;
			const FullscreenKind kind = k == 2 ? FullscreenKind::Exclusive : FullscreenKind::Desktop;
			c = chooseResolution(bad.first, bad.second, windowed, l, kind);
			check(c.replaced && c.width == 800 && c.height == 600
					&& c.why.find("has a side outside 320..4096 (the device's largest back buffer): 800 x 600 instead") != std::string::npos
					&& c.why.find("stored") == std::string::npos,
				std::to_string(bad.first) + " x " + std::to_string(bad.second) + (windowed ? " windowed" : k == 1 ? " desktop full screen" : " exclusive")
					+ ": 800 x 600 instead (" + c.why + ")");
		}
	c = chooseResolution(4096, 2304, true, l);
	check(!c.replaced && c.width == 4096, "4096 x 2304 windowed: kept (the device's largest)");
	c = chooseResolution(320, 320, true, l);
	check(!c.replaced && c.width == 320, "320 x 320 windowed: kept (the smallest accepted)");
	// The fallback with the engine's filters (finding 4; W3DDisplay.cpp's
	// isResolutionSupported and init's third attempt).
	ModeList f = buildModeList(mode(1920, 1080), { mode(720, 1280), mode(800, 600) });
	c = chooseResolution(0, 0, true, f);
	check(c.replaced && c.width == 800 && c.height == 600, "720 x 1280 listed before 800 x 600: the fallback 800 x 600 (narrower than 800 is not the engine's)");
	f = buildModeList(mode(1024, 768), { mode(200, 2400) });
	c = chooseResolution(0, 0, true, f);
	check(c.replaced && c.width == 1024 && c.height == 768, "200 x 2400 listed: the fallback 1024 x 768");
	f = buildModeList(mode(1024, 768), { mode(600, 800) });
	c = chooseResolution(1000, 700, false, f, FullscreenKind::Exclusive);
	check(c.replaced && c.width == 1024 && c.height == 768, "exclusive 1000 x 700 with 600 x 800 listed: 1024 x 768 (as the engine's list and fallback)");
	f = buildModeList(mode(900, 500), { mode(800, 500), mode(640, 480) });
	c = chooseResolution(0, 0, true, f);
	check(c.replaced && c.width == 900 && c.height == 500, "no engine mode of 800 x 600 pixels: the engine's last (900 x 500)");
	const ModeList small = buildModeList(mode(640, 480), { mode(640, 480), mode(720, 400) });
	c = chooseResolution(0, 0, true, small);
	check(c.replaced && c.width == 800 && c.height == 600 && engineModes(small).empty(), "no mode the engine lists: 800 x 600 (the engine's default)");
	std::vector<std::string> listed;
	for (const D3DDISPLAYMODE &m : engineModes(buildModeList(mode(1920, 1080), { mode(640, 480), mode(799, 600), mode(800, 450), mode(1024, 768) })))
		listed.push_back(std::to_string(m.Width) + "x" + std::to_string(m.Height));
	check(listed.size() == 3 && listed[0] == "800x450" && listed[2] == "1920x1080", "the engine's list: 800 wide or more");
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
	// Batch 43b: a mistyped value is noted (the client logs it).
	std::string note;
	fullscreenKindFrom("exclusiv", &note);
	check(note.find("RTS_NATIVE_FULLSCREEN=exclusiv is neither \"desktop\" nor \"exclusive\": desktop full screen") != std::string::npos,
		"a mistyped RTS_NATIVE_FULLSCREEN is noted (" + note + ")");
	for (const char *fine : { "desktop", "DESKTOP", "exclusive", "" })
	{
		note.clear();
		fullscreenKindFrom(fine, &note);
		check(note.empty(), std::string("RTS_NATIVE_FULLSCREEN=") + fine + ": no note");
	}
	note.clear();
	fullscreenKindFrom(nullptr, &note);
	check(note.empty(), "RTS_NATIVE_FULLSCREEN unset: no note");
	note.clear();
	check(fullscreenFitFrom("stretch", &note) == PresentFit::Stretch && fullscreenFitFrom("STRETCH", &note) == PresentFit::Stretch
			&& fullscreenFitFrom("aspect", &note) == PresentFit::Aspect && fullscreenFitFrom(nullptr, &note) == PresentFit::Aspect && note.empty(),
		"RTS_NATIVE_FULLSCREEN_SCALE: stretch, aspect (the default)");
	check(fullscreenFitFrom("strech", &note) == PresentFit::Aspect && note.find("is neither \"aspect\" nor \"stretch\"") != std::string::npos,
		"a mistyped RTS_NATIVE_FULLSCREEN_SCALE: the aspect kept, noted");
}

std::string areaText(const PresentArea &a)
{
	return std::to_string(a.width) + "x" + std::to_string(a.height) + " at " + std::to_string(a.x) + "," + std::to_string(a.y);
}

/// Where the image is shown (batch 43b, findings 3 and 5).
void areas()
{
	check(areaText(presentArea(PresentFit::Stretch, 1280, 1024, 1024, 768)) == "1024x768 at 0,0", "stretched: the whole window");
	check(areaText(presentArea(PresentFit::Aspect, 800, 600, 1024, 768)) == "1024x768 at 0,0", "the aspect kept, the same aspect: the whole window");
	check(areaText(presentArea(PresentFit::Aspect, 1280, 1024, 1024, 768)) == "960x768 at 32,0", "5:4 on 4:3: pillarboxed, centred");
	check(areaText(presentArea(PresentFit::Aspect, 1024, 768, 1920, 1080)) == "1440x1080 at 240,0", "4:3 on 16:9: pillarboxed");
	check(areaText(presentArea(PresentFit::Aspect, 1920, 1080, 1024, 768)) == "1024x576 at 0,96", "16:9 on 4:3: letterboxed");
	check(areaText(presentArea(PresentFit::Aspect, 1000, 700, 1024, 768)) == "1024x717 at 0,25", "1000 x 700 on 1024 x 768: 1024 x 716.8, rounded");
	check(areaText(presentArea(PresentFit::Aspect, 960, 600, 3840, 2160)) == "3456x2160 at 192,0", "960 x 600 (16:10) on a 16:9 panel: not stretched");
	check(areaText(presentArea(PresentFit::Exact, 1024, 768, 1025, 768)) == "1024x768 at 0,0", "1:1: the image in a window a pixel wider");
	check(areaText(presentArea(PresentFit::Exact, 1280, 720, 1281, 721)) == "1280x720 at 0,0", "1:1: a pixel each way");
	check(areaText(presentArea(PresentFit::Exact, 1024, 768, 1027, 768)) == "1027x768 at 0,0", "1:1: three pixels wider is a resize: stretched");
	check(areaText(presentArea(PresentFit::Exact, 1024, 768, 1023, 768)) == "1023x768 at 0,0", "1:1: a narrower window: stretched");
	check(areaText(presentArea(PresentFit::Exact, 2560, 1440, 800, 600)) == "800x600 at 0,0", "1:1: a much smaller window: stretched");
	check(areaText(presentArea(PresentFit::Aspect, 0, 0, 800, 600)) == "800x600 at 0,0", "no image: the whole window");
}

/// The platform as the presenter sees it: what it was asked, and whether it
/// accepts full screen, an exclusive mode, leaving full screen; a density
/// with Wayland's rounding (pixels = lround(units x density), SDL 3.4's
/// PointToPixel) and a display of DISPLAY_W x DISPLAY_H pixels.
class FakeBackend final : public WindowBackend
{
public:
	bool acceptDesktop = true, acceptExclusive = true, acceptLeave = true;
	std::vector<ScreenMode> modes;
	std::vector<std::string> calls;
	bool fullscreen = false;
	float scale = 1.0f;
	int unitsW = 800, unitsH = 600;	///< the windowed size in units
	int displayW = 1920, displayH = 1080;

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
	float density() override { return scale; }
	void setWindowUnits(int w, int h) override
	{
		calls.push_back("units " + std::to_string(w) + "x" + std::to_string(h));
		unitsW = w;
		unitsH = h;
	}
	void windowPixels(int &w, int &h) override
	{
		if (fullscreen)
		{
			w = displayW;
			h = displayH;
			return;
		}
		w = int(std::lround(double(unitsW) * double(scale)));
		h = int(std::lround(double(unitsH) * double(scale)));
	}
	void centre() override { calls.push_back("centre"); }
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
	check(p.state() == ScreenState::Windowed && !p.refused() && p.kind() == FullscreenKind::Desktop && p.fullscreenFit() == PresentFit::Aspect,
		"a new presenter: windowed, desktop kind, the aspect kept in full screen");
	p.present(true, 800, 600);
	check(p.state() == ScreenState::Windowed && b.take().empty() && p.takeNotes().empty() && p.fit() == PresentFit::Exact,
		"windowed at the window's size: nothing to do, 1:1");
	p.present(true, 1024, 768);
	check(p.state() == ScreenState::Windowed && b.take() == "units 1024x768; centre", "windowed 1024 x 768: sized (density 1: units are pixels), centred");
	p.present(false, 800, 600);
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "desktop" && !p.refused() && p.takeNotes().empty() && p.fit() == PresentFit::Aspect,
		"full screen: desktop full screen, the window not sized, the aspect kept");
	p.present(false, 1024, 768);
	check(p.state() == ScreenState::FullscreenDesktop && b.take() == "desktop", "another full-screen size: desktop full screen still");
	b.unitsW = 800, b.unitsH = 600;	// (SDL restores the windowed size on leaving)
	p.present(true, 1024, 768);
	check(p.state() == ScreenState::Windowed && b.take() == "leave; units 1024x768; centre" && !b.fullscreen,
		"windowed again: out of full screen, sized and centred");

	// Refused: the window stays usable, windowed at the back buffer's size.
	b.acceptDesktop = false;
	p.present(false, 800, 600);
	std::vector<std::string> notes = p.takeNotes();
	check(p.state() == ScreenState::Windowed && p.refused() && p.refusals() == 1 && b.take() == "desktop; leave; units 800x600; centre"
			&& notes.size() == 1 && hasNote(notes, "full screen was refused by the video driver (the fake's refusal): windowed at 800 x 600"),
		"a refused full screen: windowed at 800 x 600, refused(), one note" + (notes.empty() ? std::string() : " (" + notes[0] + ")"));
	b.acceptDesktop = true;
	p.present(false, 800, 600);
	check(p.state() == ScreenState::FullscreenDesktop && !p.refused(), "accepted later: full screen, refused() cleared");

	// Exclusive.
	p.setKind(FullscreenKind::Exclusive);
	b.take();
	p.present(false, 1920, 1080);
	check(p.state() == ScreenState::FullscreenExclusive && b.take() == "exclusive 1280x720" && p.takeNotes().empty(),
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
	check(p.state() == ScreenState::Windowed && p.refused() && b.take() == "exclusive 800x600; desktop; leave; centre" && notes.size() == 2,
		"exclusive and desktop refused: windowed (already 800 x 600: centred), two notes");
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
	check(p.state() == ScreenState::Windowed && b.take() == "leave; units 640x480; centre", "then accepted: windowed, sized");
	check(p.presents() == 14, "every request counted (" + std::to_string(p.presents()) + ")");

	// The platform's own changes (batch 43b, finding 2): a compositor's key.
	const uint32_t changes = p.changes();
	p.present(false, 800, 600);
	check(p.changes() == changes + 1 && p.outsideChanges() == 0, "a request's change counted");
	b.fullscreen = false;
	check(p.platformState(false) && p.state() == ScreenState::Windowed && p.outsideChanges() == 1 && p.changes() == changes + 2
			&& hasNote(p.takeNotes(), "the window left full screen by itself"),
		"left full screen from outside: windowed, counted, noted");
	check(!p.platformState(false) && p.changes() == changes + 2, "the same state again: no change");
	b.fullscreen = true;
	check(p.platformState(true) && p.state() == ScreenState::FullscreenDesktop && p.outsideChanges() == 2, "entered from outside: full screen");
	b.acceptDesktop = false;
	p.present(false, 800, 600);
	check(p.refused() && p.state() == ScreenState::Windowed, "refused again");
	check(p.platformState(true) && !p.refused() && p.state() == ScreenState::FullscreenDesktop, "then full screen from outside: refused() cleared");
	b.acceptDesktop = true;
	b.fullscreen = false;
	p.platformState(false);
	b.take();
	(void)p.takeNotes();
}

/// Batch 43b, finding 5: windowed sizes at fractional densities (Wayland's
/// rounding): the nearest units that give the pixels, else the smallest
/// larger, the image then 1:1 at the top left and the HWND's client the back
/// buffer's.
void densities()
{
	struct Case
	{
		float scale;
		int w, h;
		const char *calls;	// the presenter's requests
		int pw, ph;			// the window's pixels then
	};
	const Case cases[] = {
		{ 1.5f, 1024, 768, "units 683x512; units 682x512; units 683x512; centre", 1025, 768 },
		{ 1.5f, 1366, 768, "units 911x512; units 910x512; units 911x512; centre", 1367, 768 },
		{ 1.5f, 1600, 900, "units 1067x600; units 1066x600; units 1067x600; centre", 1601, 900 },
		{ 1.5f, 2560, 1440, "units 1707x960; units 1706x960; units 1707x960; centre", 2561, 1440 },
		{ 1.5f, 800, 600, "units 533x400; centre", 800, 600 },	// (533 x 1.5 = 799.5: 800)
		{ 1.75f, 1280, 720, "units 731x411; units 732x412; centre", 1281, 721 },
		{ 1.25f, 1366, 768, "units 1093x614; centre", 1366, 768 },
		{ 2.0f, 1024, 768, "units 512x384; centre", 1024, 768 },
	};
	for (const Case &k : cases)
	{
		FakeBackend b;
		b.scale = k.scale;
		b.unitsW = 400, b.unitsH = 300;
		WindowPresenter p(b);
		p.present(true, k.w, k.h);
		int pw = 0, ph = 0, cw = 0, ch = 0;
		b.windowPixels(pw, ph);
		p.clientSize(pw, ph, cw, ch);
		const PresentArea a = p.area(k.w, k.h, pw, ph);
		const std::string calls = b.take();
		const std::vector<std::string> notes = p.takeNotes();
		const bool exactPixels = pw == k.w && ph == k.h;
		const std::string what = std::to_string(k.w) + " x " + std::to_string(k.h) + " at " + fmtDensity(k.scale);
		check(calls == k.calls && pw == k.pw && ph == k.ph, what + ": the requests " + calls + ", the window " + std::to_string(pw) + " x " + std::to_string(ph));
		// The exactness: every back buffer pixel shown once, unscaled; the
		// HWND's client the back buffer's.
		check(a.x == 0 && a.y == 0 && a.width == k.w && a.height == k.h && cw == k.w && ch == k.h,
			what + ": shown 1:1 (" + areaText(a) + "), the HWND's client " + std::to_string(cw) + " x " + std::to_string(ch));
		check(exactPixels ? notes.empty() : hasNote(notes, "no whole size in its units gives those pixels"), what + ": noted when not exact");
		// The same request again: nothing asked again, nothing noted.
		p.present(true, k.w, k.h);
		check(b.take().empty() && p.takeNotes().empty(), what + ": the same size again asks nothing");
	}
	// A user's resize: stretched, the HWND's client the window's.
	FakeBackend b;
	b.scale = 1.5f;
	WindowPresenter p(b);
	p.present(true, 1024, 768);
	b.unitsW = 1000, b.unitsH = 700;
	int pw = 0, ph = 0, cw = 0, ch = 0;
	b.windowPixels(pw, ph);
	p.clientSize(pw, ph, cw, ch);
	check(areaText(p.area(1024, 768, pw, ph)) == "1500x1050 at 0,0" && cw == 1500 && ch == 1050, "resized by the user: stretched over the window, the HWND's client the window's");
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
		// (Batch 43b) A failing reset (the test hook): refused once, the hook
		// not told, the device needing a reset that succeeds.
		setTestFailResets(1);
		check(dev->Reset(&p) == D3DERR_INVALIDCALL && seen.size() == 3 && dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET,
			"setTestFailResets(1): the next Reset refused, the hook not told");
		check(dev->Reset(&p) == D3D_OK && seen.size() == 4 && dev->TestCooperativeLevel() == D3D_OK, "the one after succeeds");
		// The adapter's modes replaced while the device exists (a display
		// change; a desktop full-screen size added): the next calls answer them.
		setDisplayModes({ D3DDISPLAYMODE{ 800, 600, 60, D3DFMT_X8R8G8B8 }, D3DDISPLAYMODE{ 1000, 700, 0, D3DFMT_X8R8G8B8 },
							D3DDISPLAYMODE{ 2560, 1440, 144, D3DFMT_X8R8G8B8 }, D3DDISPLAYMODE{ 5120, 1440, 60, D3DFMT_X8R8G8B8 } },
			D3DDISPLAYMODE{ 2560, 1440, 144, D3DFMT_X8R8G8B8 });
		D3DDISPLAYMODE last = {};
		check(d3d->GetAdapterModeCount(0) == 3 && d3d->EnumAdapterModes(0, 2, &last) == D3D_OK && last.Width == 2560
				&& d3d->GetAdapterDisplayMode(0, &m) == D3D_OK && m.Width == 2560 && m.RefreshRate == 144,
			"setDisplayModes: the live IDirect3D8 answers the new list (5120 x 1440, wider than the software device's 4096, left out) and current mode");
		f.BackBufferWidth = 1000;
		f.BackBufferHeight = 700;
		check(dev->Reset(&f) == D3D_OK && seen.size() == 5 && !seen[4].windowed && seen[4].backBufferWidth == 1000,
			"a full-screen reset to the added 1000 x 700: accepted");
		f.BackBufferWidth = 5120;
		f.BackBufferHeight = 1440;
		check(dev->Reset(&f) == D3DERR_INVALIDCALL, "full screen 5120 x 1440 (beyond the device): refused");
		check(dev->Reset(&p) == D3D_OK, "windowed again");
		dev->Release();
	}
	D3DPRESENT_PARAMETERS f = p;
	f.Windowed = FALSE;
	f.BackBufferWidth = 1000;
	f.BackBufferFormat = D3DFMT_X8R8G8B8;
	dev = nullptr;
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &f, &dev) == D3DERR_INVALIDCALL && !dev && seen.size() == 6,
		"a full-screen device of a size that is no mode: refused, the hook not told");
	// (Batch 43b) No device window: the focus window is presented into
	// (D3D8), and the hook is told so.
	c.modes = { D3DDISPLAYMODE{ 800, 600, 60, D3DFMT_X8R8G8B8 }, D3DDISPLAYMODE{ 1024, 768, 75, D3DFMT_X8R8G8B8 },
		D3DDISPLAYMODE{ 1920, 1080, 60, D3DFMT_X8R8G8B8 } };
	setConfig(c);
	{
		IDirect3D8 *d3dF = Direct3DCreate8(D3D_SDK_VERSION);
		D3DPRESENT_PARAMETERS q = p;
		q.hDeviceWindow = nullptr;
		q.BackBufferFormat = D3DFMT_UNKNOWN;
		IDirect3DDevice8 *devF = nullptr;
		seen.clear();
		check(d3dF && d3dF->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &q, &devF) == D3D_OK && devF && seen.size() == 1
				&& seen[0].window == static_cast<void *>(w),
			"CreateDevice without a device window: the focus window is the one presented into (the hook told)");
		if (devF)
		{
			q.hDeviceWindow = nullptr;
			check(devF->Reset(&q) == D3D_OK && seen.size() == 2 && seen[1].window == static_cast<void *>(w), "and its Reset: the focus window");
			devF->Release();
		}
		if (d3dF)
			d3dF->Release();
	}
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
	limits();
	resolutions();
	syntax();
	areas();
	presenter();
	densities();
	shim();
	std::printf("%s: %d failure(s)\n", s_failures ? "FAIL" : "PASS", s_failures);
	return s_failures ? 1 : 0;
}
