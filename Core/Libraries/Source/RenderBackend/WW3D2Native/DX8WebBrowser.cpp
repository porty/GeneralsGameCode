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

// DX8WebBrowser natively: no embedded browser (dx8webbrowser.cpp embeds
// Internet Explorer through COM and is left out of native builds,
// D3D8Shim.cmake). Initialize answers false, which is what the Windows
// unit answers when the browser engine cannot be created; the other calls
// have nothing to act on (DX8Wrapper calls Update and Render every frame).
// The device layer's W3DWebBrowser is likewise absent natively.

#include "dx8webbrowser.h"

#if ENABLE_EMBEDDED_BROWSER

HWND DX8WebBrowser::hWnd = nullptr;

bool DX8WebBrowser::Initialize(const char *, const char *, const char *, const char *)
{
	return false;
}

void DX8WebBrowser::Shutdown()
{
}

void DX8WebBrowser::Update()
{
}

void DX8WebBrowser::Render(int)
{
}

void DX8WebBrowser::CreateBrowser(const char *, const char *, int, int, int, int, int, LONG, LPDISPATCH)
{
}

void DX8WebBrowser::DestroyBrowser(const char *)
{
}

bool DX8WebBrowser::Is_Browser_Open(const char *)
{
	return false;
}

void DX8WebBrowser::Navigate(const char *, const char *)
{
}

#endif
