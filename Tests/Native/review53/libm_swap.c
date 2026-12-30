// Review of batch 53: the engine run with another libm under it, to see what a
// difference in the last bit of a double sine, cosine or arc tangent does to a
// game. A dyld interposer (macOS): build as a dylib, start the engine with
// DYLD_INSERT_LIBRARIES naming it (through libm_swap_run: /bin/sh drops DYLD_*
// variables) and RTS_LIBM_SWAP naming the mode:
//   identity   every call passed on (the control: the harness changes nothing)
//   gm         sin, cos, tan, atan, atan2 and __sincos_stret from GameMath's
//              fdlibm-derived double functions (another libm within 1 ulp)
//   stret      only __sincos_stret, answered with Apple's own sin and cos
//              (what the engine gets where a compiler does not merge the calls)
//   ulp-atan2  Apple's atan2 one unit in the last place up (every call, or with
//              RTS_LIBM_SWAP_RANGE="LO HI" only the calls LO <= n < HI of each
//              process, counted from 0: to find the one call that matters;
//              RTS_LIBM_SWAP_TRACE=N prints call N's arguments, result and
//              call stack to the log)
//   ulp-sin    Apple's sin and __sincos_stret's sine one unit up (every call)
// Counts calls and, in gm and stret, results that differ from Apple's, and
// prints them at exit to the file RTS_LIBM_SWAP_LOG names (appended).
// Every mode also logs ("NEAR fn args result distance") each result of Apple's
// that lies within 2 ulp of a double of the middle between two floats: there
// the float depends on the last bits of the double (another libm), and at
// distance 0 on whether the value is rounded once (x87: from the extended
// result) or twice (here: to a double, then to a float; cr_check.py hard).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <execinfo.h>
#include <unistd.h>
#include <fcntl.h>

double gm_sin(double), gm_cos(double), gm_tan(double), gm_atan(double), gm_atan2(double, double);

enum { IDENTITY, GM, STRET, ULP_ATAN2, ULP_SIN };
static int mode = -1;
static unsigned long long rangeLo = 0, rangeHi = ~0ULL, traceAt = ~0ULL;
static atomic_ullong calls[6], differ[6], differFloat[6];
static const char *names[6] = { "sin", "cos", "tan", "atan", "atan2", "sincos_stret" };

static void report(void)
{
	const char *path = getenv("RTS_LIBM_SWAP_LOG");
	FILE *f = path ? fopen(path, "a") : NULL;
	if (!f)
		return;
	fprintf(f, "libm_swap mode %d:", mode);
	for (int i = 0; i < 6; ++i)
		fprintf(f, " %s %llu calls, %llu doubles differ (%llu as floats)", names[i], (unsigned long long)calls[i], (unsigned long long)differ[i], (unsigned long long)differFloat[i]);
	fprintf(f, "\n");
	fclose(f);
}
__attribute__((constructor)) static void init(void)
{
	const char *m = getenv("RTS_LIBM_SWAP");
	mode = !m ? IDENTITY : !strcmp(m, "gm") ? GM : !strcmp(m, "stret") ? STRET : !strcmp(m, "ulp-atan2") ? ULP_ATAN2 : !strcmp(m, "ulp-sin") ? ULP_SIN : IDENTITY;
	const char *r = getenv("RTS_LIBM_SWAP_RANGE");
	if (r) sscanf(r, "%llu %llu", &rangeLo, &rangeHi);
	const char *t = getenv("RTS_LIBM_SWAP_TRACE");
	if (t) sscanf(t, "%llu", &traceAt);
	atexit(report);
}
static inline uint64_t bitsOf(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static inline double up(double d)
{
	if (!(d - d == 0) || d == 0) return d;
	uint64_t u = bitsOf(d) + 1; double r; memcpy(&r, &u, 8); return r;
}
static void near(int i, double y, double x, double r)
{
	const long long d = (long long)(bitsOf(r) & 0x1FFFFFFFULL) - 0x10000000LL;
	if (d < -2 || d > 2 || !(r - r == 0)) return;
	const char *path = getenv("RTS_LIBM_SWAP_LOG");
	const int fd = path ? open(path, O_WRONLY | O_APPEND | O_CREAT, 0644) : -1;
	if (fd < 0) return;
	dprintf(fd, "NEAR %s %016llx %016llx %016llx %+lld\n", names[i], (unsigned long long)bitsOf(y), (unsigned long long)bitsOf(x), (unsigned long long)bitsOf(r), d);
	if (d == 0)
	{
		void *frames[24];
		backtrace_symbols_fd(frames, backtrace(frames, 24), fd);
	}
	close(fd);
}
// RTS_LIBM_SWAP_TIE=1: a sine that is exactly the middle between two floats is
// returned one ulp nearer zero, so that its float is the other neighbour.
static double tie(double r)
{
	static int on = -1;
	if (on < 0) on = getenv("RTS_LIBM_SWAP_TIE") != NULL;
	if (!on || (bitsOf(r) & 0x1FFFFFFFULL) != 0x10000000ULL || !(r - r == 0)) return r;
	uint64_t u = bitsOf(r) - 1; double v; memcpy(&v, &u, 8); return v;
}
static inline double pick(int i, double apple, double other)
{
	atomic_fetch_add_explicit(&calls[i], 1, memory_order_relaxed);
	if (bitsOf(apple) != bitsOf(other) && !(apple != apple && other != other))
	{
		atomic_fetch_add_explicit(&differ[i], 1, memory_order_relaxed);
		if ((float)apple != (float)other) atomic_fetch_add_explicit(&differFloat[i], 1, memory_order_relaxed);
	}
	return other;
}
static void trace(unsigned long long n, double y, double x, double a)
{
	const char *path = getenv("RTS_LIBM_SWAP_LOG");
	const int fd = path ? open(path, O_WRONLY | O_APPEND | O_CREAT, 0644) : -1;
	if (fd < 0) return;
	float fy = (float)y, fx = (float)x; unsigned uy, ux; unsigned long long ua;
	memcpy(&uy, &fy, 4); memcpy(&ux, &fx, 4); memcpy(&ua, &a, 8);
	dprintf(fd, "TRACE atan2 call %llu: y=%a (float %08x%s) x=%a (float %08x%s) apple=%a (%016llx) float %a, one up float %a\n", n, y, uy, (double)fy == y ? "" : ", NOT a float",
		x, ux, (double)fx == x ? "" : ", NOT a float", a, ua, (double)(float)a, (double)(float)up(a));
	void *frames[24];
	backtrace_symbols_fd(frames, backtrace(frames, 24), fd);
	close(fd);
}
// (this image's own calls of sin, cos... are not interposed: they reach Apple's)
static double (*volatile appleSin)(double) = sin;
static double (*volatile appleCos)(double) = cos;

static double my_sin(double x) { const double a = appleSin(x); near(0, 0, x, a); return pick(0, a, mode == GM ? gm_sin(x) : mode == ULP_SIN ? up(a) : tie(a)); }
static double my_cos(double x) { const double a = appleCos(x); near(1, 0, x, a); return pick(1, a, mode == GM ? gm_cos(x) : a); }
static double my_tan(double x) { const double a = tan(x); return pick(2, a, mode == GM ? gm_tan(x) : a); }
static double my_atan(double x) { const double a = atan(x); return pick(3, a, mode == GM ? gm_atan(x) : a); }
static double my_atan2(double y, double x)
{
	const double a = atan2(y, x);
	const unsigned long long n = atomic_load_explicit(&calls[4], memory_order_relaxed);
	if (n == traceAt) trace(n, y, x, a);
	near(4, y, x, a);
	return pick(4, a, mode == GM ? gm_atan2(y, x) : mode == ULP_ATAN2 && n >= rangeLo && n < rangeHi ? up(a) : a);
}
static struct __double2 my_sincos_stret(double x)
{
	struct __double2 a = __sincos_stret(x);
	struct __double2 r = a;
	near(0, 1, x, a.__sinval); near(1, 1, x, a.__cosval);
	if (mode == GM) { r.__sinval = gm_sin(x); r.__cosval = gm_cos(x); }
	else if (mode == STRET) { r.__sinval = appleSin(x); r.__cosval = appleCos(x); }
	else if (mode == ULP_SIN) r.__sinval = up(a.__sinval);
	else r.__sinval = tie(a.__sinval);
	atomic_fetch_add_explicit(&calls[5], 1, memory_order_relaxed);
	if (bitsOf(a.__sinval) != bitsOf(r.__sinval) || bitsOf(a.__cosval) != bitsOf(r.__cosval))
	{
		atomic_fetch_add_explicit(&differ[5], 1, memory_order_relaxed);
		if ((float)a.__sinval != (float)r.__sinval || (float)a.__cosval != (float)r.__cosval) atomic_fetch_add_explicit(&differFloat[5], 1, memory_order_relaxed);
	}
	return r;
}

#define INTERPOSE(replacement, original) \
	__attribute__((used)) static const struct { const void *r; const void *o; } interpose_##original \
	__attribute__((section("__DATA,__interpose"))) = { (const void *)(unsigned long)&replacement, (const void *)(unsigned long)&original }
INTERPOSE(my_sin, sin);
INTERPOSE(my_cos, cos);
INTERPOSE(my_tan, tan);
INTERPOSE(my_atan, atan);
INTERPOSE(my_atan2, atan2);
INTERPOSE(my_sincos_stret, __sincos_stret);
