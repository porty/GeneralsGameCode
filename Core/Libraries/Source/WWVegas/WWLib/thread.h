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

#pragma once

#include "always.h"
#include "Vector.h"
#ifndef _WIN32
#include <atomic>
#include <thread>
#include <future>
#include <memory>
#include <pthread.h>
#endif

struct _EXCEPTION_POINTERS;


// ****************************************************************************
//
// To create a new thread just derive a new class from this and define
// Thread_Function. Creating the TheadClass object doesn't start the
// thread. To start the thread you must call Execute().
//
// In your own thread remember to check for "running" flag of the base class.
// If the flag is false you must exit the asap. Stop() is the function that
// will clear the flag and expect you to exit from the thread. If you are
// not exiting in certain time (defined as a parameter to Stop()) it will
// force-kill on Windows. Native builds cannot kill a thread safely; on timeout the
// worker is detached and a diagnostic is logged. See docs/linux-thread-lifecycle.md.
//
// ****************************************************************************

class ThreadClass
{
public:
	typedef int (*ExceptionHandlerType)(int exception_code, struct _EXCEPTION_POINTERS *e_info);

	ThreadClass(const char *name = nullptr, ExceptionHandlerType exception_handler = nullptr);
	virtual ~ThreadClass();

	// Execute Thread_Function(). Note that only one instance can be executed at a time.
	void Execute();

	// Thread priority 0 is normal, positive numbers are higher and normal and negative are lower.
	// Native builds support zero only; nonzero requests abort explicitly.
	void Set_Priority(int priority);

	// Stop cooperatively and join. After ms milliseconds Windows force-kills the thread;
	// native builds detach it, log a diagnostic and return. A detached worker keeps
	// running user code, so a derived Thread_Function must not touch destroyed derived
	// state after running becomes false. The base class itself never touches the object
	// again, and natively the object's memory is not freed while a detached worker of it
	// is still running (deleting it then defers the free to that worker's return).
	// Native Execute/Stop/Set_Priority/destruction require the constructing thread.
	// Derived state must remain alive until Stop returns; stop before derived teardown.
	void Stop(unsigned ms=3000);

	// Put current thread sleep for ms milliseconds (can be called from any thread, ThreadClass or other)
	static void Sleep_Ms(unsigned ms=0);

	// Put current thread in sleep and switch to next one (Useful for balansing the thread switches with game update)
	static void Switch_Thread();

	// Return calling thread's unique thread id
	static unsigned _Get_Current_Thread_ID();

	// Returns true if the thread is running.
	bool Is_Running();

	// Gets the name of the thread.
	const char *Get_Name() {return(ThreadName);};

#ifndef _WIN32
	// Native: a deleted ThreadClass whose detached worker had not returned keeps its
	// memory until that worker returns (see Stop). Only the plain delete of a heap
	// object can be deferred; an automatic or static object should not be destroyed
	// while a detached worker still runs. Returns how many objects are held.
	static unsigned Native_Held_Objects();
	// Natively the object's memory, like the rest of the thread bookkeeping, comes
	// from the C library rather than the global operator new: a detached worker can
	// outlive the engine's memory manager (shutdownMemoryManager), and the deferred
	// free then happens after it is gone. NEW's debug form is accepted too.
	static void* operator new(size_t size);
	static void* operator new(size_t size, const char* file, int line);
	static void operator delete(void* memory);
	static void operator delete(void* memory, const char* file, int line);
#endif

	// Get info about a registered thread by it's index.
	static int Get_Thread_By_Index(int index, char *name_ptr = nullptr);

protected:

	// User defined thread function. The thread function should check for "running" flag every now and then
	// and exit the thread if running is false.
	virtual void Thread_Function() = 0;
#ifdef _WIN32
	volatile bool running;
#else
	// Native: the flag lives in the control block shared by the owner and the
	// worker, not in this object, so a worker detached by a timed-out Stop can keep
	// testing it after the ThreadClass is deleted. Thread_Function reads it as on
	// Windows ("while (running)"); a read answers for the calling worker thread's
	// own ThreadClass, and is false on any other thread.
	struct NativeRunningFlag
	{
		bool load() const;
		operator bool() const { return load(); }
	};
	static constexpr NativeRunningFlag running{};
#endif

	// Name of thread.
	char ThreadName[64];

	// ID of thread.
	unsigned ThreadID;

	// Exception handler for this thread.
	ExceptionHandlerType ExceptionHandler;

private:
	static void __cdecl Internal_Thread_Function(void*);
#ifdef _WIN32
	volatile unsigned long handle;
#else
	struct NativeControl;
	struct NativeLifetime;
	struct NativeLaunch;
	typedef void (*NativeEntry)(ThreadClass*);
	static NativeEntry Resolve_Thread_Function(ThreadClass* tc);
	static void* Native_Thread_Start(void* launch) noexcept;
	static void Native_Thread_Function(ThreadClass* tc, std::shared_ptr<NativeControl> control, NativeEntry entry);
	static thread_local NativeControl* current_control; // the worker's own block
	// A POSIX thread rather than std::thread: std::thread allocates its start state
	// with the global operator new and the worker frees it on exit, which may come
	// after shutdownMemoryManager.
	pthread_t worker;
	bool worker_joinable;
	std::shared_ptr<NativeControl> control;
	std::shared_ptr<NativeLifetime> lifetime; // counts this object's unfinished workers
	void* complete_object; // the most derived object, as operator delete receives it
	const std::thread::id owner;
	void Check_Owner() const;
#endif
	int thread_priority;
};
