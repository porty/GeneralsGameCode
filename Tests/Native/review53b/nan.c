#include <stdio.h>
#include <string.h>
#include <math.h>
int main(void)
{
	volatile float zero = 0.0f, inf = 1.0f / zero, minus = -1.0f;
	float a = zero / zero, b = inf - inf, c = sqrtf(minus), d = inf * zero;
	unsigned u[4]; memcpy(&u[0], &a, 4); memcpy(&u[1], &b, 4); memcpy(&u[2], &c, 4); memcpy(&u[3], &d, 4);
	printf("0/0 %08x  inf-inf %08x  sqrt(-1) %08x  inf*0 %08x\n", u[0], u[1], u[2], u[3]);
	return 0;
}
