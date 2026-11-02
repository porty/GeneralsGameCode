# Fable review tracking

This tracks private fork work, not an upstream submission. `AI_POLICY.md` strongly recommends an Issue, Discussion, or Discord contact before non-trivial changes; it does not mandate an Issue. Autonomous upstream submissions and review comments are prohibited by that policy.

- Commit `419292999` changes the injected `_UNIX` checks to `_WIN32` in mutex declarations and implementation, and marks `SkipNext` noinline. Validation is partial. Startup ordering and symbol fixes are assigned to Sol and are not yet done.
- Timed mutex waits use pthread_mutex_clocklock with CLOCK_MONOTONIC when detected at configure time. The pthread_mutex_timedlock fallback uses CLOCK_REALTIME and is sensitive to wall-clock changes.
- Native thread execution fails fast; thread IDs and yielding use the platform helpers. Priority is stored before execution, and stopping a never-started thread is safe. Native thread lifecycle support remains open.
- Open: audit modern Windows `DebugAddress` width and HRESULT formatting, alongside Win32/VC6 preservation.
- Open: reconcile log path and magic conventions and improve diagnostics.
- Open: close runtime test gaps, add automated CI, and resolve MinGW SSE compiler flags for the complete Windows dependency graph.

Windows runtime and VC6 behavior remain unverified. See the [plan](linux-amd64-plan.md) and [status](linux-amd64.md) for gates and historical validation; none of the open items above is claimed fixed by this document.
