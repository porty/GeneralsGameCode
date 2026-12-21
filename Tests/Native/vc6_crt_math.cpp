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

// native_vc6_crt_math: Lib/VC6CrtMath.h against the VC6 build's C runtime
// (batch 44). Computes the records of tools/vc6_crt_probe.c (acos and asin of
// 400,000 floats, -0.0f among them, pow of 400,000 pairs, half of them x^2,
// and pow of 50,000 pairs beyond the float range) with the emulation and
// compares their FNV-1a hash with the probe's output under Wine 11.0's
// msvcrt.dll (the zerohour-build image; precision control 24 bits). Also a few
// values by hand, the emulation's operations against the x87 itself on x86
// hosts (batch 44b), and the emulation's independence from the cache.
// --hash FILE prints a file's hash.

#include "Lib/VC6CrtMath.h"

#include <cfloat>
#include <cmath>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

namespace
{
const uint64_t WineHash = 0x8304e0b3ecd67ad1ULL; // vc6_crt_probe.exe under Wine 11.0 (batch 44b), 25,000,000 bytes
const uint64_t WineBytes = 25000000;

uint64_t fnv(uint64_t h, const void *data, size_t n)
{
	const unsigned char *p = (const unsigned char *)data;
	for (size_t i = 0; i < n; ++i)
	{
		h ^= p[i];
		h *= 0x100000001b3ULL;
	}
	return h;
}

struct Stream
{
	uint64_t hash = 0xcbf29ce484222325ULL;
	uint64_t bytes = 0;
	void put(int fn, float x, float y, double r)
	{
		hash = fnv(hash, &fn, 4);
		hash = fnv(hash, &x, 4);
		hash = fnv(hash, &y, 4);
		hash = fnv(hash, &r, 8);
		bytes += 20;
	}
};

unsigned int seed = 12345u;
unsigned int rnd() { seed = seed * 1664525u + 1013904223u; return seed; }
float fl(unsigned int b) { float f; memcpy(&f, &b, 4); return f; }
float uni(float lo, float hi) { return lo + (hi - lo) * (float)((rnd() >> 8) * (1.0 / 16777216.0)); }

int failures = 0;
void check(bool ok, const char *what)
{
	if (!ok)
	{
		printf("FAIL: %s\n", what);
		++failures;
	}
}

bool same(double a, double b)
{
	return (a != a && b != b) || rts_vc6_crt::bitsOf(a) == rts_vc6_crt::bitsOf(b);
}

// The emulation's operations against the x87 itself (x86 hosts): the operation at
// precision control 24, to nearest, its result stored to a double (fstp m64), as
// the emulation defines its results.
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
#define RTS_HAVE_X87 1
__attribute__((noinline)) double x87(int op, double a, double b)
{
	unsigned short old;
	const unsigned short cw = 0x007f; // all exceptions masked, precision 24, to nearest
	double r;
	switch (op)
	{
	case 0: __asm__ volatile("fnstcw %1\n\tfldcw %2\n\tfldl %3\n\tfaddl %4\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(a), "m"(b)); break;
	case 1: __asm__ volatile("fnstcw %1\n\tfldcw %2\n\tfldl %3\n\tfmull %4\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(a), "m"(b)); break;
	case 2: __asm__ volatile("fnstcw %1\n\tfldcw %2\n\tfldl %3\n\tfdivl %4\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(a), "m"(b)); break;
	default: __asm__ volatile("fnstcw %1\n\tfldcw %2\n\tfldl %3\n\tfsqrt\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(a)); break;
	}
	return r;
}
#else
#define RTS_HAVE_X87 0
#endif

double emulated(int op, double a, double b)
{
	switch (op)
	{
	case 0: return rts_vc6_crt::add(a, b);
	case 1: return rts_vc6_crt::mul(a, b);
	case 2: return rts_vc6_crt::div(a, b);
	default: return rts_vc6_crt::sqrt24(a);
	}
}

uint64_t xs = 88172645463325252ULL;
uint64_t xorshift() { xs ^= xs << 13; xs ^= xs >> 7; xs ^= xs << 17; return xs; }
// A double with a random significand (some with its low bits all 0 or all 1:
// halfway and near-halfway cases) and an exponent in [emin, emax].
double randomDouble(int emin, int emax)
{
	uint64_t m = xorshift() & ((1ULL << 52) - 1);
	const int k = (int)(xorshift() % 4);
	if (k == 0)
		m &= ~((1ULL << 29) - 1);
	if (k == 1)
		m |= (1ULL << 28) - 1;
	const int e = emin + (int)(xorshift() % (uint64_t)(emax - emin + 1));
	const double v = ldexp(1.0 + ldexp((double)m, -52), e);
	return (xorshift() & 1) ? -v : v;
}
} // namespace

int main(int argc, char **argv)
{
	if (argc == 3 && strcmp(argv[1], "--hash") == 0)
	{
		FILE *f = fopen(argv[2], "rb");
		if (!f)
			return 2;
		uint64_t h = 0xcbf29ce484222325ULL, n = 0;
		unsigned char buf[65536];
		size_t got;
		while ((got = fread(buf, 1, sizeof(buf), f)) > 0)
		{
			h = fnv(h, buf, got);
			n += got;
		}
		fclose(f);
		printf("%llu bytes, FNV-1a 0x%016llx\n", (unsigned long long)n, (unsigned long long)h);
		return 0;
	}

	Stream s;
	for (int i = 0; i < 400000; i++)
	{
		float x;
		if (i & 1)
			x = uni(-1.0f, 1.0f);
		else
		{
			x = fl(rnd() & 0x3f7fffffu);
			if (rnd() & 1)
				x = -x;
		}
		if (i < 16)
		{
			// The sixth is -0.0f, from its bits in the probe too (VC6 compiles the literal -0.0f as +0.0f).
			static const float sp[16] = {1.0f, -1.0f, 0.5f, -0.5f, 0.0f, -0.0f, 0.9999999f, -0.9999999f, 0.97500002f, -0.975f, 1e-9f, -1e-9f, 0.4999999f, 0.5000001f, 0.99998999f, 0.70710677f};
			x = sp[i];
			if (i == 5)
				x = fl(0x80000000u);
		}
		s.put(0, x, 0, rts_vc6_crt::acos((double)x));
		s.put(1, x, 0, rts_vc6_crt::asin((double)x));
	}
	for (int i = 0; i < 200000; i++)
	{
		float x = (i & 1) ? uni(-3000.0f, 3000.0f) : uni(-50.0f, 50.0f);
		float y = 2.0f;
		s.put(2, x, y, rts_vc6_crt::pow((double)x, (double)y));
		x = uni(0.0f, 100.0f);
		y = uni(-4.0f, 4.0f);
		s.put(2, x, y, rts_vc6_crt::pow((double)x, (double)y));
	}
	// Beyond the float range (batch 44b): results up to 2^+-2000, past double's range both ways.
	for (int i = 0; i < 50000; i++)
	{
		const unsigned int m = rnd() & 0x7fffffu;
		const unsigned int e = 1u + rnd() % 254u;
		float x = fl(m | (e << 23)), y = uni(-16.0f, 16.0f);
		if (i & 1)
		{
			x = uni(0.5f, 4.0f);
			y = uni(-1100.0f, 1100.0f);
		}
		if (i < 8)
		{
			static const float sx[8] = {2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 10.0f, 10.0f}, sy[8] = {1000.0f, -1000.0f, 1023.5f, -1074.0f, -1075.0f, -1022.5f, 300.0f, -320.0f};
			x = sx[i];
			y = sy[i];
		}
		s.put(2, x, y, rts_vc6_crt::pow((double)x, (double)y));
	}
	printf("%llu bytes, FNV-1a 0x%016llx (Wine: 0x%016llx)\n", (unsigned long long)s.bytes, (unsigned long long)s.hash, (unsigned long long)WineHash);
	check(s.bytes == WineBytes && s.hash == WineHash, "the emulation's records equal Wine's msvcrt at precision 24");

	// By hand: values the probe showed (Wine) that the correctly rounded functions do not give.
	check((float)rts_vc6_crt::acos((double)0.9949852f) == 0.10018957f, "acos(0.9949852f) is one float above the correctly rounded 0.10018956 (frame 2581 of 366648.rep)");
	check(rts_vc6_crt::pow(45.637268f, 2.0) == 2082.759521484375, "pow(45.637268f, 2) as Wine's msvcrt (not 2082.76025, the float square)");
	check(rts_vc6_crt::acos(-1.0) == 3.141592653589793, "acos(-1) is pi as a double (a constant, not rounded)");
	check(rts_vc6_crt::acos(1.0) == 0.0, "acos(1) is 0");
	check(rts_vc6_crt::pow(3.0, 0.0) == 1.0, "pow(x, 0) is 1");
	// Signs of zeros and results outside the float range (batch 44b): Wine's values.
	check(same(rts_vc6_crt::asin(-0.0), -0.0), "asin(-0) is -0 (Wine: 0x8000000000000000)");
	check(same(rts_vc6_crt::add(-0.0, -0.0), -0.0) && same(rts_vc6_crt::add(-0.0, 0.0), 0.0), "-0 + -0 is -0, -0 + 0 is +0");
	check(rts_vc6_crt::pow(2.0, 1000.0) == 0x1p1000 && rts_vc6_crt::pow(2.0, -1000.0) == 0x1p-1000, "pow(2, +-1000) is 2^+-1000 (Wine; not infinity and 0)");
	check(rts_vc6_crt::div(1.0, 1e40) == 0x1.16c262p-133, "1 / 1e40 rounded to 24 bits");
	check(rts_vc6_crt::sqrt24(1e100) == 0x1.11b0ecp+166, "sqrt(1e100) is 1e50 rounded to 24 bits");
	// NaNs (review of 44b): a domain error gives the x87's default NaN, sign bit set, as Wine's
	// msvcrt (0xFFF8000000000000); a NaN operand keeps its sign.
	{
		const double domain[] = {rts_vc6_crt::acos(2.0), rts_vc6_crt::acos(-1.5), rts_vc6_crt::asin(2.0), rts_vc6_crt::asin(-1e300), rts_vc6_crt::pow(-2.0, 0.5)};
		bool ok = true;
		for (double d : domain)
			ok = ok && d != d && std::signbit(d);
		check(ok, "acos, asin and pow domain errors are -NaN (Wine: 0xFFF8000000000000)");
		const double nn = -(double)NAN;
		check(rts_vc6_crt::acos(nn) != rts_vc6_crt::acos(nn) && std::signbit(rts_vc6_crt::acos(nn)) && rts_vc6_crt::asin((double)NAN) != rts_vc6_crt::asin((double)NAN) && !std::signbit(rts_vc6_crt::asin((double)NAN)),
			"acos and asin of a NaN keep its sign");
	}

	// The four operations and the root against the x87 (precision 24, stored to a
	// double): operands over all of double's range, subnormals, cancellations.
#if RTS_HAVE_X87
	{
		static const char *const names[4] = {"add", "mul", "div", "sqrt"};
		long wrong[4] = {0, 0, 0, 0};
		for (int i = 0; i < 2000000; ++i)
		{
			const int op = i & 3, mode = (i >> 2) % 3;
			double a, b;
			if (mode == 0)
			{
				a = randomDouble(-126, 127);
				b = randomDouble(-126, 127);
			}
			else if (mode == 1)
			{
				a = randomDouble(-1022, 1023);
				b = randomDouble(-1022, 1023);
			}
			else
			{
				a = randomDouble(-40, 40);
				b = (op == 0) ? -a * (1 + ldexp((double)(int)(xorshift() % 64) - 32, -30)) : randomDouble(-40, 40);
			}
			if (xorshift() % 64 == 0)
				a = ldexp((double)(int64_t)(xorshift() % 2000000) - 1e6, -1074);
			if (xorshift() % 32 == 0)
				b = (xorshift() & 1) ? DBL_MAX : -DBL_MAX; // the second operand at +-DBL_MAX (review of 44b)
			if (op == 3)
				a = fabs(a);
			const double r = x87(op, a, b), e = emulated(op, a, b);
			if (!same(r, e) && wrong[op]++ < 3)
				printf("%s(%a, %a): x87 %a, emulated %a\n", names[op], a, b, r, e);
		}
		const double special[][2] = {{-0.0, -0.0}, {0.0, -0.0}, {1.0, 1e40}, {1e100, 3.0}, {0x1p1009, 0x1p-9}, {0x1p-1022, 0x1p-22}, {0x1.fffffep127, 2.0}, {0x1.ffffffp1023, 1.0}, {1e-300, 1e300}, {0x1.2f66fdfffffffp+1022, -0x1.fffffffffffffp+1023}, {-0x1.2f66fdfffffffp+1022, 0x1.fffffffffffffp+1023}, {0x1p+1023, -0x1.fffffffffffffp+1023}};
		for (const auto &p : special)
			for (int op = 0; op < 4; ++op)
			{
				const double a = (op == 3 && p[0] < 0) ? -p[0] : p[0];
				if (!same(x87(op, a, p[1]), emulated(op, a, p[1])) && wrong[op]++ < 6)
					printf("%s(%a, %a): x87 %a, emulated %a\n", names[op], a, p[1], x87(op, a, p[1]), emulated(op, a, p[1]));
			}
		printf("against the x87: add %ld, mul %ld, div %ld, sqrt %ld wrong of 500,000 each\n", wrong[0], wrong[1], wrong[2], wrong[3]);
		check(wrong[0] + wrong[1] + wrong[2] + wrong[3] == 0, "add, mul, div and sqrt24 equal the x87's at precision 24");
	}
#else
	printf("against the x87: not an x86 host, not checked\n");
#endif

	// Lib/VC6Expr.h's round24, a float product as the x87 holds it at precision
	// 24: below 2^-126 and from 2^127 on too, where a float has no exponent left
	// (batch 51b: it gave the infinity there, the x87 a number). Against the x87
	// over all finite floats, and by hand: two products past 2^128 that cancel
	// in a sum of three with one below 2^-126 (products3Last's slow path).
	check(rts_vc6_expr::round24(0x1p200) == 0x1p200 && rts_vc6_expr::round24(0x1.0000018p130) == 0x1.000002p130
			&& rts_vc6_expr::round24(-0x1.ffffffp127) == -0x1p128 && rts_vc6_expr::round24(0x1.0000008p-140) == 0x1p-140,
		"round24 keeps 24 bits past the float's range: 2^200, 1.0000018p130 up, -1.ffffffp127 to -2^128, 1.0000008p-140 down");
	check(rts_vc6_expr::products3Last<2>(0x1p100f, 0x1p100f, -0x1p100f, 0x1p100f, 0x1p-80f, 0x1p-60f) == 0x1p-140f,
		"products3Last: 2^200 - 2^200 + 2^-140 is 2^-140 (not infinity - infinity)");
#if RTS_HAVE_X87
	{
		long wrong = 0;
		for (int i = 0; i < 1000000; ++i)
		{
			const float a = fl(rnd()), b = fl(rnd());
			if (!std::isfinite(a) || !std::isfinite(b))
				continue;
			const double r = x87(1, a, b), e = rts_vc6_expr::round24((double)a * b);
			if (!same(r, e) && wrong++ < 3)
				printf("round24(%a * %a): x87 %a, round24 %a\n", (double)a, (double)b, r, e);
		}
		check(wrong == 0, "round24 of a float product equals the x87's at precision 24 over all finite floats");
	}
#endif

	// The cache: the same argument twice, and colliding arguments, give the uncached result.
	for (int i = 0; i < 5000; ++i)
	{
		const double x = uni(0.0f, 500.0f);
		check(rts_vc6_crt::pow(x, 2.0) == rts_vc6_crt::powUncached(x, 2.0), "pow from the cache equals pow computed");
		if (failures)
			break;
	}
	printf(failures ? "FAILED\n" : "PASSED\n");
	return failures ? 1 : 0;
}
