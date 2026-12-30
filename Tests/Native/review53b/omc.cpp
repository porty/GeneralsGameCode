// review53b: (float)(1.0 - fcos(angle)) of Lib/VC6Expr.h's axis rotations (axisRotationTryToRotate,
// axisRotationNeutron) against the x87 at the game's 24-bit precision control, by the size of the angle; and a
// trial that subtracts the cosine as VC6Trig.h's unevaluated sum (value + tail) instead of its double.
#include "Lib/VC6Trig.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
static uint32_t bitsOf(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static uint64_t next(uint64_t *state) { uint64_t z = (*state += 0x9e3779b97f4a7c15ULL); z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL; z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL; return z ^ (z >> 31); }
static float x87(float t)
{
	unsigned short cw24 = 0x007f, cwOld; float r; double td = t;
	__asm__ volatile("fnstcw %[old]\n fldcw %[cw]\n fldl %[t]\n fcos\n fld1\n fsubp\n fstps %[r]\n fldcw %[old]\n" : [old] "=m"(cwOld), [r] "=m"(r) : [cw] "m"(cw24), [t] "m"(td));
	return r;
}
static float now(float t) { return (float)(1.0 - rts_vc6_trig::fcos((double)t)); }
static float trial(float t)
{
	using namespace rts_vc6_trig;
	Sum y; const int n = reduce((double)t, &y);
	Sum c = (n & 1) ? sinKernel(y) : cosKernel(y);
	if ((n + 1) & 2) { c.v = -c.v; c.tail = -c.tail; }
	return (float)((1.0 - c.v) - c.tail);
}
int main(int argc, char **argv)
{
	const uint64_t n = argc > 1 ? strtoull(argv[1], 0, 0) : 20000000;
	uint64_t state = 0x6f6d63;
	printf("%-22s %12s %12s %12s\n", "angle", "samples", "now apart", "trial apart");
	for (int e = 1; e >= -20; --e)
	{
		uint64_t a = 0, b = 0;
		for (uint64_t i = 0; i < n; ++i)
		{
			const uint64_t q = next(&state);
			float t = (float)(ldexp(1.0 + (double)(q >> 12) * 0x1p-52, e));
			if (q & 1) t = -t;
			const uint32_t want = bitsOf(x87(t));
			a += bitsOf(now(t)) != want;
			b += bitsOf(trial(t)) != want;
		}
		printf("2^%-3d .. 2^%-3d (%.2g) %12llu %12llu %12llu\n", e, e + 1, ldexp(1.0, e), (unsigned long long)n, (unsigned long long)a, (unsigned long long)b);
	}
}
