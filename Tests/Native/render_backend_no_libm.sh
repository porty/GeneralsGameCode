#!/bin/sh
# The render backend library must not call the C library's transcendental
# functions: their last bits differ between C libraries and versions, and the
# software device's pixels are pinned (docs/renderer-backend-design.md,
# "Deterministic"). Lists the archive's undefined symbols with nm and fails
# on any log/exp/pow/trigonometric function; skipped (77) without nm.
#
#   render_backend_no_libm.sh LIBRARY
set -u
lib=$1
if ! command -v nm > /dev/null 2>&1; then
	echo "render_backend_no_libm: no nm; skipped"
	exit 77
fi
undefined=$(nm -u "$lib") || { echo "render_backend_no_libm: FAIL: nm could not read $lib"; exit 1; }
found=$(printf '%s\n' "$undefined" | awk '{ print $NF }' | sed 's/@.*//' \
	| grep -Ex '_*(log|log2|log10|log1p|exp|exp2|expm1|pow|sin|cos|tan|sincos|asin|acos|atan|atan2|sinh|cosh|tanh|cbrt|hypot)[fl]?(_finite)?' | sort -u)
if [ -n "$found" ]; then
	echo "render_backend_no_libm: FAIL: the library calls the C library's" $found
	exit 1
fi
echo "render_backend_no_libm: no C library transcendental is called ($(printf '%s\n' "$undefined" | grep -c .) undefined symbols checked)"
