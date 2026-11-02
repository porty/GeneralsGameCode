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
future wait, then joins. Timeout aborts the process with a diagnostic because this
void API cannot return a safe live object for destruction. There is no cancellation
or detach. The completion handshake precedes join; the tiny runtime thread-exit
cleanup after the signal is joined without a separate deadline. Worker exceptions
retain std::thread's terminate policy. No native startup event is created.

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
restart, repeated cycles, never-started destruction, and subprocess timeout/self-stop.
This milestone establishes neither headless execution nor a playable game.
