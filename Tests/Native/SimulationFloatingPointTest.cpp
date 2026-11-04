#include "Common/SimulationFloatingPoint.h"
#include <thread>
#include <cstdlib>
static void check(bool value) { if (!value) std::abort(); }
int main()
{
    fenv_t saved;
    check(fegetenv(&saved) == 0);
    check(fesetround(FE_DOWNWARD) == 0);
    check(feraiseexcept(FE_INVALID | FE_INEXACT) == 0);
    _mm_setcsr(_mm_getcsr() | 0x8040); // FTZ and DAZ
    std::thread worker([] {
        check(resetSimulationFloatingPoint());
        check(fegetround() == FE_TONEAREST);
        check(fetestexcept(FE_ALL_EXCEPT) == 0);
        check(_mm_getcsr() == 0x1f80);
        unsigned short control;
        __asm__ volatile("fnstcw %0" : "=m" (control));
        check(control == 0x007f);
    });
    worker.join();
    check(fegetround() == FE_DOWNWARD);
    check((_mm_getcsr() & 0x8040) == 0x8040);
    check(fetestexcept(FE_INVALID) != 0);
    check(resetSimulationFloatingPoint());
    check(resetSimulationFloatingPoint());
    check(fesetenv(&saved) == 0);
}
