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
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <system_error>
#include <unordered_map>
#include "Utility/native_thread_hooks.h"	// (batch 39b; on the blank line: every line of the file where it was, as __LINE__ sees it)
namespace
{
// The native bookkeeping (control blocks, the held-object table, a worker's start
// arguments and the ThreadClass object itself) is allocated from the C library,
// never through the global operator new: in the engine that is the game's memory
// manager, which shutdownMemoryManager discards, and a worker detached by a
// timed-out Stop may return after that. Its last free must then still be valid.
template <class T>
struct SystemAllocator
{
	typedef T value_type;
	SystemAllocator() = default;
	template <class U> SystemAllocator(const SystemAllocator<U>&) {}
	T* allocate(std::size_t n)
	{
		void* memory = std::malloc(n * sizeof(T));
		if (memory == nullptr) throw std::bad_alloc();
		return static_cast<T*>(memory);
	}
	void deallocate(T* memory, std::size_t) { std::free(memory); }
	template <class U> bool operator==(const SystemAllocator<U>&) const { return true; }
	template <class U> bool operator!=(const SystemAllocator<U>&) const { return false; }
};

void* SystemAllocate(std::size_t size)
{
	void* memory = std::malloc(size != 0 ? size : 1);
	if (memory == nullptr) throw std::bad_alloc();
	return memory;
}
}

// Per object, shared with every worker the object started: how many of them have
// not returned, and the object's memory if it was deleted before they did. The
// last worker to return frees it.
struct ThreadClass::NativeLifetime
{
	std::mutex mutex;
	unsigned workers = 0;
	void* deferred_memory = nullptr;
};

// Shared between the owner and the worker (both hold a reference), so that a
// worker detached by a timed-out Stop never touches its possibly destroyed
// ThreadClass for the running flag or after Thread_Function returns. The start
// and completion handshakes use a condition variable (std::promise would
// allocate its shared state through the global operator new).
struct ThreadClass::NativeControl
{
	explicit NativeControl(std::shared_ptr<NativeLifetime> object) : lifetime(std::move(object)) {}
	std::atomic<bool> running{true}; // cleared by Stop; read through ThreadClass::running
	std::atomic<bool> active{true};  // false once Thread_Function has returned
	std::mutex mutex;
	std::condition_variable signal;
	bool started = false;   // set by the worker before it calls Thread_Function
	bool completed = false; // set by the worker after its last use of the shared blocks
	std::shared_ptr<NativeLifetime> lifetime;
};

// The worker's start arguments, handed through pthread_create.
struct ThreadClass::NativeLaunch
{
	ThreadClass* object;
	std::shared_ptr<NativeControl> control;
	NativeEntry entry;
};

namespace
{
// Objects destroyed while a worker of theirs was still running, keyed by the
// address operator delete receives (their NativeLifetime, type-erased). An entry
// for an object that was not heap allocated is replaced or erased when another
// ThreadClass at that address is destroyed. Never destroyed: detached workers may
// outlive static destruction.
struct HeldObjects
{
	typedef std::pair<void* const, std::shared_ptr<void> > Entry;
	std::mutex mutex;
	std::unordered_map<void*, std::shared_ptr<void>, std::hash<void*>, std::equal_to<void*>,
		SystemAllocator<Entry> > objects;
};
HeldObjects& Held()
{
	static HeldObjects* held = new (SystemAllocate(sizeof(HeldObjects))) HeldObjects;
	return *held;
}
}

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
 worker(),
 worker_joinable(false),
 lifetime(std::allocate_shared<NativeLifetime>(SystemAllocator<NativeLifetime>())),
 complete_object(this),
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
#ifndef _WIN32
	// A worker detached by a timed-out Stop may still be running user code on this
	// object. Its memory must outlive that worker: operator delete hands it to the
	// last worker to return instead of freeing it.
	HeldObjects& held = Held();
	std::lock_guard<std::mutex> heldLock(held.mutex);
	std::lock_guard<std::mutex> lock(lifetime->mutex);
	if (lifetime->workers != 0) {
		std::fprintf(stderr, "ThreadClass: '%s' destroyed while %u detached worker(s) still run; "
			"its memory is kept until they return\n", ThreadName, lifetime->workers);
		WWDEBUG_WARNING(("ThreadClass: '%s' destroyed while %u detached worker(s) still run; "
			"its memory is kept until they return", ThreadName, lifetime->workers));
		held.objects[complete_object] = lifetime;
	} else {
		held.objects.erase(complete_object);
	}
#endif
}

#ifndef _WIN32
void* ThreadClass::operator new(size_t size)
{
	return SystemAllocate(size);
}

void* ThreadClass::operator new(size_t size, const char*, int)
{
	return SystemAllocate(size);
}

void ThreadClass::operator delete(void* memory, const char*, int)
{
	// Only reached when a constructor throws: no worker can exist yet.
	std::free(memory);
}

void ThreadClass::operator delete(void* memory)
{
	if (memory == nullptr) return;
	// Holds the entry's lifetime block until both locks are released: erasing the
	// entry may drop the last other reference (the last worker may already have
	// released its control block), and the block's mutex must not be freed while
	// this thread still unlocks it.
	std::shared_ptr<void> keep;
	{
		HeldObjects& held = Held();
		std::lock_guard<std::mutex> heldLock(held.mutex);
		auto it = held.objects.find(memory);
		if (it != held.objects.end()) {
			keep = it->second;
			NativeLifetime* object = static_cast<NativeLifetime*>(keep.get());
			std::lock_guard<std::mutex> lock(object->mutex);
			if (object->workers != 0) {
				// Freed, and the entry erased, by the last worker to return.
				object->deferred_memory = memory;
				return;
			}
			held.objects.erase(it);
		}
	}
	std::free(memory);
}

unsigned ThreadClass::Native_Held_Objects()
{
	HeldObjects& held = Held();
	std::lock_guard<std::mutex> heldLock(held.mutex);
	unsigned count = 0;
	for (const auto& entry : held.objects) {
		NativeLifetime* object = static_cast<NativeLifetime*>(entry.second.get());
		std::lock_guard<std::mutex> lock(object->mutex);
		if (object->workers != 0) ++count;
	}
	return count;
}
#endif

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
// The final overrider of Thread_Function, read from the object's vtable by the
// owner while the object is fully constructed (Execute), so the worker never
// loads the vptr itself: a derived destructor running after a timed-out Stop
// rewrites it. Itanium C++ ABI (GCC and Clang on Linux and macOS): a virtual
// member pointer holds the vtable offset (plus one, or with the virtual bit in
// the adjustment on ARM). Returns null where the encoding is not known (and with
// pointer authentication); the worker then makes the virtual call itself.
// __has_feature must be tested on its own: a compiler without it (GCC before 14)
// cannot preprocess "defined(__has_feature) && __has_feature(x)" in one #if.
#if defined(__has_feature)
#if __has_feature(ptrauth_calls)
#define THREAD_NATIVE_PTRAUTH 1
#endif
#endif
#if defined(__arm64e__)
#undef THREAD_NATIVE_PTRAUTH
#define THREAD_NATIVE_PTRAUTH 1
#endif
ThreadClass::NativeEntry ThreadClass::Resolve_Thread_Function(ThreadClass* tc)
{
#if defined(__GXX_ABI_VERSION) && (defined(__x86_64__) || defined(__i386__) || defined(__aarch64__)) && \
	!defined(THREAD_NATIVE_PTRAUTH)
	void (ThreadClass::*member)() = &ThreadClass::Thread_Function;
	struct { std::uintptr_t ptr; std::ptrdiff_t adj; } rep;
	static_assert(sizeof(rep) == sizeof(member), "Itanium member function pointer layout");
	std::memcpy(&rep, &member, sizeof(rep));
#if defined(__aarch64__)
	if ((rep.adj & 1) == 0) return nullptr;
	const std::ptrdiff_t adjust = rep.adj >> 1;
	const std::uintptr_t offset = rep.ptr;
#else
	if ((rep.ptr & 1) == 0) return nullptr;
	const std::ptrdiff_t adjust = rep.adj;
	const std::uintptr_t offset = rep.ptr - 1;
#endif
	if (adjust != 0) return nullptr;
	const char* vtable;
	std::memcpy(&vtable, tc, sizeof(vtable));
	void* slot;
	std::memcpy(&slot, vtable + offset, sizeof(slot));
	return reinterpret_cast<NativeEntry>(slot);
#else
	(void)tc;
	return nullptr;
#endif
}

void* ThreadClass::Native_Thread_Start(void* argument) noexcept
{
	// noexcept: an exception escaping Thread_Function terminates, as with std::thread.
	NativeLaunch* launch = static_cast<NativeLaunch*>(argument);
	ThreadClass* tc = launch->object;
	std::shared_ptr<NativeControl> ctl = std::move(launch->control);
	const NativeEntry entry = launch->entry;
	launch->~NativeLaunch();
	std::free(launch);
	const rts::NativeThreadScope hooks; Native_Thread_Function(tc, std::move(ctl), entry);	// the native thread hooks (batch 39b: the client's alternate signal stack, FatalSignal.h)
	return nullptr;
}

void ThreadClass::Native_Thread_Function(ThreadClass* tc, std::shared_ptr<NativeControl> ctl, NativeEntry entry)
{
	// ctl outlives this frame's use of it: this worker holds its own reference.
	current_control = ctl.get();
	// Execute waits for this handshake, so the owner cannot Stop or delete tc
	// before this worker has written ThreadID. From here on the base class reads
	// nothing from tc: entry was resolved by the owner.
	tc->ThreadID = GetCurrentThreadId();
	{
		std::lock_guard<std::mutex> lock(ctl->mutex);
		ctl->started = true;
		ctl->signal.notify_all();
	}
	// Thread_Function always runs, as on Windows; after a Stop that arrived first
	// (Stop(0) right after Execute) it starts with running already false.
	if (entry) entry(tc);
	else tc->Thread_Function();
	// tc may have been destroyed after a timed-out Stop detached this worker;
	// only the shared blocks are touched from here on. The object's memory is
	// still allocated: its operator delete defers to the last worker to return.
	current_control = nullptr;
	ctl->active = false;
	void* memory = nullptr;
	{
		HeldObjects& held = Held();
		std::lock_guard<std::mutex> heldLock(held.mutex);
		std::lock_guard<std::mutex> lock(ctl->lifetime->mutex);
		if (--ctl->lifetime->workers == 0 && ctl->lifetime->deferred_memory != nullptr) {
			memory = ctl->lifetime->deferred_memory;
			ctl->lifetime->deferred_memory = nullptr;
			// ctl still references the lifetime block, so erasing the entry
			// cannot free the mutex locked here.
			held.objects.erase(memory);
		}
	}
	{
		std::lock_guard<std::mutex> lock(ctl->mutex);
		ctl->completed = true;
		ctl->signal.notify_all();
	}
	// The C library's free: valid even after the engine's memory manager is gone.
	std::free(memory);
}
#endif

void ThreadClass::Execute()
{
	#ifndef _WIN32
        Check_Owner();
        if (Is_Running()) { std::fprintf(stderr, "ThreadClass: Execute while active\n"); std::abort(); }
        if (worker_joinable) { pthread_join(worker, nullptr); worker_joinable = false; }
        // The object is fully constructed here, so its dynamic type is final.
        complete_object = dynamic_cast<void*>(this);
        const NativeEntry entry = Resolve_Thread_Function(this);
        control = std::allocate_shared<NativeControl>(SystemAllocator<NativeControl>(), lifetime);
        { std::lock_guard<std::mutex> lock(lifetime->mutex); ++lifetime->workers; }
        NativeLaunch* launch = nullptr;
        int error = 0;
        try {
            launch = new (SystemAllocate(sizeof(NativeLaunch))) NativeLaunch{this, control, entry};
            error = pthread_create(&worker, nullptr, &Native_Thread_Start, launch);
        } catch (...) {
            error = -1;
        }
        if (error != 0) {
            if (launch != nullptr) { launch->~NativeLaunch(); std::free(launch); }
            { std::lock_guard<std::mutex> lock(lifetime->mutex); --lifetime->workers; }
            control.reset();
            if (error == -1) throw std::bad_alloc();
            throw std::system_error(error, std::generic_category(), "ThreadClass::Execute");
        }
        worker_joinable = true;
        // Started handshake: return only once the worker is done with the object
        // for its own bookkeeping.
        std::unique_lock<std::mutex> lock(control->mutex);
        control->signal.wait(lock, [this] { return control->started; });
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
        static std::once_flag raised_said; // a priority is a hint natively: stored, not applied (raising said once)
        if (priority > 0) std::call_once(raised_said, [] {
            std::fprintf(stderr, "ThreadClass: native thread priorities are hints; a raised priority is ignored\n");
        });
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
        if (worker_joinable) {
            bool completed;
            {
                std::unique_lock<std::mutex> lock(control->mutex);
                NativeControl* ctl = control.get();
                completed = ctl->signal.wait_for(lock, std::chrono::milliseconds(ms), [ctl] { return ctl->completed; });
            }
            if (!completed) {
                // Windows force-kills here. A native thread cannot be killed safely,
                // so detach it: the base class never touches this object again.
                std::fprintf(stderr, "ThreadClass: '%s' did not stop within %u ms; detaching it\n", ThreadName, ms);
                WWDEBUG_WARNING(("ThreadClass: '%s' did not stop within %u ms; detaching it", ThreadName, ms));
                pthread_detach(worker);
            } else {
                pthread_join(worker, nullptr);
            }
            worker_joinable = false;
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
