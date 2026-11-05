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


#include "thread.h"
#include "Except.h"
#include "WWDebug/wwdebug.h"
#pragma warning ( push )
#pragma warning ( disable : 4201 )
#include "systimer.h"
#pragma warning ( pop )

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <chrono>
#include <cstdio>
#include <cstdlib>

// Shared between the owner and the worker (both hold a reference), so that a
// worker detached by a timed-out Stop never touches its possibly destroyed
// ThreadClass for the running flag or after Thread_Function returns.
struct ThreadClass::NativeControl
{
	std::atomic<bool> running{true}; // cleared by Stop; read through ThreadClass::running
	std::atomic<bool> active{true};  // false once Thread_Function has returned
	std::promise<void> start;        // set by the worker before it calls Thread_Function
	std::future<void> started = start.get_future();
	std::promise<void> completion;
	std::future<void> completed = completion.get_future();
};

thread_local ThreadClass::NativeControl* ThreadClass::current_control = nullptr;

bool ThreadClass::NativeRunningFlag::load() const
{
	const NativeControl* control = current_control;
	return control != nullptr && control->running.load();
}
#endif

ThreadClass::ThreadClass(const char *thread_name, ExceptionHandlerType exception_handler) :
#ifdef _WIN32
 running(false),
 handle(0),
#else
 owner(std::this_thread::get_id()),
#endif
 thread_priority(0)
{
	if (thread_name) {
		size_t nameLen = strlcpy(ThreadName, thread_name, ARRAY_SIZE(ThreadName));
		(void)nameLen; assert(nameLen < ARRAY_SIZE(ThreadName));
	} else {
		strcpy(ThreadName, "No name");
	}

	ThreadID = 0;
	ExceptionHandler = exception_handler;
}

ThreadClass::~ThreadClass()
{
	Stop();
}

void __cdecl ThreadClass::Internal_Thread_Function(void* params)
{
#ifdef _WIN32
	ThreadClass* tc=reinterpret_cast<ThreadClass*>(params);
	tc->running=true;
	tc->ThreadID = GetCurrentThreadId();

	Register_Thread_ID(tc->ThreadID, tc->ThreadName);

#if defined(_MSC_VER)
	// MSVC supports structured exception handling (__try/__except)
	if (tc->ExceptionHandler != nullptr) {
		__try {
			tc->Thread_Function();
		} __except(tc->ExceptionHandler(GetExceptionCode(), GetExceptionInformation())) {};
	} else {
		tc->Thread_Function();
	}
#elif defined(__GNUC__) && defined(_WIN32)
	// GCC/MinGW-w64 doesn't support MSVC's __try/__except syntax
	// Call Thread_Function directly without SEH support
	tc->Thread_Function();
#else
	#error "ThreadClass::Internal_Thread_Function: Unsupported compiler. This code requires MSVC or GCC/MinGW-w64 targeting Windows."
#endif


	Unregister_Thread_ID(tc->ThreadID, tc->ThreadName);
	tc->handle=0;
	tc->ThreadID = 0;
#else
	(void)params; // Native workers run Native_Thread_Function.
#endif // _WIN32
}

#ifndef _WIN32
void ThreadClass::Native_Thread_Function(ThreadClass* tc, std::shared_ptr<NativeControl> ctl)
{
	// ctl outlives this frame's use of it: this worker holds its own reference.
	current_control = ctl.get();
	// Execute waits for this handshake, so the owner cannot Stop or delete tc
	// before this worker has written ThreadID and reached the virtual call.
	tc->ThreadID = GetCurrentThreadId();
	ctl->start.set_value();
	tc->Thread_Function();
	// tc may have been destroyed after a timed-out Stop detached this worker;
	// only the shared control block is touched from here on.
	current_control = nullptr;
	ctl->active = false;
	ctl->completion.set_value();
}
#endif

void ThreadClass::Execute()
{
	#ifndef _WIN32
        Check_Owner();
        if (Is_Running()) { std::fprintf(stderr, "ThreadClass: Execute while active\n"); std::abort(); }
        if (worker.joinable()) worker.join();
        control = std::make_shared<NativeControl>();
        try { worker = std::thread(&Native_Thread_Function, this, control); }
        catch (...) { control.reset(); throw; }
        // Started handshake: return only once the worker is done with the object
        // for its own bookkeeping and is entering Thread_Function.
        control->started.wait();
	#else
		WWASSERT(!handle);
		handle=_beginthread(&Internal_Thread_Function,0,this);
		SetThreadPriority((HANDLE)handle,THREAD_PRIORITY_NORMAL+thread_priority);
		WWDEBUG_SAY(("ThreadClass::Execute: Started thread %s, thread ID is %X", ThreadName, handle));
	#endif
}

void ThreadClass::Set_Priority(int priority)
{
	#ifndef _WIN32
        Check_Owner();
        if (priority != 0) {
            std::fprintf(stderr, "ThreadClass: nonzero native priority unsupported\n");
            std::abort();
        }
        thread_priority=priority;
	#else
		thread_priority=priority;
		if (handle) SetThreadPriority((HANDLE)handle,THREAD_PRIORITY_NORMAL+thread_priority);
	#endif
}

void ThreadClass::Stop(unsigned ms)
{
	#ifndef _WIN32
        Check_Owner();
        if (control) control->running = false;
        if (worker.joinable()) {
            if (control->completed.wait_for(std::chrono::milliseconds(ms)) != std::future_status::ready) {
                // Windows force-kills here. A native thread cannot be killed safely,
                // so detach it: the base class never touches this object again.
                std::fprintf(stderr, "ThreadClass: '%s' did not stop within %u ms; detaching it\n", ThreadName, ms);
                WWDEBUG_WARNING(("ThreadClass: '%s' did not stop within %u ms; detaching it", ThreadName, ms));
                worker.detach();
            } else {
                worker.join();
            }
        }
        control.reset();
	#else
		running=false;
		unsigned time=TIMEGETTIME();
		while (handle) {
			if ((TIMEGETTIME()-time)>ms) {
				int res=TerminateThread((HANDLE)handle,0);
				res;	// just to silence compiler warnings
				WWASSERT(res);	// Thread still not killed!
				handle=0;
			}
			Sleep(0);
		}
	#endif
}

void ThreadClass::Sleep_Ms(unsigned ms)
{
	Sleep(ms);
}

#ifdef _WIN32
HANDLE test_event = ::CreateEvent (nullptr, FALSE, FALSE, "");
#endif

void ThreadClass::Switch_Thread()
{
	#ifndef _WIN32
		// Matches the Windows 1 ms event wait so polling loops do not spin a core.
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	#else
		//	::SwitchToThread ();
		::WaitForSingleObject (test_event, 1);
		//	Sleep(1);	// Note! Parameter can not be 0 (or the thread switch doesn't occur)
	#endif
}

// Return calling thread's unique thread id
unsigned ThreadClass::_Get_Current_Thread_ID()
{
		return GetCurrentThreadId();
}

bool ThreadClass::Is_Running()
{
#ifdef _WIN32
	return !!handle;
#else
	return control && control->active.load();
#endif
}

#ifndef _WIN32
void ThreadClass::Check_Owner() const
{
    if (std::this_thread::get_id() != owner) {
        std::fprintf(stderr, "ThreadClass: lifecycle call from non-owner (including self-stop)\n");
        std::abort();
    }
}
#endif
