// Review of batch 53: what the simulation gets from the system's libm.
//
// The native engine computes its float trigonometry as the C library's double
// function of the float, rounded to float ((float)sin((double)x), wwmath.h,
// Lib/Trig.cpp), and at the "unrounded" sites of Lib/VC6Expr.h uses the double
// itself. Two machines stay in sync only when their libms agree: for the
// rounded sites in the float result, for the unrounded ones in every bit of
// the double. This program prints what one machine's libm gives, in a form
// two machines can compare:
//
//   libm_probe exhaustive [THREADS]   sin, cos, tan, atan of every finite float:
//       per function and binade a hash of the float results, a hash of the
//       double results, and the "hard" inputs: those whose double lies within 4
//       units in its last place of where the rounding to float turns.
//   libm_probe sample [THREADS]       every 2^SHIFT-th input of the game's ranges
//       with the double's bits, for a check against exact arithmetic
//       (cr_check.py), and atan2 over pairs.
//   libm_probe atan2 [THREADS]        atan2 of 3 * 2^31 pairs: hashes and hard pairs.
//   libm_probe stret [THREADS]        macOS: __sincos_stret against sin and cos.
//   libm_probe gm [THREADS]           with -DHAVE_GAMEMATH: GameMath's gm_sin... against the libm's.
//
// Build: cc -O2 -ffp-contract=off -pthread libm_probe.c -lm -o libm_probe
// (the inputs are made with exact operations only, so they are the same
// everywhere; -ffp-contract=off keeps the unit vectors' x*x + y*y unfused).
// Output is deterministic and independent of THREADS.
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
// (<math.h> declares struct __double2 __sincos_stret(double): what Apple Clang
// calls for a sin and a cos of one argument. sin and cos are called through
// volatile pointers below so that this file's own calls are not merged.)
static double (*volatile plainSin)(double) = sin;
static double (*volatile plainCos)(double) = cos;
#endif
#ifdef HAVE_GAMEMATH
double gm_sin(double), gm_cos(double), gm_tan(double), gm_atan(double), gm_atan2(double, double);
#endif

static inline uint64_t dbits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static inline double dfrom(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float ffrom(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline uint64_t mix(uint64_t h, uint64_t v)
{
	h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
	h *= 0xff51afd7ed558ccdULL;
	return h ^ (h >> 33);
}
static inline uint64_t splitmix(uint64_t *s)
{
	uint64_t z = (*s += 0x9e3779b97f4a7c15ULL);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}
// The smallest k in 1..4 such that the doubles k units below and above d (in
// magnitude) round to different floats; 0 when none: a libm whose result is
// within k units of this one may give another float.
static inline int hardness(double d)
{
	if (!(d - d == 0) || d == 0)
		return 0;
	const uint64_t u = dbits(d);
	if ((float)dfrom(u - 4) == (float)dfrom(u + 4))
		return 0;
	for (int k = 1; k < 4; ++k)
		if ((float)dfrom(u - k) != (float)dfrom(u + k))
			return k;
	return 4;
}

typedef double (*fn1)(double);
static const struct { const char *name; fn1 f; } F1[] = { { "sin", sin }, { "cos", cos }, { "tan", tan }, { "atan", atan } };
enum { NF1 = 4 };

struct hard { uint32_t x, y; uint64_t d; int k; };
struct job
{
	int fn, exp, sign;		// exhaustive: one binade (biased exponent) of one sign
	uint64_t hashF, hashD;
	struct hard *hard; int nhard, caphard;
	uint64_t n1, n2, n3;		// counters (mode dependent)
};
static void addHard(struct job *j, uint32_t x, uint32_t y, uint64_t d, int k)
{
	if (j->nhard == j->caphard)
	{
		j->caphard = j->caphard ? 2 * j->caphard : 16;
		j->hard = (struct hard *)realloc(j->hard, sizeof(struct hard) * j->caphard);
	}
	j->hard[j->nhard++] = (struct hard){ x, y, d, k };
}

static struct job *jobs; static int njobs; static int nextJob; static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void (*work)(struct job *);
static void *runner(void *unused)
{
	(void)unused;
	for (;;)
	{
		pthread_mutex_lock(&lock);
		const int i = nextJob < njobs ? nextJob++ : -1;
		pthread_mutex_unlock(&lock);
		if (i < 0)
			return NULL;
		work(&jobs[i]);
	}
}
static void runAll(int threads)
{
	pthread_t t[64];
	nextJob = 0;
	if (threads > 64) threads = 64;
	for (int i = 0; i < threads; ++i) pthread_create(&t[i], NULL, runner, NULL);
	for (int i = 0; i < threads; ++i) pthread_join(t[i], NULL);
}

// --- exhaustive -----------------------------------------------------------
static void workExhaustive(struct job *j)
{
	const fn1 f = F1[j->fn].f;
	const uint32_t base = ((uint32_t)j->sign << 31) | ((uint32_t)j->exp << 23);
	uint64_t hf = 0, hd = 0;
	for (uint32_t m = 0; m < (1u << 23); ++m)
	{
		const uint32_t xb = base | m;
		const double d = f((double)ffrom(xb));
		const float r = (float)d;
		hf = mix(hf, fbits(r));
		hd = mix(hd, dbits(d));
		const int k = hardness(d);
		if (k)
			addHard(j, xb, 0, dbits(d), k);
	}
	j->hashF = hf; j->hashD = hd;
}
static int exhaustive(int threads)
{
	njobs = NF1 * 2 * 255;
	jobs = (struct job *)calloc(njobs, sizeof(struct job));
	int n = 0;
	for (int fn = 0; fn < NF1; ++fn)
		for (int sign = 0; sign < 2; ++sign)
			for (int e = 0; e < 255; ++e)
				jobs[n++] = (struct job){ .fn = fn, .exp = e, .sign = sign };
	work = workExhaustive;
	runAll(threads);
	printf("# exhaustive: fn sign biased-exponent hash-of-floats hash-of-doubles hard-count\n");
	for (int i = 0; i < njobs; ++i)
		printf("E %s %d %d %016" PRIx64 " %016" PRIx64 " %d\n", F1[jobs[i].fn].name, jobs[i].sign, jobs[i].exp, jobs[i].hashF, jobs[i].hashD, jobs[i].nhard);
	printf("# hard inputs: fn x-bits double-bits k (the double is within k units of a float rounding boundary)\n");
	for (int i = 0; i < njobs; ++i)
		for (int h = 0; h < jobs[i].nhard; ++h)
			printf("H %s %08x %016" PRIx64 " %d\n", F1[jobs[i].fn].name, jobs[i].hard[h].x, jobs[i].hard[h].d, jobs[i].hard[h].k);
	return 0;
}

// --- pairs for atan2 ------------------------------------------------------
// Distribution 0: coordinates' differences, each -4096..4096 in steps of 2^-11.
// 1: those as unit vectors (sqrtf and divisions: exact operations).
// 2: a small y over a large x (angles near 0 and pi), y scaled by 2^-12.
// 3: differences on the pathfinder's grid: integers -512..512 times 10 or 5.
static inline void makePair(int dist, uint64_t r, float *y, float *x)
{
	const float a = (float)((int32_t)(r & 0xffffff) - (1 << 23)) * 0x1p-11f;
	const float b = (float)((int32_t)((r >> 24) & 0xffffff) - (1 << 23)) * 0x1p-11f;
	switch (dist)
	{
	case 0: *y = a; *x = b; break;
	case 1:
	{
		const float len = sqrtf(a * a + b * b);
		if (len == 0) { *y = 0; *x = 1; break; }
		*y = a / len; *x = b / len;
		break;
	}
	case 2: *y = a * 0x1p-12f; *x = b; break;
	default:
	{
		const int iy = (int)((r >> 4) % 1025) - 512, ix = (int)((r >> 20) % 1025) - 512;
		const float cell = (r & 1) ? 10.0f : 5.0f;
		*y = (float)iy * cell; *x = (float)ix * cell;
		break;
	}
	}
}
enum { NDIST = 4, CHUNK_BITS = 24, CHUNKS = 128 };	// 2^31 pairs per distribution
static void workAtan2(struct job *j)
{
	uint64_t seed = 0x5353000000000000ULL + ((uint64_t)j->fn << 32) + (uint64_t)j->exp;
	uint64_t hf = 0, hd = 0;
	for (uint32_t i = 0; i < (1u << CHUNK_BITS); ++i)
	{
		float y, x;
		makePair(j->fn, splitmix(&seed), &y, &x);
		const double d = atan2((double)y, (double)x);
		hf = mix(hf, fbits((float)d));
		hd = mix(hd, dbits(d));
		const int k = hardness(d);
		if (k)
			addHard(j, fbits(y), fbits(x), dbits(d), k);
#ifdef HAVE_GAMEMATH
		const double g = gm_atan2((double)y, (double)x);
		if (dbits(g) != dbits(d)) { ++j->n1; if ((float)g != (float)d) ++j->n2; }
#endif
	}
	j->hashF = hf; j->hashD = hd;
}
static int atan2Mode(int threads)
{
	njobs = NDIST * CHUNKS;
	jobs = (struct job *)calloc(njobs, sizeof(struct job));
	int n = 0;
	for (int d = 0; d < NDIST; ++d)
		for (int c = 0; c < CHUNKS; ++c)
			jobs[n++] = (struct job){ .fn = d, .exp = c };
	work = workAtan2;
	runAll(threads);
	printf("# atan2: distribution chunk hash-of-floats hash-of-doubles hard-count\n");
	uint64_t n1 = 0, n2 = 0;
	(void)n1; (void)n2;
	for (int i = 0; i < njobs; ++i)
	{
		printf("A %d %d %016" PRIx64 " %016" PRIx64 " %d\n", jobs[i].fn, jobs[i].exp, jobs[i].hashF, jobs[i].hashD, jobs[i].nhard);
		n1 += jobs[i].n1; n2 += jobs[i].n2;
	}
	printf("# hard pairs: y-bits x-bits double-bits k\n");
	for (int i = 0; i < njobs; ++i)
		for (int h = 0; h < jobs[i].nhard; ++h)
			printf("HA %d %08x %08x %016" PRIx64 " %d\n", jobs[i].fn, jobs[i].hard[h].x, jobs[i].hard[h].y, jobs[i].hard[h].d, jobs[i].hard[h].k);
#ifdef HAVE_GAMEMATH
	printf("# gm_atan2 against this libm's atan2, all pairs: doubles differ %" PRIu64 ", floats differ %" PRIu64 "\n", n1, n2);
#endif
	return 0;
}

// --- sample ---------------------------------------------------------------
// One-argument functions: the floats of 2^-12 <= |x| < 2^8 (20 binades, both
// signs) whose mixed bits end in SHIFT zero bits; atan2: the first 2^14 pairs of
// each distribution. Lines "S fn x-bits double-bits" and "SA dist y-bits x-bits double-bits".
enum { SAMPLE_SHIFT = 12 };
static int sample(void)
{
	printf("# sample: fn x-bits double-bits; atan2: dist y-bits x-bits double-bits\n");
	for (int fn = 0; fn < NF1; ++fn)
		for (int sign = 0; sign < 2; ++sign)
			for (int e = 127 - 12; e < 127 + 8; ++e)
				for (uint32_t m = 0; m < (1u << 23); ++m)
				{
					const uint32_t xb = ((uint32_t)sign << 31) | ((uint32_t)e << 23) | m;
					if (mix(0x53, xb) & ((1u << SAMPLE_SHIFT) - 1))
						continue;
					printf("S %s %08x %016" PRIx64 "\n", F1[fn].name, xb, dbits(F1[fn].f((double)ffrom(xb))));
				}
	for (int d = 0; d < NDIST; ++d)
	{
		uint64_t seed = 0x5353000000000000ULL + ((uint64_t)d << 32);
		for (int i = 0; i < (1 << 14); ++i)
		{
			float y, x;
			makePair(d, splitmix(&seed), &y, &x);
			printf("SA %d %08x %08x %016" PRIx64 "\n", d, fbits(y), fbits(x), dbits(atan2((double)y, (double)x)));
		}
	}
	return 0;
}

// --- __sincos_stret -------------------------------------------------------
#ifdef __APPLE__
static void workStret(struct job *j)
{
	const uint32_t base = ((uint32_t)j->sign << 31) | ((uint32_t)j->exp << 23);
	for (uint32_t m = 0; m < (1u << 23); ++m)
	{
		const double x = (double)ffrom(base | m);
		const struct __double2 r = __sincos_stret(x);
		if (dbits(r.__sinval) != dbits(plainSin(x)))
		{
			++j->n1;
			if ((float)r.__sinval != (float)plainSin(x)) { ++j->hashF; addHard(j, base | m, 0, dbits(r.__sinval), 3); }
			else if (j->nhard < 4) addHard(j, base | m, 0, dbits(r.__sinval), 1);
		}
		if (dbits(r.__cosval) != dbits(plainCos(x))) { ++j->n2; if (j->nhard < 4) addHard(j, base | m, 0, dbits(r.__cosval), 2); }
	}
	// and doubles that are no floats
	uint64_t seed = 0x7374726574000000ULL + base;
	for (uint32_t i = 0; i < (1u << 20); ++i)
	{
		const uint64_t r = splitmix(&seed);
		const double x = dfrom(((uint64_t)j->sign << 63) | ((uint64_t)(j->exp - 127 + 1023) << 52) | (r >> 12));
		const struct __double2 v = __sincos_stret(x);
		if (dbits(v.__sinval) != dbits(plainSin(x)) || dbits(v.__cosval) != dbits(plainCos(x))) ++j->n3;
	}
}
static int stret(int threads)
{
	njobs = 2 * 255;
	jobs = (struct job *)calloc(njobs, sizeof(struct job));
	int n = 0;
	for (int sign = 0; sign < 2; ++sign)
		for (int e = 0; e < 255; ++e)
			jobs[n++] = (struct job){ .exp = e, .sign = sign };
	work = workStret;
	runAll(threads);
	uint64_t n1 = 0, n2 = 0, n3 = 0, nf = 0;
	printf("# __sincos_stret against sin and cos: per binade, the first inputs whose doubles differ (FLOAT: the floats differ too)\n");
	for (int i = 0; i < njobs; ++i)
	{
		n1 += jobs[i].n1; n2 += jobs[i].n2; n3 += jobs[i].n3; nf += jobs[i].hashF;
		if (jobs[i].n1 || jobs[i].n2)
			printf("STB sign %d exponent %d: sin differs %" PRIu64 ", cos differs %" PRIu64 "\n", jobs[i].sign, jobs[i].exp, jobs[i].n1, jobs[i].n2);
		for (int h = 0; h < jobs[i].nhard; ++h)
		{
			const double x = (double)ffrom(jobs[i].hard[h].x);
			printf("ST %s x=%08x stret=%016" PRIx64 " plain=%016" PRIx64 "%s\n", jobs[i].hard[h].k == 2 ? "cos" : "sin", jobs[i].hard[h].x, jobs[i].hard[h].d,
				dbits(jobs[i].hard[h].k == 2 ? plainCos(x) : plainSin(x)), jobs[i].hard[h].k == 3 ? " FLOAT" : "");
		}
	}
	printf("# __sincos_stret against sin and cos, every finite float: sin's double differs %" PRIu64 " (the float too: %" PRIu64 "), cos's differs %" PRIu64 "; of %d random doubles, either differs %" PRIu64 "\n", n1, nf, n2, njobs << 20, n3);
	return 0;
}
#endif

// --- GameMath against the libm ---------------------------------------------
#ifdef HAVE_GAMEMATH
static const fn1 G1[] = { gm_sin, gm_cos, gm_tan, gm_atan };
static void workGm(struct job *j)
{
	const fn1 f = F1[j->fn].f, g = G1[j->fn];
	const uint32_t base = ((uint32_t)j->sign << 31) | ((uint32_t)j->exp << 23);
	for (uint32_t m = 0; m < (1u << 23); ++m)
	{
		const double x = (double)ffrom(base | m);
		const double a = f(x), b = g(x);
		if (dbits(a) != dbits(b))
		{
			++j->n1;
			if ((float)a != (float)b && !(a != a && b != b))
			{
				++j->n2;
				if (j->nhard < 8) addHard(j, base | m, 0, dbits(a), 0), addHard(j, base | m, 0, dbits(b), 0);
			}
		}
	}
}
static int gm(int threads)
{
	njobs = NF1 * 2 * 255;
	jobs = (struct job *)calloc(njobs, sizeof(struct job));
	int n = 0;
	for (int fn = 0; fn < NF1; ++fn)
		for (int sign = 0; sign < 2; ++sign)
			for (int e = 0; e < 255; ++e)
				jobs[n++] = (struct job){ .fn = fn, .exp = e, .sign = sign };
	work = workGm;
	runAll(threads);
	printf("# GameMath's double function against this libm's, every finite float: per function and range of binades,\n# inputs whose doubles differ, and whose floats differ\n");
	for (int fn = 0; fn < NF1; ++fn)
	{
		uint64_t all1 = 0, all2 = 0, game1 = 0, game2 = 0;
		for (int i = 0; i < njobs; ++i)
		{
			if (jobs[i].fn != fn) continue;
			all1 += jobs[i].n1; all2 += jobs[i].n2;
			if (jobs[i].exp >= 127 - 12 && jobs[i].exp < 127 + 8) { game1 += jobs[i].n1; game2 += jobs[i].n2; }
			for (int h = 0; h + 1 < jobs[i].nhard; h += 2)
				printf("G %s x=%08x libm=%016" PRIx64 " gm=%016" PRIx64 "\n", F1[fn].name, jobs[i].hard[h].x, jobs[i].hard[h].d, jobs[i].hard[h + 1].d);
		}
		printf("GM %s all: doubles %" PRIu64 " floats %" PRIu64 "; 2^-12..2^8: doubles %" PRIu64 " (of %u) floats %" PRIu64 "\n", F1[fn].name, all1, all2, game1, 2u * 20u << 23, game2);
	}
	return 0;
}
#endif

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "";
	const int threads = argc > 2 ? atoi(argv[2]) : 4;
	if (!strcmp(mode, "exhaustive")) return exhaustive(threads);
	if (!strcmp(mode, "atan2")) return atan2Mode(threads);
	if (!strcmp(mode, "sample")) return sample();
#ifdef __APPLE__
	if (!strcmp(mode, "stret")) return stret(threads);
#endif
#ifdef HAVE_GAMEMATH
	if (!strcmp(mode, "gm")) return gm(threads);
#endif
	fprintf(stderr, "usage: libm_probe exhaustive|atan2|sample|stret|gm [THREADS]\n");
	return 2;
}
