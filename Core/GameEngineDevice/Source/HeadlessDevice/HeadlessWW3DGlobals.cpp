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

// The renderer library's globals the engine names (WW3D2's dx8wrapper.cpp and
// ww3d.cpp), for a process without the renderer (headless device layer). An
// archive member of their own (split from HeadlessRendererGlobals.cpp in
// batch 35): a link that has the real renderer (z_ww3d2 / g_ww3d2 over the
// D3D8 shim, before the engine archive) resolves them there and never pulls
// this object, whose definitions would otherwise clash with the renderer's.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "WW3D2/ww3d.h"

// WW3D2/dx8wrapper.cpp. CommandLine's -headless clears IsWindowed as in
// production; -FPUPreserve (RTS_DEBUG) sets PreserveFPU.
bool DX8Wrapper_IsWindowed = true;
Int DX8Wrapper_PreserveFPU = 0;

// WW3D2/ww3d.cpp: the render clock (WW3D::Sync, never called headless) and the
// texture reduction the options menu shows (none without textures).
unsigned int WW3D::SyncTime = 0;
unsigned int WW3D::PreviousSyncTime = 0;
int WW3D::Get_Texture_Reduction() { return 0; }
