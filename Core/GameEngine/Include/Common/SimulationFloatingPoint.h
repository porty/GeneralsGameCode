#pragma once

// Calling-thread simulation floating-point environment for native (non-Windows)
// builds. Windows keeps _fpreset/_controlfp in setFPMode().
//
// resetSimulationFloatingPoint() puts the calling thread into one known state:
// round to nearest, all exceptions masked and cleared, no flush-to-zero or
// denormals-are-zero. It returns false if the hardware did not accept it.
//
// Determinism: this makes repeated runs on one architecture/compiler/flag set
// start from the same state. It does not establish bit-identical results across
// architectures, nor retail (VC6 x87) simulation compatibility:
//  - x86/x86_64: x87 is set to 24-bit precision like the retail build, but
//    x86_64 compilers do float math in SSE, which always rounds to the operand
//    width; x87 precision control only affects code that still uses x87.
//  - arm64: there is no precision-control equivalent (float math is IEEE single).
//    cmake/compilers.cmake passes -ffp-contract=off so a*b+c is not fused into
//    FMA; targets built outside that setting lose this guarantee.
// No test currently compares simulation results across architectures.
#ifndef _WIN32

#include <fenv.h>

#if defined(__x86_64__) || defined(__i386__)
#if defined(__SSE__) || defined(__x86_64__)
#include <xmmintrin.h>
#define RTS_SIMULATION_FP_HAS_MXCSR 1
#endif

inline bool resetSimulationFloatingPoint()
{
    if (fesetenv(FE_DFL_ENV) != 0) return false;
    // FINIT also empties the x87 stack, as the legacy _fpreset does.
    __asm__ volatile("fninit");
    const unsigned short control = 0x007f; // all masked, nearest, 24-bit x87
    __asm__ volatile("fldcw %0" : : "m" (control));
    unsigned short actual;
    __asm__ volatile("fnstcw %0" : "=m" (actual));
    bool ok = actual == control;
#ifdef RTS_SIMULATION_FP_HAS_MXCSR
    _mm_setcsr(0x1f80); // all masked, nearest, gradual underflow, clear flags
    ok = ok && _mm_getcsr() == 0x1f80;
#endif
    return ok && fegetround() == FE_TONEAREST && fetestexcept(FE_ALL_EXCEPT) == 0;
}

#elif defined(__aarch64__)
#include <stdint.h>

// FPCR fields that must be zero: RMode[23:22] (nearest), FZ[24], DN[25], AHP[26],
// FZ16[19], and the trap enables IOE..IXE[12:8] and IDE[15].
#define RTS_SIMULATION_FPCR_MASK ((UINT64_C(3) << 22) | (UINT64_C(1) << 24) | \
    (UINT64_C(1) << 25) | (UINT64_C(1) << 26) | (UINT64_C(1) << 19) | UINT64_C(0x9f00))

inline uint64_t readSimulationFPCR()
{
    uint64_t value;
    __asm__ volatile("mrs %0, fpcr" : "=r" (value));
    return value;
}

inline bool resetSimulationFloatingPoint()
{
    if (fesetenv(FE_DFL_ENV) != 0) return false;
    // FE_DFL_ENV is the default on glibc and Darwin; make the fields explicit anyway.
    const uint64_t control = readSimulationFPCR() & ~RTS_SIMULATION_FPCR_MASK;
    __asm__ volatile("msr fpcr, %0" : : "r" (control));
    __asm__ volatile("msr fpsr, %0" : : "r" (UINT64_C(0))); // clear cumulative flags
    return (readSimulationFPCR() & RTS_SIMULATION_FPCR_MASK) == 0 &&
        fegetround() == FE_TONEAREST && fetestexcept(FE_ALL_EXCEPT) == 0;
}

#else
#error "SimulationFloatingPoint.h: no simulation floating-point reset for this architecture (supported: x86, x86_64, arm64)"
#endif

#endif // !_WIN32
