// review53b: Lib/VC6Trig.h against this CPU's x87 on arguments the author did not choose.
//   x87cmp floats [threads]      every float (2^32 patterns): fsin, fcos, fptan
//   x87cmp doubles N [threads]   N random doubles per thread (not widened floats), several distributions
//   x87cmp atan N [threads]      N pairs per thread per distribution
//   x87cmp mul24 N [threads]     the unrounded sites: a * fsin(t) at the x87's 24-bit precision against (float)(a * VC6Trig)
#include "Lib/VC6Trig.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <thread>
#include <vector>
#include <mutex>
#include <algorithm>

static uint64_t bitsOf(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static uint32_t bitsOf(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float floatOf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static double doubleOf(uint64_t u) { double f; memcpy(&f, &u, 8); return f; }
static uint64_t next(uint64_t *state) { uint64_t z = (*state += 0x9e3779b97f4a7c15ULL); z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL; z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL; return z ^ (z >> 31); }

static long double x87Sin(double x) { long double r; __asm__("fsin" : "=t"(r) : "0"((long double)x)); return r; }
static long double x87Cos(double x) { long double r; __asm__("fcos" : "=t"(r) : "0"((long double)x)); return r; }
static long double x87Tan(double x) { long double one, r; __asm__("fptan" : "=t"(one), "=u"(r) : "0"((long double)x)); return r; }
static long double x87Atan2(double y, double x) { long double r; __asm__("fpatan" : "=t"(r) : "0"((long double)x), "u"((long double)y) : "st(1)"); return r; }

struct Stat
{
	const char *name;
	uint64_t n = 0, floatsApart = 0, nanApart = 0, signApart = 0, over1 = 0, over2 = 0;
	double worst = 0; double worstX = 0, worstY = 0;
	std::vector<std::pair<double,double>> examples;
	void add(double x, double y, double got, long double want)
	{
		++n;
		if (want != want || got != got)
		{
			if ((want != want) != (got != got)) { ++nanApart; if (examples.size() < 8) examples.push_back({x, y}); }
			else if (signbit(got) != signbit((double)want)) ++signApart;
			return;
		}
		if (bitsOf((float)got) != bitsOf((float)want)) { ++floatsApart; if (examples.size() < 8) examples.push_back({x, y}); }
		const double wanted = (double)want;
		if (wanted == 0) { if (bitsOf(got) != bitsOf(wanted)) { ++over2; if (examples.size() < 8) examples.push_back({x, y}); } return; }
		if (fabs(wanted) < 0x1p-1000 || wanted - wanted != 0) { if (bitsOf(got) != bitsOf(wanted) && !(fabs(wanted) < 0x1p-1000)) ++over2; return; }
		int e; frexp(wanted, &e);
		const double off = (double)fabsl((long double)got - want) / ldexp(1.0, e - 53);
		if (off > worst) { worst = off; worstX = x; worstY = y; }
		if (off > 1) ++over1;
		if (off > 2) ++over2;
	}
	void merge(const Stat &o)
	{
		n += o.n; floatsApart += o.floatsApart; nanApart += o.nanApart; signApart += o.signApart; over1 += o.over1; over2 += o.over2;
		if (o.worst > worst) { worst = o.worst; worstX = o.worstX; worstY = o.worstY; }
		for (auto &e : o.examples) if (examples.size() < 8) examples.push_back(e);
	}
	void print() const
	{
		printf("%-22s n=%llu floats apart=%llu nan-ness apart=%llu nan sign apart=%llu >1ulp=%llu >2ulp=%llu worst=%.3f at (%a, %a)\n", name,
			(unsigned long long)n, (unsigned long long)floatsApart, (unsigned long long)nanApart, (unsigned long long)signApart, (unsigned long long)over1, (unsigned long long)over2, worst, worstX, worstY);
		for (auto &e : examples) printf("    example (%a, %a) = (%.17g, %.17g)\n", e.first, e.second, e.first, e.second);
	}
};

static void one(double x, Stat *s)
{
	using namespace rts_vc6_trig;
	s[0].add(x, 0, fsin(x), x87Sin(x));
	s[1].add(x, 0, fcos(x), x87Cos(x));
	if (fabs(x) < 0x1p63) s[2].add(x, 0, fptan(x), x87Tan(x)); // (beyond: fptan pushes nothing; the asm above would read a stale register)
}

static float x87Mul24(float a, float t, int op)
{
	// VC6 at the game's precision control (24 bits): fsin's 64-bit result goes straight into the operation.
	unsigned short cw24 = 0x007f, cwOld;
	float r; double td = t;
	__asm__ volatile("fnstcw %[old]\n fldcw %[cw]\n fldl %[t]\n" : [old] "=m"(cwOld) : [cw] "m"(cw24), [t] "m"(td));
	switch (op)
	{
	case 0: __asm__ volatile("fsin\n fmuls %[a]\n fstps %[r]\n" : [r] "=m"(r) : [a] "m"(a)); break;
	case 1: __asm__ volatile("fcos\n fmuls %[a]\n fstps %[r]\n" : [r] "=m"(r) : [a] "m"(a)); break;
	case 2: __asm__ volatile("fsin\n fadds %[a]\n fstps %[r]\n" : [r] "=m"(r) : [a] "m"(a)); break;
	default: __asm__ volatile("fcos\n fld1\n fsubp\n fstps %[r]\n" : [r] "=m"(r)); break; // 1 - cos
	}
	__asm__ volatile("fldcw %[old]\n" : : [old] "m"(cwOld));
	return r;
}
static float emuMul24(float a, float t, int op)
{
	using namespace rts_vc6_trig;
	switch (op)
	{
	case 0: return (float)(a * fsin((double)t));
	case 1: return (float)(a * fcos((double)t));
	case 2: return (float)(a + fsin((double)t));
	default: return (float)(1.0 - fcos((double)t));
	}
}

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "floats";
	std::mutex lock;
	if (!strcmp(mode, "floats"))
	{
		const int threads = argc > 2 ? atoi(argv[2]) : 8;
		Stat total[3] = { {"fsin all floats"}, {"fcos all floats"}, {"fptan all floats"} };
		Stat low[3] = { {"fsin |x|<2^20"}, {"fcos |x|<2^20"}, {"fptan |x|<2^20"} };
		Stat high[3] = { {"fsin 2^20..2^63"}, {"fcos 2^20..2^63"}, {"fptan 2^20..2^63"} };
		Stat beyond[3] = { {"fsin >=2^63, inf, NaN"}, {"fcos >=2^63, inf, NaN"}, {"fptan (none)"} };
		std::vector<std::thread> pool;
		for (int t = 0; t < threads; ++t)
			pool.emplace_back([&, t] {
				Stat a[3], b[3], c[3];
				for (int i = 0; i < 3; ++i) { a[i].name = ""; b[i].name = ""; c[i].name = ""; }
				for (uint64_t u = t; u < (1ULL << 32); u += threads)
				{
					const float f = floatOf((uint32_t)u);
					const double x = f;
					const double ax = fabs(x);
					one(x, ax < 0x1p20 ? a : ax < 0x1p63 ? b : c);
				}
				std::lock_guard<std::mutex> g(lock);
				for (int i = 0; i < 3; ++i) { low[i].merge(a[i]); high[i].merge(b[i]); beyond[i].merge(c[i]); }
			});
		for (auto &t : pool) t.join();
		for (int i = 0; i < 3; ++i) { low[i].print(); high[i].print(); beyond[i].print(); }
	}
	else if (!strcmp(mode, "doubles"))
	{
		const uint64_t n = argc > 2 ? strtoull(argv[2], 0, 0) : 10000000;
		const int threads = argc > 3 ? atoi(argv[3]) : 8;
		const char *names[6] = { "any exponent -40..62", "about k*pi/2, k<2^20", "about k*pi/2, k<2^52", "|x| < 8", "2^20..2^63", "about (k+1/2)*pi/2" };
		Stat total[6][3];
		for (int d = 0; d < 6; ++d) for (int i = 0; i < 3; ++i) total[d][i].name = i == 0 ? "fsin" : i == 1 ? "fcos" : "fptan";
		std::vector<std::thread> pool;
		for (int t = 0; t < threads; ++t)
			pool.emplace_back([&, t] {
				Stat s[6][3];
				uint64_t state = 0x5353 + t * 977;
				for (uint64_t i = 0; i < n; ++i)
				{
					const uint64_t q = next(&state), q2 = next(&state);
					const double sign = (q2 & 1) ? -1.0 : 1.0;
					// 0: any exponent
					one(sign * ldexp((double)(q >> 11 | 1ULL << 52), -52 + (int)(q2 >> 8) % 103 - 40), s[0]);
					// 1: next to a multiple of the true pi/2 (the x87's 66 bits show)
					{ const double k = (double)(1 + (q >> 44)); const double x = k * 1.5707963267948966; one(sign * doubleOf(bitsOf(x) + (int64_t)(q2 >> 8) % 9 - 4), s[1]); }
					{ const double k = (double)(1 + (q >> 12)); const double x = k * 1.5707963267948966; one(sign * doubleOf(bitsOf(x) + (int64_t)(q2 >> 8) % 9 - 4), s[2]); }
					one(sign * (double)(q >> 11) * 0x1p-50, s[3]);
					one(sign * ldexp((double)(q >> 11 | 1ULL << 52), -52 + 20 + (int)(q2 >> 8) % 43), s[4]);
					{ const double k = (double)(1 + (q >> 40)) + 0.5; const double x = k * 1.5707963267948966; one(sign * doubleOf(bitsOf(x) + (int64_t)(q2 >> 8) % 65 - 32), s[5]); }
				}
				std::lock_guard<std::mutex> g(lock);
				for (int d = 0; d < 6; ++d) for (int i = 0; i < 3; ++i) total[d][i].merge(s[d][i]);
			});
		for (auto &t : pool) t.join();
		for (int d = 0; d < 6; ++d) { printf("-- doubles: %s\n", names[d]); for (int i = 0; i < 3; ++i) total[d][i].print(); }
	}
	else if (!strcmp(mode, "atan"))
	{
		const uint64_t n = argc > 2 ? strtoull(argv[2], 0, 0) : 10000000;
		const int threads = argc > 3 ? atoi(argv[3]) : 8;
		const char *names[9] = { "any two floats", "exponents within 3", "at the interval limits", "multiples of 1/8 below 4096", "float(sin), float(cos) of a float", "tiny quotient (float denormal result)", "doubles, any", "doubles, exponents within 3", "a float and a double" };
		Stat total[9];
		for (int d = 0; d < 9; ++d) total[d].name = names[d];
		std::vector<std::thread> pool;
		for (int t = 0; t < threads; ++t)
			pool.emplace_back([&, t] {
				Stat s[9];
				uint64_t state = 0x61746e + t * 7919;
				static const double limits[4] = { 0.4375, 0.6875, 1.1875, 2.4375 };
				for (uint64_t i = 0; i < n; ++i)
				{
					const uint64_t q = next(&state), q2 = next(&state);
					float y, x;
					y = floatOf((uint32_t)q); x = floatOf((uint32_t)(q >> 32));
					if (y == y && x == x) s[0].add(y, x, rts_vc6_trig::fpatan(y, x), x87Atan2(y, x));
					y = floatOf(((uint32_t)q & 0x807fffffu) | (uint32_t)(120 + (q2 & 3)) << 23); x = floatOf(((uint32_t)(q >> 32) & 0x807fffffu) | (uint32_t)(120 + ((q2 >> 2) & 3)) << 23);
					s[1].add(y, x, rts_vc6_trig::fpatan(y, x), x87Atan2(y, x));
					x = floatOf(((uint32_t)(q >> 32) & 0x807fffffu) | 127u << 23); y = floatOf(bitsOf((float)(limits[q2 & 3] * fabs((double)x))) + (uint32_t)((q2 >> 2) % 5) - 2);
					if (q2 & 0x100) y = -y;
					if (q2 & 0x200) { float w = x; x = y; y = w; }
					s[2].add(y, x, rts_vc6_trig::fpatan(y, x), x87Atan2(y, x));
					y = (float)((int)(q & 0xffff) - 32768) * 0.125f; x = (float)((int)((q >> 16) & 0xffff) - 32768) * 0.125f;
					s[3].add(y, x, rts_vc6_trig::fpatan(y, x), x87Atan2(y, x));
					{ const float a = (float)((double)(int64_t)(q >> 11) * 0x1p-53 * 8.0 - 4.0); y = rts_vc6_trig::sinFloat(a); x = rts_vc6_trig::cosFloat(a); s[4].add(y, x, rts_vc6_trig::fpatan(y, x), x87Atan2(y, x)); }
					y = floatOf(((uint32_t)q & 0x807fffffu) | (uint32_t)(1 + (q2 & 31)) << 23); x = floatOf(((uint32_t)(q >> 32) & 0x807fffffu) | (uint32_t)(190 + ((q2 >> 5) & 63)) << 23);
					s[5].add(y, x, rts_vc6_trig::fpatan(y, x), x87Atan2(y, x));
					double yd = doubleOf(q), xd = doubleOf(q2);
					if (yd == yd && xd == xd) s[6].add(yd, xd, rts_vc6_trig::fpatan(yd, xd), x87Atan2(yd, xd));
					yd = doubleOf((q & 0x800fffffffffffffULL) | (uint64_t)(1020 + (q2 & 3)) << 52); xd = doubleOf((q2 & 0x800fffffffffffffULL) | (uint64_t)(1020 + ((q >> 52) & 3)) << 52);
					s[7].add(yd, xd, rts_vc6_trig::fpatan(yd, xd), x87Atan2(yd, xd));
					s[8].add(yd, 1.0, rts_vc6_trig::fpatan(yd, 1.0), x87Atan2(yd, 1.0));
				}
				std::lock_guard<std::mutex> g(lock);
				for (int d = 0; d < 9; ++d) total[d].merge(s[d]);
			});
		for (auto &t : pool) t.join();
		for (int d = 0; d < 9; ++d) total[d].print();
	}
	else if (!strcmp(mode, "mul24"))
	{
		const uint64_t n = argc > 2 ? strtoull(argv[2], 0, 0) : 10000000;
		const int threads = argc > 3 ? atoi(argv[3]) : 8;
		const char *names[4] = { "a * fsin(t)", "a * fcos(t)", "a + fsin(t)", "1 - fcos(t)" };
		uint64_t apart[4] = {}, count[4] = {};
		std::vector<std::pair<float,float>> ex[4];
		std::vector<std::thread> pool;
		for (int t = 0; t < threads; ++t)
			pool.emplace_back([&, t] {
				uint64_t state = 0x6d756c + t * 104729, bad[4] = {};
				std::vector<std::pair<float,float>> e[4];
				for (uint64_t i = 0; i < n; ++i)
				{
					const uint64_t q = next(&state), q2 = next(&state);
					const float angle = (float)((double)(int64_t)(q >> 11) * 0x1p-53 * 8.0 - 4.0);
					const float a = floatOf(((uint32_t)q2 & 0x807fffffu) | (uint32_t)(117 + ((q2 >> 32) % 20)) << 23);
					for (int op = 0; op < 4; ++op)
						if (bitsOf(x87Mul24(a, angle, op)) != bitsOf(emuMul24(a, angle, op))) { ++bad[op]; if (e[op].size() < 4) e[op].push_back({a, angle}); }
				}
				std::lock_guard<std::mutex> g(lock);
				for (int op = 0; op < 4; ++op) { apart[op] += bad[op]; count[op] += n; for (auto &p : e[op]) if (ex[op].size() < 6) ex[op].push_back(p); }
			});
		for (auto &t : pool) t.join();
		for (int op = 0; op < 4; ++op)
		{
			printf("%-14s %llu of %llu floats apart from the x87 at 24 bits\n", names[op], (unsigned long long)apart[op], (unsigned long long)count[op]);
			for (auto &p : ex[op]) printf("    a=%a t=%a: x87 %08x, VC6Trig %08x\n", p.first, p.second, bitsOf(x87Mul24(p.first, p.second, op)), bitsOf(emuMul24(p.first, p.second, op)));
		}
	}
	return 0;
}
