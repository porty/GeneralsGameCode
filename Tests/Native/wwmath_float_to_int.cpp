// WWMath::Float_To_Int_Chop and Float_To_Int_Floor natively: the results the
// 32-bit x86 code gives (the shift counts masked to 5 bits, wrapping
// arithmetic), with no undefined behavior (run under UBSan). The expected
// values follow the algorithm's x86 semantics, computed here in 64-bit
// arithmetic, plus the plain C conversions where the input is in range.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "WWMath/wwmath.h"

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {

int failures = 0;

void check(bool ok, const char *what, float f, long long got, long long want)
{
	if (!ok)
	{
		std::printf("FAIL %s(%a): %lld, expected %lld\n", what, (double)f, got, want);
		++failures;
	}
}

// The x86 code's chop: the integer part of |f| for |f| < 2^31 (0 below 1), with
// f's sign; for larger exponents the shift count wraps mod 32.
long long refChop(float f)
{
	uint32_t a;
	std::memcpy(&a, &f, 4);
	const int32_t sign = (int32_t)a >> 31;
	const uint32_t mantissa = (a & ((1u << 23) - 1)) | (1u << 23);
	const int32_t exponent = (int32_t)((a & 0x7fffffffu) >> 23) - 127;
	const uint32_t r = (mantissa << 8) >> ((31 - exponent) & 31);
	return (int32_t)(((r ^ (uint32_t)sign) - (uint32_t)sign) & ~(uint32_t)(exponent >> 31));
}

} // namespace

int main()
{
	const float values[] = {
		0.0f, -0.0f, 0.25f, -0.25f, 0.999f, -0.999f, 1.0f, -1.0f, 1.5f, -1.5f, 2.0f, -2.0f, 2.5f, -2.5f,
		123.0f, -123.0f, 123.75f, -123.75f, 16777216.0f, -16777216.0f, 2147483520.0f, -2147483520.0f,
		2147483648.0f, -2147483648.0f, 4294967296.0f, -4294967296.0f, 1e20f, -1e20f,
		std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::min(),
	};
	for (float f : values)
	{
		const long long chop = WWMath::Float_To_Int_Chop(f);
		check(chop == refChop(f), "Float_To_Int_Chop", f, chop, refChop(f));
		if (std::fabs(f) < 2147483648.0f)
		{
			check(chop == (long long)std::trunc(f), "Float_To_Int_Chop vs trunc", f, chop, (long long)std::trunc(f));
			const long long floor = WWMath::Float_To_Int_Floor(f);
			check(floor == (long long)std::floor(f), "Float_To_Int_Floor vs floor", f, floor, (long long)std::floor(f));
		}
		else
		{
			// Out of range: only defined behavior is checked (UBSan), and that both run.
			(void)WWMath::Float_To_Int_Floor(f);
		}
	}
	// The MSVC x87 sequences native builds follow: Float_To_Long's fistp rounds
	// to nearest even; Inv_Sqrt_Legacy's estimate and Newton steps (2 gives
	// 0x3F3504F2, not 1/sqrt(2)'s 0x3F3504F3; the x87 sequence at 24-bit
	// precision was compared bit for bit on 2,000,000 inputs).
	check(WWMath::Float_To_Long(2.5f) == 2, "Float_To_Long", 2.5f, WWMath::Float_To_Long(2.5f), 2);
	check(WWMath::Float_To_Long(3.5f) == 4, "Float_To_Long", 3.5f, WWMath::Float_To_Long(3.5f), 4);
	check(WWMath::Float_To_Long(-2.5f) == -2, "Float_To_Long", -2.5f, WWMath::Float_To_Long(-2.5f), -2);
	check(WWMath::Float_To_Long(2.7f) == 3, "Float_To_Long", 2.7f, WWMath::Float_To_Long(2.7f), 3);
	check(WWMath::Float_To_Long(3.0e9f) == INT_MIN, "Float_To_Long out of range", 3.0e9f, WWMath::Float_To_Long(3.0e9f), INT_MIN);
	{
		const float r = WWMath::Inv_Sqrt_Legacy(2.0f);
		const long long bits = (long long)std::bit_cast<unsigned int>(r);
		check(bits == 0x3F3504F2, "Inv_Sqrt_Legacy bits", 2.0f, bits, 0x3F3504F2);
		const float r4 = WWMath::Inv_Sqrt_Legacy(4.0f);
		check(std::fabs(r4 - 0.5f) < 1e-6f, "Inv_Sqrt_Legacy(4) near 0.5", 4.0f, (long long)(r4 * 1e6f), 500000);
	}
	std::printf("%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
