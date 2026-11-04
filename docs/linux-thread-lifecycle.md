# Native thread lifecycle

Linux ThreadClass supports cooperative execution, stop, join and restart. Execute,
Stop, Set_Priority and destruction require the constructing thread. Violation
(including worker self-stop) aborts with a diagnostic. These calls must not overlap
object destruction or other owner operations. Is_Running is an atomic observation,
not permission to destroy derived state. Derived objects and their external resources
must remain intact until the owner calls Stop and it returns. The base destructor
alone cannot guarantee this. Copying is disabled by the native member types.

Execute publishes running before creating the worker, so immediate Stop cannot be
lost. The worker initializes ThreadID before calling user code. ThreadID is for
worker use; it is not a synchronized public status interface. The worker clears
atomic active/running and signals completion; only the owner joins or replaces
control objects. Early completion retains the joinable thread; Execute reaps it
before restart. Execute while active aborts. Never-started Stop is harmless.

Stop clears atomic running, waits using the standard library relative steady-clock
future wait, then joins. Windows force-kills a worker that misses the deadline; a
native thread cannot be killed safely, so native Stop logs a diagnostic (stderr and
WWDEBUG_WARNING), detaches the worker and returns. Is_Running then reports false and
the object may be restarted or destroyed, as on Windows. Completion state lives in a
control block shared with the worker, so the base-class epilogue never touches a
destroyed object; the derived Thread_Function, however, keeps running and must not
use freed state once running is false (the same hazard Windows has between the
deadline and TerminateThread). The completion handshake precedes join; the tiny
runtime thread-exit cleanup after the signal is joined without a separate deadline.
Worker exceptions retain std::thread's terminate policy. No native startup event is
created.

Switch_Thread sleeps for 1 ms, matching the Windows 1 ms event wait, so polling
worker loops do not spin a core.

Only priority zero is supported. Nonzero requests abort explicitly, including the
texture loader's -4 request; Windows scheduling equivalence is not claimed.

Audit: actual subclasses are BuddyThreadClass, PSThreadClass, PeerThreadClass,
PingThreadClass, GameResultsThreadClass, MouseThreadClass and LoaderThreadClass.
GameSpyThreadClass has a declaration only, with no implementation or callers.
GameSpy queue shutdown deleted workers directly; native shutdown now stops before
delete, preserving derived strings/maps and worker virtual dispatch during join.
Mouse and texture loader shutdown already stop before tearing down resources.
Their static worker wrappers have no derived data. The queue Execute paths restart
completed workers, which is supported. Existing worker loops read protected running;
these reads are now atomic. Peer logging of running now explicitly converts to bool for varargs. GameSpy callback,
queue and rendering data synchronization remains outside this foundation; these
sources are not a supported native engine build. No worker calls Stop itself.

Tests link production WWLib: immediate stop, nonzero worker ID, natural completion,
restart, repeated cycles, never-started destruction, timed-out detach with restart
and destruction under ASan, Switch_Thread sleeping, and subprocess self-stop abort.
This milestone establishes neither headless execution nor a playable game.
