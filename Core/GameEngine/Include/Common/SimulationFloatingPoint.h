#pragma once

// Calling-thread simulation environment. SSE arithmetic retains its own precision;
// x87 single precision does not establish retail simulation compatibility.
#if defined(__linux__) && defined(__x86_64__)
#include <fenv.h>
#include <xmmintrin.h>

inline bool resetSimulationFloatingPoint()
{
    if (fesetenv(FE_DFL_ENV) != 0) return false;
    // FINIT also empties the x87 stack, as the legacy _fpreset does.
    __asm__ volatile("fninit");
    const unsigned short control = 0x007f; // all masked, nearest, 24-bit x87
    __asm__ volatile("fldcw %0" : : "m" (control));
    _mm_setcsr(0x1f80); // all masked, nearest, gradual underflow, clear flags
    unsigned short actual;
    __asm__ volatile("fnstcw %0" : "=m" (actual));
    return actual == control && _mm_getcsr() == 0x1f80 &&
        fegetround() == FE_TONEAREST && fetestexcept(FE_ALL_EXCEPT) == 0;
}
#endif
