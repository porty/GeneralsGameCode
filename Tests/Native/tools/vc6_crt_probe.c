/* vc6_crt_probe.c: what the C runtime gives the VC6 build for acos, asin, pow,
   fmod, floor, ceil and (long) under the game's FPU mode (setFPMode: precision
   control 24 bits, round to nearest): _CIacos, _CIasin, _CIpow, _CIfmod, floor,
   ceil and _ftol of the system's MSVCRT.DLL. One source, three builds:

     Windows    cl /nologo /O2 /MD vc6_crt_probe.c             (VC6, C:\dev\vc6.cmd
                of scripts/windows-vm/setup.ps1; also run it under Wine)
     the x87    cc -O2 -DPROBE_X87 vc6_crt_probe.c -lm         (any x86 machine: the
                instructions Windows uses, on that machine's CPU)
     the port   native_vc6_crt_math includes it with PROBE_MATH naming a header
                (Lib/VC6CrtMath.h behind the same names)

   Each command prints its arguments and a hash of the results, so that a line
   of one build can be compared with another's:

     arc E SIGN STEP     acos and asin, as floats, of every STEPth float with
                         exponent field E (127: 1.0 only) and that sign
     arcd E SIGN STEP    the same as doubles
     square E STEP       pow(x, 2) of every STEPth positive float
     pow SEED            pow of 2^22 pairs: any two floats; x in 0..100 with y in
                         -4..4; x next to 1 with results to 2^+-2048; x of any
                         exponent with y in -16..16
     other SEED FN       FN 0 floor, 1 ceil, 2 fmod, 3 (long) of 2^22 arguments
     special FN          FN 0 acos, 1 asin, 2 pow: 43 values (zeros, infinities,
                         NaNs, limits), pow of each pair
     table               the values behind "special", in full, with the others
     file FILE           runs the commands in FILE, one per line (what follows a
                         "=" is left out: Data/vc6_crt_windows.txt can be given)
     cw                  the x87 control word at start, after _fpreset and in the
                         game's mode (Windows builds)

   Tests/Native/Data/vc6_crt_windows.txt has the lines of a real Windows 11. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <float.h>
#include <string.h>
typedef unsigned int U;

#if defined(PROBE_MATH)
#include PROBE_MATH
#elif defined(PROBE_X87)
static void probeMode(void) { unsigned short c = 0x7f; __asm__ volatile("fldcw %0" : : "m"(c)); }
#define ARC_SIDE "fldl %1\n fld1\n fadd %%st(1)\n fld1\n fsub %%st(2)\n fmulp\n fsqrt\n" /* x, then sqrt((1 + x) * (1 - x)) */
static double probeAcos(double x) { double r; __asm__ volatile(ARC_SIDE "fxch\n fpatan\n fstpl %0" : "=m"(r) : "m"(x) : "st", "st(1)", "st(2)", "st(3)"); return r; }
static double probeAsin(double x) { double r; __asm__ volatile(ARC_SIDE "fpatan\n fstpl %0" : "=m"(r) : "m"(x) : "st", "st(1)", "st(2)", "st(3)"); return r; }
/* The plain sequence; Windows' special cases and its cut-off subnormals are not the x87's. */
static double probePow(double x, double y)
{
	double r, ax = fabs(x);
	__asm__ volatile("fldl %1\n fldl %2\n fyl2x\n fld %%st(0)\n frndint\n fsubr %%st, %%st(1)\n fxch\n f2xm1\n fld1\n faddp\n fscale\n fstpl %0\n fstp %%st(0)"
		: "=m"(r) : "m"(y), "m"(ax) : "st", "st(1)", "st(2)", "st(3)");
	return (x < 0 && fmod(y, 2) != 0) ? -r : r;
}
static double probeFmod(double x, double y) { return fmod(x, y); }
#else
#define probeAcos(x) acos(x)
#define probeAsin(x) asin(x)
#define probePow(x, y) pow(x, y)
#define probeFmod(x, y) fmod(x, y)
static void probeMode(void)
{
	U cur, nv;
	_fpreset(); cur = _statusfp(); nv = (cur & ~_MCW_RC) | (_RC_NEAR & _MCW_RC); nv = (nv & ~_MCW_PC) | (_PC_24 & _MCW_PC);
	_controlfp(nv, _MCW_PC | _MCW_RC);
}
static unsigned short controlWord(void)
{
	unsigned short c;
	__asm { fnstcw c }
	return c;
}
#endif

static float fl(U b) { float f; memcpy(&f, &b, 4); return f; }
static int isNaNf(float f) { U u; memcpy(&u, &f, 4); return (u & 0x7fffffffu) > 0x7f800000u; } /* by bits: VC6 takes x != x as false for a NaN */
static int isFiniteDouble(double d) { U u[2]; memcpy(u, &d, 8); return ((u[1] >> 20) & 2047u) != 2047u; }
static U h1, h2;
static void hashStart(void) { h1 = 0x811c9dc5u; h2 = 0; }
static void hashWord(U v) { h1 = (h1 ^ v) * 0x01000193u; h2 = (h2 + v) * 0x85ebca6bu; h2 ^= h2 >> 13; }
static void hashDouble(double d) { U u[2]; memcpy(u, &d, 8); hashWord(u[0]); hashWord(u[1]); }
static void hashFloat(volatile float *f) { U u; memcpy(&u, (void *)f, 4); hashWord(u); }
static U seed;
static U rnd(void) { seed = seed * 1664525u + 1013904223u; return seed; }

static const U specials[] = { 0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007fffff, 0x00800000, 0x33800000, 0x3effffff, 0x3f000000, 0xbf000000, 0x3f000001,
	0x3f7fffff, 0xbf7fffff, 0x3f800000, 0xbf800000, 0x3f800001, 0xbf800001, 0x3fc00000, 0x40000000, 0xc0000000, 0x40400000, 0xc0400000, 0x40490fdb, 0x4b000001,
	0x4b800000, 0xcb800001, 0x4effffff, 0x4f000000, 0xcf000000, 0x5f000000, 0xdf000000, 0x5f800000, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00000,
	0xffc00000, 0x7f800001, 0x44800000, 0xc4800000, 0x44866000, 0xc4866000 };
#define SPECIALS (sizeof(specials) / sizeof(specials[0]))
static void printDouble(double d) { U u[2]; memcpy(u, &d, 8); printf(" %08x%08x", u[1], u[0]); }

/* One command; its line without the newline in out (empty for "table" and "cw", which print). 0: done. */
static int probe(int argc, char **argv, char *out)
{
	const char *m = argv[0];
	U a = argc > 1 ? (U)atoi(argv[1]) : 0, b = argc > 2 ? (U)atoi(argv[2]) : 0, c = argc > 3 ? (U)atoi(argv[3]) : 0, i, j;
	volatile float x, y, f;
	volatile double r;
	out[0] = 0;
	probeMode();
	hashStart();
	if ((strcmp(m, "arc") == 0 || strcmp(m, "arcd") == 0) && argc == 4 && c > 0)
	{
		const int asDouble = m[3] != 0;
		for (j = 0; j < (a == 127 ? 1u : 0x800000u); j += c)
		{
			x = fl((b << 31) | (a << 23) | j);
			if (asDouble) { r = probeAcos(x); hashDouble(r); r = probeAsin(x); hashDouble(r); }
			else { f = (float)probeAcos(x); hashFloat(&f); f = (float)probeAsin(x); hashFloat(&f); } /* stored from the register */
		}
		sprintf(out, "%s %u %u %u = %08x%08x", m, a, b, c, h1, h2);
		return 0;
	}
	if (strcmp(m, "square") == 0 && argc == 3 && b > 0)
	{
		for (j = 0; j < 0x800000u; j += b) { x = fl((a << 23) | j); r = probePow(x, 2.0); hashDouble(r); }
		sprintf(out, "square %u %u = %08x%08x", a, b, h1, h2);
		return 0;
	}
	if (strcmp(m, "pow") == 0 && argc == 2)
	{
		seed = a * 7919u + 12345u;
		for (j = 0; j < 0x400000u; j++)
		{
			U p = rnd(), q = rnd();
			switch (j & 3)
			{
			case 0: x = fl(p & 0x7fffffffu); y = fl(q); break;
			case 1: x = (float)((p >> 8) * (100.0 / 16777216.0)); y = (float)((q >> 8) * (8.0 / 16777216.0) - 4.0); break;
			case 2: x = fl(0x3f800000u + ((int)p >> (8 + (q & 15)))); q = rnd(); y = (float)((q >> 8) * (4096.0 / 16777216.0) - 2048.0); break;
			default: x = fl((p & 0x7fffffu) | ((1u + (p >> 23) % 254u) << 23)); y = (float)((q >> 8) * (32.0 / 16777216.0) - 16.0); break;
			}
			if (isNaNf(x) || isNaNf(y)) { hashWord(0); continue; } /* NaNs: "special" */
			r = probePow(x, y);
			hashDouble(r);
		}
		sprintf(out, "pow %u = %08x%08x", a, h1, h2);
		return 0;
	}
	if (strcmp(m, "other") == 0 && argc == 3)
	{
		seed = a * 7919u + 12345u;
		for (j = 0; j < 0x400000u; j++)
		{
			double dx, dy;
			U p = rnd(), q = rnd(), u[2];
			if (j & 1) { x = fl(p); y = fl(q); dx = x; dy = y; }
			else { u[0] = p; u[1] = (q & 0x800fffffu) | ((1023u - 10u + (rnd() >> 8) % 50u) << 20); memcpy(&dx, u, 8); dy = (float)((rnd() >> 8) * (100.0 / 16777216.0)); }
			if (!isFiniteDouble(dx) || isNaNf((float)dy) || dy == 0)
				continue;
			if (b == 0) hashDouble(floor(dx));
			else if (b == 1) hashDouble(ceil(dx));
			else if (b == 2) { if (isFiniteDouble(dy)) hashDouble(probeFmod(dx, dy)); }
			else if (fabs(dx) < 2147483648.0) hashWord((U)(int)dx);
		}
		sprintf(out, "other %u %u = %08x%08x", a, b, h1, h2);
		return 0;
	}
	if (strcmp(m, "special") == 0 && argc == 2)
	{
		for (i = 0; i < SPECIALS; i++)
		{
			const double dx = fl(specials[i]);
			if (a < 2) hashDouble(a == 0 ? probeAcos(dx) : probeAsin(dx));
			else for (j = 0; j < SPECIALS; j++) hashDouble(probePow(dx, fl(specials[j])));
		}
		sprintf(out, "special %u = %08x%08x", a, h1, h2);
		return 0;
	}
	if (strcmp(m, "table") == 0)
	{
		for (i = 0; i < SPECIALS; i++)
		{
			const double dx = fl(specials[i]);
			printf("acos %08x", specials[i]); printDouble(probeAcos(dx));
			printf("\nasin %08x", specials[i]); printDouble(probeAsin(dx));
			printf("\nfloor %08x", specials[i]); printDouble(floor(dx));
			printf("\nceil %08x", specials[i]); printDouble(ceil(dx));
			printf("\n");
			for (j = 0; j < SPECIALS; j++)
			{
				const double dy = fl(specials[j]);
				printf("pow %08x %08x", specials[i], specials[j]); printDouble(probePow(dx, dy));
				printf("\nfmod %08x %08x", specials[i], specials[j]); printDouble(probeFmod(dx, dy));
				printf("\n");
			}
		}
		return 0;
	}
#if !defined(PROBE_MATH) && !defined(PROBE_X87)
	if (strcmp(m, "cw") == 0)
	{
		_fpreset(); printf("after _fpreset %04x", controlWord());
		probeMode(); printf(", in the game's mode %04x\n", controlWord());
		return 0;
	}
#endif
	return 2;
}

/* A line of commands: split in place. */
static int probeLine(char *line, char *out)
{
	char *argv[8];
	int argc = 0;
	char *w;
	if (strchr(line, '=')) *strchr(line, '=') = 0;
	if (line[0] == '#') line[0] = 0;
	for (w = strtok(line, " \r\n"); w && argc < 8; w = strtok(NULL, " \r\n")) argv[argc++] = w;
	out[0] = 0;
	return argc ? probe(argc, argv, out) : 0;
}

#ifndef PROBE_NO_MAIN
int main(int argc, char **argv)
{
	char line[256], out[256];
	int bad = 0;
	if (argc == 3 && strcmp(argv[1], "file") == 0)
	{
		FILE *f = fopen(argv[2], "r");
		if (!f) return 2;
		while (fgets(line, sizeof(line), f))
		{
			if (probeLine(line, out)) bad = 1;
			if (out[0]) { printf("%s\n", out); fflush(stdout); }
		}
		fclose(f);
		return bad;
	}
	if (argc < 2) return 2;
#if !defined(PROBE_MATH) && !defined(PROBE_X87)
	if (strcmp(argv[1], "cw") == 0) printf("at start %04x, ", controlWord());
#endif
	bad = probe(argc - 1, argv + 1, out);
	if (out[0]) printf("%s\n", out);
	return bad;
}
#endif
