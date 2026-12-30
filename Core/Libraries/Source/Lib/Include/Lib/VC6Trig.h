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
// place, others below 2^20 by up to 5e7), which every C library "gets right"
// and the VC6 build does not. Here the reduction is the x87's, exactly.
//
// The contract:
// - fsinSum, fcosSum and fpatanSum: the x87's 64-bit result as an unevaluated
//   sum of two doubles, right to about 58 bits of its 64 (a sine or cosine near
//   1, or near 0, to all). For the sites that add to it or subtract from it,
//   where its leading bits may cancel (batch 53c): plus(), minus(), fpatanPlus().
// - fsin, fcos, fptan, fpatan: the double next to it. Halfway between two floats
//   it is given one unit nearer the x87's result, if that does not lie there
//   itself, so that rounding it again to a float goes the way the x87's single
//   rounding goes (sin(9830.3984375f), StealthUpdate.cpp).
// - Arguments that are floats widened to double, which every site of the
//   simulation passes: the same float as the x87's on each of the 2^32 floats
//   (fsin, fcos, fptan) and on 12e9 pairs (fpatan), the double within 0.87
//   units of its last place (fptan 1.9). glibc, Apple's libm and GameMath miss
//   five of the floats below 2^20.
// - Other doubles: within 2 units; the float differs from the x87's at a few in
//   10^9 (fptan: one in 200,000 next to a multiple of pi/2). fpatan's from the
//   smallest to DBL_MAX.
// - From 2^63 on the x87 leaves the argument as it is (and VC6 does not look). An
//   infinity gives the x87's indefinite NaN, sign bit set, on every processor;
//   a NaN comes back quieted, of two the one the x87 takes.
//
// Polynomials and their arrangement: fdlibm's k_sin.c, k_cos.c and s_atan.c.
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
// Developed at SunPro, a Sun Microsystems, Inc. business.
// Permission to use, copy, modify, and distribute this software is freely
// granted, provided that this notice is preserved.
//
// Needs the round-to-nearest mode the simulation runs in. No product may be
// fused with a sum (cmake/compilers.cmake's -ffp-contract=off) and nothing
// reordered: the pragmas below see to the first for this header by itself, and
// refuse the options for the second (native_vc6_trig_contract, _fast_math). Two
// they cannot stop, both Clang's: -ffp-contract=fast, which its code generator
// follows without them, and -funsafe-math-optimizations, which defines no macro
// (native_vc6_trig fails with either).
// Included through Lib/VC6CrtMath.h (wwmath.h's native shadow).

#pragma once

#if defined(__FAST_MATH__) || defined(__ASSOCIATIVE_MATH__) || defined(__RECIPROCAL_MATH__) || defined(__NO_SIGNED_ZEROS__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0)
#error "Lib/VC6Trig.h: not with -ffast-math or any of its parts (the simulation's sines would differ)"
#endif

#include <math.h>
#include <stdint.h>
#include <string.h>

#if defined(__clang__)
#pragma float_control(push)
#pragma clang fp contract(off) reassociate(off)
#elif defined(__GNUC__) && (defined(__FP_FAST_FMA) || defined(__FP_FAST_FMAF))
// (Only where the processor has a fused multiply-add the compiler could take.)
#pragma GCC push_options
#pragma GCC optimize("fp-contract=off")
#endif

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

inline double fromBits(uint64_t u) { double d; memcpy(&d, &u, sizeof(d)); return d; }
inline uint64_t bitsOf(double d) { uint64_t u; memcpy(&u, &d, sizeof(u)); return u; }

// What the x87 gives for operands of which one is NaN: that one, quieted; of two
// the one with the larger significand, of equal ones the positive; its
// indefinite NaN when none is (an invalid operation). The bits are chosen here:
// arm64's own NaN for an infinity less itself has the sign bit clear, x86's set,
// and the logic CRC takes a float's bits.
inline double nanOf(double a, double b)
{
	const uint64_t Quiet = 0x0008000000000000ULL, Significand = 0x000fffffffffffffULL;
	const uint64_t ua = bitsOf(a) | Quiet, ub = bitsOf(b) | Quiet;
	if (a != a && b != b)
	{
		const uint64_t sa = ua & Significand, sb = ub & Significand;
		return fromBits(sa != sb ? (sa > sb ? ua : ub) : (ua & ub));
	}
	return fromBits(a != a ? ua : b != b ? ub : 0xfff8000000000000ULL);
}

// v + tail with the x87's 64 bits: the tail rounded to a multiple of 2^-11 of v's last place.
inline Sum extended(Sum s)
{
	double power = fromBits(bitsOf(s.v) & 0x7ff0000000000000ULL);
	if (fabs(s.v) == power && (s.tail < 0) != (s.v < 0))
		power *= 0.5; // just below a power of two
	const double c = power * 0x1.8p-11;
	s.tail = (s.tail + c) - c;
	return s;
}

// The double nearest v + tail (what the x87 holds): v, but not halfway between two floats when that is not.
inline double rounded(Sum s)
{
	uint64_t u = bitsOf(s.v);
	if (s.tail == 0)
		return s.v;
	if (fabs(s.v) < 0x1p-126)
	{
		const double q = fabs(s.v) * 0x1p149; // in units of the smallest float
		if (q - floor(q) != 0.5)
			return s.v;
	}
	else if ((u & 0x1fffffffULL) != 0x10000000ULL)
		return s.v;
	u += ((s.tail > 0) == (s.v > 0)) ? 1 : (uint64_t)-1;
	return fromBits(u);
}

// s + a and a - s as the x87 at 24 bits forms them from its unrounded result: to be rounded once to a float.
inline double plus(Sum s, double a)
{
	const double v = s.v + a;
	if (v - v != 0)
		return v == v ? v : nanOf(s.v, a);
	const Sum d = twoSum(s.v, a);
	return rounded(twoSum(d.v, d.tail + s.tail));
}

inline double minus(double a, Sum s)
{
	if (s.v != s.v)
		return nanOf(s.v, a); // (a NaN keeps its sign)
	return plus({ -s.v, -s.tail }, a);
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

// a / b.
inline Sum quotient(double a, double b)
{
	const double q = a / b;
	const double high = fromBits(bitsOf(q) & ~0x7ffffffULL), bHigh = fromBits(bitsOf(b) & ~0x7ffffffULL);
	const double low = q - high, bLow = b - bHigh; // (0 for a float)
	return { q, (((a - high * bHigh) - (low * bHigh + high * bLow)) - low * bLow) / b };
}

// The product of two sums, and a sum of two, to about 100 bits.
inline Sum times(Sum a, Sum b)
{
	const double p = a.v * b.v;
	const double aHigh = fromBits(bitsOf(a.v) & ~0x7ffffffULL), bHigh = fromBits(bitsOf(b.v) & ~0x7ffffffULL);
	const double aLow = a.v - aHigh, bLow = b.v - bHigh;
	const double error = (((aHigh * bHigh - p) + aHigh * bLow) + aLow * bHigh) + aLow * bLow;
	return twoSum(p, error + (a.v * b.tail + a.tail * b.v));
}

inline Sum added(Sum a, Sum b)
{
	const Sum s = twoSum(a.v, b.v);
	return twoSum(s.v, s.tail + (a.tail + b.tail));
}

// The sine or cosine of y, |y| <= pi/4 or a little more, to about 95 bits: the series (some 0.2 us).
inline Sum seriesSinCos(Sum y, bool cosine)
{
	const Sum square = times(y, y);
	Sum term = cosine ? Sum{ 1.0, 0.0 } : y;
	Sum sum = term;
	for (int k = cosine ? 1 : 2; k < 28; k += 2)
	{
		const double divisor = -(double)(k * (k + 1));
		term = times(term, square);
		const Sum q = quotient(term.v, divisor);
		term = twoSum(q.v, q.tail + term.tail / divisor);
		sum = added(sum, term);
	}
	return sum;
}

// Whether v + tail lies so near a tie of two floats that the kernels' 58 bits do not say on which side.
inline bool isUnsure(Sum s)
{
	const uint64_t u = bitsOf(s.v);
	return (u & 0x1fffffffULL) == 0x10000000ULL && fabs(s.tail) < fabs(s.v) * 0x1p-56;
}

// Not a finite number below 2^63 (or NaN): what the x87 leaves.
inline bool isBeyond(double x)
{
	return !(fabs(x) < 0x1p63);
}

inline double beyond(double x)
{
	return x - x == 0 ? x : nanOf(x, x); // the argument itself; an infinity gives NaN
}

inline Sum fsinSum(double x)
{
	if (isBeyond(x))
		return { beyond(x), 0.0 };
	if (x == 0)
		return { x, 0.0 };
	Sum y;
	const int n = reduce(x, &y);
	Sum r = (n & 1) ? cosKernel(y) : sinKernel(y);
	if (isUnsure(r))
		r = seriesSinCos(y, (n & 1) != 0);
	r = extended(r);
	return (n & 2) ? Sum{ -r.v, -r.tail } : r;
}

inline Sum fcosSum(double x)
{
	if (isBeyond(x))
		return { beyond(x), 0.0 };
	Sum y;
	const int n = reduce(x, &y);
	Sum r = (n & 1) ? sinKernel(y) : cosKernel(y);
	if (isUnsure(r))
		r = seriesSinCos(y, (n & 1) == 0);
	r = extended(r);
	return ((n + 1) & 2) ? Sum{ -r.v, -r.tail } : r;
}

inline double fsin(double x) { return rounded(fsinSum(x)); }
inline double fcos(double x) { return rounded(fcosSum(x)); }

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
	const Sum q = quotient(a.v, b.v);
	const double r = rounded(extended(twoSum(q.v, q.tail + q.v * (a.tail / a.v - b.tail / b.v))));
	return (n & 1) ? -r : r;
}

// The angle of (x, y) as atan2(y, x).
inline Sum fpatanSum(double y, double x)
{
	const double Pi = 0x1.921fb54442d18p+1, PiTail = 0x1.1a62633145c07p-53;
	const double angle[4] = { 0x1.dac670561bb4fp-2, 0x1.921fb54442d18p-1, 0x1.f730bd281f69bp-1, 0x1.921fb54442d18p+0 }; // atan of 0.5, 1, 1.5, infinity
	const double angleTail[4] = { 0x1.a2b7f222f65e2p-56, 0x1.1a62633145c07p-55, 0x1.007887af0cbbdp-56, 0x1.1a62633145c07p-54 };
	const double T[11] = { 0x1.555555555550dp-2, -0x1.999999998ebc4p-3, 0x1.24924920083ffp-3, -0x1.c71c6fe231671p-4, 0x1.745cdc54c206ep-4,
		-0x1.3b0f2af749a6dp-4, 0x1.10d66a0d03d51p-4, -0x1.dde2d52defd9ap-5, 0x1.97b4b24760debp-5, -0x1.2b4442c6a6c2fp-5, 0x1.0ad3ae322da11p-6 };
	if (x != x || y != y)
		return { nanOf(x, y), 0.0 };
	double ax = fabs(x), ay = fabs(y);
	const bool left = signbit(x), below = signbit(y);
	const bool farX = ax - ax != 0, farY = ay - ay != 0; // infinities
	if (farX && farY)
		ax = ay = 1.0;
	else if (ay == 0 || farX)
	{
		const Sum r = extended({ Pi, PiTail });
		return !left ? Sum{ below ? -0.0 : 0.0, 0.0 } : below ? Sum{ -r.v, -r.tail } : r;
	}
	else if (ax == 0 || farY)
	{
		const Sum r = extended({ angle[3], angleTail[3] });
		return below ? Sum{ -r.v, -r.tail } : r;
	}
	else if (ax >= 0x1p1000 || ay >= 0x1p1000)
		ax *= 0.125, ay *= 0.125; // (the sums below stay finite)
	else if (ax < 0x1p-900 && ay < 0x1p-900)
		ax *= 0x1p200, ay *= 0x1p200; // (and the products do not underflow)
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
	const Sum r = extended({ v, (a.v - v) + a.tail });
	return below ? Sum{ -r.v, -r.tail } : r;
}

inline double fpatan(double y, double x) { return rounded(fpatanSum(y, x)); }

// fpatan's result plus A (a heading less another), as the x87 at 24 bits forms
// it: to be rounded once to a float. A unit that is on its heading cancels all
// but the last bits, so the angle is then taken to the x87's 64 bits, by one
// Newton step from fpatanSum's 58 (floats only).
inline double fpatanPlus(double y, double x, double a)
{
	Sum r = fpatanSum(y, x);
	const double d = plus(r, a);
	if (!(fabs(d) < fabs(r.v) * 0x1p-14) || y == 0 || x == 0 || isBeyond(x) || isBeyond(y))
		return d;
	const Sum quarter = { -0x1.921fb54442d18p+0, -0x1.1a62633145c07p-54 };
	const bool below = r.v < 0;
	if (below)
		r = { -r.v, -r.tail };
	const int n = r.v > 0x1.2d97c7f3321d2p+1 ? 2 : r.v > 0x1.921fb54442d18p-1 ? 1 : 0; // (pi/2's)
	const Sum rest = added(r, { n * quarter.v, n * quarter.tail });
	const Sum s = seriesSinCos(rest, false), c = seriesSinCos(rest, true);
	// (x, |y|) turned back by the quarters, against (c, s).
	const double ay = fabs(y), u = n == 0 ? x : n == 1 ? ay : -x, v = n == 0 ? ay : n == 1 ? -x : -ay;
	const Sum across = added(times({ v, 0.0 }, c), times({ -u, 0.0 }, s));
	r = extended(twoSum(r.v, r.tail + across.v / (u * c.v + v * s.v)));
	return plus(below ? Sum{ -r.v, -r.tail } : r, a);
}

// The float functions: one rounding of the x87's result.
inline float sinFloat(float x) { return (float)fsin((double)x); }
inline float cosFloat(float x) { return (float)fcos((double)x); }
inline float tanFloat(float x) { return (float)fptan((double)x); }
inline float atan2Float(float y, float x) { return (float)fpatan((double)y, (double)x); }
inline float atanFloat(float x) { return (float)fpatan((double)x, 1.0); }
} // namespace rts_vc6_trig

#if defined(__clang__)
#pragma float_control(pop)
#elif defined(__GNUC__) && (defined(__FP_FAST_FMA) || defined(__FP_FAST_FMAF))
#pragma GCC pop_options
#endif
