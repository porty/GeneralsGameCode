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

// native_vc6_trig: Lib/VC6Trig.h, the only sine, cosine, tangent and arc
// tangent of the native simulation (batch 53b).
//
// 1. The bits of its results (doubles, and the floats they round to) over a
//    fixed set of arguments, hashed to one committed value: the same with
//    every compiler, optimization level, C library and processor. The file is
//    compiled as the build compiles, at -O0 and -O3, and where the processor
//    has a fused multiply-add with the compiler free to use it (CMakeLists.txt).
//    A NaN's bits count too (batch 53c), and so do the floats of the sums the
//    simulation forms from an unrounded result (1 - fcos, a heading less another).
// 2. Special values, ties and the largest and smallest doubles.
// 3. On x86 the same arguments against the processor's own fsin, fcos, fptan
//    and fpatan: the same float for every one, the doubles within 1 unit of
//    their last place for floats (tan and other doubles within 2), the sums at
//    the x87's 24-bit precision, as the game sets it.
//
// The committed value may only change with a change of VC6Trig.h or of the set.

#include "Lib/VC6Trig.h"

#include <stdio.h>
#include <float.h>
#include <stdint.h>
#include <string.h>

namespace
{
const uint64_t TrigHash = 0x2ad5f542a8e9eda5ULL;
const uint64_t TrigValues = 2662454;

int failures = 0;

uint64_t bitsOf(double d) { uint64_t u; memcpy(&u, &d, sizeof(u)); return u; }
double doubleOf(uint64_t u) { double d; memcpy(&d, &u, sizeof(d)); return d; }
uint32_t bitsOf(float f) { uint32_t u; memcpy(&u, &f, sizeof(u)); return u; }
float floatOf(uint32_t u) { float f; memcpy(&f, &u, sizeof(f)); return f; }

uint64_t next(uint64_t *state) // (splitmix64)
{
	uint64_t z = (*state += 0x9e3779b97f4a7c15ULL);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

void fail(const char *what, double x, double y, double got, double want)
{
	if (++failures <= 20)
		printf("FAIL: %s(%.17g, %.17g) = %016llx, not %016llx\n", what, x, y, (unsigned long long)bitsOf(got), (unsigned long long)bitsOf(want));
}

#if defined(__i386__) || defined(__x86_64__)
#define HAVE_X87 1
long double x87Sin(double x) { long double r; __asm__("fsin" : "=t"(r) : "0"((long double)x)); return r; }
long double x87Cos(double x) { long double r; __asm__("fcos" : "=t"(r) : "0"((long double)x)); return r; }
long double x87Tan(double x) { long double one, r; __asm__("fptan" : "=t"(one), "=u"(r) : "0"((long double)x)); return r; }
long double x87Atan2(double y, double x) { long double r; __asm__("fpatan" : "=t"(r) : "0"((long double)x), "u"((long double)y) : "st(1)"); return r; }
// 1 - fcos(x), 1 - fsin(x), fcos(x) + a and fpatan(y, x) + a at 24 bits, stored to a float once.
float x87Sum(int which, float y, float x, float a)
{
	const unsigned short single = 0x007f;
	unsigned short was;
	float r;
	__asm__ volatile("fnstcw %0\n\tfldcw %1" : "=m"(was) : "m"(single));
	switch (which)
	{
	case 0: __asm__ volatile("flds %1\n\tfcos\n\tfsubrs %2\n\tfstps %0" : "=m"(r) : "m"(x), "m"(a)); break;
	case 1: __asm__ volatile("flds %1\n\tfsin\n\tfsubrs %2\n\tfstps %0" : "=m"(r) : "m"(x), "m"(a)); break;
	case 2: __asm__ volatile("flds %1\n\tfcos\n\tfadds %2\n\tfstps %0" : "=m"(r) : "m"(x), "m"(a)); break;
	default: __asm__ volatile("flds %1\n\tflds %2\n\tfpatan\n\tfadds %3\n\tfstps %0" : "=m"(r) : "m"(y), "m"(x), "m"(a)); break;
	}
	__asm__ volatile("fldcw %0" : : "m"(was));
	return r;
}
#endif

struct Run
{
	uint64_t hash = 0xcbf29ce484222325ULL;
	uint64_t values = 0;
	uint64_t floatsApart = 0;	// from the x87's
	double worst = 0;			// units of the double's last place from it
	uint64_t sums = 0, sumsApart = 0;	// the headings' (fpatanPlus)

	void byte(uint64_t v, int n)
	{
		for (int i = 0; i < n; ++i, v >>= 8)
			hash = (hash ^ (v & 0xff)) * 0x100000001b3ULL;
	}
	void put(double r)
	{
		byte(bitsOf(r), 8);
		byte(bitsOf((float)r), 4);
		++values;
	}
	// 1 - fcos, 1 - fsin and a + fcos of X, in one float each.
	void sum(float x, float a)
	{
		using namespace rts_vc6_trig;
		const float got[3] = { (float)minus(1.0, fcosSum((double)x)), (float)minus(1.0, fsinSum((double)x)), (float)plus(fcosSum((double)x), (double)a) };
		for (int i = 0; i < 3; ++i)
		{
			byte(bitsOf(got[i]), 4);
			++values;
#if defined(HAVE_X87)
			const float want = x87Sum(i, 0, x, i == 2 ? a : 1.0f);
			if (bitsOf(got[i]) != bitsOf(want))
				fail(i == 0 ? "1 - fcos" : i == 1 ? "1 - fsin" : "a + fcos", (double)x, (double)a, (double)got[i], (double)want);
#endif
		}
	}
	// The heading of (X, Y) less another one.
	void heading(float y, float x, float a)
	{
		const float got = (float)rts_vc6_trig::fpatanPlus((double)y, (double)x, -(double)a);
		byte(bitsOf(got), 4);
		++values;
		++sums;
#if defined(HAVE_X87)
		sumsApart += bitsOf(got) != bitsOf(x87Sum(3, y, x, -a));
#endif
	}
#if defined(HAVE_X87)
	void against(const char *what, double x, double y, double r, long double want, double bound)
	{
		if (want != want || r != r)
		{
			if (bitsOf(r) != bitsOf((double)want))
				fail(what, x, y, r, (double)want);
			return;
		}
		if (bitsOf((float)r) != bitsOf((float)want))
		{
			++floatsApart;
			fail(what, x, y, r, (double)want);
		}
		const double wanted = (double)want;
		if (wanted == 0 || fabs(wanted) < 0x1p-1000 || wanted - wanted != 0)
			return;
		int e;
		frexp(wanted, &e);
		const double off = (double)fabsl((long double)r - want) / ldexp(1.0, e - 53);
		if (off > worst)
			worst = off;
		if (off > bound)
			fail(what, x, y, r, wanted);
	}
#endif
	void one(double x, bool isFloat)
	{
		const double s = rts_vc6_trig::fsin(x), c = rts_vc6_trig::fcos(x), t = rts_vc6_trig::fptan(x);
		put(s);
		put(c);
		put(t);
#if defined(HAVE_X87)
		if (fabs(x) < 0x1p63)
		{
			against("fsin", x, 0, s, x87Sin(x), isFloat ? 1 : 2);
			against("fcos", x, 0, c, x87Cos(x), isFloat ? 1 : 2);
			against("fptan", x, 0, t, x87Tan(x), 2);
		}
		else if (x - x != 0)	// (fptan pushes no 1.0 then)
		{
			against("fsin", x, 0, s, x87Sin(x), 0);
			against("fcos", x, 0, c, x87Cos(x), 0);
		}
#else
		(void)isFloat;
#endif
	}
	void two(double y, double x, bool isFloat)
	{
		const double a = rts_vc6_trig::fpatan(y, x);
		put(a);
#if defined(HAVE_X87)
		against("fpatan", y, x, a, x87Atan2(y, x), isFloat ? 1 : 2);
#else
		(void)isFloat;
#endif
	}
};

void arguments(Run &r)
{
	uint64_t state = 53;
	// Floats of every binade the functions tell apart, both signs.
	for (uint32_t e = 1; e < 255; ++e)
		for (int i = 0; i < (e >= 100 && e < 160 ? 4096 : 64); ++i)
		{
			const uint64_t q = next(&state);
			r.one(floatOf(((uint32_t)(q >> 32) & 0x807fffffu) | e << 23), true);
		}
	// The angles the game works with, and headings kept as floats.
	for (int i = 0; i < 200000; ++i)
		r.one((float)((double)(int64_t)(next(&state) >> 11) * 0x1p-53 * 8.0 - 4.0), true);
	for (int d = -1080; d <= 1080; ++d)
		r.one((float)d * (3.14159265359f / 180.0f), true);
	// The floats about each multiple of pi/2, where the x87's 66 bits of pi show.
	for (int n = 1; n < 20000; ++n)
	{
		const uint32_t u = bitsOf((float)(n * 1.5707963267948966));
		for (uint32_t i = 0; i < 3; ++i)
			r.one(floatOf(u - 1 + i), true);
	}
	// The sines and the cosine that lie on a tie of two floats once rounded to a double.
	static const uint32_t ties[] = { 0x46199998u, 0x49795cacu };
	for (uint32_t u : ties)
		for (int i = -2; i <= 2; ++i)
			r.one(floatOf(u + (uint32_t)i), true), r.one(-floatOf(u + (uint32_t)i), true);
	// Infinities and NaNs.
	for (uint32_t i = 0; i < 32; ++i)
		r.one(floatOf(0x7f800000u | (i < 2 ? 0 : (uint32_t)next(&state) & 0x7fffffu) | i << 31), true);
	// What is formed from an unrounded result: angles that cancel, down to 2^-24 from 0, pi/2 and pi, and any.
	for (int i = 0; i < 100000; ++i)
	{
		const uint64_t q = next(&state);
		const double off = ldexp(1.0 + (double)(q >> 12) * 0x1p-52, -(i % 25)) * ((q & 1) ? -1 : 1);
		const double about[4] = { 0, 1.5707963267948966, 3.141592653589793, (double)(int64_t)next(&state) * 0x1p-60 };
		r.sum((float)(about[i / 25 % 4] + off), i % 3 ? 1.0f : (float)((double)(int64_t)next(&state) * 0x1p-55));
	}
	// A heading less the same one as a float, less one some units off, and less any.
	for (int i = 0; i < 100000; ++i)
	{
		const uint64_t q = next(&state);
		const float y = (float)((int)(q & 0xffffff) - (1 << 23)) * 0x1p-11f, x = (float)((int)((q >> 24) & 0xffffff) - (1 << 23)) * 0x1p-11f;
		float a = rts_vc6_trig::atan2Float(y, x);
		if (i % 4 == 1)
			a = floatOf(bitsOf(a) + (uint32_t)(q >> 48) % 17 - 8);
		else if (i % 4 == 2)
			a += (float)((double)(int64_t)next(&state) * 0x1p-73);
		else if (i % 4 == 3)
			a = (float)((double)(int64_t)next(&state) * 0x1p-61);
		r.heading(y, x, a);
	}
	// Pairs of the largest and smallest doubles, infinities and NaNs.
	{
		const double ends[] = { DBL_MAX, DBL_MAX / 2, 0x1.8p1022, 0x1p1000, 0x1.fffffffffffffp999, 0x1p511, 3.0, 1.0, 0x1p-500, DBL_MIN, 0x1p-1050, 0x1p-1074, 0.0,
			HUGE_VAL, doubleOf(0x7ff8000000000000ULL), doubleOf(0x7ff8000000000001ULL), doubleOf(0xfff8000020000000ULL), doubleOf(0x7ffc000000000000ULL) };
		for (double y : ends)
			for (double x : ends)
				for (int k = 0; k < 4; ++k)
					r.two((k & 1) ? -y : y, (k & 2) ? -x : x, false);
	}
	// Doubles.
	for (int i = 0; i < 100000; ++i)
	{
		const uint64_t q = next(&state);
		r.one(ldexp((double)(int64_t)q, -70 + i % 60), false);
	}
	// Pairs: offsets on a map, unit vectors, one much smaller, whole cells, any floats.
	for (int i = 0; i < 400000; ++i)
	{
		const uint64_t q = next(&state);
		float y = (float)((int)(q & 0xffffff) - (1 << 23)) * 0x1p-11f, x = (float)((int)((q >> 24) & 0xffffff) - (1 << 23)) * 0x1p-11f;
		switch (i % 5)
		{
		case 1:
		{
			const volatile float xx = x * x, yy = y * y;	// (no fused multiply-add in the set itself)
			const float length = sqrtf(xx + yy);
			if (length > 0)
				x /= length, y /= length;
			break;
		}
		case 2: y *= 0x1p-12f; break;
		case 3: y = (float)((int)((q >> 4) % 1025) - 512) * 5; x = (float)((int)((q >> 20) % 1025) - 512) * 5; break;
		case 4: y = floatOf((uint32_t)q & 0xbfffffffu); x = floatOf((uint32_t)(q >> 32) & 0xbfffffffu); break;
		}
		r.two(y, x, true);
	}
}

void special()
{
	using namespace rts_vc6_trig;
	const double inf = HUGE_VAL, nan = doubleOf(0xfff8000000000000ULL) /* the x87's own */, pi = 0x1.921fb54442d18p+1;
	struct { const char *what; double x, y, got, want; } cases[] = {
		{ "fsin", 0, 0, fsin(0.0), 0.0 }, { "fsin", -0.0, 0, fsin(-0.0), -0.0 }, { "fcos", 0, 0, fcos(0.0), 1.0 }, { "fcos", -0.0, 0, fcos(-0.0), 1.0 },
		{ "fptan", -0.0, 0, fptan(-0.0), -0.0 }, { "fsin", inf, 0, fsin(inf), nan }, { "fcos", -inf, 0, fcos(-inf), nan }, { "fsin", nan, 0, fsin(nan), nan },
		{ "fptan", nan, 0, fptan(nan), nan }, { "fptan", inf, 0, fptan(inf), nan },
		// A NaN comes back with its sign and payload, a signalling one quieted; of two the larger payload, of equal ones the positive.
		{ "fsin", 1, 0, fsin(doubleOf(0x7ff4000000000001ULL)), doubleOf(0x7ffc000000000001ULL) }, { "fcos", 2, 0, fcos(-nan), -nan },
		{ "fpatan", 1, 1, fpatan(doubleOf(0xfff8000000000001ULL), -nan), doubleOf(0xfff8000000000001ULL) },
		{ "fpatan", 1, 2, fpatan(-nan, doubleOf(0xfff8000000000001ULL)), doubleOf(0xfff8000000000001ULL) },
		{ "fpatan", 1, 3, fpatan(nan, -nan), -nan }, { "fpatan", 1, 4, fpatan(-nan, nan), -nan }, { "fpatan", 1, 5, fpatan(inf, nan), nan },
		{ "1 - fcos", inf, 0, minus(1.0, fcosSum(inf)), nan }, { "1 - fcos", nan, 0, minus(1.0, fcosSum(-nan)), -nan },
		{ "fpatanPlus", 1, 1, fpatanPlus(1.0, 1.0, -nan), -nan }, { "fpatanPlus", 1, 2, fpatanPlus(nan, 1.0, inf), nan },
		// Next to halfway between two floats, by the x87's last bits: a unit nearer. Halfway itself: left there.
		{ "fsin", 0x1.7b855ep+59, 0, fsin(0x1.7b855ep+59), -0x1.54944efffffffp-1 }, { "fsin", 0x1.000003p-40, 0, fsin(0x1.000003p-40), 0x1.000003p-40 },
		// From 2^63 on the x87 leaves the argument.
		{ "fsin", 0x1p63, 0, fsin(0x1p63), 0x1p63 }, { "fcos", -0x1p100, 0, fcos(-0x1p100), -0x1p100 },
		{ "fpatan", 0.0, 1.0, fpatan(0.0, 1.0), 0.0 }, { "fpatan", -0.0, 1.0, fpatan(-0.0, 1.0), -0.0 },
		{ "fpatan", 0.0, -1.0, fpatan(0.0, -1.0), pi }, { "fpatan", -0.0, -1.0, fpatan(-0.0, -1.0), -pi },
		{ "fpatan", 0.0, 0.0, fpatan(0.0, 0.0), 0.0 }, { "fpatan", -0.0, 0.0, fpatan(-0.0, 0.0), -0.0 },
		{ "fpatan", 0.0, -0.0, fpatan(0.0, -0.0), pi }, { "fpatan", -0.0, -0.0, fpatan(-0.0, -0.0), -pi },
		{ "fpatan", 1.0, 0.0, fpatan(1.0, 0.0), pi / 2 }, { "fpatan", -1.0, -0.0, fpatan(-1.0, -0.0), -pi / 2 },
		{ "fpatan", 1.0, 1.0, fpatan(1.0, 1.0), pi / 4 }, { "fpatan", inf, inf, fpatan(inf, inf), pi / 4 },
		{ "fpatan", -inf, -inf, fpatan(-inf, -inf), -0x1.2d97c7f3321d2p+1 }, { "fpatan", inf, -inf, fpatan(inf, -inf), 0x1.2d97c7f3321d2p+1 },
		{ "fpatan", 1.0, inf, fpatan(1.0, inf), 0.0 }, { "fpatan", 1.0, -inf, fpatan(1.0, -inf), pi }, { "fpatan", -1.0, -inf, fpatan(-1.0, -inf), -pi },
		{ "fpatan", inf, 1.0, fpatan(inf, 1.0), pi / 2 },
		{ "fpatan", DBL_MAX, DBL_MAX, fpatan(DBL_MAX, DBL_MAX), pi / 4 }, { "fpatan", DBL_MAX, -DBL_MAX, fpatan(DBL_MAX, -DBL_MAX), 0x1.2d97c7f3321d2p+1 },
		{ "fpatan", DBL_MAX, DBL_MAX / 2, fpatan(DBL_MAX, DBL_MAX / 2), 0x1.1b6e192ebbe44p+0 }, { "fpatan", nan, 1.0, fpatan(nan, 1.0), nan }, { "fpatan", 1.0, nan, fpatan(1.0, nan), nan },
	};
	for (const auto &c : cases)
		if (bitsOf(c.got) != bitsOf(c.want))
			fail(c.what, c.x, c.y, c.got, c.want);
	// The sine of StealthUpdate.cpp that lies next to halfway between two
	// floats: fsin rounded once gives beb1fa5d, a correctly rounded double
	// rounded again beb1fa5e.
	if (bitsOf(sinFloat(9830.3984375f)) != 0xbeb1fa5du)
		fail("sinFloat", 9830.3984375, 0, sinFloat(9830.3984375f), floatOf(0xbeb1fa5du));
	// The float nearest pi: the x87's sine of it, not the true one (-0x1.777a5cf72cecep-24).
	if (bitsOf(fsin((double)3.14159274f)) != bitsOf(-0x1.777a5cf72cff8p-24))
		fail("fsin", 3.14159274f, 0, fsin((double)3.14159274f), -0x1.777a5cf72cff8p-24);
}
}

int main()
{
#if defined(__x86_64__) && defined(__FMA__)
	if (!__builtin_cpu_supports("fma"))	// (native_vc6_trig_contract)
	{
		printf("vc6_trig: no fused multiply-add on this processor; skipped\n");
		return 77;
	}
#endif
	special();
	Run r;
	arguments(r);
#if defined(HAVE_X87)
	printf("against this processor's x87: %llu float(s) apart, doubles within %.3f units; %llu of %llu headings less another apart\n",
		(unsigned long long)r.floatsApart, r.worst, (unsigned long long)r.sumsApart, (unsigned long long)r.sums);
	if (r.sumsApart > 2)	// (5 in a million where all but the last bits cancel; 8% with the double, batch 53b's)
	{
		printf("FAIL: too many\n");
		++failures;
	}
#else
	printf("no x87 here\n");
#endif
	printf("%llu values, hash %016llx\n", (unsigned long long)r.values, (unsigned long long)r.hash);
	if (r.hash != TrigHash || r.values != TrigValues)
	{
		printf("FAIL: the committed hash is %016llx of %llu values\n", (unsigned long long)TrigHash, (unsigned long long)TrigValues);
		++failures;
	}
	printf("vc6_trig: %s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
