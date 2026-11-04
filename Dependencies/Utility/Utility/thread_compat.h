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
#elif defined(__APPLE__)
#include <pthread.h>
#include <cstdint>
#else
#include <atomic>
#endif
#include <unistd.h>

// Returns a positive id that is unique among the process's live threads and
// fits the engine's integer thread-id fields. pthread_t is an opaque handle
// (a pointer on macOS) and must not be narrowed into those fields.
inline int GetCurrentThreadId()
{
#if defined(__linux__)
  // Kernel thread id: matches debuggers, top and /proc.
  return static_cast<int>(syscall(SYS_gettid));
#elif defined(__APPLE__)
  // System-wide 64-bit thread id; the kernel assigns these sequentially, so the
  // low 31 bits stay unique for any realistic process lifetime.
  uint64_t id = 0;
  pthread_threadid_np(nullptr, &id);
  return static_cast<int>(id & 0x7fffffff);
#else
  // Portable fallback: process-local sequential ids, assigned on first use.
  static std::atomic<int> next{1};
  thread_local const int id = next.fetch_add(1, std::memory_order_relaxed);
  return id;
#endif
}

inline void Sleep(int ms)
{
  if (ms < 0)
    return;
  timespec remaining{ms / 1000, (ms % 1000) * 1000000L};
  while (nanosleep(&remaining, &remaining) != 0 && errno == EINTR) {}
}
