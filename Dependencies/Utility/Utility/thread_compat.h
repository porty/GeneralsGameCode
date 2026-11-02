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

// This file contains thread related functions for compatibility with non-windows platforms.
#pragma once
#include <cerrno>
#include <ctime>
#if defined(__linux__)
#include <sys/syscall.h>
#else
#include <pthread.h>
#endif
#include <unistd.h>

// Linux thread IDs fit the existing engine's integer ID fields. pthread_t is
// an opaque handle and must not be narrowed into those fields.
inline int GetCurrentThreadId()
{
#if defined(__linux__)
  return static_cast<int>(syscall(SYS_gettid));
#else
  return pthread_self();
#endif
}

inline void Sleep(int ms)
{
  if (ms < 0)
    return;
  timespec remaining{ms / 1000, (ms % 1000) * 1000000L};
  while (nanosleep(&remaining, &remaining) != 0 && errno == EINTR) {}
}
