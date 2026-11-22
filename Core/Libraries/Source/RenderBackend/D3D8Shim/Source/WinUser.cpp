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

// The window calls of D3D8Shim/WinUser.h natively (D3D8Shim/Window.h says
// what a window is here): DX8Wrapper::Resize_And_Position_Window's
// GetClientRect / GetWindowLong / AdjustWindowRect / SetWindowPos /
// MonitorFromWindow / GetMonitorInfo, and the desktop window the gamma code
// asks GetDC for. Windows' rules where the documentation states them:
// invalid windows fail (FALSE / 0 / null), SetWindowPos honours SWP_NOSIZE
// and SWP_NOMOVE, MONITOR_DEFAULTTONULL gives null for a window that is not
// on a monitor, GetMonitorInfo needs cbSize at least sizeof(MONITORINFO).

#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"

#include <map>
#include <mutex>
#include <new>

namespace
{

struct NativeWindow
{
	d3d8shim::WindowState state;
	d3d8shim::WindowListener listener;
};

std::mutex g_windowMutex;
std::map<HWND, NativeWindow> g_windows;
uintptr_t g_nextWindow = 0x1000;

// The desktop window and the one monitor: fixed handles, never in g_windows.
char g_desktopTag, g_monitorTag;
HWND desktopWindow() { return reinterpret_cast<HWND>(&g_desktopTag); }
HMONITOR primaryMonitor() { return reinterpret_cast<HMONITOR>(&g_monitorTag); }

} // namespace

namespace d3d8shim
{

HWND createWindow(int width, int height, DWORD style)
{
	if (width <= 0 || height <= 0)
		return nullptr;
	std::lock_guard<std::mutex> lock(g_windowMutex);
	// Handles are opaque values, never dereferenced (as Win32's).
	const HWND window = reinterpret_cast<HWND>(g_nextWindow);
	NativeWindow w;
	w.state.width = width;
	w.state.height = height;
	w.state.style = style;
	try
	{
		g_windows.emplace(window, w);
	}
	catch (const std::bad_alloc &)
	{
		return nullptr;	// no exception leaves the shim (batch 34b's rule)
	}
	g_nextWindow += 0x10;
	return window;
}

bool destroyWindow(HWND window)
{
	std::lock_guard<std::mutex> lock(g_windowMutex);
	return g_windows.erase(window) == 1;
}

bool windowState(HWND window, WindowState &out)
{
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return false;
	out = it->second.state;
	return true;
}

bool setClientSize(HWND window, int width, int height)
{
	if (width < 0 || height < 0)
		return false;
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return false;
	it->second.state.width = width;
	it->second.state.height = height;
	return true;
}

bool setMinimized(HWND window, bool minimized)
{
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return false;
	it->second.state.minimized = minimized;
	return true;
}

bool setWindowPosition(HWND window, int x, int y)
{
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return false;
	it->second.state.x = x;
	it->second.state.y = y;
	return true;
}

bool setWindowListener(HWND window, WindowListener listener)
{
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return false;
	try
	{
		it->second.listener = std::move(listener);
	}
	catch (const std::bad_alloc &)
	{
		return false;
	}
	return true;
}

void desktopSize(int &width, int &height)
{
	const Config c = config();
	if (c.currentMode.Width > 0 && c.currentMode.Height > 0)
		width = int(c.currentMode.Width), height = int(c.currentMode.Height);
	else if (!c.modes.empty())
		width = int(c.modes.front().Width), height = int(c.modes.front().Height);
	else
		width = int(c.adapterWidth), height = int(c.adapterHeight);
}

} // namespace d3d8shim

/// Whether WINDOW is a window GDI can make a DC for (GetDC): the desktop, a
/// window createWindow made, or null (the screen). WinGdi.cpp's.
bool d3d8shimIsDcWindow(HWND window)
{
	if (window == nullptr || window == desktopWindow())
		return true;
	std::lock_guard<std::mutex> lock(g_windowMutex);
	return g_windows.count(window) == 1;
}

BOOL GetClientRect(HWND window, LPRECT rect)
{
	if (!rect)
		return FALSE;
	int w = 0, h = 0;
	if (window == desktopWindow())
		d3d8shim::desktopSize(w, h);
	else
	{
		std::lock_guard<std::mutex> lock(g_windowMutex);
		const auto it = g_windows.find(window);
		if (it == g_windows.end())
			return FALSE;
		w = it->second.state.width, h = it->second.state.height;
	}
	SetRect(rect, 0, 0, w, h);
	return TRUE;
}

BOOL GetWindowRect(HWND window, LPRECT rect)
{
	if (!rect)
		return FALSE;
	if (window == desktopWindow())
	{
		int w = 0, h = 0;
		d3d8shim::desktopSize(w, h);
		SetRect(rect, 0, 0, w, h);
		return TRUE;
	}
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return FALSE;
	const d3d8shim::WindowState &s = it->second.state;
	SetRect(rect, s.x, s.y, s.x + s.width, s.y + s.height);
	return TRUE;
}

BOOL AdjustWindowRect(LPRECT rect, DWORD, BOOL)
{
	// No non-client area natively: the window rectangle is the client's.
	return rect ? TRUE : FALSE;
}

LONG GetWindowLongA(HWND window, int index)
{
	std::lock_guard<std::mutex> lock(g_windowMutex);
	const auto it = g_windows.find(window);
	if (it == g_windows.end())
		return 0;
	switch (index)
	{
	case GWL_STYLE: return LONG(it->second.state.style);
	case GWL_EXSTYLE: return 0;
	default: return 0;
	}
}

BOOL SetWindowPos(HWND window, HWND insertAfter, int x, int y, int cx, int cy, UINT flags)
{
	d3d8shim::WindowListener listener;
	d3d8shim::WindowState after;
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(g_windowMutex);
		const auto it = g_windows.find(window);
		if (it == g_windows.end())
			return FALSE;
		d3d8shim::WindowState &s = it->second.state;
		const d3d8shim::WindowState before = s;
		if (!(flags & SWP_NOMOVE))
			s.x = x, s.y = y;
		// Windows clamps a negative size to 0 (a window of no area is valid).
		if (!(flags & SWP_NOSIZE))
			s.width = cx > 0 ? cx : 0, s.height = cy > 0 ? cy : 0;
		if (!(flags & SWP_NOZORDER))
			s.topmost = insertAfter == HWND_TOPMOST ? true : insertAfter == HWND_NOTOPMOST ? false : s.topmost;
		++s.setWindowPosCalls;
		changed = s.x != before.x || s.y != before.y || s.width != before.width || s.height != before.height;
		after = s;
		if (changed && it->second.listener)
		{
			try
			{
				listener = it->second.listener;
			}
			catch (const std::bad_alloc &)
			{
				// The state changed; the platform window is not told (no
				// exception leaves the shim).
			}
		}
	}
	// Outside the lock: the listener may ask the shim about the window.
	if (listener)
		listener(window, after);
	return TRUE;
}

HWND GetDesktopWindow()
{
	return desktopWindow();
}

HMONITOR MonitorFromWindow(HWND window, DWORD flags)
{
	if (window == desktopWindow())
		return primaryMonitor();
	bool known = false;
	{
		std::lock_guard<std::mutex> lock(g_windowMutex);
		known = g_windows.count(window) == 1;
	}
	// One monitor: every window is on it; an unknown handle is on none.
	if (known || flags != MONITOR_DEFAULTTONULL)
		return primaryMonitor();
	return nullptr;
}

BOOL GetMonitorInfoA(HMONITOR monitor, LPMONITORINFO info)
{
	if (monitor != primaryMonitor() || !info || info->cbSize < sizeof(MONITORINFO))
		return FALSE;
	int w = 0, h = 0;
	d3d8shim::desktopSize(w, h);
	SetRect(&info->rcMonitor, 0, 0, w, h);
	info->rcWork = info->rcMonitor;
	info->dwFlags = MONITORINFOF_PRIMARY;
	return TRUE;
}

int GetSystemMetrics(int index)
{
	int w = 0, h = 0;
	d3d8shim::desktopSize(w, h);
	switch (index)
	{
	case SM_CXSCREEN: return w;
	case SM_CYSCREEN: return h;
	default: return 0;
	}
}

BOOL IsIconic(HWND window)
{
	// The platform layer's window behind it, as its event loop last said
	// (d3d8shim::setMinimized); FALSE for any other.
	d3d8shim::WindowState s;
	return d3d8shim::windowState(window, s) && s.minimized ? TRUE : FALSE;
}
