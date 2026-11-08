/* Reference build only: the C math functions as VC6's CRT computes them, with
   x87 instructions at the current precision control (setFPMode: 24 bits). */
static double x87_1(double x, int op) {
	long double r;
	switch (op) {
	case 0: __asm__ ("fsin" : "=t"(r) : "0"((long double)x)); break;
	case 1: __asm__ ("fcos" : "=t"(r) : "0"((long double)x)); break;
	case 2: __asm__ ("fsqrt" : "=t"(r) : "0"((long double)x)); break;
	case 3: __asm__ ("fptan\n\tfstp %%st(0)" : "=t"(r) : "0"((long double)x)); break;
	}
	return (double)(float)r;	/* one rounding to float, as VC6's (float)sin((double)x) */
}
double sin(double x) { return x87_1(x, 0); }
double cos(double x) { return x87_1(x, 1); }
double sqrt(double x) { return x87_1(x, 2); }
double tan(double x) { return x87_1(x, 3); }
double atan2(double y, double x) { long double r; __asm__ ("fpatan" : "=t"(r) : "0"((long double)x), "u"((long double)y) : "st(1)"); return (double)(float)r; }
double atan(double x) { return atan2(x, 1.0); }
/* acos and asin: MSVCRT.DLL imports in the retail Game.dat (_CIacos, _CIasin);
   modelled as double precision (SSE2 msvcrt), at 64-bit precision control. */
static double x87_arc(double x, int cosine) {
	unsigned short cw, n; long double r, s;
	__asm__ volatile ("fnstcw %0" : "=m"(cw)); n = cw | 0x300; __asm__ volatile ("fldcw %0" : : "m"(n));
	s = (1.0L - (long double)x) * (1.0L + (long double)x);
	__asm__ ("fsqrt" : "=t"(s) : "0"(s));
	if (cosine) __asm__ ("fpatan" : "=t"(r) : "0"((long double)x), "u"(s) : "st(1)");
	else __asm__ ("fpatan" : "=t"(r) : "0"(s), "u"((long double)x) : "st(1)");
	__asm__ volatile ("fldcw %0" : : "m"(cw));
	return (double)r;
}
double asin(double x) { return x87_arc(x, 0); }
double acos(double x) { return x87_arc(x, 1); }
float sinf(float x) { return (float)sin(x); }
float cosf(float x) { return (float)cos(x); }
float sqrtf(float x) { return (float)sqrt(x); }
float tanf(float x) { return (float)tan(x); }
float atan2f(float y, float x) { return (float)atan2(y, x); }
float atanf(float x) { return (float)atan(x); }
float asinf(float x) { return (float)asin(x); }
float acosf(float x) { return (float)acos(x); }
