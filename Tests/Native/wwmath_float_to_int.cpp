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

#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
// WWMath::Inv_Sqrt_Legacy's MSVC x87 sequence at 24-bit precision control.
float x87InvSqrt(float a)
{
	unsigned short cw, pc24;
	__asm__ volatile("fnstcw %0" : "=m"(cw));
	pc24 = (unsigned short)(cw & ~0x300);
	__asm__ volatile("fldcw %0" : : "m"(pc24));
	const unsigned int ab = std::bit_cast<unsigned int>(a);
	const float y0 = std::bit_cast<float>(ab - 0x800000u);
	const float r0 = std::bit_cast<float>((0xbe6eb508u - ab) >> 1);
	const float one5 = 1.5f;
	float ret;
	__asm__ volatile(
		"flds %[r]\n\tfmul %%st(0),%%st\n\tflds %[r]\n\tfxch %%st(1)\n\tfmuls %[y0]\n\tflds %[c]\n\tfld %%st(0)\n\t"
		"fsub %%st(2),%%st\n\t"
		"fld %%st(1)\n\tfxch %%st(1)\n\tfmul %%st,%%st(3)\n\tfmul %%st,%%st(3)\n\tfmulp %%st,%%st(4)\n\t"
		"fsub %%st(2),%%st\n\tfmul %%st,%%st(2)\n\tfmul %%st,%%st(3)\n\tfmulp %%st,%%st(2)\n\tfxch %%st(1)\n\t"
		"fsubrp %%st,%%st(1)\n\t"		// MASM's fsubp st(1),st (GAS swaps the r)
		"fmulp %%st,%%st(1)\n\tfstps %[out]\n\t"
		: [out] "=m"(ret) : [r] "m"(r0), [y0] "m"(y0), [c] "m"(one5)
		: "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)");
	__asm__ volatile("fldcw %0" : : "m"(cw));
	return ret;
}
#endif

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
	// fistp into 32 bits: the integer indefinite for out of range, infinities
	// and NaN; the double version's rounding near the bounds.
	{
		const float nanF = std::numeric_limits<float>::quiet_NaN(), infF = std::numeric_limits<float>::infinity();
		const double nanD = std::numeric_limits<double>::quiet_NaN();
		struct { float f; long long want; } fl[] = {
			{ nanF, INT_MIN }, { infF, INT_MIN }, { -infF, INT_MIN }, { 2147483520.0f, 2147483520LL },
			{ -2147483648.0f, INT_MIN }, { 2147483648.0f, INT_MIN }, { -3.0e9f, INT_MIN },
		};
		for (const auto &c : fl)
		{
			check(WWMath::Float_To_Long(c.f) == c.want, "Float_To_Long(float) bound", c.f, WWMath::Float_To_Long(c.f), c.want);
			const long long ff = fast_float2long_round(c.f);
			check(ff == c.want, "fast_float2long_round bound", c.f, ff, c.want);
		}
		struct { double d; long long want; } dl[] = {
			{ nanD, INT_MIN }, { 2147483647.4, 2147483647LL }, { 2147483647.5, INT_MIN }, { -2147483648.5, INT_MIN },
			{ -2147483648.7, INT_MIN }, { -2147483647.5, -2147483648LL }, { 2.5, 2 }, { -3.5, -4 },
		};
		for (const auto &c : dl)
			check(WWMath::Float_To_Long(c.d) == c.want, "Float_To_Long(double)", (float)c.d, WWMath::Float_To_Long(c.d), c.want);
		check(fast_float2long_round(2.5f) == 2 && fast_float2long_round(3.5f) == 4 && fast_float2long_round(-2.5f) == -2,
			"fast_float2long_round ties to even", 2.5f, fast_float2long_round(2.5f), 2);
	}
	{
		const float r = WWMath::Inv_Sqrt_Legacy(2.0f);
		const long long bits = (long long)std::bit_cast<unsigned int>(r);
		check(bits == 0x3F3504F2, "Inv_Sqrt_Legacy bits", 2.0f, bits, 0x3F3504F2);
		// The x87 exponent range: 0x7f000000's intermediates leave float's range.
		const float big = std::bit_cast<float>(0x7f000000u);
		const long long bigBits = (long long)std::bit_cast<unsigned int>(WWMath::Inv_Sqrt_Legacy(big));
		check(bigBits == 0x1FB504F2, "Inv_Sqrt_Legacy(0x7f000000) bits", big, bigBits, 0x1FB504F2);
		const float r4 = WWMath::Inv_Sqrt_Legacy(4.0f);
		check(std::fabs(r4 - 0.5f) < 1e-6f, "Inv_Sqrt_Legacy(4) near 0.5", 4.0f, (long long)(r4 * 1e6f), 500000);
	}
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
	{
		// The emulation against MSVC's x87 sequence itself (GAS spelling) at
		// 24-bit precision control, on a sample of positive floats.
		int differ = 0, compared = 0;
		for (unsigned int b = 1; b < 0x7f800000u; b += 4099)
		{
			const float a = std::bit_cast<float>(b);
			if (std::bit_cast<unsigned int>(x87InvSqrt(a)) != std::bit_cast<unsigned int>(WWMath::Inv_Sqrt_Legacy(a)))
				++differ;
			++compared;
		}
		std::printf("Inv_Sqrt_Legacy against the x87 sequence: %d of %d differ\n", differ, compared);
		check(differ == 0, "Inv_Sqrt_Legacy equals the x87 sequence", 0.0f, differ, 0);
	}
#endif
	std::printf("%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
