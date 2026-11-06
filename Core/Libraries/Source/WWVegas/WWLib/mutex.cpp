/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

#include "mutex.h"
#ifdef _WIN32
#include "WWDebug/wwdebug.h"
#endif
#ifdef _WIN32
#include <windows.h>
#endif

#ifndef _WIN32
#include <pthread.h>
#include <cerrno>
// ThreadSanitizer (GCC 14's libtsan) does not intercept pthread_mutex_clocklock:
// it would miss the acquisition and report the matching unlock. Its builds use
// pthread_mutex_timedlock (CLOCK_REALTIME deadline), which it does intercept.
#if defined(__SANITIZE_THREAD__)
#define WWLIB_MUTEX_THREAD_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define WWLIB_MUTEX_THREAD_SANITIZER 1
#endif
#endif
#if defined(WWLIB_MUTEX_THREAD_SANITIZER) && defined(WWLIB_HAVE_PTHREAD_MUTEX_CLOCKLOCK)
#undef WWLIB_HAVE_PTHREAD_MUTEX_CLOCKLOCK
#endif
#include <cstdio>
#include <cstdlib>
#include <ctime>
#ifdef __APPLE__
#include <chrono>
#include <thread>
#endif

namespace {
void CheckMutexError(int error)
{
    if (error) {
        std::fprintf(stderr, "Native mutex failure: %d\n", error);
        std::abort();
    }
}

pthread_mutex_t* CreateNativeMutex()
{
    // Use libc allocation: WWLib's game allocator may itself need synchronization.
    auto* mutex = static_cast<pthread_mutex_t*>(std::malloc(sizeof(pthread_mutex_t)));
    if (!mutex) std::abort();
    pthread_mutexattr_t attributes;
    CheckMutexError(pthread_mutexattr_init(&attributes));
    CheckMutexError(pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE));
    CheckMutexError(pthread_mutex_init(mutex, &attributes));
    CheckMutexError(pthread_mutexattr_destroy(&attributes));
    return mutex;
}

void DestroyNativeMutex(void* handle)
{
    CheckMutexError(pthread_mutex_destroy(static_cast<pthread_mutex_t*>(handle)));
    std::free(handle);
}
}
#endif

// ----------------------------------------------------------------------------

MutexClass::MutexClass(const char* name) : handle(nullptr), locked(false)
{
	#ifndef _WIN32
		(void)name;
        handle = CreateNativeMutex();
	#else
		handle=CreateMutex(nullptr,false,name);
		WWASSERT(handle);
	#endif
}

MutexClass::~MutexClass()
{
	#ifndef _WIN32
		DestroyNativeMutex(handle);
	#else
		WWASSERT(!locked); // Can't delete locked mutex!
		CloseHandle(handle);
	#endif
}

bool MutexClass::Lock(int time)
{
	#ifndef _WIN32
		if (time < 0 && time != WAIT_INFINITE) return false;
        auto* mutex = static_cast<pthread_mutex_t*>(handle);
        int result;
        if (time == WAIT_INFINITE) {
            result = pthread_mutex_lock(mutex);
        } else if (time == 0) {
            result = pthread_mutex_trylock(mutex);
#if defined(__APPLE__) && !defined(WWLIB_HAVE_PTHREAD_MUTEX_CLOCKLOCK)
        } else {
            // Darwin has neither pthread_mutex_clocklock nor pthread_mutex_timedlock:
            // poll trylock against a steady-clock deadline.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(time);
            while ((result = pthread_mutex_trylock(mutex)) == EBUSY &&
                   std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::microseconds(500));
#else
        } else {
            timespec deadline;
#ifdef WWLIB_HAVE_PTHREAD_MUTEX_CLOCKLOCK
            const clockid_t clock = CLOCK_MONOTONIC;
#else
            const clockid_t clock = CLOCK_REALTIME;
#endif
            if (clock_gettime(clock, &deadline) != 0) CheckMutexError(errno);
            deadline.tv_sec += time / 1000;
            deadline.tv_nsec += (time % 1000) * 1000000L;
            if (deadline.tv_nsec >= 1000000000L) {
                ++deadline.tv_sec;
                deadline.tv_nsec -= 1000000000L;
            }
#ifdef WWLIB_HAVE_PTHREAD_MUTEX_CLOCKLOCK
            result = pthread_mutex_clocklock(mutex, clock, &deadline);
#else
            result = pthread_mutex_timedlock(mutex, &deadline);
#endif
#endif
        }
        if (result == EBUSY || result == ETIMEDOUT) return false;
        CheckMutexError(result);
        return true;
	#else
		int res = WaitForSingleObject(handle,time==WAIT_INFINITE ? INFINITE : time);
		if (res!=WAIT_OBJECT_0) return false;
		locked++;
		return true;
	#endif
}

void MutexClass::Unlock()
{
	#ifndef _WIN32
		CheckMutexError(pthread_mutex_unlock(static_cast<pthread_mutex_t*>(handle)));
	#else
		WWASSERT(locked);
		locked--;
		int res=ReleaseMutex(handle);
		res;	// silence compiler warnings
		WWASSERT(res);
	#endif
}

// ----------------------------------------------------------------------------

MutexClass::LockClass::LockClass(MutexClass& mutex_,int time) : mutex(mutex_)
{
	failed=!mutex.Lock(time);
}

MutexClass::LockClass::~LockClass()
{
	if (!failed) mutex.Unlock();
}







// ----------------------------------------------------------------------------

CriticalSectionClass::CriticalSectionClass() : handle(nullptr), locked(false)
{
	#ifndef _WIN32
		handle = CreateNativeMutex();
	#else
		handle=W3DNEWARRAY char[sizeof(CRITICAL_SECTION)];
		InitializeCriticalSection((CRITICAL_SECTION*)handle);
	#endif
}

CriticalSectionClass::~CriticalSectionClass()
{
	#ifndef _WIN32
		DestroyNativeMutex(handle);
	#else
		WWASSERT(!locked); // Can't delete locked mutex!
		DeleteCriticalSection((CRITICAL_SECTION*)handle);
		delete[] handle;
	#endif
}

void CriticalSectionClass::Lock()
{
	#ifndef _WIN32
		CheckMutexError(pthread_mutex_lock(static_cast<pthread_mutex_t*>(handle)));
	#else
		EnterCriticalSection((CRITICAL_SECTION*)handle);
		locked++;
	#endif
}

void CriticalSectionClass::Unlock()
{
	#ifndef _WIN32
		CheckMutexError(pthread_mutex_unlock(static_cast<pthread_mutex_t*>(handle)));
	#else
		WWASSERT(locked);
		locked--;
		LeaveCriticalSection((CRITICAL_SECTION*)handle);
	#endif
}

// ----------------------------------------------------------------------------

CriticalSectionClass::LockClass::LockClass(CriticalSectionClass& critical_section) : CriticalSection(critical_section)
{
	CriticalSection.Lock();
}

CriticalSectionClass::LockClass::~LockClass()
{
	CriticalSection.Unlock();
}


