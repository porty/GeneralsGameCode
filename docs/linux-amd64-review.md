# Fable review tracking

This tracks private fork work, not an upstream submission. `AI_POLICY.md` strongly recommends an Issue, Discussion, or Discord contact before non-trivial changes; it does not mandate an Issue. Autonomous upstream submissions and review comments are prohibited by that policy.

- Commit `419292999` changes the injected `_UNIX` checks to `_WIN32` in mutex declarations and implementation, and marks `SkipNext` noinline. The changed mutex and debug implementation compiled for MinGW i686. Commit `618611ae3` adds explicit, idempotent startup initialization after registration and native symbol exports; the foundation test exercises default profile commands and a known exported application frame. Hidden/stripped symbols and inline frames remain outside this symbol-resolution guarantee.
- Timed mutex waits use pthread_mutex_clocklock with CLOCK_MONOTONIC when detected at configure time. The pthread_mutex_timedlock fallback uses CLOCK_REALTIME and is sensitive to wall-clock changes.
- Native thread execution fails fast; thread IDs and yielding use the platform helpers. Priority is stored before execution, and stopping a never-started thread is safe. Native thread lifecycle support remains open.
- Commit `a68c5bf56` makes `DebugAddress` pointer-width on Windows x64, retains the Windows32 type, adds a width check on supported compilers, and formats HRESULT bits as 32-bit values. This does not establish full Windows x64 support; other pointer casts remain blockers.
- Commit `81cab9856` makes common log formatting reentrant and reports native log-open failures. Commit `b34a24ab7` fixes a failed-open unlimited-buffer overflow and limits repeated I/O diagnostics. Native `*e` intentionally uses the basename/current directory; Windows retains full-path semantics. Tests cover this distinction, invalid paths, `/dev/full` and copy collisions.
- Foundation CI is added, with native sanitizer jobs and a MinGW i686 library gate using explicit SSE2 flags. Hosted execution is pending. Legacy Windows profiling requires MSVC assembly and is excluded from the MinGW gate. Native assertion abort, recursive log handlers, file failures/copies/magic, and startup-file processing now have regression coverage. Exhaustive misuse/error-path testing remains outside this foundation pass.

Windows runtime and VC6 behavior remain unverified. See the [plan](linux-amd64-plan.md) and [status](linux-amd64.md) for gates and historical validation; none of the open items above is claimed fixed by this document.

The parent integrated thread-services and HRESULT tests into CTest. All seven tests passed in the production-linked debug/profile ON build under ASan/UBSan, with legacy process-lifetime leak detection excluded. All seven also passed with debug/profile OFF.

Final integrated validation: all nine native tests pass with debug/profile ON under ASan/UBSan (leak detection excluded) and with both OFF. Full native game execution, full thread lifecycle, Windows x64 and Windows runtime/VC6 compatibility remain separate milestones.

Native lifecycle follow-up: see [contract and caller audit](linux-thread-lifecycle.md).
Thread execution now supports cooperative stop, owner-only join and restart, with
atomic stop/running state. Native timeout and owner violations abort explicitly.
GameSpy shutdown stops workers before deleting derived objects. Nonzero priorities
remain explicitly unsupported. Windows lifecycle implementation is retained.
Validation: nine tests passed debug/profile OFF and ON with ASan/UBSan
(ASAN_OPTIONS=detect_leaks=0). MinGW i686 core_wwlib compiled successfully.
Standalone TSan instrumentation of production thread.cpp and its regression test
passed, linked against uninstrumented existing dependency archives; this is not
whole-engine race coverage. Windows runtime and VC6 remain untested.
