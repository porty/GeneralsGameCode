#include "Common/SimulationFloatingPoint.h"
#include <thread>
#include <cstdlib>
static void check(bool value) { if (!value) std::abort(); }

// Perturbs flush-to-zero/denormal state that fesetenv alone might not cover.
static void perturbArchitectureState()
{
#if defined(__x86_64__) || defined(__i386__)
#ifdef RTS_SIMULATION_FP_HAS_MXCSR
    _mm_setcsr(_mm_getcsr() | 0x8040); // FTZ and DAZ
#endif
#elif defined(__aarch64__)
    const uint64_t control = readSimulationFPCR() | (UINT64_C(1) << 24) | (UINT64_C(1) << 25); // FZ, DN
    __asm__ volatile("msr fpcr, %0" : : "r" (control));
#endif
}

static bool architectureStatePerturbed()
{
#if defined(__x86_64__) || defined(__i386__)
#ifdef RTS_SIMULATION_FP_HAS_MXCSR
    return (_mm_getcsr() & 0x8040) == 0x8040;
#else
    return true;
#endif
#elif defined(__aarch64__)
    const uint64_t bits = (UINT64_C(1) << 24) | (UINT64_C(1) << 25);
    return (readSimulationFPCR() & bits) == bits;
#endif
}

static void checkArchitectureStateReset()
{
#if defined(__x86_64__) || defined(__i386__)
#ifdef RTS_SIMULATION_FP_HAS_MXCSR
    check(_mm_getcsr() == 0x1f80);
#endif
    unsigned short control;
    __asm__ volatile("fnstcw %0" : "=m" (control));
    check(control == 0x007f);
#elif defined(__aarch64__)
    check((readSimulationFPCR() & RTS_SIMULATION_FPCR_MASK) == 0);
#endif
}

int main()
{
    fenv_t saved;
    check(fegetenv(&saved) == 0);
    check(fesetround(FE_DOWNWARD) == 0);
    check(feraiseexcept(FE_INVALID | FE_INEXACT) == 0);
    perturbArchitectureState();
    check(architectureStatePerturbed());
    // The environment is per thread: a reset on a worker must not leak back.
    std::thread worker([] {
        check(resetSimulationFloatingPoint());
        check(fegetround() == FE_TONEAREST);
        check(fetestexcept(FE_ALL_EXCEPT) == 0);
        checkArchitectureStateReset();
    });
    worker.join();
    check(fegetround() == FE_DOWNWARD);
    check(architectureStatePerturbed());
    check(fetestexcept(FE_INVALID) != 0);
    check(resetSimulationFloatingPoint());
    checkArchitectureStateReset();
    check(resetSimulationFloatingPoint());
    check(fesetenv(&saved) == 0);
}
