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
// 400,000 floats, pow of 400,000 pairs, half of them x^2) with the emulation
// and compares their FNV-1a hash with the probe's output under Wine 11.20's
// msvcrt.dll (precision control 24 bits). Also a few values by hand, and the
// emulation's independence from the cache. --hash FILE prints a file's hash.

#include "Lib/VC6CrtMath.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

namespace
{
const uint64_t WineHash = 0x1575b7dae8414ea2ULL; // vc6_crt_probe.exe under Wine 11.20, 24,000,000 bytes
const uint64_t WineBytes = 24000000;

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
			// The probe's table has -0.0f sixth, which VC6 compiles as +0.0f.
			static const float sp[16] = {1.0f, -1.0f, 0.5f, -0.5f, 0.0f, 0.0f, 0.9999999f, -0.9999999f, 0.97500002f, -0.975f, 1e-9f, -1e-9f, 0.4999999f, 0.5000001f, 0.99998999f, 0.70710677f};
			x = sp[i];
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
	printf("%llu bytes, FNV-1a 0x%016llx (Wine: 0x%016llx)\n", (unsigned long long)s.bytes, (unsigned long long)s.hash, (unsigned long long)WineHash);
	check(s.bytes == WineBytes && s.hash == WineHash, "the emulation's records equal Wine's msvcrt at precision 24");

	// By hand: values the probe showed (Wine) that the correctly rounded functions do not give.
	check((float)rts_vc6_crt::acos((double)0.9949852f) == 0.10018957f, "acos(0.9949852f) is one float above the correctly rounded 0.10018956 (frame 2581 of 366648.rep)");
	check(rts_vc6_crt::pow(45.637268f, 2.0) == 2082.759521484375, "pow(45.637268f, 2) as Wine's msvcrt (not 2082.76025, the float square)");
	check(rts_vc6_crt::acos(-1.0) == 3.141592653589793, "acos(-1) is pi as a double (a constant, not rounded)");
	check(rts_vc6_crt::acos(1.0) == 0.0, "acos(1) is 0");
	check(rts_vc6_crt::pow(3.0, 0.0) == 1.0, "pow(x, 0) is 1");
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
