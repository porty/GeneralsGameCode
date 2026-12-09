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

// Native builds: logic expressions as the VC6 build computes them where its
// x87 code differs from the text's float semantics in a way the logic CRC sees
// (batch 44). VC6 rounds arithmetic to 24 bits (precision control) but keeps
// the result of fsin, fcos and fpatan unrounded (64-bit significand) when it
// feeds it straight into arithmetic instead of storing it; which call sites do
// that depends on its register allocation, so native shadow patches use these
// helpers site by site (the VC6 objects' disassembly decides). The unrounded
// value is the double function here (its rounding to float matches fsin /
// fcos; a product rounds once to float through double).
// Included through Lib/VC6CrtMath.h (wwmath.h's native shadow).

#pragma once

#include <math.h>

namespace rts_vc6_expr
{
// Matrix3D::In_Place_Pre_Rotate_X / _Y as ToppleUpdate::update gets them: the
// cosine stored as a float, the sine (fsin's result) multiplied unrounded.
template <class Matrix> inline void preRotateXSinUnrounded(Matrix &m, float theta)
{
	const float c = (float)cos((double)theta);
	const double s = sin((double)theta);
	for (int j = 0; j < 3; ++j)
	{
		const float t1 = m[1][j];
		const float t2 = m[2][j];
		m[1][j] = c * t1 - (float)(s * t2);
		m[2][j] = (float)(s * t1) + c * t2;
	}
}

template <class Matrix> inline void preRotateYSinUnrounded(Matrix &m, float theta)
{
	const float c = (float)cos((double)theta);
	const double s = sin((double)theta);
	for (int j = 0; j < 3; ++j)
	{
		const float t1 = m[0][j];
		const float t2 = m[2][j];
		m[0][j] = c * t1 + (float)(s * t2);
		m[2][j] = c * t2 - (float)(s * t1);
	}
}

// Matrix3D's rotation about a unit axis (Matrix3D(axis, angle), Set(axis, s, c))
// as Locomotor.cpp's tryToRotateVector3D gets it: cos and sin unrounded, the
// products of (1 - c) taken as ((1 - c)*a)*b, and the shared terms stored.
template <class Matrix, class Vector> inline void axisRotationTryToRotate(Matrix &m, const Vector &axis, float angle)
{
	const double c = cos((double)angle);
	const double s = sin((double)angle);
	const float x = axis[0], y = axis[1], z = axis[2];
	const float xx = x * x, yy = y * y, zz = z * z;
	const float omc = (float)(1.0 - c);
	const float t1 = (omc * y) * x;
	const float t2 = (float)(z * s);
	const float omcz = omc * z;
	const float t3 = omcz * x;
	const float t4 = (float)(y * s);
	const float t5 = omcz * y;
	const float sx = (float)(s * x);
	m[0][0] = xx + (float)((1.0f - xx) * c); m[0][1] = t1 - t2; m[0][2] = t4 + t3; m[0][3] = 0.0f;
	m[1][0] = t2 + t1; m[1][1] = yy + (float)((1.0f - yy) * c); m[1][2] = t5 - sx; m[1][3] = 0.0f;
	m[2][0] = t3 - t4; m[2][1] = sx + t5; m[2][2] = zz + (float)((1.0f - zz) * c); m[2][3] = 0.0f;
}

// Vector3::Length2, Normalize and Dot_Product as VC6 inlines them at some call
// sites: the three terms summed last to first, (z*z + y*y) + x*x, where the
// text and the out-of-line copy sum x first. INV_SQRT is the caller's
// WWMath::Inv_Sqrt_Legacy (wwmath.h is not declared yet where this is included).
template <class Vector> inline float dotZYX(const Vector &a, const Vector &b)
{
	return (a.Z * b.Z + a.Y * b.Y) + a.X * b.X;
}

template <class Vector, class InvSqrt> inline void normalizeZYX(Vector &v, InvSqrt invSqrt)
{
	const float len2 = dotZYX(v, v);
	if (len2 != 0.0f)
	{
		const float oolen = invSqrt(len2);
		v.X *= oolen;
		v.Y *= oolen;
		v.Z *= oolen;
	}
}

template <class Vector, class InvSqrt> inline void normalizedCrossZYX(const Vector &a, const Vector &b, Vector *result, InvSqrt invSqrt)
{
	result->X = (a.Y * b.Z - a.Z * b.Y);
	result->Y = (a.Z * b.X - a.X * b.Z);
	result->Z = (a.X * b.Y - a.Y * b.X);
	normalizeZYX(*result, invSqrt);
}

// Matrix3D::Rotate_X / _Y / _Z with fsin's and fcos's results both unrounded
// (PhysicsBehavior::update's tumbling): each product rounded once, then the
// sum or difference.
template <class Matrix> inline void rotateXUnrounded(Matrix &m, float theta)
{
	const double s = sin((double)theta);
	const double c = cos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][1];
		const float t2 = m[i][2];
		m[i][1] = (float)(c * t1) + (float)(s * t2);
		m[i][2] = (float)(c * t2) - (float)(s * t1);
	}
}

template <class Matrix> inline void rotateYUnrounded(Matrix &m, float theta)
{
	const double s = sin((double)theta);
	const double c = cos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][0];
		const float t2 = m[i][2];
		m[i][0] = (float)(c * t1) - (float)(s * t2);
		m[i][2] = (float)(c * t2) + (float)(s * t1);
	}
}

template <class Matrix> inline void rotateZUnrounded(Matrix &m, float theta)
{
	const double s = sin((double)theta);
	const double c = cos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][0];
		const float t2 = m[i][1];
		m[i][0] = (float)(c * t1) + (float)(s * t2);
		m[i][1] = (float)(c * t2) - (float)(s * t1);
	}
}

// Matrix3D::Rotate_Y with fsin's result stored as a float and fcos's kept
// unrounded (ObjectCreationList's calcRandomForce inlined into
// ApplyRandomForceNugget::create).
template <class Matrix> inline void rotateYCosUnrounded(Matrix &m, float theta)
{
	const float s = (float)sin((double)theta);
	const double c = cos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][0];
		const float t2 = m[i][2];
		m[i][0] = (float)(c * t1) - s * t2;
		m[i][2] = (float)(c * t2) + s * t1;
	}
}
} // namespace rts_vc6_expr
