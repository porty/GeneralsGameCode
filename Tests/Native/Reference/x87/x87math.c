/* Reference build only (cmake/reference-x87.cmake; MinGW i686, cdecl: the
   argument at 4(%esp), the result in st(0)): the C math functions as VC6
   computes them inline (/Oi: fsin, fcos, fptan, fpatan, fsqrt), as whole
   functions in x87 assembly, so nothing a compiler emits around them (or the
   optimization level) changes what they compute. Each leaves the x87 result
   in st(0) unrounded, as VC6's inline code leaves it in a register: the caller
   rounds it where VC6's code would (a float store, (float)sin((double)x)).
   fsin, fcos, fptan and fpatan ignore the precision control; fsqrt follows it
   (the game sets 24 bits, setFPMode). A GCC caller compiled at -O0 may spill
   the result as a double before rounding it to float (two roundings where
   VC6 has one); that differs only for results within 2^-53 relative of a
   float rounding tie. */

#define X87_NAKED __attribute__((naked, used))

X87_NAKED double sin(double x) { __asm__ ("fldl 4(%esp)\n\tfsin\n\tret"); }
X87_NAKED double cos(double x) { __asm__ ("fldl 4(%esp)\n\tfcos\n\tret"); }
X87_NAKED double tan(double x) { __asm__ ("fldl 4(%esp)\n\tfptan\n\tfstp %st(0)\n\tret"); }
X87_NAKED double sqrt(double x) { __asm__ ("fldl 4(%esp)\n\tfsqrt\n\tret"); }
/* fpatan: arctan(st(1) / st(0)) with the quadrant, i.e. atan2(st(1), st(0)). */
X87_NAKED double atan2(double y, double x) { __asm__ ("fldl 4(%esp)\n\tfldl 12(%esp)\n\tfpatan\n\tret"); }
X87_NAKED double atan(double x) { __asm__ ("fldl 4(%esp)\n\tfld1\n\tfpatan\n\tret"); }
X87_NAKED float sinf(float x) { __asm__ ("flds 4(%esp)\n\tfsin\n\tret"); }
X87_NAKED float cosf(float x) { __asm__ ("flds 4(%esp)\n\tfcos\n\tret"); }
X87_NAKED float tanf(float x) { __asm__ ("flds 4(%esp)\n\tfptan\n\tfstp %st(0)\n\tret"); }
X87_NAKED float sqrtf(float x) { __asm__ ("flds 4(%esp)\n\tfsqrt\n\tret"); }
X87_NAKED float atan2f(float y, float x) { __asm__ ("flds 4(%esp)\n\tflds 8(%esp)\n\tfpatan\n\tret"); }
X87_NAKED float atanf(float x) { __asm__ ("flds 4(%esp)\n\tfld1\n\tfpatan\n\tret"); }

/* acos and asin: MSVCRT.DLL imports in the retail Game.dat (_CIacos, _CIasin),
   not inline code; modelled (a guess, not the real MSVCRT) as computed at
   64-bit precision control and returned rounded to double:
   fpatan(sqrt((1 - x)(1 + x)), x). The control word is changed and restored
   inside the one assembly body, so no compiled arithmetic runs between. Stack:
   0(%esp) the caller's control word, 2(%esp) the 64-bit one, 4(%esp) the
   double result; the argument at 16(%esp) (float: the same slot). */
#define X87_ARC_BODY(load, order) \
	__asm__ ("subl $12, %esp\n\t" \
		"fnstcw (%esp)\n\tmovw (%esp), %ax\n\torw $0x300, %ax\n\tmovw %ax, 2(%esp)\n\tfldcw 2(%esp)\n\t" \
		load " 16(%esp)\n\t"				/* x */ \
		"fld1\n\tfsub %st(1), %st\n\t"		/* 1 - x, x */ \
		"fld1\n\tfadd %st(2), %st\n\t"		/* 1 + x, 1 - x, x */ \
		"fmulp\n\tfsqrt\n\t"				/* s, x */ \
		order								/* asin: atan2(x, s); acos: atan2(s, x) */ \
		"fpatan\n\t" \
		"fstpl 4(%esp)\n\tfldl 4(%esp)\n\t"	/* rounded to double */ \
		"fldcw (%esp)\n\taddl $12, %esp\n\tret")
X87_NAKED double asin(double x) { X87_ARC_BODY("fldl", ""); }
X87_NAKED double acos(double x) { X87_ARC_BODY("fldl", "fxch %st(1)\n\t"); }
X87_NAKED float asinf(float x) { X87_ARC_BODY("flds", ""); }
X87_NAKED float acosf(float x) { X87_ARC_BODY("flds", "fxch %st(1)\n\t"); }
