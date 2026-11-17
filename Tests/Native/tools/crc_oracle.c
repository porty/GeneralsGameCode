/*
 * crc_oracle: tests hypotheses about a recorded logic CRC against the words a
 * native build fed into its own CRC of the same frame (docs/headless-milestone.md,
 * batch 25). The words come from Common/CRCWordDump.h (RTS_CRC_DUMP_PREFIX,
 * RTS_CRC_DUMP_FRAME); the recorded value from the replay ("crc check: ...
 * recorded X" with RTS_REPLAY_CRC_LOG=1).
 *
 * XferCRC adds each word w as crc = rotl(crc, 1) + w (mod 2^32), starting at 0;
 * getCRC returns the byte-swapped state. Each step can be undone
 * (crc = rotr(next - w)), so running forwards from 0 and backwards from the
 * recorded value gives, for every position k, the one word that would make the
 * whole CRC equal the recorded one if every other word stayed as native has it.
 *
 *   crc_oracle single WORDS TARGET [MAXDELTA]
 *       every position whose required word is within MAXDELTA (default 4096) of
 *       native's, as an integer or as float ulps, or 1-2 bits away
 *   crc_oracle seed WORDS CTX TARGET [MAXCALLS]
 *       the seed word the recorded CRC requires (everything else as native) and
 *       whether any logic RNG state within MAXCALLS (default 20000000) calls of
 *       the replay's base seed has that CRC
 *   crc_oracle object WORDS CTX TARGET RANGE OFFSET...
 *       for every object block, every combination of -RANGE..RANGE ulps on the
 *       words at the given offsets within the block (0 is the status byte,
 *       1..12 the transform rows, 4/8/12 the translation, 13 the ID)
 *   crc_oracle selftest DIR
 *       checks the three searches on a synthetic stream, and leaves it in DIR
 *       (selftest.words, selftest.ctx) with the three perturbed CRCs
 *       (selftest.targets: "single X", "object X", "seed X") for running the
 *       modes above on (Tests/Native/crc_oracle_test.sh)
 *
 * TARGET is the recorded CRC as printed (getCRC's byte order). A hit is only as
 * good as the chance of a false one, which each mode prints.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t U;

static U rotl(U x) { return (x << 1) | (x >> 31); }
static U rotr(U x) { return (x >> 1) | (x << 31); }
static U bswap(U x) { return (x >> 24) | ((x >> 8) & 0xFF00u) | ((x << 8) & 0xFF0000u) | (x << 24); }

typedef struct { U *w; long n; } Stream;

static int loadWords(const char *path, Stream *s)
{
	FILE *f = fopen(path, "rb");
	if (!f) { perror(path); return 0; }
	fseek(f, 0, SEEK_END);
	long bytes = ftell(f);
	rewind(f);
	s->n = bytes / 4;
	s->w = (U *)malloc((size_t)(s->n + 1) * 4);
	long got = s->w ? (long)fread(s->w, 4, (size_t)s->n, f) : -1;
	fclose(f);
	if (got != s->n) { fprintf(stderr, "%s: short read\n", path); free(s->w); s->w = NULL; return 0; }
	return 1;
}

/* f[i]: state before word i (f[0] = 0); b[i]: state before word i that ends at
   the target. */
static void prefixes(const Stream *s, U target, U **fOut, U **bOut)
{
	U *f = (U *)malloc((size_t)(s->n + 1) * 4), *b = (U *)malloc((size_t)(s->n + 1) * 4);
	f[0] = 0;
	for (long i = 0; i < s->n; ++i) f[i + 1] = rotl(f[i]) + s->w[i];
	b[s->n] = bswap(target);
	for (long i = s->n - 1; i >= 0; --i) b[i] = rotr(b[i + 1] - s->w[i]);
	*fOut = f;
	*bOut = b;
}

static int popcount(U x) { int c = 0; while (x) { x &= x - 1; ++c; } return c; }

/* The words are the byte-swapped values (htobe of little-endian memory). */
static long singleSearch(const Stream *s, U target, long maxDelta, int quiet)
{
	U *f, *b;
	prefixes(s, target, &f, &b);
	if (!quiet)
		printf("native %08X recorded %08X, %ld words\n", bswap(f[s->n]), target, s->n);
	long hits = 0;
	for (long k = 0; k < s->n; ++k)
	{
		U need = b[k + 1] - rotl(f[k]);
		if (need == s->w[k]) continue;
		U v = bswap(s->w[k]), vn = bswap(need);
		long long d = (long long)(int32_t)(vn - v);
		int flips = popcount(v ^ vn);
		if (d >= -maxDelta && d <= maxDelta) ++hits;
		else if (flips <= 2) ++hits;
		else continue;
		if (!quiet)
			printf("hit: word %ld native %08X needed %08X (delta %lld, %d bits)\n", k, v, vn, d, flips);
	}
	if (!quiet)
		printf("%ld hit(s); expected false hits about %.3g\n", hits,
			(double)s->n * (2.0 * maxDelta + 1 + 32 + 496) / 4294967296.0);
	free(f);
	free(b);
	return hits;
}

/* Logic RNG (Core/GameEngine/Source/Common/RandomValue.cpp). */
static void seedRandom(U seed, U s[6])
{
	U ax = seed + 0xf22d0e56u;
	s[0] = ax; ax += 0x883126e9u - 0xf22d0e56u;
	s[1] = ax; ax += 0xc624dd2fu - 0x883126e9u;
	s[2] = ax; ax += 0x0702c49cu - 0xc624dd2fu;
	s[3] = ax; ax += 0x9e353f7du - 0x0702c49cu;
	s[4] = ax; ax += 0x6fdf3b64u - 0x9e353f7du;
	s[5] = ax;
}
#define ADC(SUM, A, B, C) SUM = (A) + (B) + (C); C = ((SUM < (A)) || (SUM < (B)))
static void randomStep(U s[6])
{
	U ax, c = 0;
	ADC(ax, s[5], s[4], c); s[4] = ax;
	ADC(ax, ax, s[3], c); s[3] = ax;
	ADC(ax, ax, s[2], c); s[2] = ax;
	ADC(ax, ax, s[1], c); s[1] = ax;
	ADC(ax, ax, s[0], c); s[0] = ax;
	if (!++s[5]) if (!++s[4]) if (!++s[3]) if (!++s[2]) if (!++s[1]) ++s[0];
}
static U seedCRC(const U s[6])
{
	/* CRC::computeCRC over the six words' bytes (little-endian memory). */
	U c = 0;
	for (int i = 0; i < 6; ++i)
		for (int j = 0; j < 4; ++j)
		{
			U hi = c >> 31;
			c = (c << 1) + ((s[i] >> (8 * j)) & 0xFF) + hi;
		}
	return c;
}

static int findMark(const char *ctx, const char *prefix, long *pos, char *rest, size_t restSize)
{
	FILE *f = fopen(ctx, "r");
	if (!f) { perror(ctx); return 0; }
	char line[1024];
	int found = 0;
	while (fgets(line, sizeof line, f))
	{
		char *sp = strchr(line, ' ');
		if (!sp) continue;
		if (strncmp(sp + 1, prefix, strlen(prefix)) == 0)
		{
			*pos = strtol(line, NULL, 10);
			snprintf(rest, restSize, "%s", sp + 1 + strlen(prefix));
			found = 1;
			break;
		}
	}
	fclose(f);
	return found;
}

static int seedSearch(const Stream *s, const char *ctx, U target, long maxCalls)
{
	long pos;
	char rest[512];
	unsigned base, nativeCRC;
	if (!findMark(ctx, "seed base ", &pos, rest, sizeof rest) || sscanf(rest, "%x crc %x", &base, &nativeCRC) != 2 ||
		pos < 0 || pos >= s->n)
	{
		fprintf(stderr, "%s: no seed marker\n", ctx);
		return 2;
	}
	U *f, *b;
	prefixes(s, target, &f, &b);
	U need = bswap(b[pos + 1] - rotl(f[pos]));
	printf("seed word %ld: native %08X, the recorded CRC needs %08X\n", pos, nativeCRC, need);
	U st[6];
	seedRandom(base, st);
	long nativeAt = -1, needAt = -1;
	for (long k = 0; k <= maxCalls && (nativeAt < 0 || needAt < 0); ++k)
	{
		U c = seedCRC(st);
		if (c == nativeCRC && nativeAt < 0) nativeAt = k;
		if (c == need && needAt < 0) needAt = k;
		randomStep(st);
	}
	printf("native's seed state: %ld logic random call(s) after the base seed %08X\n", nativeAt, base);
	if (needAt >= 0)
		printf("HIT: the needed seed state is %ld call(s) after the base seed\n", needAt);
	else
		printf("no state within %ld calls of the base seed has the needed seed CRC\n", maxCalls);
	free(f);
	free(b);
	return needAt >= 0 ? 0 : 1;
}

static long objectSearch(const Stream *s, const char *ctx, U target, int range, const int *offsets, int count, int quiet)
{
	FILE *cf = fopen(ctx, "r");
	if (!cf) { perror(ctx); return -1; }
	U *f, *b;
	prefixes(s, target, &f, &b);
	long combos = 1;
	for (int i = 0; i < count; ++i) combos *= 2 * range + 1;
	char line[1024];
	long objects = 0, hits = 0;
	while (fgets(line, sizeof line, cf))
	{
		long pos;
		unsigned id;
		char name[256];
		if (sscanf(line, "%ld object %u %255s", &pos, &id, name) != 3) continue;
		++objects;
		long first = pos + offsets[0], last = pos + offsets[count - 1];
		if (last >= s->n) continue;
		for (long c = 0; c < combos; ++c)
		{
			long cc = c;
			int d[16], zero = 1;
			for (int i = 0; i < count; ++i) { d[i] = (int)(cc % (2 * range + 1)) - range; cc /= 2 * range + 1; if (d[i]) zero = 0; }
			if (zero) continue;
			U st = f[first];
			int k = 0;
			for (long p = first; p <= last; ++p)
			{
				U w = s->w[p];
				if (k < count && p == pos + offsets[k]) { w = bswap(bswap(w) + (U)d[k]); ++k; }
				st = rotl(st) + w;
			}
			if (st == b[last + 1])
			{
				++hits;
				if (!quiet)
				{
					printf("HIT: object %u %s deltas", id, name);
					for (int i = 0; i < count; ++i) printf(" %+d", d[i]);
					printf("\n");
				}
			}
		}
	}
	fclose(cf);
	if (!quiet)
		printf("%ld object(s), %ld combination(s) each, %ld hit(s); expected false hits about %.3g\n",
			objects, combos, hits, (double)objects * combos / 4294967296.0);
	free(f);
	free(b);
	return hits;
}

static U finalCRC(const Stream *s)
{
	U c = 0;
	for (long i = 0; i < s->n; ++i) c = rotl(c) + s->w[i];
	return bswap(c);
}

static int selftest(const char *dir)
{
	char ctx[4096], words[4096], targets[4096];
	snprintf(ctx, sizeof(ctx), "%s/selftest.ctx", dir);
	snprintf(words, sizeof(words), "%s/selftest.words", dir);
	snprintf(targets, sizeof(targets), "%s/selftest.targets", dir);
	FILE *cf = fopen(ctx, "w");
	if (!cf) { perror(ctx); return 2; }
	Stream s;
	s.n = 4000;
	s.w = (U *)malloc((size_t)s.n * 4);
	U x = 12345;
	for (long i = 0; i < s.n; ++i) { x = x * 1103515245u + 12345u; s.w[i] = x; }
	/* 100 "objects" of 20 words from word 1000, and a seed word at 3500. */
	for (int o = 0; o < 100; ++o) fprintf(cf, "%d object %d Thing%d\n", 1000 + 20 * o, o + 1, o);
	U st[6];
	seedRandom(0x1234u, st);
	for (int k = 0; k < 77; ++k) randomStep(st);
	fprintf(cf, "3500 seed base 00001234 crc %08X\n", seedCRC(st));
	s.w[3500] = bswap(seedCRC(st));
	fclose(cf);
	FILE *wf = fopen(words, "wb"), *tf = fopen(targets, "w");
	if (!wf || !tf || fwrite(s.w, 4, (size_t)s.n, wf) != (size_t)s.n) { perror(words); return 2; }
	fclose(wf);
	int fail = 0;

	/* single: one word 3 ulps off */
	Stream t = s;
	t.w = (U *)malloc((size_t)s.n * 4);
	memcpy(t.w, s.w, (size_t)s.n * 4);
	t.w[2222] = bswap(bswap(t.w[2222]) + 3);
	U target = finalCRC(&t);
	if (singleSearch(&s, target, 16, 1) < 1) { fprintf(stderr, "selftest: single missed\n"); fail = 1; }
	fprintf(tf, "single %08X\n", target);

	/* object: object 42's translation x and z off by -2 and +1 */
	memcpy(t.w, s.w, (size_t)s.n * 4);
	long base = 1000 + 20 * 41;
	t.w[base + 4] = bswap(bswap(t.w[base + 4]) - 2);
	t.w[base + 12] = bswap(bswap(t.w[base + 12]) + 1);
	target = finalCRC(&t);
	int offs[3] = { 4, 8, 12 };
	if (objectSearch(&s, ctx, target, 3, offs, 3, 1) < 1) { fprintf(stderr, "selftest: object missed\n"); fail = 1; }
	fprintf(tf, "object %08X\n", target);

	/* seed: the state five calls further on */
	memcpy(t.w, s.w, (size_t)s.n * 4);
	for (int k = 0; k < 5; ++k) randomStep(st);
	t.w[3500] = bswap(seedCRC(st));
	target = finalCRC(&t);
	if (seedSearch(&s, ctx, target, 1000) != 0) { fprintf(stderr, "selftest: seed missed\n"); fail = 1; }
	fprintf(tf, "seed %08X\n", target);
	fclose(tf);

	free(t.w);
	free(s.w);
	printf("crc_oracle selftest: %s\n", fail ? "FAIL" : "PASS");
	return fail;
}

int main(int argc, char **argv)
{
	if (argc >= 3 && strcmp(argv[1], "selftest") == 0)
		return selftest(argv[2]);
	Stream s;
	int status;
	if (argc >= 4 && strcmp(argv[1], "single") == 0)
	{
		if (!loadWords(argv[2], &s)) return 2;
		singleSearch(&s, (U)strtoul(argv[3], NULL, 16), argc > 4 ? atol(argv[4]) : 4096, 0);
		free(s.w);
		return 0;
	}
	if (argc >= 5 && strcmp(argv[1], "seed") == 0)
	{
		if (!loadWords(argv[2], &s)) return 2;
		status = seedSearch(&s, argv[3], (U)strtoul(argv[4], NULL, 16), argc > 5 ? atol(argv[5]) : 20000000);
		free(s.w);
		return status;
	}
	if (argc >= 7 && strcmp(argv[1], "object") == 0)
	{
		if (!loadWords(argv[2], &s)) return 2;
		int offsets[16], count = argc - 6;
		if (count > 16) count = 16;
		for (int i = 0; i < count; ++i) offsets[i] = atoi(argv[6 + i]);
		status = objectSearch(&s, argv[3], (U)strtoul(argv[4], NULL, 16), atoi(argv[5]), offsets, count, 0) < 0 ? 2 : 0;
		free(s.w);
		return status;
	}
	fprintf(stderr, "usage: see the comment at the top of crc_oracle.c\n");
	return 2;
}
