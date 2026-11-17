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

// Deterministic transcendental functions (RenderBackend/DetMath.h): series in
// double precision after exact range reduction. No C library transcendental
// is called (native_render_backend_no_libm checks the library's symbols).

#include "RenderBackend/DetMath.h"

#include <cmath>	// frexp, ldexp, floor, fmod: exact on every IEEE-754 C library
#include <limits>

namespace rb
{
namespace detmath
{
namespace
{

const double kInvLn2 = 0x1.71547652b82fep+0;	// 1 / ln 2
const double kLn2 = 0x1.62e42fefa39efp-1;		// ln 2
const double kSqrt2 = 0x1.6a09e667f3bcdp+0;
const double kTwoPi = 0x1.921fb54442d18p+2;
const double kPi = 0x1.921fb54442d18p+1;
const double kTwoOverPi = 0x1.45f306dc9c883p-1;
// pi/2 in three parts of 33 significant bits (fdlibm's pio2_1, pio2_2,
// pio2_3) and the rest: k * part is exact for |k| < 2^20.
const double kPio2_1 = 0x1.921fb544p+0;
const double kPio2_2 = 0x1.0b4611a6p-34;
const double kPio2_3 = 0x1.3198a2ep-69;
const double kPio2_3t = 0x1.b839a252049c1p-104;

/// ln(M) for M in [sqrt(2)/2, sqrt(2)]: 2 atanh(s), s = (M - 1) / (M + 1),
/// |s| <= 0.1716; terms to s^21 (the next is below 1e-17 relative).
double lnReduced(double m)
{
	const double s = (m - 1.0) / (m + 1.0);
	const double s2 = s * s;
	double term = s, sum = 0.0;
	for (int k = 1; k <= 21; k += 2)
	{
		sum = sum + term / double(k);
		term = term * s2;
	}
	return 2.0 * sum;
}

/// 2^F for F in [0, 1): e^(F ln 2) by its series, terms to y^17/17! (below
/// 1e-17 for y <= ln 2).
double exp2Fraction(double f)
{
	const double y = f * kLn2;
	double term = 1.0, sum = 1.0;
	for (int k = 1; k <= 17; ++k)
	{
		term = term * y / double(k);
		sum = sum + term;
	}
	return sum;
}

double log2d(double x)
{
	int e = 0;
	double m = std::frexp(x, &e);	// x = m 2^e, m in [0.5, 1)
	m = m * 2.0;
	e = e - 1;
	if (m > kSqrt2)
	{
		m = m * 0.5;
		e = e + 1;
	}
	return double(e) + lnReduced(m) * kInvLn2;
}

/// cos(R) for R in [-pi, pi]: the series to r^30/30! (below 1e-17).
double cosSeries(double r)
{
	const double r2 = r * r;
	double term = 1.0, sum = 1.0;
	for (int k = 2; k <= 30; k += 2)
	{
		term = -term * r2 / double((k - 1) * k);
		sum = sum + term;
	}
	return sum;
}

double exp2d(double x)
{
	if (x < -150.0)
		return 0.0;
	if (x > 128.0)
		return std::numeric_limits<double>::infinity();
	const double k = std::floor(x);
	return std::ldexp(exp2Fraction(x - k), int(k));
}

} // namespace

float log2(float x)
{
	if (!(x == x) || x < 0.0f)
		return std::numeric_limits<float>::quiet_NaN();
	if (x == 0.0f)
		return -std::numeric_limits<float>::infinity();
	if (x == std::numeric_limits<float>::infinity())
		return x;
	return float(log2d(double(x)));
}

float exp2(float x)
{
	if (!(x == x))
		return x;
	return float(exp2d(double(x)));
}

float exp(float x)
{
	if (!(x == x))
		return x;
	return float(exp2d(double(x) * kInvLn2));
}

float pow(float x, float y)
{
	if (!(x == x) || !(y == y) || x < 0.0f)
		return std::numeric_limits<float>::quiet_NaN();
	if (y == 0.0f)
		return 1.0f;
	if (x == 0.0f)
		return y > 0.0f ? 0.0f : std::numeric_limits<float>::infinity();
	if (x == 1.0f)
		return 1.0f;
	if (x == std::numeric_limits<float>::infinity())
		return y > 0.0f ? x : 0.0f;
	return float(exp2d(double(y) * log2d(double(x))));
}

float cos(float x)
{
	if (!(x == x) || x == std::numeric_limits<float>::infinity() || x == -std::numeric_limits<float>::infinity())
		return std::numeric_limits<float>::quiet_NaN();
	double r = double(x);
	if (r >= -kPi && r <= kPi)
	{
		// [-pi, pi] (the spot cone half-angles are in [0, pi/2]): the series
		// to r^30/30! (below 1e-17 for |r| <= pi) directly. These are the bits
		// the pins were made with; the reduction below would change some.
		r = r - std::floor(r / kTwoPi + 0.5) * kTwoPi;	// 0 here, but for r = pi itself
		return float(cosSeries(r));
	}
	// Beyond: r = x - k pi/2 (Cody-Waite, the three 33-bit parts of pi/2
	// exact for |k| < 2^20, i.e. |x| below about 1.6e6), then cos or sin of r
	// in [-pi/4, pi/4] by the quadrant, so that near cos's zeros the result is
	// sin of a small r with a small relative error rather than a difference
	// of terms near 1.
	const double k = std::floor(r * kTwoOverPi + 0.5);
	if (!(std::fabs(k) < 1048576.0))
	{
		// Beyond the exact reduction (|x| above about 1.6e6): the exact
		// remainder by the double nearest 2 pi (fmod is exact in IEEE-754),
		// then the series. Bounded, deterministic, but the error grows with
		// |x| (the remainder is by 2 pi's rounding, 2.4e-16 relative).
		r = std::fmod(r, kTwoPi);
		if (r > kPi)
			r = r - kTwoPi;
		else if (r < -kPi)
			r = r + kTwoPi;
		return float(cosSeries(r));
	}
	r = (((r - k * kPio2_1) - k * kPio2_2) - k * kPio2_3) - k * kPio2_3t;
	const double r2 = r * r;
	// k mod 4 without converting k to an integer type (|x| may be 3e38): exact
	// in double, k / 4 being a power-of-two scaling.
	const int quadrant = int(k - 4.0 * std::floor(k * 0.25));
	double term, sum;
	if (quadrant == 0 || quadrant == 2)
	{
		// cos r: terms to r^20/20! (below 1e-19 for |r| <= pi/4).
		term = 1.0, sum = 1.0;
		for (int i = 2; i <= 20; i += 2)
		{
			term = -term * r2 / double((i - 1) * i);
			sum = sum + term;
		}
	}
	else
	{
		// sin r: terms to r^21/21!.
		term = r, sum = r;
		for (int i = 3; i <= 21; i += 2)
		{
			term = -term * r2 / double((i - 1) * i);
			sum = sum + term;
		}
	}
	return float(quadrant == 1 || quadrant == 2 ? -sum : sum);
}

} // namespace detmath
} // namespace rb
