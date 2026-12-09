/* vc6_crt_probe.c: the C runtime's acos, asin and pow under the game's FPU mode
   (setFPMode: precision control 24 bits, round to nearest), as a VC6 build gets
   them (_CIacos, _CIasin, _CIpow from MSVCRT.DLL). Writes the records
   {int function, float x, float y, double result} for a fixed input sequence;
   native_vc6_crt_math (Tests/Native/vc6_crt_math.cpp) computes the same
   records with Lib/VC6CrtMath.h and compares their FNV-1a hash with the one this
   probe gives under Wine's msvcrt.dll (batch 44: Wine 11.20; batch 44b, with a
   real -0.0f and pow beyond the float range: the zerohour-build image's Wine
   11.0, which gives batch 44's records too). To check another DLL:
   in the VC6 image (scripts/docker-build.sh), cl /nologo /O2 /MD vc6_crt_probe.c,
   then wine vc6_crt_probe.exe out.bin (no display needed) and hash out.bin
   (native_vc6_crt_math_test --hash out.bin). */
#include <stdio.h>
#include <math.h>
#include <float.h>
#include <string.h>
static unsigned int s = 12345u;
static unsigned int rnd(void) { s = s * 1664525u + 1013904223u; return s; }
static float fl(unsigned int b) { float f; memcpy(&f, &b, 4); return f; }
static float uni(float lo, float hi) { return lo + (hi - lo) * (float)((rnd() >> 8) * (1.0 / 16777216.0)); }
static void put(FILE *o, int fn, float x, float y, double r)
{ fwrite(&fn, 4, 1, o); fwrite(&x, 4, 1, o); fwrite(&y, 4, 1, o); fwrite(&r, 8, 1, o); }
int main(int argc, char **argv)
{
	FILE *o = fopen(argv[1], "wb"); int i; unsigned int cur, nv; volatile double r;
	_fpreset(); cur = _statusfp(); nv = (cur & ~_MCW_RC) | (_RC_NEAR & _MCW_RC); nv = (nv & ~_MCW_PC) | (_PC_24 & _MCW_PC);
	_controlfp(nv, _MCW_PC | _MCW_RC);
	for (i = 0; i < 400000; i++) {
		float x;
		if (i & 1) x = uni(-1.0f, 1.0f); else { x = fl(rnd() & 0x3f7fffffu); if (rnd() & 1) x = -x; }
		if (i < 16) { static const float sp[16] = {1.0f,-1.0f,0.5f,-0.5f,0.0f,-0.0f,0.9999999f,-0.9999999f,0.97500002f,-0.975f,1e-9f,-1e-9f,0.4999999f,0.5000001f,0.99998999f,0.70710677f}; x = sp[i]; if (i == 5) x = fl(0x80000000u); }
		r = acos((double)x); put(o, 0, x, 0, r);
		r = asin((double)x); put(o, 1, x, 0, r);
	}
	for (i = 0; i < 200000; i++) {
		float x = (i & 1) ? uni(-3000.0f, 3000.0f) : uni(-50.0f, 50.0f);
		float y = 2.0f;
		r = pow((double)x, (double)y); put(o, 2, x, y, r);
		x = uni(0.0f, 100.0f); y = uni(-4.0f, 4.0f);
		r = pow((double)x, (double)y); put(o, 2, x, y, r);
	}
	/* Beyond the float range (batch 44b): results up to 2^+-2000, past double's range both ways. */
	for (i = 0; i < 50000; i++) {
		unsigned int m = rnd() & 0x7fffffu, e = 1u + rnd() % 254u; /* two initializers, in order (within one expression it is unspecified) */
		float x = fl(m | (e << 23)), y = uni(-16.0f, 16.0f);
		if (i & 1) { x = uni(0.5f, 4.0f); y = uni(-1100.0f, 1100.0f); }
		if (i < 8) { static const float sx[8] = {2.0f,2.0f,2.0f,2.0f,2.0f,2.0f,10.0f,10.0f}, sy[8] = {1000.0f,-1000.0f,1023.5f,-1074.0f,-1075.0f,-1022.5f,300.0f,-320.0f}; x = sx[i]; y = sy[i]; }
		r = pow((double)x, (double)y); put(o, 2, x, y, r);
	}
	fclose(o); return 0;
}
