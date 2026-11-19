// Production cpudetect.cpp runs CPUDetectInitClass at static initialization in
// every process that links it. This test links it and checks, on the build's own
// architecture, that the initializer completed and that _rdtsc ticks at the rate
// it reported: on x86 the calibrated TSC rate, elsewhere the counter's fixed rate
// (arm64 CNTFRQ_EL0, or CLOCK_MONOTONIC nanoseconds).
#include "cpudetect.h"
#include <Utility/intrin_compat.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unistd.h>

// WWLib's debug-new overloads (StringClass); the engine allocator is not linked.
void* operator new[](size_t size, const char*, int) { return ::operator new[](size); }
void operator delete[](void* p, const char*, int) { ::operator delete[](p); }

static void checkAt(bool ok, int line)
{
	if (!ok) { std::fprintf(stderr, "cpu_detect check failed at line %d\n", line); std::abort(); }
}
#define check(ok) checkAt((ok), __LINE__)

int main()
{
	const long long ticksPerSecond = CPUDetectClass::Get_Processor_Ticks_Per_Second();
	std::printf("ticks/s %lld, CPUID %d, speed %d MHz\n", ticksPerSecond,
		int(CPUDetectClass::Has_CPUID_Instruction()), CPUDetectClass::Get_Processor_Speed());
	check(ticksPerSecond > 0);
	check(CPUDetectClass::Get_Inv_Processor_Ticks_Per_Second() > 0.0);
#if RTS_TICK_COUNTER_IS_X86_TSC
	check(CPUDetectClass::Has_CPUID_Instruction());
#else
	check(!CPUDetectClass::Has_CPUID_Instruction());
	check(CPUDetectClass::Get_Processor_Speed() == 0); // unknown, not the timer rate
	check((unsigned long long)ticksPerSecond == rts_tick_counter_frequency());
#endif

	// The counter is monotonic and its reported rate matches wall time within a
	// generous tolerance (loaded CI machines and emulators).
	const auto wall0 = std::chrono::steady_clock::now();
	const unsigned long long tick0 = _rdtsc();
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	const unsigned long long tick1 = _rdtsc();
	const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
	check(tick1 > tick0);
	const double measured = double(tick1 - tick0) * CPUDetectClass::Get_Inv_Processor_Ticks_Per_Second();
	std::printf("100 ms sleep: wall %.3f s, counter %.3f s\n", wall, measured);
	check(measured > wall * 0.5 && measured < wall * 2.0);
	// The system's memory (batch 38: natively 0 before, which failed GameLOD's
	// 256 MB check and turned the shell map off): the total is the system's
	// physical memory, the available part at most that.
	const unsigned long long total = (unsigned long long)sysconf(_SC_PHYS_PAGES) * (unsigned long long)sysconf(_SC_PAGESIZE);
	std::printf("physical memory %llu bytes (system %llu), available %llu\n", (unsigned long long)CPUDetectClass::Get_Total_Physical_Memory(),
		total, (unsigned long long)CPUDetectClass::Get_Available_Physical_Memory());
	check(CPUDetectClass::Get_Total_Physical_Memory() == total);
	check(CPUDetectClass::Get_Available_Physical_Memory() > 0 && CPUDetectClass::Get_Available_Physical_Memory() <= total);
	check(CPUDetectClass::Get_Total_Virtual_Memory() >= CPUDetectClass::Get_Total_Physical_Memory());
	return 0;
}
