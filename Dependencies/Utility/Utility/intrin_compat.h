/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// This file contains macros to help compiling on non-windows platforms and VC6 compatibility macros.
#pragma once

// 1 when _rdtsc reads the x86 time-stamp counter, so CPUID and TSC calibration
// apply; 0 on other architectures (see _rdtsc below).
#if defined(_WIN32) || defined(_M_IX86) || defined(__i386__) || defined(__x86_64__)
#define RTS_TICK_COUNTER_IS_X86_TSC 1
#else
#define RTS_TICK_COUNTER_IS_X86_TSC 0
#endif

// VC6 macros
#if defined(_MSC_VER) && _MSC_VER < 1300

#ifndef __debugbreak
#define __debugbreak() __asm { int 3 }
#endif

#ifndef _rdtsc
static inline __int64 _rdtsc()
{
	int h;
	int l;

	__asm {
		_emit 0Fh
		_emit 31h
		mov	[h],edx
		mov	[l],eax
	}

    __int64 result ((__int64)h << 32 | l);
    return result;
}
#endif //_rdtsc

#if defined _WIN32 && (defined _M_IX86 || defined _M_AMD64)
#ifndef cpuid
#define cpuid(regs, cpuid_type) __asm\
{\
    __asm { pushad }\
    __asm { mov eax,[cpuid_type] }\
    __asm { xor ebx,ebx }\
    __asm { xor ecx,ecx }\
    __asm { xor edx,edx }\
    __asm { cpuid}\
    __asm { mov [regs + 0],eax }\
    __asm { mov [regs + 4],ebx }\
    __asm { mov [regs + 8],ecx }\
    __asm { mov [regs + 12],edx }\
    __asm { popad }\
}
#endif
#endif //defined _WIN32 && (defined _M_IX86 || defined _M_AMD64)

#endif // defined(_MSC_VER) && _MSC_VER < 1300


// Non-VC6 macros
#if !(defined(_MSC_VER) && _MSC_VER < 1300)

#include <cstdint>

#if !defined(_lrotl) && !defined(_WIN32)
static inline uint32_t _lrotl(uint32_t value, int shift)
{
#if defined(__has_builtin) && __has_builtin(__builtin_rotateleft32)
    return __builtin_rotateleft32(value, shift);
#else
    shift &= 31;
    return ((value << shift) | (value >> (32 - shift)));
#endif
}
#endif

#ifndef _rdtsc
#ifdef _WIN32
#include <intrin.h>
#pragma intrinsic(__rdtsc)
#endif // _WIN32
#endif // _rdtsc
// _rdtsc is a free-running tick counter, not necessarily the CPU clock:
// - Windows and x86 (GCC/Clang): the time-stamp counter (RDTSC). Its rate must be
//   calibrated (CPUDetectClass does so at startup).
// - arm64: the generic timer's virtual count CNTVCT_EL0, readable from user space
//   on Linux and macOS, at the fixed rate CNTFRQ_EL0. __builtin_readcyclecounter
//   is not used there: on arm64 it reads PMCCNTR_EL0, which user space normally
//   cannot access (SIGILL).
// - anything else: CLOCK_MONOTONIC nanoseconds.
// RTS_TICK_COUNTER_IS_X86_TSC (defined at the top, for VC6 too) is 1 only when
// the counter is the x86 TSC; rts_tick_counter_frequency() returns the counter's
// fixed rate in ticks per second, or 0 when it must be calibrated.
#if !defined(_WIN32) && !RTS_TICK_COUNTER_IS_X86_TSC && !defined(__aarch64__)
#include <time.h>
#endif

#ifndef _rdtsc
static inline uint64_t _rdtsc()
{
#ifdef _WIN32
    return __rdtsc();
#elif defined(__i386__) || defined(__x86_64__)
    return __builtin_ia32_rdtsc();
#elif defined(__aarch64__)
    uint64_t ticks;
    __asm__ __volatile__("isb\n\tmrs %0, cntvct_el0" : "=r"(ticks) : : "memory");
    return ticks;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
#endif
}
#endif // _rdtsc

static inline uint64_t rts_tick_counter_frequency()
{
#if RTS_TICK_COUNTER_IS_X86_TSC
    return 0;
#elif defined(__aarch64__)
    uint64_t frequency;
    __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(frequency));
    return frequency;
#else
    return 1000000000u;
#endif
}

#ifdef _WIN32
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)
#elif defined(__has_builtin)
    #if __has_builtin(__builtin_return_address)
    static inline uintptr_t _ReturnAddress()
    {
        return reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    }
    #else
    #error "No implementation for _ReturnAddress"
    #endif
#else
#error "No implementation for _ReturnAddress"
#endif

#if defined(__has_builtin)
    #if  __has_builtin(__builtin_debugtrap)
    #define __debugbreak() __builtin_debugtrap()
    #elif __has_builtin(__builtin_trap)
    #define __debugbreak() __builtin_trap()
    #elif !defined(_MSC_VER)
    #error "No implementation for __debugbreak"
    #endif
#elif !defined(_MSC_VER)
#error "No implementation for __debugbreak"
#endif

#ifndef cpuid
#if (defined _M_IX86 || defined _M_X64 || defined __i386__ || defined __amd64__)
#ifdef _WIN32
#include <intrin.h>
#define cpuid(regs, cpuid_type) __cpuid(reinterpret_cast<int *>(regs), cpuid_type)
#elif (defined __clang__ || defined __GNUC__)
#include <cpuid.h>
#define cpuid(regs, cpuid_type) __cpuid(cpuid_type, regs[0], regs[1], regs[2], regs[3])
#endif
#endif // (defined _M_IX86 || defined _M_X64 || defined __i386__ || defined __amd64__)
#endif // cpuid
#ifndef cpuid
/* Just return 0 for everything if its not x86 or as fallback */
#include <string.h>
#define cpuid(regs, cpuid_type) memset(regs, 0, 16)
#endif // cpuid

#endif // !(defined(_MSC_VER) && _MSC_VER < 1300)
