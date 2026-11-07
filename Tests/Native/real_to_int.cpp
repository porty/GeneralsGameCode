// simulationRealToInt gives one result on every CPU, the CRT _ftol's (a 64-bit
// x87 conversion, low 32 bits): 0 for NaN, infinities and values outside the
// 64-bit range, the low 32 bits inside it, truncation toward zero
// (SimulationRealToInt.h). The expected values are what Wine's msvcrt _ftol
// returned for the same inputs.
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

typedef int Int;   // as Lib/BaseType.h
typedef float Real;
#include "Common/SimulationRealToInt.h"

static void check(bool ok, const char *what)
{
	if (!ok)
	{
		std::fprintf(stderr, "FAIL: %s\n", what);
		std::exit(1);
	}
}

int main()
{
	volatile Real zero = 0.0f;
	check(simulationRealToInt(zero / zero) == 0, "NaN (0 / 0, SlowDeathBehavior on an InactiveBody)");
	check(simulationRealToInt(std::numeric_limits<Real>::infinity()) == 0, "+inf");
	check(simulationRealToInt(-std::numeric_limits<Real>::infinity()) == 0, "-inf");
	check(simulationRealToInt(1e19f) == 0, "beyond the 64-bit range");
	check(simulationRealToInt(2147483648.0f) == INT_MIN, "2^31 (low 32 bits)");
	check(simulationRealToInt(3e9f) == -1294967296, "3e9 (low 32 bits)");
	check(simulationRealToInt(-2147483904.0f) == 2147483392, "below INT_MIN (low 32 bits)");
	check(simulationRealToInt(-2147483648.0f) == INT_MIN, "INT_MIN itself");
	check(simulationRealToInt(2147483520.0f) == 2147483520, "largest float below 2^31");
	check(simulationRealToInt(-2.75f) == -2 && simulationRealToInt(2.75f) == 2, "truncation toward zero");
	std::printf("PASS\n");
	return 0;
}
