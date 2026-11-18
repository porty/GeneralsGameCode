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

// <dinput.h> (DirectInput 8) for native builds: the types the W3D device
// layer's headers name. W3DGameClient.h includes Win32DIKeyboard.h, whose
// DirectInputKeyboard holds an LPDIRECTINPUT8 and an LPDIRECTINPUTDEVICE8;
// five W3D units include that header. Types only, opaque: natively the
// keyboard is the platform layer's (SDL3Keyboard), and Win32DIKeyboard.cpp,
// which calls DirectInput, does not build natively
// (docs/renderer-backend-design.md, section 9, "The W3D device layer").

#pragma once

#include "windows.h"

#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif

struct IDirectInput8A;
struct IDirectInputDevice8A;
typedef IDirectInput8A *LPDIRECTINPUT8A;
typedef IDirectInputDevice8A *LPDIRECTINPUTDEVICE8A;
typedef LPDIRECTINPUT8A LPDIRECTINPUT8;
typedef LPDIRECTINPUTDEVICE8A LPDIRECTINPUTDEVICE8;

// Win32DIMouse.h's buffered input record.
typedef struct DIDEVICEOBJECTDATA
{
	DWORD dwOfs;
	DWORD dwData;
	DWORD dwTimeStamp;
	DWORD dwSequence;
	UINT_PTR uAppData;
} DIDEVICEOBJECTDATA, *LPDIDEVICEOBJECTDATA;
