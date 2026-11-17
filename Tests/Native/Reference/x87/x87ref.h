/* Reference build only (cmake/reference-x87.cmake force-includes this into every
   C and C++ unit of an RTS_REFERENCE_X87 build): the x87 instruction sequences
   the shipped VC6 game runs where native builds emulate them in C++, so the
   reference computes them with the x87 itself instead of sharing the native
   emulation. WWMath::Inv_Sqrt_Legacy, both WWMath::Float_To_Long and
   fast_float2long_round (BaseFunctions.h) use these when they are defined.
   They run at the precision control and rounding mode the game set (setFPMode:
   24 bits, to nearest), as VC6's inline assembly does. */
#pragma once
#if defined(RTS_REFERENCE_X87) && defined(__GNUC__) && defined(__i386__)

/* WWMath::Inv_Sqrt_Legacy's MSVC sequence in GAS spelling (MASM's
   fsubp st(1),st is GAS's fsubrp %st,%st(1)); the same text as
   native_wwmath_float_to_int's x87InvSqrt, which checks the native emulation
   against it. The scratch values MSVC keeps below esp are memory operands. */
static inline float rts_x87_inv_sqrt_legacy(float a)
{
	unsigned int abits, y0bits, r0bits;
	float y0, r0, retval;
	const float one5 = 1.5f;
	__builtin_memcpy(&abits, &a, 4);
	y0bits = abits - 0x800000u;				/* a/2 */
	r0bits = (0xbe6eb508u - abits) >> 1;	/* the first estimate */
	__builtin_memcpy(&y0, &y0bits, 4);
	__builtin_memcpy(&r0, &r0bits, 4);
	__asm__ volatile(
		"flds %[r]\n\tfmul %%st(0),%%st\n\tflds %[r]\n\tfxch %%st(1)\n\tfmuls %[y0]\n\tflds %[c]\n\tfld %%st(0)\n\t"
		"fsub %%st(2),%%st\n\t"
		"fld %%st(1)\n\tfxch %%st(1)\n\tfmul %%st,%%st(3)\n\tfmul %%st,%%st(3)\n\tfmulp %%st,%%st(4)\n\t"
		"fsub %%st(2),%%st\n\tfmul %%st,%%st(2)\n\tfmul %%st,%%st(3)\n\tfmulp %%st,%%st(2)\n\tfxch %%st(1)\n\t"
		"fsubrp %%st,%%st(1)\n\tfmulp %%st,%%st(1)\n\tfstps %[out]\n\t"
		: [out] "=m"(retval) : [r] "m"(r0), [y0] "m"(y0), [c] "m"(one5)
		: "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)", "memory");
	return retval;
}

/* fld and fistp into a 32-bit integer, as VC6's Float_To_Long and
   fast_float2long_round: the rounding mode's result, the integer indefinite
   0x80000000 out of range. */
static inline long rts_x87_fistp_float(float f)
{
	long i;
	__asm__ volatile("flds %1\n\tfistpl %0" : "=m"(i) : "m"(f) : "st", "memory");
	return i;
}
static inline long rts_x87_fistp_double(double f)
{
	long i;
	__asm__ volatile("fldl %1\n\tfistpl %0" : "=m"(i) : "m"(f) : "st", "memory");
	return i;
}

#define RTS_X87_INV_SQRT_LEGACY(a) rts_x87_inv_sqrt_legacy(a)
#define RTS_X87_FISTP_FLOAT(f) rts_x87_fistp_float(f)
#define RTS_X87_FISTP_DOUBLE(f) rts_x87_fistp_double(f)

#endif
