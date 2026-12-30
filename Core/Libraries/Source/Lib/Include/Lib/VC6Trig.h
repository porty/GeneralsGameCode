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

// Native builds (RTS_VC6_EMULATION): fsin, fcos, fptan and fpatan as the VC6
// build gets them from the x87 (it has these four inline), computed with plain
// double arithmetic, the same bits on every platform, compiler and C library
// (batch 53b). The simulation takes them from here and nowhere else: the C
// library's sin, cos and atan2 are not the same everywhere (glibc 2.44 and
// macOS 15's libm give other last bits of the double for 2% of the sines and
// cosines and 0.1 to 0.6% of the atan2s, glibc's also depend on the CPU, and
// Apple Clang makes a third function of a sine and a cosine), and one such bit
// at a site that uses the double unrounded (VC6Expr.h) changes the game
// (docs/handoff.md, batch 53b). native_no_host_trig checks the objects,
// native_vc6_trig pins the results.
//
// The x87 reduces an argument beyond pi/4 with pi cut to 66 bits, not with pi:
// near a multiple of pi/2 its result differs from the true sine well above the
// last place (sin of the float nearest pi: by 306 units of a double's last
// place, others below 2^20 by up to 5e7), which every C library "gets right" and the VC6 build does not. Here the
// reduction is the x87's, exactly. The result is the double next to the x87's
// 64-bit one (within 0.87 units of a double's last place on every float of
// 2^-27 <= |x| < 2^20 and on 2^28 pairs; the same float after rounding on every
// one, where glibc, Apple's libm and GameMath miss 5): a value whose double lies
// exactly halfway between two floats is given one unit nearer the exact value,
// so that rounding it again to a float goes the way the x87's single rounding
// goes (sin(9830.3984375f), StealthUpdate.cpp).
//
// The arguments are floats widened to double at every site of the simulation;
// for other doubles fpatan's quotient loses its extra bits (within 1 unit).
// Beyond 2^63 the x87 leaves the argument as it is (and VC6 does not look).
//
// Polynomials and their arrangement: fdlibm's k_sin.c, k_cos.c and s_atan.c.
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
// Developed at SunPro, a Sun Microsystems, Inc. business.
// Permission to use, copy, modify, and distribute this software is freely
// granted, provided that this notice is preserved.
//
// Needs -ffp-contract=off (cmake/compilers.cmake), no -ffast-math, and the
// round-to-nearest mode the simulation runs in.
// Included through Lib/VC6CrtMath.h (wwmath.h's native shadow).

#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace rts_vc6_trig
{
// An unevaluated sum: v + tail, v the double nearest it.
struct Sum
{
	double v;
	double tail;
};

// a + b exactly (TwoSum).
inline Sum twoSum(double a, double b)
{
	const double v = a + b;
	const double bb = v - a;
	return { v, (a - (v - bb)) + (b - bb) };
}

// The double for the exact v + tail: v, but not halfway between two floats when the exact value is not.
inline double rounded(Sum s)
{
	uint64_t u;
	memcpy(&u, &s.v, sizeof(u));
	if ((u & 0x1fffffffULL) != 0x10000000ULL || s.tail == 0)
		return s.v;
	u += ((s.tail > 0) == (s.v > 0)) ? 1 : (uint64_t)-1;
	double v;
	memcpy(&v, &u, sizeof(v));
	return v;
}

// x (2^20 <= |x| < 2^63) less the nearest multiple of the x87's pi/2, exactly; the multiple modulo 4.
inline int reduceLarge(double x, Sum *y)
{
	__extension__ typedef unsigned __int128 Wide;
	const Wide halfPi = ((Wide)0x3 << 64) | 0x243F6A8885A308D3ULL; // in units of 2^-65: pi's first 66 bits, halved
	int e;
	const double m = frexp(fabs(x), &e);
	Wide r = (Wide)(uint64_t)(m * 0x1p53); // |x| = r * 2^(e - 53)
	unsigned int n = 0;
	for (int i = e - 53 + 65; i > 0; --i) // (e >= 21: at least 33 steps; r starts below halfPi)
	{
		r <<= 1;
		n <<= 1;
		if (r >= halfPi)
		{
			r -= halfPi;
			n |= 1;
		}
	}
	const bool up = (r << 1) > halfPi;
	if (up)
	{
		r = halfPi - r;
		++n;
	}
	Sum s = twoSum((double)(uint32_t)(r >> 34) * 0x1p34, (double)(uint64_t)(r & 0x3ffffffffULL));
	if (up != (x < 0))
	{
		s.v = -s.v;
		s.tail = -s.tail;
	}
	*y = { s.v * 0x1p-65, s.tail * 0x1p-65 };
	return (int)((x < 0 ? 0u - n : n) & 3u);
}

// x less the nearest multiple of the x87's pi/2 (|the rest| <= pi/4 or a little more); the multiple modulo 4.
inline int reduce(double x, Sum *y)
{
	const double a = fabs(x);
	if (a <= 0x1.921fb54442d18p-1)
	{
		*y = { x, 0.0 };
		return 0;
	}
	if (a >= 0x1p20)
		return reduceLarge(x, y);
	const double halfPi1 = 0x1.921fb544p+0;    // its first 33 bits
	const double halfPi2 = 0x1.0b4611a6p-34;   // and the next 33
	const double n = (x * 0x1.45f306dc9c883p-1 + 0x1.8p52) - 0x1.8p52;
	*y = twoSum(x - n * halfPi1, -(n * halfPi2)); // both products and the first difference are exact
	return (int)n & 3;
}

// The sine and cosine of y, |y| <= pi/4 or a little more.
inline Sum sinKernel(Sum y)
{
	const double S1 = -0x1.5555555555549p-3, S2 = 0x1.111111110f8a6p-7, S3 = -0x1.a01a019c161d5p-13,
		S4 = 0x1.71de357b1fe7dp-19, S5 = -0x1.ae5e68a2b9cebp-26, S6 = 0x1.5d93a5acfd57cp-33;
	const double x = y.v, z = x * x, w = z * z, v = z * x;
	const double r = S2 + z * (S3 + z * S4) + z * w * (S5 + z * S6);
	const double t = (z * (0.5 * y.tail - v * r) - y.tail) - v * S1;
	const double s = x - t;
	return { s, (x - s) - t };
}

inline Sum cosKernel(Sum y)
{
	const double C1 = 0x1.555555555554cp-5, C2 = -0x1.6c16c16c15177p-10, C3 = 0x1.a01a019cb159p-16,
		C4 = -0x1.27e4f809c52adp-22, C5 = 0x1.1ee9ebdb4b1c4p-29, C6 = -0x1.8fae9be8838d4p-37;
	const double x = y.v, z = x * x, w = z * z;
	const double r = z * (C1 + z * (C2 + z * C3)) + w * w * (C4 + z * (C5 + z * C6));
	const double hz = 0.5 * z;
	const double c = 1.0 - hz;
	const double t = ((1.0 - c) - hz) + (z * r - x * y.tail);
	const double s = c + t;
	return { s, (c - s) + t };
}

// Not a finite number below 2^63 (or NaN): what the x87 leaves.
inline bool isBeyond(double x)
{
	return !(fabs(x) < 0x1p63);
}

inline double beyond(double x)
{
	return x - x == 0 ? x : x - x; // the argument itself; an infinity gives NaN
}

inline double fsin(double x)
{
	if (isBeyond(x))
		return beyond(x);
	if (x == 0)
		return x;
	Sum y;
	const int n = reduce(x, &y);
	const double r = rounded((n & 1) ? cosKernel(y) : sinKernel(y));
	return (n & 2) ? -r : r;
}

inline double fcos(double x)
{
	if (isBeyond(x))
		return beyond(x);
	Sum y;
	const int n = reduce(x, &y);
	const double r = rounded((n & 1) ? sinKernel(y) : cosKernel(y));
	return ((n + 1) & 2) ? -r : r;
}

// a / b, b of 27 bits or fewer (else its tail is approximate).
inline Sum quotient(double a, double b)
{
	const double q = a / b;
	uint64_t u;
	memcpy(&u, &q, sizeof(u));
	u &= ~0x7ffffffULL;
	double high;
	memcpy(&high, &u, sizeof(high));
	return { q, ((a - high * b) - (q - high) * b) / b };
}

// The client's (no site of the simulation takes a tangent).
inline double fptan(double x)
{
	if (isBeyond(x))
		return beyond(x);
	if (x == 0)
		return x;
	Sum y;
	const int n = reduce(x, &y);
	const Sum s = sinKernel(y), c = cosKernel(y);
	const Sum a = (n & 1) ? c : s, b = (n & 1) ? s : c; // tan = s / c, or -c / s
	const double q = a.v / b.v;
	const double r = q * (1.0 + (a.tail / a.v - b.tail / b.v));
	return (n & 1) ? -r : r;
}

// The angle of (x, y) as atan2(y, x).
inline double fpatan(double y, double x)
{
	const double Pi = 0x1.921fb54442d18p+1, PiTail = 0x1.1a62633145c07p-53;
	const double angle[4] = { 0x1.dac670561bb4fp-2, 0x1.921fb54442d18p-1, 0x1.f730bd281f69bp-1, 0x1.921fb54442d18p+0 }; // atan of 0.5, 1, 1.5, infinity
	const double angleTail[4] = { 0x1.a2b7f222f65e2p-56, 0x1.1a62633145c07p-55, 0x1.007887af0cbbdp-56, 0x1.1a62633145c07p-54 };
	const double T[11] = { 0x1.555555555550dp-2, -0x1.999999998ebc4p-3, 0x1.24924920083ffp-3, -0x1.c71c6fe231671p-4, 0x1.745cdc54c206ep-4,
		-0x1.3b0f2af749a6dp-4, 0x1.10d66a0d03d51p-4, -0x1.dde2d52defd9ap-5, 0x1.97b4b24760debp-5, -0x1.2b4442c6a6c2fp-5, 0x1.0ad3ae322da11p-6 };
	if (x != x || y != y)
		return x + y;
	double ax = fabs(x), ay = fabs(y);
	const bool left = signbit(x), below = signbit(y);
	const bool farX = ax - ax != 0, farY = ay - ay != 0; // infinities
	if (farX && farY)
		ax = ay = 1.0;
	else if (ay == 0 || farX)
		return left ? (below ? -Pi : Pi) : (below ? -0.0 : 0.0);
	else if (ax == 0 || farY)
		return below ? -angle[3] : angle[3];
	// ay / ax = tan(angle[i] + the angle of t), t = n / d small (exact n and d for floats).
	int i;
	double n, d;
	if (ay < 0.4375 * ax) { i = -1; n = ay; d = ax; }
	else if (ay < 0.6875 * ax) { i = 0; n = 2.0 * ay - ax; d = 2.0 * ax + ay; }
	else if (ay < 1.1875 * ax) { i = 1; n = ay - ax; d = ax + ay; }
	else if (ay < 2.4375 * ax) { i = 2; n = ay - 1.5 * ax; d = ax + 1.5 * ay; }
	else { i = 3; n = -ax; d = ay; }
	const Sum t = quotient(n, d);
	const double z = t.v * t.v, w = z * z;
	const double s1 = z * (T[0] + w * (T[2] + w * (T[4] + w * (T[6] + w * (T[8] + w * T[10])))));
	const double s2 = w * (T[1] + w * (T[3] + w * (T[5] + w * (T[7] + w * T[9]))));
	const double c = t.v * (s1 + s2) - t.tail / (1.0 + z); // the angle of t = t.v - c
	Sum a = { t.v, -c };
	if (i >= 0)
	{
		a.v = angle[i] + t.v;
		a.tail = ((angle[i] - a.v) + t.v) + (angleTail[i] - c);
	}
	if (left)
	{
		const double v = Pi - a.v;
		a.tail = ((Pi - v) - a.v) + (PiTail - a.tail);
		a.v = v;
	}
	const double v = a.v + a.tail;
	const double r = rounded({ v, (a.v - v) + a.tail });
	return below ? -r : r;
}

// The float functions: one rounding of the x87's result.
inline float sinFloat(float x) { return (float)fsin((double)x); }
inline float cosFloat(float x) { return (float)fcos((double)x); }
inline float tanFloat(float x) { return (float)fptan((double)x); }
inline float atan2Float(float y, float x) { return (float)fpatan((double)y, (double)x); }
inline float atanFloat(float x) { return (float)fpatan((double)x, 1.0); }
} // namespace rts_vc6_trig
