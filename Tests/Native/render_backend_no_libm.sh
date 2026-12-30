#!/bin/sh
# The render backend library may reference only the C library math functions
# whose results IEEE-754 fixes exactly (an allowlist): their last bits cannot
# differ between C libraries and versions, while a transcendental's can, and
# the software device's pixels are pinned (docs/renderer-backend-design.md,
# "Deterministic"). Lists the archive's undefined symbols with nm, keeps the
# ones that are math functions (the names libm exports, from the compiler's
# libm.so.6; without one, the C99/POSIX <math.h> names), and fails on any
# that is not allowed. Skipped (77) without nm. NM names the nm to use (the
# test sets the toolchain's, CMAKE_NM: a cross build's objects are the
# target's; batch 45).
#
#   render_backend_no_libm.sh LIBRARY [CXX]
set -u
lib=$1
cxx=${2:-c++}
nm=${NM:-nm}
# Exact by IEEE-754 (correctly rounded or no rounding at all).
allowed='floor floorf ceil ceilf trunc truncf frexp frexpf ldexp ldexpf fmod fmodf sqrt sqrtf fabs fabsf copysign copysignf'
if ! command -v "$nm" > /dev/null 2>&1; then
	echo "render_backend_no_libm: no nm ($nm); skipped"
	exit 77
fi
undefined=$("$nm" -u "$lib") || { echo "render_backend_no_libm: FAIL: nm could not read $lib"; exit 1; }
names=$(printf '%s\n' "$undefined" | awk 'NF { print $NF }' | sed 's/@.*//' | sort -u)
# (Mach-O's C symbols have an underscore in front: _pow; batch 53.)
[ "$(uname)" != Darwin ] || names=$(printf '%s\n' "$names" | sed 's/^_//' | sort -u)
libm=$("$cxx" -print-file-name=libm.so.6 2>/dev/null)
if [ -n "$libm" ] && [ -f "$libm" ] && math=$("$nm" -D --defined-only "$libm" 2>/dev/null | awk 'NF { print $NF }' | sed 's/@.*//' | sort -u) && [ -n "$math" ]; then
	source="libm's $(printf '%s\n' "$math" | grep -c .) exported names ($libm)"
else
	# The C99 and POSIX <math.h> functions, each with its f and l forms.
	math=$(for f in acos asin atan atan2 cos sin tan sincos acosh asinh atanh cosh sinh tanh exp exp2 exp10 expm1 \
		frexp ilogb ldexp log log10 log1p log2 logb modf scalb scalbn scalbln significand cbrt fabs hypot pow pow10 sqrt \
		erf erfc lgamma lgamma_r tgamma gamma ceil floor nearbyint rint lrint llrint round lround llround trunc fmod \
		remainder drem remquo copysign nan nextafter nexttoward fdim fmax fmin fma j0 j1 jn y0 y1 yn; do
		printf '%s\n%sf\n%sl\n__%s_finite\n__%sf_finite\n' "$f" "$f" "$f" "$f" "$f"; done | sort -u)
	source="the C99/POSIX <math.h> names (no libm.so.6 from $cxx)"
fi
used=$(printf '%s\n' "$names" | grep -Fx "$math")
bad=
for f in $used; do
	case " $allowed " in
	*" $f "*) ;;
	*) bad="$bad $f" ;;
	esac
done
if [ -n "$bad" ]; then
	echo "render_backend_no_libm: FAIL: the library calls C library math functions outside the exact ones:$bad"
	exit 1
fi
echo "render_backend_no_libm: math functions referenced:" $used "(all exact; checked against $source)"
