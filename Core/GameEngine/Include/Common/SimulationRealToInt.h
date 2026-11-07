/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// Real to Int conversions in the simulation whose operand can be NaN or out of
// range (native builds only; Windows converts directly).
//
// C++ leaves such a conversion undefined, and CPUs and compilers disagree: an
// SSE cvttss2si or a 32-bit x87 fistp gives INT_MIN for NaN and for any value
// outside Int, arm64's fcvtzs gives 0 for NaN and saturates otherwise.
//
// What the retail game does here is not verified. VC6 generates no SSE code and
// normally compiles a float to int cast as a call to the CRT's _ftol, which
// converts to 64 bits (fistp qword) and returns the low 32: Wine's msvcrt
// _ftol (probed under Wine with a MinGW i686 caller) gives 0 for NaN and
// infinities, the low 32 bits for values inside the 64-bit range (3e9 gives
// -1294967296) and truncation otherwise. The retail executables could not be
// inspected (their code is not readable as plain x86 on disk), so the VC6 call
// site's instruction is inferred, not seen.
//
// A lockstep simulation needs one result on every CPU; natively this returns
// _ftol's, the most likely retail behavior, deterministically.
#pragma once

#include "Lib/BaseType.h"

inline Int simulationRealToInt(Real value)
{
	// NaN fails both comparisons; outside the 64-bit range _ftol's fistp stores
	// the 64-bit integer indefinite (0x8000000000000000), whose low half is 0.
	if (!(value >= -9223372036854775808.0f && value < 9223372036854775808.0f))
		return 0;
	// Inside it, the low 32 bits of the truncated 64-bit integer (two's complement).
	return (Int)(unsigned int)(unsigned long long)(long long)value;
}
