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
// value is Lib/VC6Trig.h's double here, next to the x87's and the same on every
// platform (batch 53b); a product rounds once to float through double. A sum or
// difference may cancel the leading bits, so it takes the x87's 64 (VC6Trig.h's
// Sum; batch 53c: 1 - cos of a small angle, a heading less nearly the same one).
// Included through Lib/VC6CrtMath.h (wwmath.h's native shadow).

#pragma once

#include <math.h>

#include "Lib/VC6Trig.h"

namespace rts_vc6_expr
{
// A result as the x87 holds it at 24 bits: below 2^-126 a float has fewer (it is
// denormal there), the x87's register has not. A tilt that decays passes through
// such values for some 80 frames, and the logic CRC sees a matrix's bits (batch 49b).
// The sum of two such values is exact enough in double to round once more. From
// 2^127 on a float's exponent ends (a value rounding to 2^128 is its infinity),
// the register's does not: 24 bits at the value's own exponent (batch 51b; no
// site that uses this sees such values from the game's: products of a float and
// a sine or cosine, of a rate and its damping, and the matrix products whose
// sum takes this path only when one of them is below 2^-126).
inline double round24(double v)
{
	if (fabs(v) < 0x1p-126)
		return (double)(float)(v * 0x1p172) * 0x1p-172;
	if (fabs(v) < 0x1p127)
		return (double)(float)v;
	int e = 0;
	const double m = frexp(v, &e);	// (infinities and NaN as they are)
	return ldexp((double)(float)m, e);
}

// A product that is stored: rounded to 24 bits, then to the float, which is twice below 2^-126.
inline float product24(float a, float b)
{
	return (float)round24((double)a * b);
}

// Matrix3D::In_Place_Pre_Rotate_X / _Y as ToppleUpdate::update gets them: the
// cosine stored as a float, the sine (fsin's result) multiplied unrounded.
template <class Matrix> inline void preRotateXSinUnrounded(Matrix &m, float theta)
{
	const float c = (float)rts_vc6_trig::fcos((double)theta);
	const double s = rts_vc6_trig::fsin((double)theta);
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
	const float c = (float)rts_vc6_trig::fcos((double)theta);
	const double s = rts_vc6_trig::fsin((double)theta);
	for (int j = 0; j < 3; ++j)
	{
		const float t1 = m[0][j];
		const float t2 = m[2][j];
		m[0][j] = c * t1 + (float)(s * t2);
		m[2][j] = c * t2 - (float)(s * t1);
	}
}

// In_Place_Pre_Rotate_Z likewise (batch 54, StructureToppleUpdate::doToppleDoneStuff).
template <class Matrix> inline void preRotateZSinUnrounded(Matrix &m, float theta)
{
	const float c = (float)rts_vc6_trig::fcos((double)theta);
	const double s = rts_vc6_trig::fsin((double)theta);
	for (int j = 0; j < 3; ++j)
	{
		const float t1 = m[0][j];
		const float t2 = m[1][j];
		m[0][j] = c * t1 - (float)(s * t2);
		m[1][j] = (float)(s * t1) + c * t2;
	}
}

// Matrix3D's rotation about a unit axis (Matrix3D(axis, angle), Set(axis, s, c))
// as Locomotor.cpp's tryToRotateVector3D gets it: cos and sin unrounded, the
// products of (1 - c) taken as ((1 - c)*a)*b, and the shared terms stored.
template <class Matrix, class Vector> inline void axisRotationTryToRotate(Matrix &m, const Vector &axis, float angle)
{
	const rts_vc6_trig::Sum cosine = rts_vc6_trig::fcosSum((double)angle);
	const double c = rts_vc6_trig::rounded(cosine);
	const double s = rts_vc6_trig::fsin((double)angle);
	const float x = axis[0], y = axis[1], z = axis[2];
	const float xx = x * x, yy = y * y, zz = z * z;
	const float omc = (float)rts_vc6_trig::minus(1.0, cosine);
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
	const double s = rts_vc6_trig::fsin((double)theta);
	const double c = rts_vc6_trig::fcos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][1];
		const float t2 = m[i][2];
		m[i][1] = (float)round24(round24(c * t1) + round24(s * t2));
		m[i][2] = (float)round24(round24(c * t2) - round24(s * t1));
	}
}

template <class Matrix> inline void rotateYUnrounded(Matrix &m, float theta)
{
	const double s = rts_vc6_trig::fsin((double)theta);
	const double c = rts_vc6_trig::fcos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][0];
		const float t2 = m[i][2];
		m[i][0] = (float)round24(round24(c * t1) - round24(s * t2));
		m[i][2] = (float)round24(round24(c * t2) + round24(s * t1));
	}
}

template <class Matrix> inline void rotateZUnrounded(Matrix &m, float theta)
{
	const double s = rts_vc6_trig::fsin((double)theta);
	const double c = rts_vc6_trig::fcos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][0];
		const float t2 = m[i][1];
		m[i][0] = (float)round24(round24(c * t1) + round24(s * t2));
		m[i][1] = (float)round24(round24(c * t2) - round24(s * t1));
	}
}

// Matrix3D::Rotate_Y with fsin's result stored as a float and fcos's kept
// unrounded (ObjectCreationList's calcRandomForce inlined into
// ApplyRandomForceNugget::create).
template <class Matrix> inline void rotateYCosUnrounded(Matrix &m, float theta)
{
	const float s = (float)rts_vc6_trig::fsin((double)theta);
	const double c = rts_vc6_trig::fcos((double)theta);
	for (int i = 0; i < 3; ++i)
	{
		const float t1 = m[i][0];
		const float t2 = m[i][2];
		m[i][0] = (float)(c * t1) - s * t2;
		m[i][2] = (float)(c * t2) + s * t1;
	}
}
// Three-term sums (dot products, Matrix3D rows) as VC6 associates them at an
// inlined site (batch 47; the site's asm decides, x87sym.py in the batch's
// method): LAST names the term added last, ((a + b) + c) for the text's order
// (LAST 2), ((a + c) + b) for LAST 1, ((c + b) + a) for LAST 0. The other two
// terms' order does not matter (float addition is commutative).
template <int LAST> inline float sum3Last(float a, float b, float c)
{
	return LAST == 2 ? (a + b) + c : LAST == 1 ? (a + c) + b : (c + b) + a;
}

// The same sum of the products a*x, b*y, c*z, with the products below 2^-126 as the
// x87 holds them (round24; batch 49b): the sum of three floats is the same either way.
inline bool isTinyProduct(float p, float a, float x)
{
	return fabsf(p) < 0x1p-126f && a != 0.0f && x != 0.0f;
}

template <int LAST> inline float products3Last(float a, float x, float b, float y, float c, float z)
{
	const float p = a * x, q = b * y, r = c * z;
	if (!isTinyProduct(p, a, x) && !isTinyProduct(q, b, y) && !isTinyProduct(r, c, z))
		return sum3Last<LAST>(p, q, r);
	const double t[3] = { round24((double)a * x), round24((double)b * y), round24((double)c * z) };
	return (float)round24(round24(t[LAST == 2 ? 0 : 2] + t[LAST == 2 || LAST == 0 ? 1 : 0]) + t[LAST]);
}

// Matrix3D::Transform_Vector(A, in, out) inlined with row r's products summed
// with LASTr last, then A's W added (out may be in).
template <int LAST0, int LAST1, int LAST2, class Matrix, class Vector> inline void transformRows(const Matrix &A, const Vector &in, Vector *out)
{
	const float x = in.X, y = in.Y, z = in.Z;
	const float ox = sum3Last<LAST0>(A[0][0] * x, A[0][1] * y, A[0][2] * z) + A[0][3];
	const float oy = sum3Last<LAST1>(A[1][0] * x, A[1][1] * y, A[1][2] * z) + A[1][3];
	const float oz = sum3Last<LAST2>(A[2][0] * x, A[2][1] * y, A[2][2] * z) + A[2][3];
	out->X = ox;
	out->Y = oy;
	out->Z = oz;
}

// Coord3D::length and normalize (batch 49, RailroadGuideAIUpdate.cpp) as VC6
// inlines them: the squares summed z first, then the text's root and divisions.
template <class Coord> inline float lengthZYX(const Coord &c)
{
	return sqrtf((c.z * c.z + c.y * c.y) + c.x * c.x);
}

template <class Coord> inline void coordNormalizeZYX(Coord &c)
{
	const float len = lengthZYX(c);
	if (len != 0.0f)
	{
		c.x /= len;
		c.y /= len;
		c.z /= len;
	}
}

// Coord3D::length with the term LAST added last (batch 49b; lengthLast<1> is the
// (x*x + z*z) + y*y of a few sites).
template <int LAST, class Coord> inline float lengthLast(const Coord &c)
{
	return sqrtf(sum3Last<LAST>(c.x * c.x, c.y * c.y, c.z * c.z));
}

// stdAngleDiff(WWMath::Atan2(y, x), a) (batch 49b): VC6 subtracts a from
// fpatan's unrounded result.
template <float (*Normalize)(float)> inline float atan2DiffUnrounded(float y, float x, float a)
{
	return Normalize((float)rts_vc6_trig::fpatanPlus((double)y, (double)x, -(double)a));
}

// Matrix3D::In_Place_Pre_Rotate_Y / _Z with fsin's and fcos's results both
// unrounded (batch 49b, PhysicsBehavior::setAngles, a bounce's new angles).
template <class Matrix> inline void preRotateYUnrounded(Matrix &m, float theta)
{
	const double s = rts_vc6_trig::fsin((double)theta);
	const double c = rts_vc6_trig::fcos((double)theta);
	for (int j = 0; j < 3; ++j)
	{
		const float t1 = m[0][j];
		const float t2 = m[2][j];
		m[0][j] = (float)(c * t1) + (float)(s * t2);
		m[2][j] = (float)(c * t2) - (float)(s * t1);
	}
}

template <class Matrix> inline void preRotateZUnrounded(Matrix &m, float theta)
{
	const double s = rts_vc6_trig::fsin((double)theta);
	const double c = rts_vc6_trig::fcos((double)theta);
	for (int j = 0; j < 3; ++j)
	{
		const float t1 = m[0][j];
		const float t2 = m[1][j];
		m[0][j] = (float)(c * t1) - (float)(s * t2);
		m[1][j] = (float)(c * t2) + (float)(s * t1);
	}
}

// The rotation about a unit axis as NeutronMissileUpdate.cpp's calcTransform
// gets it (batch 49b): as axisRotationTryToRotate, but (y*x)*(1 - c).
template <class Matrix, class Vector> inline void axisRotationNeutron(Matrix &m, const Vector &axis, float angle)
{
	axisRotationTryToRotate(m, axis, angle);
	const float x = axis[0], y = axis[1], z = axis[2];
	const float t1 = (y * x) * (float)rts_vc6_trig::minus(1.0, rts_vc6_trig::fcosSum((double)angle));
	const float t2 = (float)(z * rts_vc6_trig::fsin((double)angle));
	m[0][1] = t1 - t2;
	m[1][0] = t2 + t1;
}

// The third corner's x of a building's footprint (TerrainLogic::flattenTerrain,
// batch 49b): the two games' VC6 builds add its three terms in another order.
inline float flattenCornerXGenerals(float x, float xc, float ys)
{
	return (ys + xc) + x;
}

inline float flattenCornerX(float x, float xc, float ys)
{
#if RTS_GENERALS
	return flattenCornerXGenerals(x, xc, ys);
#else
	return (ys + x) + xc;
#endif
}

// stdAngleDiff(a, m.Get_Z_Rotation()): VC6's Get_Z_Rotation returns fpatan's
// result unrounded, and the caller subtracts it before any store rounds it.
template <float (*Normalize)(float), class Matrix> inline float zRotationDiffUnrounded(float a, const Matrix &m)
{
	return Normalize((float)(0.0 - rts_vc6_trig::fpatanPlus((double)m[1][0], (double)m[0][0], -(double)a)));
}

// Sin and Cos where the expression that calls them uses their result (batch
// 49): fsin's and fcos's results stay in the register, so VC6 rounds only the
// product or sum they go into. Elsewhere (a variable of type Real) the result
// may be stored or not; those are not these.
struct UnroundedTrig { rts_vc6_trig::Sum value; };
inline UnroundedTrig sinUnrounded(float x) { return { rts_vc6_trig::fsinSum((double)x) }; }
inline UnroundedTrig cosUnrounded(float x) { return { rts_vc6_trig::fcosSum((double)x) }; }
inline float operator*(float a, UnroundedTrig t) { return (float)(a * rts_vc6_trig::rounded(t.value)); }
inline float operator*(UnroundedTrig t, float a) { return (float)(rts_vc6_trig::rounded(t.value) * a); }
inline float operator+(float a, UnroundedTrig t) { return (float)rts_vc6_trig::plus(t.value, (double)a); }

// A float constant divisor as VC6 compiles x / C: a multiplication by C's
// reciprocal rounded to float (batch 47; the macro PathfindConstants.h keeps
// for this under RETAIL_COMPATIBLE_CRC, which GCC still divides by). Other
// uses convert to the float itself. Only a float dividend is defined: an
// integer one does not compile (ambiguous), nor does a double one or x /= C
// (deleted: they would divide by the float, or round where VC6 does not), so
// such a use must be looked at.
struct VC6ConstDivisor
{
	float value;
	float reciprocal;
	constexpr operator float() const { return value; }
};
inline float operator/(float x, VC6ConstDivisor d) { return x * d.reciprocal; }
double operator/(double x, VC6ConstDivisor d) = delete;
float &operator/=(float &x, VC6ConstDivisor d) = delete;
// BaseAlgorithm.h's sqr(T) would deduce the divisor type: the float's square.
inline float sqr(VC6ConstDivisor d) { return d.value * d.value; }
} // namespace rts_vc6_expr
