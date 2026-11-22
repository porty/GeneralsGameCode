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

// Display modes and the window's full-screen state (DisplayModes.h).

#include "D3D8Shim/DisplayModes.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>

namespace d3d8shim
{

namespace
{

std::string text(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string text(const char *f, ...)
{
	char buffer[512];
	va_list args;
	va_start(args, f);
	std::vsnprintf(buffer, sizeof(buffer), f, args);
	va_end(args);
	return buffer;
}

bool withinSides(long long width, long long height, long long low, long long high)
{
	return width >= low && height >= low && width <= high && height <= high;
}

/// TEXT equals WORD, ignoring case (WORD lower case).
bool sameWord(const char *text, const char *word)
{
	size_t i = 0;
	for (; word[i] && text[i]; ++i)
		if (std::tolower(static_cast<unsigned char>(text[i])) != word[i])
			return false;
	return !word[i] && !text[i];
}

} // namespace

bool modePixels(const ScreenMode &mode, int &width, int &height)
{
	if (!std::isfinite(mode.density) || mode.density <= 0.0f)
		return false;
	const double w = std::floor(double(mode.width) * double(mode.density) + 0.5);
	const double h = std::floor(double(mode.height) * double(mode.density) + 0.5);
	if (!(w >= 1.0 && h >= 1.0 && w <= double(MAX_SCREEN_SIDE) && h <= double(MAX_SCREEN_SIDE)))
		return false;
	width = int(w);
	height = int(h);
	return true;
}

ModeList buildModeList(const ScreenMode &desktop, const std::vector<ScreenMode> &fullscreen, int maxSide, int fallbackWidth, int fallbackHeight)
{
	ModeList list;
	list.maxSide = std::max(MIN_RESOLUTION, std::min(maxSide, MAX_SCREEN_SIDE));
	struct Entry
	{
		UINT rate = 0;
		bool exact = false;
	};
	// (width, height) -> the highest refresh rate of that size, and whether a
	// display mode has those pixels (not only one scaled down to maxSide).
	std::map<std::pair<int, int>, Entry> sizes;
	auto rateOf = [](float rate) -> UINT {
		const double r = std::isfinite(rate) && rate > 0.0f ? std::floor(double(rate) + 0.5) : 0.0;
		return UINT(std::min(r, 1000.0));
	};
	auto take = [&](const ScreenMode &m, const char *what) -> bool {
		int w = 0, h = 0;
		if (m.bitsPerPixel < 24)
		{
			list.notes.push_back(text("%s %d x %d: left out (%d bits per pixel, fewer than 24)", what, m.width, m.height, m.bitsPerPixel));
			return false;
		}
		if (!modePixels(m, w, h))
		{
			list.notes.push_back(text("%s %d x %d at density %g: left out (its pixels are not within 1..%d)", what, m.width, m.height,
				double(m.density), MAX_SCREEN_SIDE));
			return false;
		}
		bool exact = true;
		if (w > list.maxSide || h > list.maxSide)
		{
			// Scaled down to the device's limit, the aspect kept (rounded down,
			// so neither side passes it).
			const int big = std::max(w, h);
			const int sw = std::max(1, int((long long)w * list.maxSide / big)), sh = std::max(1, int((long long)h * list.maxSide / big));
			list.notes.push_back(text("%s %d x %d pixels: larger than the device's %d a side, listed as %d x %d (shown over the display in desktop "
									  "full screen; no exclusive mode)",
				what, w, h, list.maxSide, sw, sh));
			w = sw;
			h = sh;
			exact = false;
		}
		const UINT r = rateOf(m.refreshRate);
		auto it = sizes.find(std::make_pair(w, h));
		if (it == sizes.end())
		{
			Entry e;
			e.rate = r;
			e.exact = exact;
			sizes.emplace(std::make_pair(w, h), e);
		}
		else
		{
			if (r > it->second.rate)
				it->second.rate = r;
			it->second.exact = it->second.exact || exact;
		}
		return true;
	};
	for (const ScreenMode &m : fullscreen)
		take(m, "a display mode");
	int dw = 0, dh = 0;
	if (take(desktop, "the desktop's mode") && modePixels(desktop, dw, dh))
	{
		// The current mode: the desktop's real pixels and its own refresh rate
		// (not the highest listed for its size). (Listed by take() alone: no
		// operator[] here, batch 43's mutant m04.)
		list.desktop = D3DDISPLAYMODE{ UINT(dw), UINT(dh), rateOf(desktop.refreshRate), D3DFMT_X8R8G8B8 };
	}
	if (sizes.empty())
	{
		const int w = std::max(1, std::min(fallbackWidth, list.maxSide)), h = std::max(1, std::min(fallbackHeight, list.maxSide));
		list.notes.push_back(text("no usable display mode: %d x %d assumed", w, h));
		Entry e;
		e.exact = true;
		sizes.emplace(std::make_pair(w, h), e);
	}
	for (const auto &s : sizes)
	{
		list.modes.push_back(D3DDISPLAYMODE{ UINT(s.first.first), UINT(s.first.second), s.second.rate, D3DFMT_X8R8G8B8 });
		list.exact.push_back(s.second.exact);
	}
	// (std::map's order: ascending width, then height.)
	if (list.desktop.Width == 0)
	{
		// The largest mode stands for the desktop.
		list.desktop = list.modes.back();
		list.notes.push_back(text("the desktop's mode is not usable: %u x %u assumed", unsigned(list.desktop.Width), unsigned(list.desktop.Height)));
	}
	return list;
}

std::vector<D3DDISPLAYMODE> engineModes(const ModeList &list)
{
	std::vector<D3DDISPLAYMODE> out;
	for (const D3DDISPLAYMODE &m : list.modes)
		if (m.Width >= UINT(ENGINE_MIN_WIDTH))	// (every listed mode is X8R8G8B8: 32 bits)
			out.push_back(m);
	return out;
}

void engineFallback(const ModeList &list, int &width, int &height)
{
	// W3DDisplay::init's third attempt: 800 x 600 when the engine lists no
	// mode; else the first listed of at least 800 x 600 pixels, else the last.
	width = ENGINE_MIN_WIDTH;
	height = ENGINE_MIN_HEIGHT;
	for (const D3DDISPLAYMODE &m : engineModes(list))
	{
		width = int(m.Width);
		height = int(m.Height);
		if ((long long)m.Width * m.Height >= (long long)ENGINE_MIN_WIDTH * ENGINE_MIN_HEIGHT)
			break;
	}
}

bool listedMode(const ModeList &list, long long width, long long height, bool *exact)
{
	for (size_t i = 0; i < list.modes.size(); ++i)
		if ((long long)list.modes[i].Width == width && (long long)list.modes[i].Height == height)
		{
			if (exact)
				*exact = i < list.exact.size() && list.exact[i];
			return true;
		}
	if (exact)
		*exact = false;
	return false;
}

ResolutionChoice chooseResolution(long long width, long long height, bool windowed, const ModeList &list, FullscreenKind kind)
{
	ResolutionChoice c;
	const bool sides = withinSides(width, height, MIN_RESOLUTION, list.maxSide);
	bool exact = false;
	const bool mode = listedMode(list, width, height, &exact) && exact;
	if (sides && (windowed || kind == FullscreenKind::Desktop || mode))
	{
		c.width = int(width);
		c.height = int(height);
		return c;
	}
	// The engine's own fallback (W3DDisplay::init's third attempt over the
	// engine's list).
	c.replaced = true;
	engineFallback(list, c.width, c.height);
	c.why = text("%lld x %lld ", width, height)
		+ (sides ? std::string("is not one of the display's modes (exclusive full screen)")
				 : text("has a side outside %d..%d (the device's largest back buffer)", MIN_RESOLUTION, list.maxSide))
		+ text(": %d x %d instead", c.width, c.height);
	return c;
}

int chooseBitDepth(long long bits, std::string *note)
{
	if (bits == 16 || bits == 24 || bits == 32)
		return int(bits);
	if (note)
		*note = text("a bit depth of %lld: 32 instead", bits);
	return 32;
}

bool parseScreenModes(const char *text, std::vector<ScreenMode> &out)
{
	out.clear();
	if (!text)
		return false;
	const char *p = text;
	while (*p)
	{
		ScreenMode m;
		char *end = nullptr;
		errno = 0;
		const long w = std::strtol(p, &end, 10);
		if (end == p || *end != 'x' || errno)
			return false;
		p = end + 1;
		const long h = std::strtol(p, &end, 10);
		if (end == p || errno)
			return false;
		p = end;
		m.width = int(std::max(-1000000L, std::min(w, 1000000L)));
		m.height = int(std::max(-1000000L, std::min(h, 1000000L)));
		if (*p == '@')
		{
			++p;
			m.density = std::strtof(p, &end);
			if (end == p)
				return false;
			p = end;
		}
		if (*p == ':')
		{
			++p;
			const long bits = std::strtol(p, &end, 10);
			if (end == p)
				return false;
			m.bitsPerPixel = int(std::max(0L, std::min(bits, 64L)));
			p = end;
		}
		out.push_back(m);
		if (*p == ',' && p[1])
			++p;
		else if (*p)
			return false;
	}
	return !out.empty();
}

FullscreenKind fullscreenKindFrom(const char *text, std::string *note)
{
	if (!text || !*text)
		return FullscreenKind::Desktop;
	if (sameWord(text, "exclusive"))
		return FullscreenKind::Exclusive;
	if (note && !sameWord(text, "desktop"))
		*note = d3d8shim::text("RTS_NATIVE_FULLSCREEN=%.60s is neither \"desktop\" nor \"exclusive\": desktop full screen", text);
	return FullscreenKind::Desktop;
}

const char *presentFitName(PresentFit fit)
{
	switch (fit)
	{
	case PresentFit::Stretch: return "stretched";
	case PresentFit::Aspect: return "aspect kept";
	case PresentFit::Exact: return "1:1";
	}
	return "?";
}

PresentFit fullscreenFitFrom(const char *text, std::string *note)
{
	if (!text || !*text)
		return PresentFit::Aspect;
	if (sameWord(text, "stretch"))
		return PresentFit::Stretch;
	if (note && !sameWord(text, "aspect"))
		*note = d3d8shim::text("RTS_NATIVE_FULLSCREEN_SCALE=%.60s is neither \"aspect\" nor \"stretch\": the aspect kept", text);
	return PresentFit::Aspect;
}

PresentArea presentArea(PresentFit fit, int imageWidth, int imageHeight, int windowWidth, int windowHeight)
{
	PresentArea a;
	a.width = std::max(0, windowWidth);
	a.height = std::max(0, windowHeight);
	if (imageWidth <= 0 || imageHeight <= 0 || windowWidth <= 0 || windowHeight <= 0)
		return a;
	if (fit == PresentFit::Exact)
	{
		if (windowWidth >= imageWidth && windowHeight >= imageHeight && windowWidth - imageWidth <= EXACT_SLACK
			&& windowHeight - imageHeight <= EXACT_SLACK)
		{
			a.width = imageWidth;
			a.height = imageHeight;
		}
		return a;
	}
	if (fit == PresentFit::Aspect)
	{
		// The image's aspect kept, as large as the window allows, centred; a
		// side the window's whole when the other one is (rounded to the
		// nearest pixel).
		const long long iw = imageWidth, ih = imageHeight, ww = windowWidth, wh = windowHeight;
		if (iw * wh >= ww * ih)
		{
			a.width = windowWidth;
			a.height = int(std::min(wh, (ww * ih * 2 + iw) / (iw * 2)));
		}
		else
		{
			a.height = windowHeight;
			a.width = int(std::min(ww, (wh * iw * 2 + ih) / (ih * 2)));
		}
		a.width = std::max(1, a.width);
		a.height = std::max(1, a.height);
		a.x = (windowWidth - a.width) / 2;
		a.y = (windowHeight - a.height) / 2;
	}
	return a;
}

const char *screenStateName(ScreenState state)
{
	switch (state)
	{
	case ScreenState::Windowed: return "windowed";
	case ScreenState::FullscreenDesktop: return "desktop full screen";
	case ScreenState::FullscreenExclusive: return "exclusive full screen";
	}
	return "?";
}

void WindowPresenter::note(const std::string &text)
{
	m_notes.push_back(text);
}

std::vector<std::string> WindowPresenter::takeNotes()
{
	std::vector<std::string> n;
	n.swap(m_notes);
	return n;
}

void WindowPresenter::setState(ScreenState state)
{
	if (state != m_state)
		++m_changes;
	m_state = state;
}

PresentArea WindowPresenter::area(int imageWidth, int imageHeight, int windowWidth, int windowHeight) const
{
	return presentArea(fit(), imageWidth, imageHeight, windowWidth, windowHeight);
}

void WindowPresenter::clientSize(int windowWidth, int windowHeight, int &width, int &height) const
{
	width = windowWidth;
	height = windowHeight;
	if (m_state != ScreenState::Windowed || m_imageWidth <= 0 || m_imageHeight <= 0)
		return;
	const PresentArea a = presentArea(PresentFit::Exact, m_imageWidth, m_imageHeight, windowWidth, windowHeight);
	if (a.width == m_imageWidth && a.height == m_imageHeight)
	{
		width = m_imageWidth;
		height = m_imageHeight;
	}
}

bool WindowPresenter::sizeWindow(int width, int height, bool centre)
{
	if (width <= 0 || height <= 0)
		return false;
	float d = m_backend.density();
	if (!std::isfinite(d) || d <= 0.0f)
		d = 1.0f;
	int pw = 0, ph = 0;
	m_backend.windowPixels(pw, ph);
	const int startW = pw, startH = ph;
	// (The last request's answer again: not asked again, not noted again.)
	const bool again = width == m_wantWidth && height == m_wantHeight && pw == m_gotWidth && ph == m_gotHeight;
	if ((pw != width || ph != height) && !again)
	{
		// The nearest units first; a side whose pixels are not exact is tried
		// one unit towards them; when neither is exact, the smallest that is
		// not short of them (presentArea's Exact shows the image 1:1).
		int uw = std::max(1, int(std::floor(double(width) / d + 0.5))), uh = std::max(1, int(std::floor(double(height) / d + 0.5)));
		m_backend.setWindowUnits(uw, uh);
		m_backend.windowPixels(pw, ph);
		if (pw != width || ph != height)
		{
			const int uw2 = pw == width ? uw : std::max(1, uw + (pw < width ? 1 : -1));
			const int uh2 = ph == height ? uh : std::max(1, uh + (ph < height ? 1 : -1));
			const int pw1 = pw, ph1 = ph;
			m_backend.setWindowUnits(uw2, uh2);
			m_backend.windowPixels(pw, ph);
			// Each side: the exact one, else the one not short (the smaller).
			auto pick = [](int want, int u1, int p1, int u2, int p2) {
				if (p2 == want)
					return u2;
				if (p1 == want)
					return u1;
				if (p1 >= want && p2 >= want)
					return p1 <= p2 ? u1 : u2;
				return p2 >= want ? u2 : u1;
			};
			const int fw = pick(width, uw, pw1, uw2, pw), fh = pick(height, uh, ph1, uh2, ph);
			if (fw != uw2 || fh != uh2)
			{
				m_backend.setWindowUnits(fw, fh);
				m_backend.windowPixels(pw, ph);
			}
		}
		if (pw != width || ph != height)
			note(text("the window is %d x %d pixels for a %d x %d back buffer (density %g: no whole size in its units gives those pixels): the image "
					  "shown 1:1 at the top left",
				pw, ph, width, height, double(d)));
	}
	m_wantWidth = width;
	m_wantHeight = height;
	m_gotWidth = pw;
	m_gotHeight = ph;
	if (centre || pw != startW || ph != startH)
		m_backend.centre();
	return pw == width && ph == height;
}

bool WindowPresenter::platformState(bool fullscreen)
{
	if (fullscreen == (m_state != ScreenState::Windowed))
		return false;
	// The platform changed it by itself (a compositor's or the OS's key): the
	// state follows; an exclusive mode is not told apart (desktop).
	setState(fullscreen ? ScreenState::FullscreenDesktop : ScreenState::Windowed);
	m_refused = false;
	++m_outsideChanges;
	note(fullscreen ? "the window entered full screen by itself (the compositor or the OS)"
					: "the window left full screen by itself (the compositor or the OS): windowed");
	return true;
}

void WindowPresenter::present(bool windowed, int width, int height)
{
	++m_presents;
	m_imageWidth = width;
	m_imageHeight = height;
	std::string why;
	if (windowed)
	{
		bool left = false;
		if (m_state != ScreenState::Windowed)
		{
			if (m_backend.setFullscreen(false, nullptr, why))
			{
				setState(ScreenState::Windowed);
				left = true;
			}
			else
			{
				++m_refusals;
				note(text("leaving full screen was refused by the video driver (%s): the window stays %s", why.c_str(), screenStateName(m_state)));
			}
		}
		m_refused = false;
		if (m_state == ScreenState::Windowed)
			sizeWindow(width, height, left);
		return;
	}
	if (m_kind == FullscreenKind::Exclusive)
	{
		ScreenMode mode;
		if (m_backend.findMode(width, height, mode))
		{
			if (m_backend.setFullscreen(true, &mode, why))
			{
				setState(ScreenState::FullscreenExclusive);
				m_refused = false;
				return;
			}
			++m_refusals;
			note(text("the display mode %d x %d was refused by the video driver (%s): desktop full screen", width, height, why.c_str()));
		}
		else
			note(text("the display has no mode of %d x %d pixels for exclusive full screen: desktop full screen", width, height));
	}
	why.clear();
	if (m_backend.setFullscreen(true, nullptr, why))
	{
		setState(ScreenState::FullscreenDesktop);
		m_refused = false;
		return;
	}
	++m_refusals;
	note(text("full screen was refused by the video driver (%s): windowed at %d x %d", why.c_str(), width, height));
	std::string ignored;
	m_backend.setFullscreen(false, nullptr, ignored);
	setState(ScreenState::Windowed);
	m_refused = true;
	sizeWindow(width, height, true);
}

} // namespace d3d8shim
