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

// Native builds (RTS_VC6_EMULATION): the C runtime's acos, asin and pow as the
// VC6 build gets them. The game imports these from MSVCRT.DLL (_CIacos,
// _CIasin, _CIpow) and calls them with the x87 in the mode setFPMode sets:
// precision control 24 bits, round to nearest. The reference here is Wine's
// msvcrt.dll (Wine 11), which compiles musl's double functions for the x87:
// every arithmetic operation of them then rounds to a 24-bit significand
// (with the x87's wide exponent), while constants load exactly; musl's sqrt
// (integer arithmetic) ends with y + tiny, so it too rounds to 24 bits. pow is
// Wine's build of musl's (TOINT_INTRINSICS: round() for the exponent's k). The
// results differ from correctly rounded ones in the last float bit of about 1%
// of the acos and asin inputs, and pow(x, 2) equals the float x*x for only
// about 14% of x. Checked bit for bit against a VC6 probe under Wine
// (Tests/Native/tools/vc6_crt_probe.c, native_vc6_crt_math); the replay
// recorded with Windows agrees with Wine's acos where the correctly rounded one
// desyncs (366648.rep, frame 2581). Windows' own msvcrt.dll is not checked
// here (none is at hand).
//
// Each operation: the double result and its exact error (TwoSum, or fma for
// products and quotients), then the one rounding to 24 bits; outside the float
// range through a 113-bit type. Native builds only (the x87 reference build has
// no native shadows and calls its CRT).
//
// musl: Copyright (c) 2005-2020 Rich Felker et al. (acos, asin, from FreeBSD:
// Copyright (C) 1993 by Sun Microsystems, Inc.; "Permission to use, copy,
// modify, and distribute this software is freely granted, provided that this
// notice is preserved."), pow: Copyright (c) 2018, Arm Limited,
// SPDX-License-Identifier: MIT.

#pragma once

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "Lib/VC6CrtMathData.h"
#include "Lib/VC6Expr.h"

namespace rts_vc6_crt
{
#if defined(__SIZEOF_FLOAT128__) && (defined(__x86_64__) || defined(__i386__))
typedef __float128 Wide;
#else
typedef long double Wide;
static_assert(LDBL_MANT_DIG >= 113, "VC6CrtMath.h needs a 113-bit floating point type");
#endif

inline uint64_t bitsOf(double d) { uint64_t u; memcpy(&u, &d, sizeof(u)); return u; }
inline double fromBits(uint64_t u) { double d; memcpy(&d, &u, sizeof(d)); return d; }

// The x87 with precision control 24 bits: the value rounded (to nearest, ties
// to even) to a 24-bit significand.
inline double round24(Wide v)
{
	if (!(v != 0) || v != v)
		return (double)v;
	const Wide magnitude = v < 0 ? -v : v;
	if (magnitude >= (Wide)0x1p-125 && magnitude < (Wide)0x1p127)
		return (double)(float)v; // a normal float: the conversion rounds once
	const double approx = (double)v;
	if (approx - approx != 0)
		return approx; // beyond double
	int e;
	frexp(approx, &e);
	if (e < -960 || e > 960)
		return (double)(float)v; // far outside what these functions produce
	const float f = (float)(v * (Wide)ldexp(1.0, -e));
	return ldexp((double)f, e);
}

// The exact s + e (s the double nearest it, e the error: an error-free
// transformation) rounded to 24 bits. Rounding s to float rounds the exact
// value the same unless s lies exactly halfway between two 24-bit values;
// then e decides (or ties to even when it is 0). Outside the normal float
// range through the wide type.
inline double round24Pair(double s, double e)
{
	const double m = fabs(s);
	if (!(m >= 0x1p-125 && m < 0x1p127))
		return round24((Wide)s + (Wide)e);
	const uint64_t b = bitsOf(s);
	const uint64_t low = b & ((1ULL << 29) - 1);
	if (low == (1ULL << 28) && e != 0)
	{
		const uint64_t truncated = b - low;
		return fromBits(((e > 0) == (s > 0)) ? truncated + (1ULL << 29) : truncated);
	}
	return (double)(float)s;
}

// The four operations of the x87 at precision 24 on doubles. Needs
// -ffp-contract=off (cmake/compilers.cmake) and no -ffast-math.
inline double add(double a, double b)
{
	const double s = a + b;
	if (s - s != 0)
		return round24((Wide)a + (Wide)b);
	const double bb = s - a;
	return round24Pair(s, (a - (s - bb)) + (b - bb));
}
inline double sub(double a, double b) { return add(a, -b); }
inline double mul(double a, double b)
{
	const double p = a * b;
	if (p - p != 0 || fabs(p) < 0x1p-900)
		return round24((Wide)a * (Wide)b);
	return round24Pair(p, fma(a, b, -p));
}
inline double div(double a, double b)
{
	const double q = a / b;
	if (q - q != 0 || fabs(q) < 0x1p-900 || fabs(a) < 0x1p-900)
		return round24((Wide)a / (Wide)b);
	const double r = fma(-q, b, a); // a - q*b, exact
	return round24Pair(q, (b > 0) ? r : -r);
}

// musl's sqrt: the correctly rounded double (integer arithmetic), which its
// last step, y + tiny (tiny = +-0x1p-1022 by the side of the exact root, for the
// inexact flag and the rounding modes), rounds to 24 bits under precision 24:
// the root rounded once to 24 bits.
inline double sqrt24(double z)
{
	if (!(z > 0) || z - z != 0)
		return sqrt(z);
	const double root = sqrt(z); // IEEE: correctly rounded
	return round24Pair(root, fma(-root, root, z)); // the residual's sign: the side of the exact root
}

inline constexpr double pio2_hi = 1.57079632679489655800e+00;
inline constexpr double pio2_lo = 6.12323399573676603587e-17;
inline constexpr double pS0 = 1.66666666666666657415e-01;
inline constexpr double pS1 = -3.25565818622400915405e-01;
inline constexpr double pS2 = 2.01212532134862925881e-01;
inline constexpr double pS3 = -4.00555345006794114027e-02;
inline constexpr double pS4 = 7.91534994289814532176e-04;
inline constexpr double pS5 = 3.47933107596021167570e-05;
inline constexpr double qS1 = -2.40339491173441421878e+00;
inline constexpr double qS2 = 2.02094576023350569471e+00;
inline constexpr double qS3 = -6.88283971605453293030e-01;
inline constexpr double qS4 = 7.70381505559019352791e-02;

inline double acosR(double z)
{
	const double p = mul(z, add(pS0, mul(z, add(pS1, mul(z, add(pS2, mul(z, add(pS3, mul(z, add(pS4, mul(z, pS5)))))))))));
	const double q = add(1.0, mul(z, add(qS1, mul(z, add(qS2, mul(z, add(qS3, mul(z, qS4))))))));
	return div(p, q);
}

inline double acos(double x)
{
	const uint64_t bx = bitsOf(x);
	const uint32_t hx = (uint32_t)(bx >> 32);
	const uint32_t ix = hx & 0x7fffffff;
	if (ix >= 0x3ff00000)
	{
		if (((ix - 0x3ff00000) | (uint32_t)bx) == 0)
			return (hx >> 31) ? 2 * pio2_hi : 0.0;
		return NAN;
	}
	if (ix < 0x3fe00000)
	{
		if (ix <= 0x3c600000)
			return pio2_hi;
		return sub(pio2_hi, sub(x, sub(pio2_lo, mul(x, acosR(mul(x, x))))));
	}
	if (hx >> 31)
	{
		const double z = mul(add(1.0, x), 0.5);
		const double s = sqrt24(z);
		const double w = sub(mul(acosR(z), s), pio2_lo);
		return mul(2.0, sub(pio2_hi, add(s, w)));
	}
	const double z = mul(sub(1.0, x), 0.5);
	const double s = sqrt24(z);
	const double df = fromBits(bitsOf(s) & 0xffffffff00000000ULL);
	const double c = div(sub(z, mul(df, df)), add(s, df));
	const double w = add(mul(acosR(z), s), c);
	return mul(2.0, add(df, w));
}

inline double asin(double x)
{
	const uint64_t bx = bitsOf(x);
	const uint32_t hx = (uint32_t)(bx >> 32);
	const uint32_t ix = hx & 0x7fffffff;
	if (ix >= 0x3ff00000)
	{
		if (((ix - 0x3ff00000) | (uint32_t)bx) == 0)
			return add(mul(x, pio2_hi), 0x1p-120);
		return NAN;
	}
	if (ix < 0x3fe00000)
	{
		if (ix < 0x3e500000 && ix >= 0x00100000)
			return x;
		return add(x, mul(x, acosR(mul(x, x))));
	}
	const double z = mul(sub(1.0, fabs(x)), 0.5);
	const double s = sqrt24(z);
	const double r = acosR(z);
	double y;
	if (ix >= 0x3fef3333)
	{
		y = sub(pio2_hi, sub(mul(2.0, add(s, mul(s, r))), pio2_lo));
	}
	else
	{
		const double f = fromBits(bitsOf(s) & 0xffffffff00000000ULL);
		const double c = div(sub(z, mul(f, f)), add(s, f));
		y = sub(0.5 * pio2_hi, sub(sub(mul(mul(2.0, s), r), sub(pio2_lo, mul(2.0, c))), sub(0.5 * pio2_hi, mul(2.0, f))));
	}
	return (hx >> 31) ? -y : y;
}

// pow: musl's pow (Arm's optimized routines, the version without fma).

inline uint32_t top12(double x) { return (uint32_t)(bitsOf(x) >> 52); }

inline double powLog(uint64_t ix, double *tail)
{
	const uint64_t OFF = 0x3fe6955500000000ULL;
	const uint64_t tmp = ix - OFF;
	const int i = (int)((tmp >> (52 - 7)) % 128);
	const int k = (int)((int64_t)tmp >> 52);
	const uint64_t iz = ix - (tmp & 0xfffULL << 52);
	const double z = fromBits(iz);
	const double kd = (double)k;
	const double invc = PowLogTab[i][0];
	const double logc = PowLogTab[i][1];
	const double logctail = PowLogTab[i][2];
	const double zhi = fromBits((iz + (1ULL << 31)) & (~0ULL << 32));
	const double zlo = sub(z, zhi);
	const double rhi = sub(mul(zhi, invc), 1.0);
	const double rlo = mul(zlo, invc);
	const double r = add(rhi, rlo);
	const double t1 = add(mul(kd, PowLn2hi), logc);
	const double t2 = add(t1, r);
	const double lo1 = add(mul(kd, PowLn2lo), logctail);
	const double lo2 = add(sub(t1, t2), r);
	const double ar = mul(PowPoly[0], r);
	const double ar2 = mul(r, ar);
	const double ar3 = mul(r, ar2);
	const double arhi = mul(PowPoly[0], rhi);
	const double arhi2 = mul(rhi, arhi);
	const double hi = add(t2, arhi2);
	const double lo3 = mul(rlo, add(ar, arhi));
	const double lo4 = add(sub(t2, hi), arhi2);
	const double p = mul(ar3, add(add(PowPoly[1], mul(r, PowPoly[2])),
		mul(ar2, add(add(PowPoly[3], mul(r, PowPoly[4])), mul(ar2, add(PowPoly[5], mul(r, PowPoly[6])))))));
	const double lo = add(add(add(add(lo1, lo2), lo3), lo4), p);
	const double y = add(hi, lo);
	*tail = add(sub(hi, y), lo);
	return y;
}

inline double powOverflow(uint32_t sign) { return sign ? -INFINITY : INFINITY; }
inline double powUnderflow(uint32_t sign) { return sign ? -0.0 : 0.0; }

inline double powSpecialCase(double tmp, uint64_t sbits, uint64_t ki)
{
	if ((ki & 0x80000000) == 0)
	{
		sbits -= 1009ULL << 52;
		const double scale = fromBits(sbits);
		return mul(0x1p1009, add(scale, mul(scale, tmp)));
	}
	sbits += 1022ULL << 52;
	const double scale = fromBits(sbits);
	double y = add(scale, mul(scale, tmp));
	if (fabs(y) < 1.0)
	{
		const double one = y < 0.0 ? -1.0 : 1.0;
		double lo = add(sub(scale, y), mul(scale, tmp));
		const double hi = add(one, y);
		lo = add(add(sub(one, hi), y), lo);
		y = sub(add(hi, lo), one);
		if (y == 0.0)
			y = fromBits(sbits & 0x8000000000000000ULL);
	}
	return mul(0x1p-1022, y);
}

inline double powExp(double x, double xtail, uint32_t sign_bias)
{
	uint32_t abstop = top12(x) & 0x7ff;
	if (abstop - top12(0x1p-54) >= top12(512.0) - top12(0x1p-54))
	{
		if (abstop - top12(0x1p-54) >= 0x80000000)
		{
			const double one = add(1.0, x);
			return sign_bias ? -one : one;
		}
		if (abstop >= top12(1024.0))
			return (bitsOf(x) >> 63) ? powUnderflow(sign_bias) : powOverflow(sign_bias);
		abstop = 0;
	}
	// Wine builds this with TOINT_INTRINSICS: kd = round(z) (integer arithmetic,
	// ties away from zero), ki = kd as an integer.
	const double z = mul(ExpInvLn2N, x);
	const double kd = ::round(z);
	const uint64_t ki = (uint64_t)(int64_t)kd;
	double r = add(add(x, mul(kd, ExpNegLn2hiN)), mul(kd, ExpNegLn2loN));
	r = add(r, xtail);
	const uint64_t idx = 2 * (ki % 128);
	const uint64_t top = (ki + sign_bias) << (52 - 7);
	const double tail = fromBits(ExpTab[idx]);
	const uint64_t sbits = ExpTab[idx + 1] + top;
	const double r2 = mul(r, r);
	const double tmp = add(add(add(tail, r), mul(r2, add(ExpPoly[0], mul(r, ExpPoly[1])))),
		mul(mul(r2, r2), add(ExpPoly[2], mul(r, ExpPoly[3]))));
	if (abstop == 0)
		return powSpecialCase(tmp, sbits, ki);
	const double scale = fromBits(sbits);
	return add(scale, mul(scale, tmp));
}

inline int powCheckInt(uint64_t iy)
{
	const int e = (int)(iy >> 52 & 0x7ff);
	if (e < 0x3ff)
		return 0;
	if (e > 0x3ff + 52)
		return 2;
	if (iy & ((1ULL << (0x3ff + 52 - e)) - 1))
		return 0;
	if (iy & (1ULL << (0x3ff + 52 - e)))
		return 1;
	return 2;
}

inline bool powZeroInfNan(uint64_t i) { return 2 * i - 1 >= 2 * bitsOf(INFINITY) - 1; }

inline double powUncached(double x, double y)
{
	const uint32_t SIGN_BIAS = 0x800 << 7;
	uint32_t sign_bias = 0;
	uint64_t ix = bitsOf(x);
	const uint64_t iy = bitsOf(y);
	uint32_t topx = top12(x);
	const uint32_t topy = top12(y);
	if (topx - 0x001 >= 0x7ff - 0x001 || (topy & 0x7ff) - 0x3be >= 0x43e - 0x3be)
	{
		if (powZeroInfNan(iy))
		{
			if (2 * iy == 0)
				return 1.0;
			if (ix == bitsOf(1.0))
				return 1.0;
			if (2 * ix > 2 * bitsOf(INFINITY) || 2 * iy > 2 * bitsOf(INFINITY))
				return add(x, y);
			if (2 * ix == 2 * bitsOf(1.0))
				return 1.0;
			if ((2 * ix < 2 * bitsOf(1.0)) == !(iy >> 63))
				return 0.0;
			return mul(y, y);
		}
		if (powZeroInfNan(ix))
		{
			double x2 = mul(x, x);
			if ((ix >> 63) && powCheckInt(iy) == 1)
				x2 = -x2;
			return (iy >> 63) ? div(1.0, x2) : x2;
		}
		if (ix >> 63)
		{
			const int yint = powCheckInt(iy);
			if (yint == 0)
				return NAN;
			if (yint == 1)
				sign_bias = SIGN_BIAS;
			ix &= 0x7fffffffffffffffULL;
			topx &= 0x7ff;
		}
		if ((topy & 0x7ff) - 0x3be >= 0x43e - 0x3be)
		{
			if (ix == bitsOf(1.0))
				return 1.0;
			if ((topy & 0x7ff) < 0x3be)
				return ix > bitsOf(1.0) ? add(1.0, y) : sub(1.0, y);
			return (ix > bitsOf(1.0)) == (topy < 0x800) ? powOverflow(0) : powUnderflow(0);
		}
		if (topx == 0)
		{
			ix = bitsOf(mul(fromBits(ix), 0x1p52));
			ix &= 0x7fffffffffffffffULL;
			ix -= 52ULL << 52;
		}
	}
	double lo;
	const double hi = powLog(ix, &lo);
	const double yhi = fromBits(iy & (~0ULL << 27));
	const double ylo = sub(y, yhi);
	const double lhi = fromBits(bitsOf(hi) & (~0ULL << 27));
	const double llo = add(sub(hi, lhi), lo);
	const double ehi = mul(yhi, lhi);
	const double elo = add(mul(ylo, lhi), mul(y, llo));
	return powExp(ehi, elo, sign_bias);
}

// The logic calls pow mostly as pow(d, 2) over a few distances (the threat
// map's cells), and the emulation costs some microseconds: the last results,
// by their arguments' bits.
inline double pow(double x, double y)
{
	struct Entry { uint64_t x, y; double r; bool used; };
	static thread_local Entry cache[1024];
	const uint64_t bx = bitsOf(x), by = bitsOf(y);
	uint64_t h = (bx ^ (by * 0x9e3779b97f4a7c15ULL)) * 0xff51afd7ed558ccdULL;
	Entry &e = cache[(h >> 54) & 1023];
	if (e.used && e.x == bx && e.y == by)
		return e.r;
	const double r = powUncached(x, y);
	e.x = bx; e.y = by; e.r = r; e.used = true;
	return r;
}

} // namespace rts_vc6_crt
