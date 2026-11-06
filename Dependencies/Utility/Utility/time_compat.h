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

// This file contains the time functions for compatibility with non-windows platforms.
#pragma once
#include <time.h>

#define TIMERR_NOERROR 0
typedef int MMRESULT;
static inline MMRESULT timeBeginPeriod(int) { return TIMERR_NOERROR; }
static inline MMRESULT timeEndPeriod(int) { return TIMERR_NOERROR; }

inline unsigned int timeGetTime()
{
  struct timespec ts;
#ifdef CLOCK_BOOTTIME
  // Linux: counts time spent suspended, like the Windows system time.
  clock_gettime(CLOCK_BOOTTIME, &ts);
#else
  // Darwin has no CLOCK_BOOTTIME; its CLOCK_MONOTONIC already counts time
  // asleep (CLOCK_UPTIME_RAW is the one that stops), so it is the equivalent.
  clock_gettime(CLOCK_MONOTONIC, &ts);
#endif
  return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
// The Windows performance counter: a monotonic count of nanoseconds, so the
// frequency is 10^9. Callers use QuadPart (or cast an __int64 to LARGE_INTEGER*).
typedef union _LARGE_INTEGER
{
  struct
  {
    unsigned int LowPart;
    int HighPart;
  };
  long long QuadPart;
} LARGE_INTEGER;
static_assert(sizeof(LARGE_INTEGER) == 8, "LARGE_INTEGER is 64 bits");
inline int QueryPerformanceCounter(LARGE_INTEGER *count)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  count->QuadPart = (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
  return 1;
}
inline int QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
  frequency->QuadPart = 1000000000LL;
  return 1;
}

inline unsigned int GetTickCount()
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  // Return ms since boot
  return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

