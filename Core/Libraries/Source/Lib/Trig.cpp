/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// Trig.cpp
// fast trig functions
// Author: Michael S. Booth, March 1994
// Converted to Generals by Matthew D. Campbell, February 2002

#include <math.h>

#include "Lib/BaseDefines.h"
#include "Lib/trig.h"

#if USE_DETERMINISTIC_MATH
#include "gmath.h"
#endif

// Native builds compute the float functions through the double ones, as VC6's
// <math.h> defines sinf, cosf, tanf, acosf and asinf for C++ (inline casts of
// the double functions); glibc's float functions round differently in the last
// bit of about 1.3% of the inputs (see WWMath/wwmath.h). Windows keeps them.

Real Sin(Real x)
{
#if USE_DETERMINISTIC_MATH
	return gm_sinf(x);
#elif RTS_VC6_EMULATION
	return (Real)sin((double)x);
#else
	return sinf(x);
#endif
}

Real Cos(Real x)
{
#if USE_DETERMINISTIC_MATH
	return gm_cosf(x);
#elif RTS_VC6_EMULATION
	return (Real)cos((double)x);
#else
	return cosf(x);
#endif
}

Real Tan(Real x)
{
#if USE_DETERMINISTIC_MATH
	return gm_tanf(x);
#elif RTS_VC6_EMULATION
	return (Real)tan((double)x);
#else
	return tanf(x);
#endif
}

Real ACos(Real x)
{
#if USE_DETERMINISTIC_MATH
	return gm_acosf(x);
#elif RTS_VC6_EMULATION
	return (Real)acos((double)x);
#else
	return acosf(x);
#endif
}

Real ASin(Real x)
{
#if USE_DETERMINISTIC_MATH
	return gm_asinf(x);
#elif RTS_VC6_EMULATION
	return (Real)asin((double)x);
#else
	return asinf(x);
#endif
}

Real Sqrt(Real x)
{
#if USE_DETERMINISTIC_MATH
	return gm_sqrtf(x);
#else
	return (Real)sqrt((double)x);
#endif
}

double Sqrt(double x)
{
#if USE_DETERMINISTIC_MATH
	return gm_sqrt(x);
#else
	return sqrt(x);
#endif
}
