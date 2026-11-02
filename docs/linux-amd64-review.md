# Fable review tracking

This tracks private fork work, not an upstream submission. `AI_POLICY.md` strongly recommends an Issue, Discussion, or Discord contact before non-trivial changes; it does not mandate an Issue. Autonomous upstream submissions and review comments are prohibited by that policy.

- Commit `419292999` changes the injected `_UNIX` checks to `_WIN32` in mutex declarations and implementation, and marks `SkipNext` noinline. The changed mutex and debug implementation compiled for MinGW i686. Commit `618611ae3` adds explicit, idempotent startup initialization after registration and native symbol exports; the foundation test exercises default profile commands and a known exported application frame. Hidden/stripped symbols and inline frames remain outside this symbol-resolution guarantee.
- Timed mutex waits use pthread_mutex_clocklock with CLOCK_MONOTONIC when detected at configure time. The pthread_mutex_timedlock fallback uses CLOCK_REALTIME and is sensitive to wall-clock changes.
- Native thread execution fails fast; thread IDs and yielding use the platform helpers. Priority is stored before execution, and stopping a never-started thread is safe. Native thread lifecycle support remains open.
- Commit `a68c5bf56` makes `DebugAddress` pointer-width on Windows x64, retains the Windows32 type, adds a width check on supported compilers, and formats HRESULT bits as 32-bit values. This does not establish full Windows x64 support; other pointer casts remain blockers.
- Commit `81cab9856` makes common log formatting reentrant and reports native log-open failures. Flat-log path/magic conventions and failed-stream handling are still being validated.
- Open: close runtime test gaps, add automated CI, and resolve MinGW SSE compiler flags for the complete Windows dependency graph.

Windows runtime and VC6 behavior remain unverified. See the [plan](linux-amd64-plan.md) and [status](linux-amd64.md) for gates and historical validation; none of the open items above is claimed fixed by this document.

The parent integrated thread-services and HRESULT tests into CTest. All seven tests passed in the production-linked debug/profile ON build under ASan/UBSan, with legacy process-lifetime leak detection excluded. All seven also passed with debug/profile OFF.
