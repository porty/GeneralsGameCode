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
// VC6 build gets them on Windows. The game imports these from MSVCRT.DLL
// (_CIacos, _CIasin, _CIpow) and calls them with the x87 in the mode setFPMode
// sets: precision control 24 bits, round to nearest. Windows computes them with
// the x87's own functions, in the control word it finds (measured by black box
// on Windows 11's msvcrt.dll 7.0.26100, batch 54):
//
//   acos(x)    fpatan(sqrt((1 + x) * (1 - x)), x)
//   asin(x)    fpatan(x, sqrt((1 + x) * (1 - x)))
//   pow(x, y)  l = fyl2x(|x|, y), k = l to the nearest integer,
//              (f2xm1(l - k) + 1) * 2^k, the sign by y's parity
//
// The sums, the product and the root round to 24 bits; fpatan, fyl2x and f2xm1
// do not look at the precision control and give 64 bits. The DLL returns the
// arc rounded to a double; pow's result has 24 bits.
// The same CPU instructions in this order give Windows' doubles bit for bit: for acos
// and asin of every float of |x| <= 1, x^2 of every positive float, and 10^8
// other pairs (Tests/Native/tools/vc6_crt_probe.c). Until batch 54 this
// file reproduced Wine's msvcrt.dll (musl's functions compiled for the x87),
// which gives another float for 5% of the probe's arcs cosine, 13% of its arcs
// sine and 86% of its squares: under Wine, the VC6 build and every native build left the
// 16 Windows recordings, which play clean on Windows (docs/handoff.md, batch 54).
//
// Here in plain double arithmetic and fma, the same bits on every target (no
// 80-bit or 128-bit type: macOS has neither a 113-bit long double nor
// __float128): each 24-bit operation is the double result and the sign of its
// error, then one rounding; fpatan is Lib/VC6Trig.h's; pow's logarithm and power are sums of
// two doubles (about 2^-75 and 2^-60 relative), rounded where the x87 rounds.
//   acos, asin   Windows' double, or one next to it (Lib/VC6Trig.h's 58 bits do
//                not always tell), the same float for every float argument
//   pow          the x87's 24-bit result, exactly
// native_vc6_crt_math holds both against Windows' results.
// Native builds only (the x87 reference build has no native shadows and calls
// its CRT).

#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "Lib/VC6Expr.h"
#include "Lib/VC6Trig.h"

namespace rts_vc6_crt
{
using rts_vc6_trig::Sum;
using rts_vc6_trig::added;
using rts_vc6_trig::bitsOf;
using rts_vc6_trig::fromBits;
using rts_vc6_trig::nanOf;
using rts_vc6_trig::times;
using rts_vc6_trig::twoSum;

// The exact value s + tail rounded (to nearest, ties to even) to a 24-bit
// significand, s the double nearest it (or the exact value itself, tail 0),
// tail of the sign of the rest (only its sign and whether it is 0 count). The
// 24-bit value nearest the exact one is the one nearest s, unless s lies
// exactly halfway between two of them: then tail decides (or ties to even when
// it is 0). A carry past the largest double gives the infinity (the x87's
// value, stored). A subnormal s (exact, from a sum) is rounded at its own
// exponent, then to double's grid (ldexp), as fstp stores the x87's value.
inline double round24(double s, double tail)
{
	if (!(s != 0) || s - s != 0)
		return s; // zeros keep their sign; infinities, NaN
	uint64_t b = bitsOf(s);
	if ((b & 0x7ff0000000000000ULL) == 0)
		return ldexp(round24(s * 0x1p64, tail), -64);
	const uint64_t low = b & ((1ULL << 29) - 1);
	const uint64_t half = 1ULL << 28;
	b -= low;
	if (low > half || (low == half && (tail != 0 ? ((tail > 0) == (s > 0)) : ((b >> 29) & 1) != 0)))
		b += 1ULL << 29;
	return fromBits(b);
}

// Sum, difference, product and root of the x87 at precision 24 on doubles.
// Needs -ffp-contract=off (cmake/compilers.cmake) and no -ffast-math.
inline double add(double a, double b)
{
	const double s = a + b;
	if (s - s != 0)
		return s; // an infinity or NaN operand; or the sum beyond double, which the 24-bit rounding keeps beyond
	// Fast2Sum on the operands ordered by magnitude: its s - hi cannot overflow (TwoSum's s - a does
	// when b is +-DBL_MAX, review of 44b). A subnormal sum is exact (its error 0); 0 keeps IEEE's
	// sign (-0 + -0 = -0), as the x87.
	const bool aBigger = fabs(a) >= fabs(b);
	const double hi = aBigger ? a : b, lo = aBigger ? b : a;
	return round24(s, lo - (s - hi));
}
inline double sub(double a, double b) { return add(a, -b); }
inline double mul(double a, double b)
{
	const double p = a * b;
	if (p - p != 0 || a == 0 || b == 0)
		return p;
	if (fabs(p) < 0x1p-900)
	{
		// The product's error underflows (or the product): the significands' product, scaled back.
		int ea, eb;
		const double ma = frexp(a, &ea), mb = frexp(b, &eb);
		const double m = ma * mb;
		return ldexp(round24(m, fma(ma, mb, -m)), ea + eb);
	}
	return round24(p, fma(a, b, -p));
}

// Rounded once to 24 bits, as fsqrt.
inline double sqrt24(double z)
{
	if (!(z > 0) || z - z != 0)
		return sqrt(z);
	if (z < 0x1p-900)
	{
		int e;
		double m = frexp(z, &e);
		if (e & 1)
		{
			m *= 2;
			--e;
		}
		const double root = sqrt(m);
		return ldexp(round24(root, fma(-root, root, m)), e / 2);
	}
	const double root = sqrt(z); // IEEE: correctly rounded
	return round24(root, fma(-root, root, z)); // the residual's sign: the side of the exact root
}

// sqrt((1 + x) * (1 - x)) as both arcs take it.
inline double arcSide(double x)
{
	return sqrt24(mul(add(1.0, x), sub(1.0, x)));
}

// Outside [-1, 1] the root's NaN is the result, the x87's own; a NaN operand is
// quieted, its sign kept (nanOf gives both).
inline bool hasNoArc(double x)
{
	return !(fabs(x) <= 1.0);
}

// fpatan's result as the DLL leaves it in the register: rounded to a double, also for a caller that
// stores it to a float at once or takes it unrounded (so acos(0x1.110b46p-26f) is 0x1.921fb4p+0f, where one
// rounding of the 64 bits gives 0x1.921fb6p+0f).
inline double arcAngle(double y, double x)
{
	const Sum s = rts_vc6_trig::extended(rts_vc6_trig::fpatanSum(y, x));
	return s.tail == 0 ? s.v : s.v + s.tail; // (a zero keeps its sign)
}

inline double acos(double x)
{
	return hasNoArc(x) ? nanOf(x, x) : arcAngle(arcSide(x), x);
}

inline double asin(double x)
{
	return hasNoArc(x) ? nanOf(x, x) : arcAngle(x, arcSide(x));
}

// The logarithm to base 2 of x, 0 < x < infinity. x = 2^e * m, m next to 1: e plus the series of
// 2/ln 2 * atanh(f), f = (m - 1) / (m + 1), |f| <= 0.172. Exact for a power of 2.
inline Sum log2Of(double x)
{
	static constexpr Sum C[5] = { // 2/ln 2 / (2k + 1)
		{ 0x1.71547652b82fep+1, 0x1.777d0ffda0d24p-55 },
		{ 0x1.ec709dc3a03fdp-1, 0x1.d27f05548af0cp-55 },
		{ 0x1.2776c50ef9bfep-1, 0x1.e4b29ccc535d4p-55 },
		{ 0x1.a61762a7aded9p-2, 0x1.fb22e490ee2f0p-57 },
		{ 0x1.484b13d7c02a9p-2, -0x1.e55fc724e0a2cp-60 },
	};
	static constexpr double D[12] = { // the same from k = 5 on: here a double's bits are enough
		0x1.0c9a84994022dp-2, 0x1.c68f568d31760p-3, 0x1.89f3b1694cffep-3, 0x1.5b9ac9b743f0dp-3, 0x1.3703c1f4d0ffep-3, 0x1.1964ec6fc9491p-3,
		0x1.00ecd7e080215p-3, 0x1.d8be0817f5ffep-4, 0x1.b5b96fca558e1p-4, 0x1.9789566cee8d2p-4, 0x1.7d3e699fb5deep-4, 0x1.66235b77002e7p-4,
	};
	int e;
	double m = frexp(x, &e);
	if (m < 0x1.6a09e667f3bcdp-1)
	{
		m *= 2;
		--e;
	}
	const double n = m - 1.0; // exact
	if (n == 0)
		return { (double)e, 0.0 };
	const Sum d = twoSum(m, 1.0);
	const double q = n / d.v;
	const Sum f = twoSum(q, (fma(-q, d.v, n) - q * d.tail) / d.v);
	const Sum z = times(f, f);
	double r = D[11];
	for (int k = 10; k >= 0; --k)
		r = r * z.v + D[k];
	Sum s = { r, 0.0 };
	for (int k = 4; k >= 0; --k)
		s = added(C[k], times(z, s));
	return added({ (double)e, 0.0 }, times(f, s));
}

// f2xm1(f) + 1 at precision 24, |f| <= 0.5, f of 24 bits.
inline double exp2Of(double f)
{
	const double hi = f * 0x1.62e42fefa39efp-1; // f * ln 2
	const double lo = fma(f, 0x1.62e42fefa39efp-1, -hi) + f * 0x1.abc9e3b39803fp-56;
	const double square = hi * hi, squareTail = fma(hi, hi, -square);
	const double r = hi * square * (0x1.5555555555555p-3 + hi * (0x1.5555555555555p-5 + hi * (0x1.1111111111111p-7 + hi * (0x1.6c16c16c16c17p-10
		+ hi * (0x1.a01a01a01a01ap-13 + hi * (0x1.a01a01a01a01ap-16 + hi * (0x1.71de3a556c734p-19 + hi * (0x1.27e4fb7789f5cp-22
		+ hi * (0x1.ae64567f544e4p-26 + hi * (0x1.1eed8eff8d898p-29 + hi * (0x1.6124613a86d09p-33 + hi * 0x1.93974a8c07c9dp-37)))))))))));
	const Sum a = twoSum(1.0, hi), b = twoSum(a.v, 0.5 * square);
	const Sum s = twoSum(b.v, r + (a.tail + b.tail + lo * (1.0 + hi) + 0.5 * squareTail));
	return round24(s.v, s.tail);
}

// pow of finite x > 0 and y != 0.
inline double powPositive(double x, double y)
{
	const Sum log = log2Of(x);
	if (fabs(log.v) * fabs(y) >= 4096.0)
		return ((log.v > 0) == (y > 0)) ? INFINITY : 0.0;
	if (fabs(log.v) * fabs(y) < 0x1p-60)
		return 1.0;
	const Sum l = rts_vc6_trig::extended(times(log, { y, 0.0 }));
	const double k = nearbyint(l.v);
	const Sum rest = twoSum(l.v - k, l.tail); // l - k, exact
	const double part = round24(rest.v, rest.tail);
	const double r = ldexp(exp2Of(part), (int)k);
	if (r < 0x1p-1022)
		return fromBits((uint64_t)ldexp(exp2Of(part), (int)k + 1074)); // Windows cuts a subnormal result off, where fstp would round it
	return r;
}

// 0: y is no integer; 1: an odd one; 2: an even one.
inline int parity(double y)
{
	const double a = fabs(y);
	if (a >= 0x1p53)
		return 2;
	const double t = floor(a);
	if (t != a)
		return 0;
	return ((uint64_t)t & 1) ? 1 : 2;
}

// Windows' pow, its special cases as its msvcrt.dll has them (not all C99's: pow(NaN, 0) is NaN,
// pow(+-1, -infinity) is NaN).
inline double powUncached(double x, double y)
{
	if (x != x || y != y)
		return nanOf(x, y);
	if (y == 0)
		return 1.0;
	const double ax = fabs(x), ay = fabs(y);
	if (ay == INFINITY)
	{
		if (ax == 1.0)
			return (y > 0) ? 1.0 : nanOf(0, 0);
		return ((ax > 1.0) == (y > 0)) ? INFINITY : 0.0;
	}
	const int whole = (bitsOf(x) >> 63) ? parity(y) : 2;
	double r;
	if (ax == 0 || ax == INFINITY)
		r = ((ax == 0) == (y > 0)) ? 0.0 : INFINITY;
	else if (whole == 0)
		return nanOf(0, 0); // a domain error: the x87's own NaN
	else
		r = powPositive(ax, y);
	return (whole == 1) ? -r : r;
}

// The logic calls pow mostly as pow(d, 2) over a few distances (the threat
// map's cells), and the emulation costs some 0.15 us: the last results,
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


// Coord2D::toAngle (Lib/Coord2D.h), inlined where the caller goes on with acos's
// result in the register: the double, not its float (batch 54; the callers are
// StructureToppleUpdate::doToppleDoneStuff and BridgeBehavior::createScaffolding,
// all others store it). The two games' texts bring the vector to unit length
// each in its own way: Generals by the length's reciprocal.
template <bool Generals, class Coord> inline double toAngleUnroundedOf(const Coord &v)
{
	const float length = sqrtf(v.x * v.x + v.y * v.y);
	if (length == 0.0f)
		return 0.0;
	float c = Generals ? v.x * (1.0f / length) : v.x / length;
	if (c < -1.0f)
		c = -1.0f;
	else if (c > 1.0f)
		c = 1.0f;
	const double angle = acos((double)c);
	return v.y < 0.0f ? -angle : angle;
}

template <class Coord> inline double toAngleUnrounded(const Coord &v)
{
#if RTS_GENERALS
	return toAngleUnroundedOf<true>(v);
#else
	return toAngleUnroundedOf<false>(v);
#endif
}

// The same angle and a float added, as the x87 at 24 bits adds them.
template <class Coord> inline float toAnglePlus(const Coord &v, float a)
{
	return (float)rts_vc6_trig::plus({ toAngleUnrounded(v), 0.0 }, (double)a);
}
} // namespace rts_vc6_crt
