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

// The native W3D client's display (W3DNativeDisplay.h). Compiled like the
// W3D device library (the D3D8 shim's headers first).

#include <windows.h>

#include "W3DNativeDevice/W3DNativeDisplay.h"
#include "W3DNativeDevice/W3DNativeClient.h"

#include "Common/GlobalData.h"
#include "GameClient/Mouse.h"
#include "W3DDevice/GameClient/W3DAssetManager.h"
#include "WW3D2/render2d.h"
#include "WW3D2/ww3d.h"

#include <cstdio>
#include <string>

Display *rtsNativeCreateDisplay()
{
	return NEW W3DNativeDisplay;
}

void W3DNativeDisplay::init()
{
	// The stored resolution against the display's modes (W3DDisplay::init
	// reads it from TheGlobalData: Options.ini's or -xres / -yres).
	if (TheGlobalData && !TheGlobalData->m_headless)
	{
		int w = 0, h = 0;
		std::string why;
		if (w3dnative::replaceResolution(TheGlobalData->m_xResolution, TheGlobalData->m_yResolution, TheGlobalData->m_windowed != FALSE, w, h,
				&why))
		{
			w3dnative::displayLog(why);
			TheWritableGlobalData->m_xResolution = w;
			TheWritableGlobalData->m_yResolution = h;
		}
	}
	W3DDisplay::init();
	followRefusal();
}

Bool W3DNativeDisplay::setDisplayMode(UnsignedInt xres, UnsignedInt yres, UnsignedInt bitdepth, Bool windowed)
{
	std::string note;
	const int bits = w3dnative::chooseBitDepth((long long)(Int)bitdepth, &note);
	if (!note.empty())
		w3dnative::displayLog("setDisplayMode: " + note);
	// (Sizes as the signed values the engine stores: a negative one arrives as
	// a huge unsigned value.)
	int w = 0, h = 0;
	std::string why;
	if (w3dnative::replaceResolution((long long)(Int)xres, (long long)(Int)yres, windowed != FALSE, w, h, &why))
	{
		w3dnative::displayLog("setDisplayMode refused: " + why.substr(0, why.find(':')));
		return FALSE;
	}
	Bool ok = FALSE;
	if ((windowed != FALSE) == (getWindowed() != FALSE))
		ok = W3DDisplay::setDisplayMode(xres, yres, UnsignedInt(bits), windowed);
	else
	{
		// Set_Device_Resolution keeps the windowed state; Set_Render_Device's
		// reset path (the current device, the new size, depth and state, the
		// window sized, assets restored) takes it. The rest as
		// W3DDisplay::setDisplayMode.
		const UnsignedInt oldWidth = getWidth(), oldHeight = getHeight(), oldBitDepth = getBitDepth();
		const Bool oldWindowed = getWindowed();
		if (WW3D::Set_Render_Device(-1, Int(xres), Int(yres), bits, windowed ? 1 : 0, true, true, true) == WW3D_ERROR_OK)
		{
			Render2DClass::Set_Screen_Resolution(RectClass(0, 0, Real(xres), Real(yres)));
			Display::setDisplayMode(xres, yres, UnsignedInt(bits), windowed);
			WW3DAssetManager::Get_Instance()->Free_All_FontChars_Glyph_Caches();
			// (Display::setDisplayMode keeps the windowed flag: set here.) The
			// cursor capture's rules depend on it (Mouse::canCapture).
			setWindowed(windowed);
			if (TheMouse)
				TheMouse->refreshCursorCapture();
			ok = TRUE;
		}
		else
		{
			w3dnative::displayLog("setDisplayMode: the device's reset to the new windowed state failed: the old mode again");
			WW3D::Set_Render_Device(-1, Int(oldWidth), Int(oldHeight), Int(oldBitDepth), oldWindowed ? 1 : 0, true, true, true);
			Render2DClass::Set_Screen_Resolution(RectClass(0, 0, Real(oldWidth), Real(oldHeight)));
			Display::setDisplayMode(oldWidth, oldHeight, oldBitDepth, oldWindowed);
		}
	}
	followRefusal();
	return ok;
}

void W3DNativeDisplay::followRefusal()
{
	const w3dnative::DisplayState d = w3dnative::displayState();
	if (d.haveWindow && d.refused && !getWindowed())
	{
		w3dnative::displayLog("the video driver refused full screen: the game runs windowed (the engine's display told)");
		setWindowed(TRUE);
		if (TheMouse)
			TheMouse->refreshCursorCapture();
	}
}
