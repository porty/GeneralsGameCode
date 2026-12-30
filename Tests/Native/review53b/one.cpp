#include "Lib/VC6Trig.h"
#include <stdio.h>
#include <stdlib.h>
static long double x87Sin(double x) { long double r; __asm__("fsin" : "=t"(r) : "0"((long double)x)); return r; }
static long double x87Cos(double x) { long double r; __asm__("fcos" : "=t"(r) : "0"((long double)x)); return r; }
int main(int argc, char **argv)
{
	for (int i = 1; i < argc; ++i)
	{
		const double x = strtod(argv[i], 0);
		const long double s = x87Sin(x), c = x87Cos(x);
		const double es = rts_vc6_trig::fsin(x), ec = rts_vc6_trig::fcos(x);
		rts_vc6_trig::Sum y; const int n = rts_vc6_trig::reduce(x, &y);
		rts_vc6_trig::Sum ks = (n & 1) ? rts_vc6_trig::cosKernel(y) : rts_vc6_trig::sinKernel(y);
		printf("x=%a n=%d y=%a + %a\n sin: x87 %La (double %a float %a)  VC6Trig %a (float %a) kernel %a + %a\n cos: x87 %La (float %a) VC6Trig %a (float %a)\n",
			x, n, y.v, y.tail, s, (double)s, (double)(float)s, es, (double)(float)es, ks.v, ks.tail, c, (double)(float)c, ec, (double)(float)ec);
	}
}
