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

// WWMath's conversions between its matrices and D3DMATRIX, declared for
// native builds of the renderer. WWMath/matrix4.h and matrix3d.h declare them
// only under #ifdef _WIN32 (and matrix4.cpp / matrix3d.cpp define them only
// there), while the renderer's headers (dx8wrapper.h) call them in inline
// functions. Declaring them here, from the shim's d3d8types.h, makes those
// units compile natively without touching the shared headers (whose Windows
// text must stay the same); the declarations are matrix4.h's and matrix3d.h's
// exactly, so a later definition natively (the plan: matrix4.cpp's and
// matrix3d.cpp's bodies in a native unit of the renderer, or their guards
// widened, checked by the Windows -E -P comparison) matches them.
// docs/renderer-backend-design.md, "The D3D8 compatibility shim".

#pragma once

struct _D3DMATRIX;
inline namespace d3d8shim_math
{
struct D3DXMATRIX;	// d3dx8math.h's (its inline namespace)
}
class Matrix4x4;
class Matrix3D;

extern void To_D3DMATRIX(_D3DMATRIX &dxm, const Matrix4x4 &m);
extern _D3DMATRIX To_D3DMATRIX(const Matrix4x4 &m);
extern D3DXMATRIX To_D3DXMATRIX(const Matrix4x4 &m);
extern void To_Matrix4x4(Matrix4x4 &m, const _D3DMATRIX &dxm);
extern Matrix4x4 To_Matrix4x4(const _D3DMATRIX &dxm);
extern void To_D3DMATRIX(_D3DMATRIX &dxm, const Matrix3D &m);
extern _D3DMATRIX To_D3DMATRIX(const Matrix3D &m);
extern D3DXMATRIX To_D3DXMATRIX(const Matrix3D &m);
