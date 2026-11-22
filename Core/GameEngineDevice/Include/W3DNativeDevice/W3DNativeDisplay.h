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
// shadow creates it, batch 43): W3DDisplay with the native client's display
// modes (D3D8Shim/DisplayModes.h has the rules):
//
// - init: a stored resolution (Options.ini's, -xres / -yres) that cannot be
//   used (a side outside 320..16384; full screen, not one of the display's
//   modes) is replaced before W3DDisplay::init, with a "display:" line (the
//   engine's own fallback, W3DDisplay::init's third attempt, would take the
//   first mode of at least 800 x 600 too, but silently, and a negative
//   stored size reached the display as a huge unsigned one);
// - setDisplayMode: a bit depth other than 16, 24 or 32 is 32, an unusable
//   size is refused (FALSE, nothing changed), each with a line; a change of
//   the windowed state resets the device with it (DX8Wrapper's
//   Set_Device_Resolution keeps the state it had: "TODO: support changing
//   windowed status"; Set_Render_Device's reset path takes it), so the
//   window follows (the options menu passes the current state: the retail
//   menu has no windowed control, and no Alt+Enter is added);
// - after either: when the window's full screen was refused by the video
//   driver (the window windowed), the display says it is windowed, so the
//   cursor capture rules (Mouse::canCapture) are the windowed ones.
#pragma once

#include "W3DDevice/GameClient/W3DDisplay.h"

class W3DNativeDisplay : public W3DDisplay
{
public:
	virtual void init() override;
	virtual Bool setDisplayMode(UnsignedInt xres, UnsignedInt yres, UnsignedInt bitdepth, Bool windowed) override;

private:
	void followRefusal();
};

/// W3DGameClient::createGameDisplay's (the native shadow's) factory.
Display *rtsNativeCreateDisplay();
