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

// The sphere prototype loader for native debug builds of the renderer, where
// WW3D2's sphereobj.cpp is left out (D3D8Shim.cmake): its assertion at line
// 1673, WWASSERT(((int)out) == ((int)(tri_poly + face_ct))), casts pointers
// to int, an error on 64-bit targets that only RTS_DEBUG builds compile
// (Windows text, not edited here). WW3DAssetManager registers _SphereLoader;
// this one refuses sphere prototypes (W3D_CHUNK_SPHERE), so a model's sphere
// effects are not available in native debug builds; the asset manager skips
// a chunk whose loader gives no prototype. Release builds compile
// sphereobj.cpp itself and this unit to nothing
// (RTS_WW3D2_NATIVE_NO_SPHEREOBJ is defined for it only in debug builds).

#ifdef RTS_WW3D2_NATIVE_NO_SPHEREOBJ

#include "sphereobj.h"
#include "WWDebug/wwdebug.h"

SphereLoaderClass _SphereLoader;

PrototypeClass *SphereLoaderClass::Load_W3D(ChunkLoadClass &)
{
	WWDEBUG_SAY(("SphereLoaderClass: sphere prototypes are not loaded in native debug builds (sphereobj.cpp left out)"));
	return nullptr;
}

#endif
