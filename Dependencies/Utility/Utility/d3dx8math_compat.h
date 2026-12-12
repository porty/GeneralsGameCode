/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// The subset of <d3dx8math.h> engine (non-rendering) code uses, for platforms
// without DirectX 8: D3DXVECTOR4, D3DXMATRIX and the 4D transform and dot
// product. Windows code keeps including <d3dx8math.h>.
//
// The retail-compatible engine (BezierSegment, BezFwdIterator: projectile
// flight paths, so CRCs) calls these where the Windows build calls D3DX 8,
// so they evaluate as the Windows build does. d3dx8.lib picks D3DXVec4Transform's
// code at its first call (D3DXCpuOptimizations): 3DNow when the CPU has it, else
// SSE2, else SSE, else the x87. The first three all compute
// (x*row0 + y*row1) + (z*row2 + w*row3), each operation rounded to float: the
// order here, and every modern CPU's (batch 47b read all four). The x87 one
// sums in sequence, ((x*row0 + y*row1) + z*row2) + w*row3: a Windows PC without
// any of them, or with the registry value DisableD3DXPSGP set to 1, computes other
// bits (and so mismatches the others there).
// D3DXVec4Dot is inline in the SDK; VC6 evaluates it as
// ((w*w' + z*z') + y*y') + x*x' (BezierSegment::evaluateBezSegmentAtT,
// its only engine caller).
#pragma once

#if !defined(_WIN32)

struct D3DXVECTOR4
{
	D3DXVECTOR4() {}
	D3DXVECTOR4(float fx, float fy, float fz, float fw) : x(fx), y(fy), z(fz), w(fw) {}
	float x, y, z, w;
};

struct D3DXMATRIX
{
	D3DXMATRIX() {}
	D3DXMATRIX(float f11, float f12, float f13, float f14,
		float f21, float f22, float f23, float f24,
		float f31, float f32, float f33, float f34,
		float f41, float f42, float f43, float f44)
	{
		m[0][0] = f11; m[0][1] = f12; m[0][2] = f13; m[0][3] = f14;
		m[1][0] = f21; m[1][1] = f22; m[1][2] = f23; m[1][3] = f24;
		m[2][0] = f31; m[2][1] = f32; m[2][2] = f33; m[2][3] = f34;
		m[3][0] = f41; m[3][1] = f42; m[3][2] = f43; m[3][3] = f44;
	}
	float m[4][4];
};

// out = v * m (row vector times matrix, as D3DX), in D3DX's SSE order.
inline D3DXVECTOR4 *D3DXVec4Transform(D3DXVECTOR4 *out, const D3DXVECTOR4 *v, const D3DXMATRIX *m)
{
	const float x = v->x, y = v->y, z = v->z, w = v->w;
	out->x = (x * m->m[0][0] + y * m->m[1][0]) + (z * m->m[2][0] + w * m->m[3][0]);
	out->y = (x * m->m[0][1] + y * m->m[1][1]) + (z * m->m[2][1] + w * m->m[3][1]);
	out->z = (x * m->m[0][2] + y * m->m[1][2]) + (z * m->m[2][2] + w * m->m[3][2]);
	out->w = (x * m->m[0][3] + y * m->m[1][3]) + (z * m->m[2][3] + w * m->m[3][3]);
	return out;
}

inline float D3DXVec4Dot(const D3DXVECTOR4 *a, const D3DXVECTOR4 *b)
{
	return ((a->w * b->w + a->z * b->z) + a->y * b->y) + a->x * b->x;
}

#endif // !_WIN32
