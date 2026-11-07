// simulationRealToInt gives the x86 conversion on every CPU: INT_MIN for NaN and
// for values outside Int, truncation otherwise (SimulationRealToInt.h).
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
	check(simulationRealToInt(zero / zero) == INT_MIN, "NaN (0 / 0, SlowDeathBehavior on an InactiveBody)");
	check(simulationRealToInt(std::numeric_limits<Real>::infinity()) == INT_MIN, "+inf");
	check(simulationRealToInt(-std::numeric_limits<Real>::infinity()) == INT_MIN, "-inf");
	check(simulationRealToInt(2147483648.0f) == INT_MIN, "2^31");
	check(simulationRealToInt(-2147483904.0f) == INT_MIN, "below INT_MIN");
	check(simulationRealToInt(-2147483648.0f) == INT_MIN, "INT_MIN itself");
	check(simulationRealToInt(2147483520.0f) == 2147483520, "largest float below 2^31");
	check(simulationRealToInt(-2.75f) == -2 && simulationRealToInt(2.75f) == 2, "truncation toward zero");
	std::printf("PASS\n");
	return 0;
}
