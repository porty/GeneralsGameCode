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

// native_vc6_crt_math: Lib/VC6CrtMath.h against the C runtime of a real Windows
// (batch 54). tools/vc6_crt_probe.c, built by VC6, ran on Windows 11 and wrote
// Data/vc6_crt_windows.txt, one line per command with a hash of the results; here
// the same source is compiled with the emulation in the runtime's place and
// must give the same lines: acos and asin as floats (of every 1021st float
// of |x| <= 1), pow as the whole double (the square of every 1021st positive float, 2^22
// pairs over all ranges), the special values of all three, and what the simulation takes
// from the C library as it is (floor, ceil, (long)). --full PROCESSES: every line of
// the file, i.e. every float (native_vc6_crt_math_full, label long).
// On x86 the arcs' doubles are also held to the CPU's own x87 (within 1 unit), and the
// emulation's operations to its operations.

#include "Lib/VC6CrtMath.h"

#include <cfloat>
#include <cmath>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// The probe, with the emulation as its runtime.
static void probeMode() {}
static double probeAcos(double x) { return rts_vc6_crt::acos(x); }
static double probeAsin(double x) { return rts_vc6_crt::asin(x); }
static double probePow(double x, double y) { return rts_vc6_crt::powUncached(x, y); }
static double probeFmod(double x, double y) { return fmod(x, y); }
#define PROBE_NO_MAIN
#define PROBE_MATH "Lib/VC6CrtMath.h"
#include "tools/vc6_crt_probe.c"

namespace
{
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
	default: __asm__ volatile("fnstcw %1\n\tfldcw %2\n\tfldl %3\n\tfsqrt\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(a)); break;
	}
	return r;
}

// acos and asin as Windows computes them, on this CPU.
__attribute__((noinline)) double x87Arc(bool sine, double x)
{
	unsigned short old;
	const unsigned short cw = 0x007f;
	double r;
#define ARC_SIDE "fnstcw %1\n\tfldcw %2\n\tfldl %3\n\tfld1\n\tfadd %%st(1)\n\tfld1\n\tfsub %%st(2)\n\tfmulp\n\tfsqrt\n\t"
	if (sine)
		__asm__ volatile(ARC_SIDE "fpatan\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(x) : "st", "st(1)", "st(2)", "st(3)");
	else
		__asm__ volatile(ARC_SIDE "fxch\n\tfpatan\n\tfstpl %0\n\tfldcw %1" : "=m"(r), "=m"(old) : "m"(cw), "m"(x) : "st", "st(1)", "st(2)", "st(3)");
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
	default: return rts_vc6_crt::sqrt24(a);
	}
}

float uni(float lo, float hi) { return lo + (hi - lo) * (float)((rnd() >> 8) * (1.0 / 16777216.0)); }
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

// The lines of Windows whose number is FIRST, FIRST + STRIDE...: how many differ here.
int judge(const std::vector<std::string> &lines, size_t first, size_t stride)
{
	int wrong = 0;
	for (size_t i = first; i < lines.size(); i += stride)
	{
		char command[256], out[256];
		snprintf(command, sizeof(command), "%s", lines[i].c_str());
		if (probeLine(command, out) != 0 || lines[i] != out)
		{
			printf("Windows: %s\nhere:    %s\n", lines[i].c_str(), out);
			++wrong;
		}
	}
	fflush(stdout);
	return wrong;
}
} // namespace

int main(int argc, char **argv)
{
	// vc6_crt_math DATA/vc6_crt_windows.txt [--full PROCESSES]
	const bool full = argc == 4 && strcmp(argv[2], "--full") == 0;
	if (argc != 2 && !full)
		return 2;
	std::vector<std::string> lines;
	FILE *f = fopen(argv[1], "r");
	if (!f)
		return 2;
	size_t arcs = 0, squares = 0;
	for (char line[256]; fgets(line, sizeof(line), f);)
	{
		line[strcspn(line, "\r\n")] = 0;
		unsigned e, sign, step;
		const bool arc = sscanf(line, "arc %u %u %u", &e, &sign, &step) == 3, square = !arc && sscanf(line, "square %u %u", &e, &step) == 2;
		if (line[0] == '#' || line[0] == 0 || (!full && (((arc || square) && step == 1) || (sscanf(line, "pow %u", &e) == 1 && e > 1))))
			continue;
		arcs += arc;
		squares += square;
		lines.push_back(line);
	}
	fclose(f);
	check(arcs == (full ? 512u : 256u) && squares == (full ? 510u : 255u) && lines.size() >= arcs + squares + 12, "the file has every exponent's arcs and squares, pow, the special values and the others");
	if (full)
	{
		const int processes = atoi(argv[3]);
		for (int k = 0; k < processes; ++k)
			if (fork() == 0)
				_exit(judge(lines, (size_t)k, (size_t)processes) != 0);
		int status, ended = 0, good = 0;
		while (wait(&status) > 0)
		{
			++ended;
			good += WIFEXITED(status) && WEXITSTATUS(status) == 0;
		}
		check(processes > 0 && ended == processes && good == processes, "every line of Windows");
		printf("%zu lines; %s\n", lines.size(), failures ? "FAILED" : "PASSED");
		return failures ? 1 : 0;
	}
	const int wrong = judge(lines, 0, 1);
	printf("%zu lines of Windows, %d differ here\n", lines.size(), wrong);
	check(wrong == 0, "acos, asin and pow give Windows' results");
	seed = 12345u;

	// By hand, Windows' values: most are others than Wine's (until batch 54) or than a
	// correctly rounded function's.
	check((float)rts_vc6_crt::acos((double)0.9949852f) == 0.10018957f, "acos(0.9949852f) is one float above the correctly rounded 0.10018956 (frame 2581 of 366648.rep)");
	check(rts_vc6_crt::pow(45.637268f, 2.0) == 0x1.045854p+11, "pow(45.637268f, 2)");
	check((float)rts_vc6_crt::acos(0x1.110b46p-26) == 0x1.921fb4p+0f, "acos(0x1.110b46p-26f) is rounded twice, to a double and to a float");
	check(rts_vc6_crt::acos(-1.0) == 3.141592653589793 && rts_vc6_crt::acos(1.0) == 0.0 && rts_vc6_crt::pow(3.0, 0.0) == 1.0, "acos(-1), acos(1), pow(3, 0)");
	check(same(rts_vc6_crt::asin(-0.0), -0.0), "asin(-0) is -0");
	check(same(rts_vc6_crt::add(-0.0, -0.0), -0.0) && same(rts_vc6_crt::add(-0.0, 0.0), 0.0), "-0 + -0 is -0, -0 + 0 is +0");
	check(rts_vc6_crt::pow(2.0, 1000.0) == 0x1p1000 && rts_vc6_crt::pow(2.0, -1000.0) == 0x1p-1000, "pow(2, +-1000) is 2^+-1000");
	check(rts_vc6_crt::sqrt24(1e100) == 0x1.11b0ecp+166, "sqrt(1e100) is 1e50 rounded to 24 bits");

	// The operations and the root against the x87 (precision 24, stored to a
	// double): operands over all of double's range, subnormals, cancellations.
#if RTS_HAVE_X87
	{
		static const char *const names[3] = {"add", "mul", "sqrt"};
		long wrong[3] = {0, 0, 0};
		for (int i = 0; i < 2000000; ++i)
		{
			const int op = i % 3, mode = (i >> 2) % 3;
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
			if (op == 2)
				a = fabs(a);
			const double r = x87(op, a, b), e = emulated(op, a, b);
			if (!same(r, e) && wrong[op]++ < 3)
				printf("%s(%a, %a): x87 %a, emulated %a\n", names[op], a, b, r, e);
		}
		const double special[][2] = {{-0.0, -0.0}, {0.0, -0.0}, {1.0, 1e40}, {1e100, 3.0}, {0x1p1009, 0x1p-9}, {0x1p-1022, 0x1p-22}, {0x1.fffffep127, 2.0}, {0x1.ffffffp1023, 1.0}, {1e-300, 1e300}, {0x1.2f66fdfffffffp+1022, -0x1.fffffffffffffp+1023}, {-0x1.2f66fdfffffffp+1022, 0x1.fffffffffffffp+1023}, {0x1p+1023, -0x1.fffffffffffffp+1023}};
		for (const auto &p : special)
			for (int op = 0; op < 3; ++op)
			{
				const double a = (op == 2 && p[0] < 0) ? -p[0] : p[0];
				if (!same(x87(op, a, p[1]), emulated(op, a, p[1])) && wrong[op]++ < 6)
					printf("%s(%a, %a): x87 %a, emulated %a\n", names[op], a, p[1], x87(op, a, p[1]), emulated(op, a, p[1]));
			}
		printf("against the x87: add %ld, mul %ld, sqrt %ld wrong of 666,667 each\n", wrong[0], wrong[1], wrong[2]);
		check(wrong[0] + wrong[1] + wrong[2] == 0, "add, mul and sqrt24 equal the x87's at precision 24");
	}
#else
	printf("against the x87: not an x86 host, not checked\n");
#endif

	// The arcs' doubles against this CPU's: at most one unit apart (Windows' floats are pinned above).
#if RTS_HAVE_X87
	{
		long apart = 0, wrongArcs = 0;
		for (int i = 0; i < 400000; ++i)
		{
			float x = (i & 2) ? uni(-1.0f, 1.0f) : fl(rnd() & 0xbf7fffffu);
			const double r = x87Arc((i & 1) != 0, x), e = (i & 1) ? rts_vc6_crt::asin(x) : rts_vc6_crt::acos(x);
			const int64_t units = (int64_t)(rts_vc6_crt::bitsOf(r) - rts_vc6_crt::bitsOf(e));
			apart += units != 0;
			if ((units > 1 || units < -1) && wrongArcs++ < 3)
				printf("%s(%a): x87 %a, emulated %a\n", (i & 1) ? "asin" : "acos", (double)x, r, e);
		}
		printf("the arcs' doubles against the x87: %ld of 400,000 one unit apart\n", apart);
		check(wrongArcs == 0 && apart < 4000, "acos and asin are the x87's doubles, or next to them for fewer than 1%");
	}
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
