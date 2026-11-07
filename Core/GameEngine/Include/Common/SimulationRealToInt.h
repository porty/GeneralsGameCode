// Real to Int conversions in the simulation whose operand can be NaN or out of
// range (native builds only; Windows converts directly).
//
// C++ leaves such a conversion undefined. The x86 game converts with fistp or
// cvttss2si, which give INT_MIN (the "integer indefinite") for NaN and for any
// value outside Int; arm64's fcvtzs gives 0 for NaN and saturates otherwise. A
// lockstep simulation needs the x86 result on every CPU, so this returns it.
#pragma once

#include <climits>

inline Int simulationRealToInt(Real value)
{
	// NaN fails both comparisons.
	return (value >= -2147483648.0f && value < 2147483648.0f) ? (Int)value : INT_MIN;
}
