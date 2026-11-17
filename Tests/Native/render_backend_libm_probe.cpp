// A library that calls C library math functions the render backend must not
// (asinh, acosh, atanh, erf, lgamma, tgamma and a float cos: names the batch
// 29 pattern missed or the allowlist must catch), for
// native_render_backend_no_libm_self_test: render_backend_no_libm.sh has to
// fail on it.

#include <cmath>

extern "C" double render_backend_libm_probe(double x)
{
	return std::asinh(x) + std::acosh(x) + std::atanh(x) + std::erf(x) + std::lgamma(x) + std::tgamma(x)
		+ double(std::cos(float(x)));
}
