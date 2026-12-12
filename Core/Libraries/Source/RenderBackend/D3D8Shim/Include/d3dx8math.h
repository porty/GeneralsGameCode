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

// The D3DX 8 math the renderer and the W3D device use, for native builds:
// D3DXVECTOR3/4 and D3DXMATRIX (a D3DMATRIX, as in the SDK, so a D3DXMATRIX
// passes where a D3DMATRIX is taken) with the SDK's C++ operators, and the
// functions called: D3DXMatrixIdentity, Multiply, Inverse, Transpose,
// Scaling, Translation, RotationZ, D3DXVec3Transform, D3DXVec4Transform,
// D3DXVec4Dot. Row vectors (v * M), as D3DX.
//
// D3DXVec4Transform and D3DXVec4Dot evaluate in the order of the port's
// Utility/d3dx8math_compat.h (the engine uses them: BezierSegment, so
// CRCs; D3DX's 3DNow / SSE order and VC6's inline dot), so code moving between the
// two gets the same bits. The other functions are written for clarity;
// D3DX's own results can differ in the last bits (its SSE paths), which
// nothing pinned depends on.

#pragma once

#include "d3d8types.h"

#include <cmath>

#ifndef D3DX_PI
#define D3DX_PI ((FLOAT)3.141592654f)
#define D3DX_1BYPI ((FLOAT)0.318309886f)
#define D3DXToRadian(degree) ((degree) * (D3DX_PI / 180.0f))
#define D3DXToDegree(radian) ((radian) * (180.0f / D3DX_PI))
#endif

// The classes and functions live in an inline namespace: unqualified names
// work as the SDK's, but their linker names differ from those of
// Utility/d3dx8math_compat.h's D3DXMATRIX / D3DXVECTOR4 / D3DXVec4Transform /
// D3DXVec4Dot (the engine's native stand-ins, a different class of the same
// name), so the two can never merge at link time (an ODR violation no linker
// reports); a unit including both cannot name D3DXMATRIX (ambiguous: a
// compile error). native_d3d8_shim_clash checks both.
inline namespace d3d8shim_math
{

struct D3DXVECTOR2
{
	D3DXVECTOR2() {}
	D3DXVECTOR2(FLOAT fx, FLOAT fy) : x(fx), y(fy) {}
	operator FLOAT *() { return &x; }
	operator CONST FLOAT *() const { return &x; }
	FLOAT x, y;
};

struct D3DXVECTOR3 : public D3DVECTOR
{
	D3DXVECTOR3() {}
	D3DXVECTOR3(CONST FLOAT *f) { x = f[0]; y = f[1]; z = f[2]; }
	D3DXVECTOR3(CONST D3DVECTOR &v) { x = v.x; y = v.y; z = v.z; }
	D3DXVECTOR3(FLOAT fx, FLOAT fy, FLOAT fz) { x = fx; y = fy; z = fz; }
	operator FLOAT *() { return &x; }
	operator CONST FLOAT *() const { return &x; }
	D3DXVECTOR3 &operator+=(CONST D3DXVECTOR3 &v) { x += v.x; y += v.y; z += v.z; return *this; }
	D3DXVECTOR3 &operator-=(CONST D3DXVECTOR3 &v) { x -= v.x; y -= v.y; z -= v.z; return *this; }
	D3DXVECTOR3 &operator*=(FLOAT f) { x *= f; y *= f; z *= f; return *this; }
	D3DXVECTOR3 &operator/=(FLOAT f) { const FLOAT inv = 1.0f / f; x *= inv; y *= inv; z *= inv; return *this; }
	D3DXVECTOR3 operator+() const { return *this; }
	D3DXVECTOR3 operator-() const { return D3DXVECTOR3(-x, -y, -z); }
	D3DXVECTOR3 operator+(CONST D3DXVECTOR3 &v) const { return D3DXVECTOR3(x + v.x, y + v.y, z + v.z); }
	D3DXVECTOR3 operator-(CONST D3DXVECTOR3 &v) const { return D3DXVECTOR3(x - v.x, y - v.y, z - v.z); }
	D3DXVECTOR3 operator*(FLOAT f) const { return D3DXVECTOR3(x * f, y * f, z * f); }
	D3DXVECTOR3 operator/(FLOAT f) const { const FLOAT inv = 1.0f / f; return D3DXVECTOR3(x * inv, y * inv, z * inv); }
	BOOL operator==(CONST D3DXVECTOR3 &v) const { return x == v.x && y == v.y && z == v.z; }
	BOOL operator!=(CONST D3DXVECTOR3 &v) const { return x != v.x || y != v.y || z != v.z; }
};

struct D3DXVECTOR4
{
	D3DXVECTOR4() {}
	D3DXVECTOR4(CONST FLOAT *f) : x(f[0]), y(f[1]), z(f[2]), w(f[3]) {}
	D3DXVECTOR4(FLOAT fx, FLOAT fy, FLOAT fz, FLOAT fw) : x(fx), y(fy), z(fz), w(fw) {}
	operator FLOAT *() { return &x; }
	operator CONST FLOAT *() const { return &x; }
	D3DXVECTOR4 &operator+=(CONST D3DXVECTOR4 &v) { x += v.x; y += v.y; z += v.z; w += v.w; return *this; }
	D3DXVECTOR4 &operator-=(CONST D3DXVECTOR4 &v) { x -= v.x; y -= v.y; z -= v.z; w -= v.w; return *this; }
	D3DXVECTOR4 &operator*=(FLOAT f) { x *= f; y *= f; z *= f; w *= f; return *this; }
	D3DXVECTOR4 operator-() const { return D3DXVECTOR4(-x, -y, -z, -w); }
	D3DXVECTOR4 operator+(CONST D3DXVECTOR4 &v) const { return D3DXVECTOR4(x + v.x, y + v.y, z + v.z, w + v.w); }
	D3DXVECTOR4 operator-(CONST D3DXVECTOR4 &v) const { return D3DXVECTOR4(x - v.x, y - v.y, z - v.z, w - v.w); }
	D3DXVECTOR4 operator*(FLOAT f) const { return D3DXVECTOR4(x * f, y * f, z * f, w * f); }
	BOOL operator==(CONST D3DXVECTOR4 &v) const { return x == v.x && y == v.y && z == v.z && w == v.w; }
	BOOL operator!=(CONST D3DXVECTOR4 &v) const { return !(*this == v); }
	FLOAT x, y, z, w;
};

struct D3DXMATRIX : public D3DMATRIX
{
	D3DXMATRIX() {}
	D3DXMATRIX(CONST FLOAT *f) { std::memcpy(&_11, f, sizeof(D3DMATRIX)); }
	D3DXMATRIX(CONST D3DMATRIX &mat) { std::memcpy(&_11, &mat, sizeof(D3DMATRIX)); }
	D3DXMATRIX(FLOAT f11, FLOAT f12, FLOAT f13, FLOAT f14,
		FLOAT f21, FLOAT f22, FLOAT f23, FLOAT f24,
		FLOAT f31, FLOAT f32, FLOAT f33, FLOAT f34,
		FLOAT f41, FLOAT f42, FLOAT f43, FLOAT f44)
	{
		_11 = f11; _12 = f12; _13 = f13; _14 = f14;
		_21 = f21; _22 = f22; _23 = f23; _24 = f24;
		_31 = f31; _32 = f32; _33 = f33; _34 = f34;
		_41 = f41; _42 = f42; _43 = f43; _44 = f44;
	}
	FLOAT &operator()(UINT row, UINT col) { return m[row][col]; }
	FLOAT operator()(UINT row, UINT col) const { return m[row][col]; }
	operator FLOAT *() { return &_11; }
	operator CONST FLOAT *() const { return &_11; }
	inline D3DXMATRIX &operator*=(CONST D3DXMATRIX &mat);
	D3DXMATRIX &operator+=(CONST D3DXMATRIX &mat) { for (int i = 0; i < 16; ++i) (&_11)[i] += (&mat._11)[i]; return *this; }
	D3DXMATRIX &operator-=(CONST D3DXMATRIX &mat) { for (int i = 0; i < 16; ++i) (&_11)[i] -= (&mat._11)[i]; return *this; }
	D3DXMATRIX &operator*=(FLOAT f) { for (int i = 0; i < 16; ++i) (&_11)[i] *= f; return *this; }
	D3DXMATRIX &operator/=(FLOAT f) { const FLOAT inv = 1.0f / f; return *this *= inv; }
	D3DXMATRIX operator+() const { return *this; }
	D3DXMATRIX operator-() const { D3DXMATRIX r(*this); return r *= -1.0f; }
	inline D3DXMATRIX operator*(CONST D3DXMATRIX &mat) const;
	D3DXMATRIX operator+(CONST D3DXMATRIX &mat) const { D3DXMATRIX r(*this); return r += mat; }
	D3DXMATRIX operator-(CONST D3DXMATRIX &mat) const { D3DXMATRIX r(*this); return r -= mat; }
	D3DXMATRIX operator*(FLOAT f) const { D3DXMATRIX r(*this); return r *= f; }
	D3DXMATRIX operator/(FLOAT f) const { D3DXMATRIX r(*this); return r /= f; }
	BOOL operator==(CONST D3DXMATRIX &mat) const { return std::memcmp(this, &mat, sizeof(D3DXMATRIX)) == 0; }
	BOOL operator!=(CONST D3DXMATRIX &mat) const { return !(*this == mat); }
};

inline D3DXMATRIX *D3DXMatrixIdentity(D3DXMATRIX *out)
{
	*out = D3DXMATRIX(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
	return out;
}

inline BOOL D3DXMatrixIsIdentity(CONST D3DXMATRIX *m)
{
	D3DXMATRIX i;
	D3DXMatrixIdentity(&i);
	return *m == i;
}

/// out = a * b (out may alias either).
inline D3DXMATRIX *D3DXMatrixMultiply(D3DXMATRIX *out, CONST D3DXMATRIX *a, CONST D3DXMATRIX *b)
{
	D3DXMATRIX r;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			r.m[i][j] = ((a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j]) + a->m[i][2] * b->m[2][j]) + a->m[i][3] * b->m[3][j];
	*out = r;
	return out;
}

inline D3DXMATRIX &D3DXMATRIX::operator*=(CONST D3DXMATRIX &mat)
{
	D3DXMatrixMultiply(this, this, &mat);
	return *this;
}

inline D3DXMATRIX D3DXMATRIX::operator*(CONST D3DXMATRIX &mat) const
{
	D3DXMATRIX r;
	D3DXMatrixMultiply(&r, this, &mat);
	return r;
}

inline D3DXMATRIX operator*(FLOAT f, CONST D3DXMATRIX &mat) { return mat * f; }

inline D3DXMATRIX *D3DXMatrixTranspose(D3DXMATRIX *out, CONST D3DXMATRIX *m)
{
	D3DXMATRIX r;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			r.m[i][j] = m->m[j][i];
	*out = r;
	return out;
}

inline FLOAT D3DXMatrixfDeterminant(CONST D3DXMATRIX *m)
{
	const float *a = &m->_11;
	const double s0 = double(a[0]) * a[5] - double(a[1]) * a[4], s1 = double(a[0]) * a[6] - double(a[2]) * a[4];
	const double s2 = double(a[0]) * a[7] - double(a[3]) * a[4], s3 = double(a[1]) * a[6] - double(a[2]) * a[5];
	const double s4 = double(a[1]) * a[7] - double(a[3]) * a[5], s5 = double(a[2]) * a[7] - double(a[3]) * a[6];
	const double c5 = double(a[10]) * a[15] - double(a[11]) * a[14], c4 = double(a[9]) * a[15] - double(a[11]) * a[13];
	const double c3 = double(a[9]) * a[14] - double(a[10]) * a[13], c2 = double(a[8]) * a[15] - double(a[11]) * a[12];
	const double c1 = double(a[8]) * a[14] - double(a[10]) * a[12], c0 = double(a[8]) * a[13] - double(a[9]) * a[12];
	return FLOAT(s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0);
}

/// The inverse of M (out may alias M), the determinant in *DETERMINANT when
/// it is not null; null (OUT untouched) when M is singular, as D3DX.
inline D3DXMATRIX *D3DXMatrixInverse(D3DXMATRIX *out, FLOAT *determinant, CONST D3DXMATRIX *m)
{
	const float *a = &m->_11;
	const double s0 = double(a[0]) * a[5] - double(a[1]) * a[4], s1 = double(a[0]) * a[6] - double(a[2]) * a[4];
	const double s2 = double(a[0]) * a[7] - double(a[3]) * a[4], s3 = double(a[1]) * a[6] - double(a[2]) * a[5];
	const double s4 = double(a[1]) * a[7] - double(a[3]) * a[5], s5 = double(a[2]) * a[7] - double(a[3]) * a[6];
	const double c5 = double(a[10]) * a[15] - double(a[11]) * a[14], c4 = double(a[9]) * a[15] - double(a[11]) * a[13];
	const double c3 = double(a[9]) * a[14] - double(a[10]) * a[13], c2 = double(a[8]) * a[15] - double(a[11]) * a[12];
	const double c1 = double(a[8]) * a[14] - double(a[10]) * a[12], c0 = double(a[8]) * a[13] - double(a[9]) * a[12];
	const double det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
	if (determinant)
		*determinant = FLOAT(det);
	if (det == 0.0 || !std::isfinite(det))
		return nullptr;
	const double inv = 1.0 / det;
	D3DXMATRIX r;
	float *b = &r._11;
	b[0] = FLOAT((a[5] * c5 - a[6] * c4 + a[7] * c3) * inv);
	b[1] = FLOAT((-a[1] * c5 + a[2] * c4 - a[3] * c3) * inv);
	b[2] = FLOAT((a[13] * s5 - a[14] * s4 + a[15] * s3) * inv);
	b[3] = FLOAT((-a[9] * s5 + a[10] * s4 - a[11] * s3) * inv);
	b[4] = FLOAT((-a[4] * c5 + a[6] * c2 - a[7] * c1) * inv);
	b[5] = FLOAT((a[0] * c5 - a[2] * c2 + a[3] * c1) * inv);
	b[6] = FLOAT((-a[12] * s5 + a[14] * s2 - a[15] * s1) * inv);
	b[7] = FLOAT((a[8] * s5 - a[10] * s2 + a[11] * s1) * inv);
	b[8] = FLOAT((a[4] * c4 - a[5] * c2 + a[7] * c0) * inv);
	b[9] = FLOAT((-a[0] * c4 + a[1] * c2 - a[3] * c0) * inv);
	b[10] = FLOAT((a[12] * s4 - a[13] * s2 + a[15] * s0) * inv);
	b[11] = FLOAT((-a[8] * s4 + a[9] * s2 - a[11] * s0) * inv);
	b[12] = FLOAT((-a[4] * c3 + a[5] * c1 - a[6] * c0) * inv);
	b[13] = FLOAT((a[0] * c3 - a[1] * c1 + a[2] * c0) * inv);
	b[14] = FLOAT((-a[12] * s3 + a[13] * s1 - a[14] * s0) * inv);
	b[15] = FLOAT((a[8] * s3 - a[9] * s1 + a[10] * s0) * inv);
	*out = r;
	return out;
}

inline D3DXMATRIX *D3DXMatrixScaling(D3DXMATRIX *out, FLOAT sx, FLOAT sy, FLOAT sz)
{
	*out = D3DXMATRIX(sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, sz, 0, 0, 0, 0, 1);
	return out;
}

inline D3DXMATRIX *D3DXMatrixTranslation(D3DXMATRIX *out, FLOAT x, FLOAT y, FLOAT z)
{
	*out = D3DXMATRIX(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1);
	return out;
}

/// A rotation by ANGLE radians about z (row vectors: x' = x cos - y sin).
inline D3DXMATRIX *D3DXMatrixRotationZ(D3DXMATRIX *out, FLOAT angle)
{
	const FLOAT c = std::cos(angle), s = std::sin(angle);
	*out = D3DXMATRIX(c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
	return out;
}

/// out = (v, 1) * m.
inline D3DXVECTOR4 *D3DXVec3Transform(D3DXVECTOR4 *out, CONST D3DXVECTOR3 *v, CONST D3DXMATRIX *m)
{
	const FLOAT x = v->x, y = v->y, z = v->z;
	D3DXVECTOR4 r;
	r.x = ((x * m->m[0][0] + y * m->m[1][0]) + z * m->m[2][0]) + m->m[3][0];
	r.y = ((x * m->m[0][1] + y * m->m[1][1]) + z * m->m[2][1]) + m->m[3][1];
	r.z = ((x * m->m[0][2] + y * m->m[1][2]) + z * m->m[2][2]) + m->m[3][2];
	r.w = ((x * m->m[0][3] + y * m->m[1][3]) + z * m->m[2][3]) + m->m[3][3];
	*out = r;
	return out;
}

/// out = v * m (row vector times matrix), in Utility/d3dx8math_compat.h's order.
inline D3DXVECTOR4 *D3DXVec4Transform(D3DXVECTOR4 *out, CONST D3DXVECTOR4 *v, CONST D3DXMATRIX *m)
{
	const FLOAT x = v->x, y = v->y, z = v->z, w = v->w;
	out->x = (x * m->m[0][0] + y * m->m[1][0]) + (z * m->m[2][0] + w * m->m[3][0]);
	out->y = (x * m->m[0][1] + y * m->m[1][1]) + (z * m->m[2][1] + w * m->m[3][1]);
	out->z = (x * m->m[0][2] + y * m->m[1][2]) + (z * m->m[2][2] + w * m->m[3][2]);
	out->w = (x * m->m[0][3] + y * m->m[1][3]) + (z * m->m[2][3] + w * m->m[3][3]);
	return out;
}

inline FLOAT D3DXVec4Dot(CONST D3DXVECTOR4 *a, CONST D3DXVECTOR4 *b)
{
	return ((a->w * b->w + a->z * b->z) + a->y * b->y) + a->x * b->x;
}

inline FLOAT D3DXVec3Dot(CONST D3DXVECTOR3 *a, CONST D3DXVECTOR3 *b)
{
	return (a->x * b->x + a->y * b->y) + a->z * b->z;
}

} // inline namespace d3d8shim_math

// The SDK's d3dx8math.h includes d3dx8.h: a unit that includes d3dx8math.h
// alone has the rest of D3DX (W3DWater.cpp's D3DXAssembleShader and
// ID3DXBuffer). Here after the math, which d3dx8.h's other parts use.
#include "d3dx8.h"
