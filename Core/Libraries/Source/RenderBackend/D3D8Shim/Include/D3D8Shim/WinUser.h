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

// Window management (a winuser.h subset) for native builds of the renderer:
// what dx8wrapper.cpp's window code above the D3D8 seam (resizing and placing
// the game window on mode changes) and the 2D text renderer's screen DC name.
// Defined natively by Source/WinUser.cpp over the windows D3D8Shim/Window.h
// makes (the platform layer, SDL3Window, makes one for its window): no
// non-client area, one monitor of the adapter's mode
// (docs/renderer-backend-design.md, section 9).

#pragma once

#include "D3D8Shim/Win32.h"

typedef struct tagMONITORINFO
{
	DWORD cbSize;
	RECT rcMonitor, rcWork;
	DWORD dwFlags;
} MONITORINFO, *LPMONITORINFO;

#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define SWP_NOSIZE 0x0001
#define SWP_NOMOVE 0x0002
#define SWP_NOZORDER 0x0004
#define SWP_NOREDRAW 0x0008
#define SWP_NOACTIVATE 0x0010
#define SWP_FRAMECHANGED 0x0020
#define SWP_SHOWWINDOW 0x0040
#define HWND_TOP ((HWND)0)
#define HWND_TOPMOST ((HWND)-1)
#define HWND_NOTOPMOST ((HWND)-2)
#define MONITOR_DEFAULTTONULL 0x00000000
#define MONITOR_DEFAULTTOPRIMARY 0x00000001
#define MONITOR_DEFAULTTONEAREST 0x00000002
#define MONITORINFOF_PRIMARY 0x00000001
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define WS_OVERLAPPED 0x00000000L
#define WS_POPUP 0x80000000L
#define WS_CAPTION 0x00C00000L
#define WS_SYSMENU 0x00080000L
#define WS_MINIMIZEBOX 0x00020000L
#define WS_VISIBLE 0x10000000L

inline BOOL SetRect(LPRECT rect, int left, int top, int right, int bottom)
{
	if (!rect)
		return FALSE;
	rect->left = left, rect->top = top, rect->right = right, rect->bottom = bottom;
	return TRUE;
}
inline BOOL SetRectEmpty(LPRECT rect) { return SetRect(rect, 0, 0, 0, 0); }

HDC GetDC(HWND window);
int ReleaseDC(HWND window, HDC dc);
BOOL GetClientRect(HWND window, LPRECT rect);
BOOL GetWindowRect(HWND window, LPRECT rect);
BOOL AdjustWindowRect(LPRECT rect, DWORD style, BOOL menu);
LONG GetWindowLongA(HWND window, int index);
#define GetWindowLong GetWindowLongA
BOOL SetWindowPos(HWND window, HWND insertAfter, int x, int y, int cx, int cy, UINT flags);
HWND GetDesktopWindow();
HMONITOR MonitorFromWindow(HWND window, DWORD flags);
BOOL GetMonitorInfoA(HMONITOR monitor, LPMONITORINFO info);
#define GetMonitorInfo GetMonitorInfoA
int GetSystemMetrics(int index);
