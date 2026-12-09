/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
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

// The native client's report of a fatal signal (native builds; batch 39,
// reworked in 39b after its review). A client that died of SIGSEGV said
// nothing (exit 139, no output): Windows has the engine's own crash dialog and
// minidump, natively nothing ran. Now the signal's number and name, its
// si_code, the faulting address (when the kernel gives one), the program
// counter and a backtrace go to stderr, and the process still ends with the
// original signal:
//
// - The report cannot keep the process alive: SIGPIPE is ignored while it is
//   written (a closed stderr pipe gives EPIPE, not a SIGPIPE death), no write
//   blocks (a pipe, FIFO or terminal is written through an O_NONBLOCK open
//   file description of the report's own, /proc/self/fd/2, a socket with
//   MSG_DONTWAIT; batch 39c), every write waits at most until a deadline (a
//   full pipe nobody reads, or one another writer keeps full), and a
//   watchdog (alarm) ends the process with the original signal when the
//   report has not finished in time (a lock the backtrace needs held by the
//   faulting code); the watchdog writes only where that cannot block.
// - A fault the kernel raised (SIGSEGV, SIGBUS, SIGILL, SIGFPE with a
//   positive si_code, and arm64's BRK: SIGTRAP, TRAP_BRKPT) returns to the
//   faulting instruction with the default action restored: it faults again
//   and the process ends with the kernel's own siginfo (a core dump shows the
//   fault, not a raise from the handler). Any other SIGTRAP (x86's int3, a
//   single step: the pc is past the instruction) and a signal sent or raised
//   are raised again with the default action.
// - Every thread the engine creates itself gets its own alternate signal
//   stack (Utility/native_thread_hooks.h; sigaltstack is per thread): a stack
//   overflow on such a thread is reported too.
// - Under AddressSanitizer or ThreadSanitizer only SIGABRT is handled and no
//   alternate stack is installed (the sanitizers report faults themselves,
//   on stacks of their own).
//
// What the handler calls (docs/headless-milestone.md, batches 39b and 39c):
// write, send, poll, open, fstat, close, sigaction, sigprocmask, alarm,
// clock_gettime, raise, _exit (async-signal-safe), then glibc's backtrace
// (libgcc's unwinder: not listed as async-signal-safe; primed at
// installation, its frame lookup lock-free with glibc 2.35+ and libgcc 12+)
// for the raw return addresses, written before dladdr names them (in
// backtrace_symbols_fd's format; dladdr takes the dynamic loader's lock). A
// fault inside the loader or the unwinder can therefore block the symbol
// names; the raw addresses (with the executable's base address for
// addr2line) are out by then and the watchdog ends the process.

#pragma once

namespace w3dnative
{

/// Handlers for SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT and SIGTRAP (arm64's
/// __builtin_trap, Clang's __debugbreak on x86-64) that write
/// "TAG: fatal signal N (SIGNAME) ..." and a backtrace (symbol names where
/// the executable exports them) to stderr on an alternate stack, then end the
/// process with the signal. MARKER (when not null or empty): a file the
/// handler writes "SIGNAL N SIGNAME" into (created new, mode 0600; the
/// launcher's evidence that a signal ended the client, not an exit status
/// of 128 + N). WATCHDOG_SECONDS: the time the report may take (at least 1).
/// Also sets the native thread hooks (Utility/native_thread_hooks.h) that
/// give each created thread an alternate stack. Errors (sigaction,
/// sigaltstack) are written to stderr; false when any.
bool installFatalSignalHandlers(const char *tag, const char *marker = nullptr, unsigned watchdogSeconds = 5);

/// The calling thread's alternate signal stack (the thread hooks' start; also
/// for a thread the hooks do not reach): allocated here, released by
/// releaseThreadAltStack. False when it could not be installed (reported on
/// stderr) or sanitizer builds (none needed).
bool provisionThreadAltStack();
void releaseThreadAltStack();

/// The name of signal SIG ("SIGSEGV"), "signal" for one not listed.
const char *signalName(int sig);

/// The name of SIG's si_code CODE ("SEGV_MAPERR", "SI_KERNEL", "SI_TKILL"),
/// "" when not known.
const char *signalCodeName(int sig, int code);

} // namespace w3dnative
