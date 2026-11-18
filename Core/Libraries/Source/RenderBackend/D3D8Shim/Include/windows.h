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

// <windows.h> for native builds of the renderer (the D3D8 shim's include
// directory): the Win32 base types and COM (D3D8Shim/Win32.h), and the
// window-management and GDI declarations the renderer's units name
// (D3D8Shim/WinUser.h, D3D8Shim/WinGdi.h). docs/renderer-backend-design.md,
// "The D3D8 compatibility shim", lists what is declared only (no native
// definition yet: the link step names them) and what is implemented.

#pragma once

#include "D3D8Shim/Win32.h"
#include "D3D8Shim/WinBase.h"
#include "D3D8Shim/WinUser.h"
#include "D3D8Shim/WinGdi.h"
