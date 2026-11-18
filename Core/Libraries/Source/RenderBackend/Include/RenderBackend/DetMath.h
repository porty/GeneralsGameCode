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
// These use only IEEE-exact operations (frexp, ldexp, floor, fmod) and +, -, *, /
// in double precision in a fixed order, compiled without contraction
// (-ffp-contract=off), so they give the same bits wherever float and double
// arithmetic is evaluated in its own precision (FLT_EVAL_METHOD 0: x86-64,
// x86 with SSE2 math, arm64), with any compiler. x87 extended-precision
// evaluation (FLT_EVAL_METHOD 2, i686's default) is refused below: nothing
// established that it gives the same bits (batch 30 found none different in
// samples of all five functions under GCC and Clang -m32, and the composite
// pin held, but double rounding can differ), and the software device's own
// float arithmetic has the same exposure.
//
// What the guards below do and do not establish. FLT_EVAL_METHOD is the
// evaluation precision of the unit being compiled, nothing more:
// - It does not enforce the rounding mode. The bits assume IEEE
//   round-to-nearest-even, the C default; nothing here sets or checks it, so
//   a caller (or a library it loads) that changes it with fesetround, or the
//   x87 control word, gets other bits, and so does the software device's own
//   arithmetic.
// - It does not enforce IEEE subnormals. Flush-to-zero / denormals-are-zero
//   (the SSE MXCSR bits) change results that pass through subnormals; they
//   are runtime state of the thread, set by code anywhere in the process:
//   linking any object built with -ffast-math (or -Ofast) makes GCC add
//   crtfastmath.o, which sets them at startup. Not checked.
// - It does not prohibit -ffast-math. Its reassociation, reciprocal
//   approximations, contraction and finite-math assumptions change these
//   functions' bits (and the device's) while FLT_EVAL_METHOD stays 0. The
//   second guard refuses the macros GCC and Clang define for -ffast-math
//   (__FAST_MATH__) and -ffinite-math-only (__FINITE_MATH_ONLY__) in every
//   unit including this header (the library's own and its tests); the
//   individual flags behind them (-fassociative-math, -freciprocal-math,
//   -fno-signed-zeros, -ffp-contract=fast) define no macro and are not
//   detected. The library sets its own flags (RenderBackend.cmake:
//   -ffp-contract=off); a build that adds such flags to it is not supported,
//   and a downstream unit compiled with them must not expect these bits from
//   inline code (there is none here: the functions are out of line).
//
// Accuracy: log2, exp2, exp and pow are accurate to about 1e-13 relative in
// double before the final rounding to float (within one float ulp of the
// true value; not correctly rounded). cos: within half an ulp of cosl over
// every float with |x| <= 1.6e6 (batch 30, exhaustively): [-pi, pi] by its
// series directly, beyond by a Cody-Waite reduction to [-pi/4, pi/4].

#pragma once

#include <cfloat>

#if !defined(FLT_EVAL_METHOD) || FLT_EVAL_METHOD != 0
#error "RenderBackend needs FLT_EVAL_METHOD 0 (float and double evaluated in their own precision: x86-64, -mfpmath=sse -msse2 on x86, arm64); its pinned bits are not established under x87 extended precision"
#endif
#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__)
#error "RenderBackend's deterministic math must not be compiled with -ffast-math or -ffinite-math-only (see above)"
#endif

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
/// cos(X), within half an ulp for |X| <= 1.6e6 (spot cone half-angles are
/// within [0, pi/2]); beyond, bounded, with an error that grows with |X|.
float cos(float x);

} // namespace detmath
} // namespace rb
