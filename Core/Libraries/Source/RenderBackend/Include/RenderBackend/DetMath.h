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

// Transcendental functions for the software backend without the C library's
// (docs/renderer-backend-design.md, "Deterministic"). libm's log2f, powf,
// expf and cosf differ between C libraries and versions in their last bits,
// and those bits reach pixels (trilinear weights, specular, fog, spot cones).
// These use only IEEE-exact operations (frexp, ldexp, floor) and +, -, *, /
// in double precision in a fixed order, compiled without contraction
// (-ffp-contract=off), so they give the same bits on every IEEE-754 platform
// and compiler. They are accurate to about 1e-13 relative in double before
// the final rounding to float (not correctly rounded: within one float ulp
// of the true value).

#pragma once

namespace rb
{
namespace detmath
{

/// log2(X); -infinity for 0, NaN for negative or NaN, +infinity for +infinity.
float log2(float x);
/// 2^X; 0 below -150, +infinity above 128, NaN for NaN.
float exp2(float x);
/// e^X.
float exp(float x);
/// X^Y for X >= 0 (the uses: specular N.H^power, spot falloff): 0^Y is 0 for
/// Y > 0 and 1 for Y == 0; NaN for negative X.
float pow(float x, float y);
/// cos(X) for |X| up to about 1e6 (spot cone angles are within [0, pi]).
float cos(float x);

} // namespace detmath
} // namespace rb
