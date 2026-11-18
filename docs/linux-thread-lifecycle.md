# Native thread lifecycle

Linux ThreadClass supports cooperative execution, stop, join and restart. Execute,
Stop, Set_Priority and destruction require the constructing thread. Violation
(including worker self-stop) aborts with a diagnostic. These calls must not overlap
object destruction or other owner operations. Is_Running is an atomic observation,
not permission to destroy derived state. Derived objects and their external resources
must remain intact until the owner calls Stop and it returns. The base destructor
alone cannot guarantee this. Copying is disabled by the native member types.

The running flag lives in the control block shared by the owner and the worker,
not in the ThreadClass. Execute creates the block with running set, so immediate
Stop cannot be lost. Natively `running` is a static, stateless accessor: worker
loops still read `while (running)`, and a read returns the flag of the calling
worker's own control block (false on any thread that is not a ThreadClass
worker). A worker detached by a timed-out Stop can therefore keep testing it
after the object is deleted.

Start: Execute, on the owner thread while the object is fully constructed,
reads the final overrider of Thread_Function from the object's vtable and passes
it to the worker as a plain function pointer (Itanium C++ ABI: GCC and Clang on
Linux and macOS, x86 and arm64; elsewhere, or with pointer authentication, the
worker makes the virtual call itself). The worker writes ThreadID, signals the
started handshake, and calls that function; the base class reads nothing else
from the object. Execute returns only after the handshake. A derived destructor
that runs after a timed-out Stop rewrites the vptr, so a worker that loaded it
afterwards would call the pure virtual; with the overrider resolved by the owner
there is no such window. Thread_Function always runs once, as on Windows: after
`Execute(); Stop(0);` it starts with running already false. ThreadID is for
worker use; it is not a synchronized public status interface. The worker clears
atomic active and signals completion; only the owner joins or replaces control
objects. Early completion retains the joinable thread; Execute reaps it before
restart. Execute while active aborts. Never-started Stop is harmless.

Stop clears the shared running flag, waits using the standard library relative steady-clock
future wait, then joins. Windows force-kills a worker that misses the deadline; a
native thread cannot be killed safely, so native Stop logs a diagnostic (stderr and
WWDEBUG_WARNING), detaches the worker and returns. Is_Running then reports false and
the object may be restarted or destroyed, as on Windows. Completion state lives in a
control block shared with the worker, so the base-class epilogue never touches a
destroyed object. The completion handshake precedes join; the tiny
runtime thread-exit cleanup after the signal is joined without a separate deadline.
Worker exceptions retain std::thread's terminate policy (the start routine is
noexcept). No native startup event is created.

Allocation: natively the worker is a POSIX thread and every piece of the
bookkeeping (control and lifetime blocks, the held-object table, the start
arguments) and the ThreadClass object itself (class `operator new`, including
`NEW`'s debug form) come from `malloc`, never the global operator new. In the
engine the global operator new is GameMemory's allocator, which
`shutdownMemoryManager` discards; a detached worker returning after that would
otherwise free its object, its `std::thread` start state and its control block
through a null `TheDynamicMemoryAllocator` (a crash), and would have been
touching memory already returned to the system. `native_thread_after_shutdown`
runs exactly that with the real GameMemory.cpp (it failed with a
heap-use-after-free before). The start and completion handshakes are a mutex
and condition variable (std::promise allocates its shared state).

Memory of a detached worker's object: each ThreadClass has a lifetime block,
shared with every worker it started, counting the workers that have not returned.
If the destructor finds any (a timed-out Stop, now or earlier), it logs that the
object's memory is kept and records the object; ThreadClass's own `operator delete`
then does not free the memory but hands it to the block, and the last worker to
return frees it. So a timed-out Stop is never followed by freeing memory a
detached worker may still touch; `ThreadClass::Native_Held_Objects()` reports how
many objects are held. Limits: only a plain `delete` of a heap object can be
deferred (an automatic or static ThreadClass whose detached worker still runs is
reclaimed with its scope; none exists in the engine: GameSpy workers are heap
objects, the mouse and texture loader workers are statics stopped at shutdown);
a derived class that declares its own operator delete opts out; and the derived
destructors have still run, so a detached Thread_Function must not use derived
state (members with destructors, resources) once running is false — the same
hazard Windows has between the deadline and TerminateThread. If such a worker
never returns, the object is leaked deliberately.

Switch_Thread sleeps for 1 ms, matching the Windows 1 ms event wait, so polling
worker loops do not spin a core.

Every priority is accepted and stored but not applied: a priority is a
scheduling hint natively (the texture loader's -4, which DX8Wrapper's device
creation requests; batch 35 runs the real renderer natively, which reached the
earlier abort). A raised priority (above zero) is said once on stderr and
otherwise ignored (batch 35b; batch 35 still aborted on it). Windows
scheduling equivalence is not claimed.

Audit: actual subclasses are BuddyThreadClass, PSThreadClass, PeerThreadClass,
PingThreadClass, GameResultsThreadClass, MouseThreadClass and LoaderThreadClass.
GameSpyThreadClass has a declaration only, with no implementation or callers.
GameSpy queue shutdown deleted workers directly; native shutdown now stops before
delete, preserving derived strings/maps and worker virtual dispatch during join.
Mouse and texture loader shutdown already stop before tearing down resources.
Their static worker wrappers have no derived data. The queue Execute paths restart
completed workers, which is supported. Existing worker loops read protected running;
these reads now go to the shared control block. Peer logging of running now explicitly converts to bool for varargs. GameSpy callback,
queue and rendering data synchronization remains outside this foundation; these
sources are not a supported native engine build. No worker calls Stop itself.

Tests link production WWLib: immediate stop, nonzero worker ID, natural completion,
restart, repeated cycles, never-started destruction, timed-out detach with restart
and destruction under ASan, a detached worker that keeps reading running after
its object is deleted (ASan), an `Execute(); Stop(0); delete` loop with workers
that return at once, spin on running, or write the object's memory, and a worker
that keeps writing and reading the object after `Stop(10); delete` (memory held,
then freed by the worker: ASan), Switch_Thread sleeping, and subprocess self-stop
abort. Run under GCC and Clang ASan+UBSan on x86_64 and under qemu on arm64,
and under ThreadSanitizer (`linux-amd64-tsan` presets: `ctest --preset
linux-amd64-tsan` runs the `thread` label). TSan found (batch 12) that
`operator delete` unlocked a lifetime block's mutex after erasing the table
entry that may have held its last reference (16 of 60 runs failed); it now
keeps a reference until both locks are released. It also found that GCC 14's
libtsan does not intercept `pthread_mutex_clocklock`, so TSan builds of
MutexClass use `pthread_mutex_timedlock`.
This milestone establishes neither headless execution nor a playable game.
