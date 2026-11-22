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
	char buffer[256];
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

bool listed(const ModeList &list, long long width, long long height)
{
	for (const D3DDISPLAYMODE &m : list.modes)
		if ((long long)m.Width == width && (long long)m.Height == height)
			return true;
	return false;
}

} // namespace

bool modePixels(const ScreenMode &mode, int &width, int &height)
{
	if (!std::isfinite(mode.density) || mode.density <= 0.0f)
		return false;
	const double w = std::floor(double(mode.width) * double(mode.density) + 0.5);
	const double h = std::floor(double(mode.height) * double(mode.density) + 0.5);
	if (!(w >= 1.0 && h >= 1.0 && w <= double(MAX_RESOLUTION) && h <= double(MAX_RESOLUTION)))
		return false;
	width = int(w);
	height = int(h);
	return true;
}

ModeList buildModeList(const ScreenMode &desktop, const std::vector<ScreenMode> &fullscreen, int fallbackWidth, int fallbackHeight)
{
	ModeList list;
	// (width, height) -> the highest refresh rate of that size.
	std::map<std::pair<int, int>, UINT> sizes;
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
				double(m.density), MAX_RESOLUTION));
			return false;
		}
		const double rate = std::isfinite(m.refreshRate) && m.refreshRate > 0.0f ? std::floor(double(m.refreshRate) + 0.5) : 0.0;
		const UINT r = UINT(std::min(rate, 1000.0));
		auto it = sizes.find(std::make_pair(w, h));
		if (it == sizes.end())
			sizes.emplace(std::make_pair(w, h), r);
		else if (r > it->second)
			it->second = r;
		return true;
	};
	for (const ScreenMode &m : fullscreen)
		take(m, "a display mode");
	int dw = 0, dh = 0;
	if (take(desktop, "the desktop's mode") && modePixels(desktop, dw, dh))
	{
		// (find, not operator[]: the desktop is listed by take() alone.)
		const auto it = sizes.find(std::make_pair(dw, dh));
		list.desktop = D3DDISPLAYMODE{ UINT(dw), UINT(dh), it != sizes.end() ? it->second : 0u, D3DFMT_X8R8G8B8 };
	}
	if (sizes.empty())
	{
		const int w = std::max(1, std::min(fallbackWidth, MAX_RESOLUTION)), h = std::max(1, std::min(fallbackHeight, MAX_RESOLUTION));
		list.notes.push_back(text("no usable display mode: %d x %d assumed", w, h));
		sizes.emplace(std::make_pair(w, h), 0u);
	}
	for (const auto &s : sizes)
		list.modes.push_back(D3DDISPLAYMODE{ UINT(s.first.first), UINT(s.first.second), s.second, D3DFMT_X8R8G8B8 });
	// (std::map's order: ascending width, then height.)
	if (list.desktop.Width == 0)
	{
		// The largest mode stands for the desktop.
		list.desktop = list.modes.back();
		list.notes.push_back(text("the desktop's mode is not usable: %u x %u assumed", unsigned(list.desktop.Width), unsigned(list.desktop.Height)));
	}
	return list;
}

ResolutionChoice chooseResolution(long long width, long long height, bool windowed, const ModeList &list)
{
	ResolutionChoice c;
	const bool sides = withinSides(width, height, MIN_RESOLUTION, MAX_RESOLUTION);
	if (sides && (windowed || listed(list, width, height)))
	{
		c.width = int(width);
		c.height = int(height);
		return c;
	}
	// The engine's own fallback (W3DDisplay::init's third attempt): the first
	// listed mode of at least 800 x 600 pixels, else the desktop's.
	c.replaced = true;
	for (const D3DDISPLAYMODE &m : list.modes)
		if ((long long)m.Width * m.Height >= (long long)ENGINE_MIN_WIDTH * ENGINE_MIN_HEIGHT)
		{
			c.width = int(m.Width);
			c.height = int(m.Height);
			break;
		}
	if (c.width == 0)
	{
		c.width = list.desktop.Width ? int(list.desktop.Width) : ENGINE_MIN_WIDTH;
		c.height = list.desktop.Height ? int(list.desktop.Height) : ENGINE_MIN_HEIGHT;
	}
	c.why = text("the stored resolution %lld x %lld ", width, height)
		+ (sides ? std::string("is not one of the display's modes (full screen)")
				 : text("has a side outside %d..%d", MIN_RESOLUTION, MAX_RESOLUTION))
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

FullscreenKind fullscreenKindFrom(const char *text)
{
	static const char kExclusive[] = "exclusive";
	if (!text)
		return FullscreenKind::Desktop;
	size_t i = 0;
	for (; kExclusive[i] && text[i]; ++i)
		if (std::tolower(static_cast<unsigned char>(text[i])) != kExclusive[i])
			return FullscreenKind::Desktop;
	return !kExclusive[i] && !text[i] ? FullscreenKind::Exclusive : FullscreenKind::Desktop;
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

void WindowPresenter::present(bool windowed, int width, int height)
{
	++m_presents;
	std::string why;
	if (windowed)
	{
		bool left = false;
		if (m_state != ScreenState::Windowed)
		{
			if (m_backend.setFullscreen(false, nullptr, why))
			{
				m_state = ScreenState::Windowed;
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
			m_backend.setClientPixels(width, height, left);
		return;
	}
	if (m_kind == FullscreenKind::Exclusive)
	{
		ScreenMode mode;
		if (m_backend.findMode(width, height, mode))
		{
			if (m_backend.setFullscreen(true, &mode, why))
			{
				m_state = ScreenState::FullscreenExclusive;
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
		m_state = ScreenState::FullscreenDesktop;
		m_refused = false;
		return;
	}
	++m_refusals;
	note(text("full screen was refused by the video driver (%s): windowed at %d x %d", why.c_str(), width, height));
	std::string ignored;
	m_backend.setFullscreen(false, nullptr, ignored);
	m_state = ScreenState::Windowed;
	m_refused = true;
	m_backend.setClientPixels(width, height, true);
}

} // namespace d3d8shim
