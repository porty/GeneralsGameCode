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

// The native W3D client's display (native builds; W3DGameClient.h's native
// shadow creates it, batch 43; its review fixes batch 43b): W3DDisplay with
// the native client's display modes (D3D8Shim/DisplayModes.h has the rules):
//
// - init: a stored resolution (Options.ini's, -xres / -yres) that cannot be
//   used (a side outside 320 to the device's largest back buffer; exclusive
//   full screen, not one of the display's modes) is replaced before
//   W3DDisplay::init by the engine's own fallback (W3DDisplay::init's third
//   attempt over the same list), with a "display:" line (the engine would
//   reach it too, but silently, after two device creations refused, and a
//   negative stored size reached the display as a huge unsigned one); a
//   desktop full-screen size that is no display mode is listed for the
//   device (w3dnative::allowFullscreenSize);
// - the resolution list (getDisplayModeCount / getDisplayModeDescription):
//   the client's (the engine's filter over the display's modes, every size
//   one the device can make; rebuilt when the window's display changes);
// - setDisplayMode: a bit depth other than 16, 24 or 32 is 32, an unusable
//   size is refused (FALSE, nothing changed), each with a line; a change of
//   the device's windowed state (the request against what the device
//   presents now, DX8Wrapper's) resets the device with it (DX8Wrapper's
//   Set_Device_Resolution keeps the state it had: "TODO: support changing
//   windowed status"; Set_Render_Device's reset path takes it), so the
//   window follows (the options menu passes the display's state: the retail
//   menu has no windowed control, and no Alt+Enter is added);
// - the windowed flag (getWindowed: the cursor capture rules,
//   Mouse::canCapture) follows the window's real state after init, after
//   every setDisplayMode and whenever the window enters or leaves full
//   screen by itself (followState; w3dnative::setDisplayListener): a refused
//   full screen, a refused leave, a compositor's key. TheGlobalData's
//   m_windowed, the user's setting, is kept.
#pragma once

#include "W3DDevice/GameClient/W3DDisplay.h"

class W3DNativeDisplay : public W3DDisplay
{
public:
	virtual ~W3DNativeDisplay() override;
	virtual void init() override;
	virtual Bool setDisplayMode(UnsignedInt xres, UnsignedInt yres, UnsignedInt bitdepth, Bool windowed) override;
	virtual Int getDisplayModeCount() override;
	virtual void getDisplayModeDescription(Int modeIndex, Int *xres, Int *yres, Int *bitDepth) override;

	/// The windowed flag from the window's state now (a line when it changes).
	void followState();
};

/// W3DGameClient::createGameDisplay's (the native shadow's) factory.
Display *rtsNativeCreateDisplay();
