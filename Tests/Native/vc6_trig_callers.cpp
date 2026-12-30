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

// native_vc6_trig_callers: the functions the game calls (WWMath's of wwmath.h,
// its lookup tables, Lib/Trig.cpp's) as the engine's libraries have them give
// Lib/VC6Trig.h's sines, cosines, tangents and arc tangents and
// Lib/VC6CrtMath.h's acos, asin and pow, bit for bit (batch 53b: a native
// shadow that no longer applies would fall back to the C library's or to
// GameMath's, which part from them on the arguments here), and the whole of it
// hashes to one committed value, like native_vc6_trig. So do the expressions of
// Lib/VC6Expr.h that add to a sine, cosine or arc tangent or subtract from one,
// with the 64 bits of the x87's result, not a double's (batch 53c).

#include "WWMath/wwmath.h"
#include "WWMath/matrix3d.h"
#include "Lib/trig.h"
#include "Lib/VC6CrtMath.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

namespace
{
const uint64_t CallersHash = 0xb89afca1d1af47e8ULL;

int failures = 0;
uint64_t hash = 0xcbf29ce484222325ULL;

uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, sizeof(u)); return u; }
float floatOf(uint32_t u) { float f; memcpy(&f, &u, sizeof(f)); return f; }

uint64_t next(uint64_t *state) // (splitmix64)
{
	uint64_t z = (*state += 0x9e3779b97f4a7c15ULL);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

void equal(const char *what, float x, float y, float got, float want)
{
	for (uint32_t u = bits(got), i = 0; i < 4; ++i, u >>= 8)
		hash = (hash ^ (u & 0xff)) * 0x100000001b3ULL;
	if (bits(got) != bits(want) && ++failures <= 20)
		printf("FAIL: %s(%.9g, %.9g) = %08x, not %08x\n", what, x, y, bits(got), bits(want));
}

void angle(float x)
{
	using namespace rts_vc6_trig;
	equal("WWMath::Sin", x, 0, WWMath::Sin(x), sinFloat(x));
	equal("WWMath::Sinf", x, 0, WWMath::Sinf(x), sinFloat(x));
	equal("WWMath::Sinf_Legacy", x, 0, WWMath::Sinf_Legacy(x), sinFloat(x));
	equal("WWMath::Cos", x, 0, WWMath::Cos(x), cosFloat(x));
	equal("WWMath::Cosf", x, 0, WWMath::Cosf(x), cosFloat(x));
	equal("WWMath::Cosf_Legacy", x, 0, WWMath::Cosf_Legacy(x), cosFloat(x));
	equal("WWMath::Tan", x, 0, WWMath::Tan(x), tanFloat(x));
	equal("WWMath::Tanf", x, 0, WWMath::Tanf(x), tanFloat(x));
	equal("WWMath::Atan", x, 0, WWMath::Atan(x), atanFloat(x));
	equal("WWMath::Atanf", x, 0, WWMath::Atanf(x), atanFloat(x));
	equal("Sin", x, 0, Sin(x), sinFloat(x));
	equal("Cos", x, 0, Cos(x), cosFloat(x));
	equal("Tan", x, 0, Tan(x), tanFloat(x));
}

float asIs(float a) { return a; }

// The angle X (small, or near pi), and the heading of (X, Y) less A.
void expressions(float x, float y, float a)
{
	using namespace rts_vc6_trig;
	// (An axis of 1, 1, 0: the element is 1 - cos itself.)
	const float axis[3] = { 1.0f, 1.0f, 0.0f };
	const float omc = (float)minus(1.0, fcosSum((double)x));
	float m[3][4];
	rts_vc6_expr::axisRotationTryToRotate(m, axis, x);
	equal("axisRotationTryToRotate", x, 0, m[0][1], omc);
	rts_vc6_expr::axisRotationNeutron(m, axis, x);
	equal("axisRotationNeutron", x, 0, m[0][1], omc);
	equal("1 + cosUnrounded", x, 0, 1.0f + rts_vc6_expr::cosUnrounded(x), (float)plus(fcosSum((double)x), 1.0));
	equal("-1 + sinUnrounded", x, 0, -1.0f + rts_vc6_expr::sinUnrounded(x), (float)plus(fsinSum((double)x), -1.0));
	Matrix3D turned(true);
	turned.Set(x, 0, 0, 0, y, 1, 0, 0, 0, 0, 1, 0);
	equal("zRotationDiffUnrounded", x, y, rts_vc6_expr::zRotationDiffUnrounded<asIs>(a, turned), (float)(0.0 - fpatanPlus((double)y, (double)x, -(double)a)));
}
}

int main()
{
	WWMath::Init();
	uint64_t state = 531;
	for (int i = 0; i < 200000; ++i)
	{
		const uint64_t q = next(&state);
		angle((float)((double)(int64_t)q * 0x1p-60));		// -8 to 8
		angle((float)((double)(int64_t)q * (i & 1 ? 0x1p-48 : 0x1p-44)));	// to 2^15, 2^19
		const float y = (float)((int)(q & 0xffffff) - (1 << 23)) * 0x1p-11f, x = (float)((int)((q >> 24) & 0xffffff) - (1 << 23)) * 0x1p-11f;
		equal("WWMath::Atan2", y, x, WWMath::Atan2(y, x), rts_vc6_trig::atan2Float(y, x));
		equal("WWMath::Atan2f", y, x, WWMath::Atan2f(y, x), rts_vc6_trig::atan2Float(y, x));
		const float c = (float)((int)(q & 0xffffff) - (1 << 23)) * 0x1p-23f;	// a cosine: -1 to 1
		const float acosine = (float)rts_vc6_crt::acos((double)c), asine = (float)rts_vc6_crt::asin((double)c);
		equal("WWMath::Acos", c, 0, WWMath::Acos(c), acosine);
		equal("WWMath::Acosf", c, 0, WWMath::Acosf(c), acosine);
		equal("ACos", c, 0, ACos(c), acosine);
		equal("WWMath::Asin", c, 0, WWMath::Asin(c), asine);
		equal("WWMath::Asinf", c, 0, WWMath::Asinf(c), asine);
		equal("ASin", c, 0, ASin(c), asine);
		const float base = fabsf(y), power = (float)((q >> 48) & 7) * 0.5f;
		equal("WWMath::Powf", base, power, WWMath::Powf(base, power), (float)rts_vc6_crt::pow((double)base, (double)power));
	}
	for (int i = 0; i < 20000; ++i)
	{
		const uint64_t q = next(&state);
		const float x = (float)((int)((q >> 24) & 0xffffff) - (1 << 23)) * 0x1p-11f, y = (float)((int)(q & 0xffffff) - (1 << 23)) * 0x1p-11f;
		const float small = (float)ldexp(1.0 + (double)(q >> 12) * 0x1p-52, -(i % 22));
		expressions(i & 1 ? small : 3.14159274f - small, y, 0);
		expressions(x, y, rts_vc6_trig::atan2Float(y, x));
	}
	// Those that no C library gives the x87's float for (batch 53b).
	static const uint32_t apart[] = { 0x46199998u, 0x49795cacu };
	for (uint32_t u : apart)
		angle(floatOf(u)), angle(-floatOf(u));
	for (int i = 0; i < 4096; ++i)
	{
		const float a = (float)(i - 2048) / 2048.0f;
		equal("WWMath::Fast_Acos", a, 0, WWMath::Fast_Acos(a), WWMath::Fast_Acos(a));
		equal("WWMath::Fast_Asin", a, 0, WWMath::Fast_Asin(a), WWMath::Fast_Asin(a));
		equal("WWMath::Fast_Sin", a * 7, 0, WWMath::Fast_Sin(a * 7), WWMath::Fast_Sin(a * 7));
		equal("WWMath::Fast_Cos", a * 7, 0, WWMath::Fast_Cos(a * 7), WWMath::Fast_Cos(a * 7));
	}
	WWMath::Shutdown();
	printf("hash %016llx\n", (unsigned long long)hash);
	if (hash != CallersHash)
	{
		printf("FAIL: the committed hash is %016llx\n", (unsigned long long)CallersHash);
		++failures;
	}
	printf("vc6_trig_callers: %s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
