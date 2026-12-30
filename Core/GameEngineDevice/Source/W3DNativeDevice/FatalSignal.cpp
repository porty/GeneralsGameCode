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

// FatalSignal.h. The handler allocates nothing and calls only what the header
// lists; everything it reads is prepared at installation.

#include "W3DNativeDevice/FatalSignal.h"

#include "Utility/native_thread_hooks.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

// SIGTRAP: arm64's __builtin_trap (and with it __debugbreak,
// Utility/intrin_compat.h) is BRK, which raises it where x86's UD2 raises
// SIGILL (batch 45); on x86-64, Clang's __debugbreak is __builtin_debugtrap,
// int3, which raises it too (batch 45b, Fable's review: it went unreported).
// Handled on every target; only arm64's BRK is returned to (see refaults).

#if defined(__GLIBC__)
#include <dlfcn.h>
#include <execinfo.h>
#include <ucontext.h>
#define RTS_FATAL_SIGNAL_BACKTRACE 1
#elif defined(__APPLE__)
// (batch 53) The same calls in libSystem (its backtrace follows the frame
// pointers, which arm64 always has; the handler's frame leads to the fault's).
#include <dlfcn.h>
#include <execinfo.h>
#include <mach/mach.h>
#include <sys/ucontext.h>
#define RTS_FATAL_SIGNAL_BACKTRACE 1
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0	// (older Darwin; SIGPIPE is ignored while the report writes)
#endif
// SI_KERNEL and SI_TKILL are Linux's: Darwin gives a raised signal the code 0,
// a fault the code of its kind and its address always.
#ifdef SI_KERNEL
#define RTS_IS_SI_KERNEL(code) ((code) == SI_KERNEL)
#else
#define RTS_IS_SI_KERNEL(code) false
#endif

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define RTS_FATAL_SIGNAL_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define RTS_FATAL_SIGNAL_SANITIZED 1
#endif
#endif

namespace w3dnative
{

namespace
{

const char *s_tag = "client";
char s_marker[4096] = "";				///< the marker file's path ("": none)
unsigned s_watchdogSeconds = 5;
uintptr_t s_executableBase = 0;			///< the executable's load address (addr2line takes offsets from it)
std::atomic<int> s_reportingSignal{ 0 };	///< the signal being reported (the watchdog's), 0 when none
std::atomic<bool> s_outputDead{ false };	///< stderr gave up (a write failed or timed out)
timespec s_deadline = {};					///< the report's writes wait until this (CLOCK_MONOTONIC)
const size_t kAltStackBytes = 128 * 1024;
char s_mainStack[kAltStackBytes];			// the main thread's alternate stack
thread_local void *t_altStack = nullptr;	// a created thread's (provisionThreadAltStack)

long remainingMs()
{
	timespec now = {};
	clock_gettime(CLOCK_MONOTONIC, &now);
	const long ms = long(s_deadline.tv_sec - now.tv_sec) * 1000 + (s_deadline.tv_nsec - now.tv_nsec) / 1000000;
	return ms > 0 ? ms : 0;
}

/// Where the report's bytes go (chosen by openOutput when the report starts).
/// None of the three blocks: a write that cannot go now answers EAGAIN, and
/// putBytes waits for it with poll until the deadline.
enum OutputKind
{
	kOutputNone,		///< no stderr, or its reader is gone
	kOutputOwn,			///< a pipe, FIFO or character device (a terminal): an open file description of the report's own, O_NONBLOCK
	kOutputSocket,		///< a socket: send() with MSG_DONTWAIT on stderr itself
	kOutputFile,		///< a regular file or block device: write() on stderr (storage does not wait for a reader)
	kOutputBlocking		///< none of those could be had (no /proc): write() on stderr, bounded by the watchdog only
};
std::atomic<int> s_outputKind{ kOutputNone };
std::atomic<int> s_outputFd{ -1 };

/// The report's output (batch 39c, the review of 39b: a poll() saying a pipe
/// has room reserves nothing; another writer can fill it before the write,
/// and a blocking write then waits forever, the watchdog's own write too).
/// O_NONBLOCK is a flag of the open file description, which stderr shares
/// with the processes that inherited it (the shell, the launcher): setting it
/// there would make their writes fail with EAGAIN. Opening /proc/self/fd/2
/// gives a pipe, FIFO or terminal a description of the report's own (open is
/// async-signal-safe), O_NONBLOCK on it alone; a pipe or FIFO without a
/// reader refuses the open (ENXIO): no output, no SIGPIPE. A socket cannot be
/// opened so: send() takes MSG_DONTWAIT per call. A regular file keeps
/// stderr's own description (its offset: a description of its own would
/// write over what is there).
///
/// macOS (batch 53) has no /proc, and opening /dev/fd/2 duplicates the
/// description: a terminal is opened by its name (found at installation, a
/// description of the report's own); a pipe has no name to open, so its writes
/// are kOutputBlocking: at most 512 bytes (PIPE_BUF) when poll says there is
/// room, a write another writer blocks ended by the watchdog.
#if defined(__APPLE__)
char s_terminal[1024] = "";				///< stderr's terminal at installation ("": none)
#endif

void openOutput()
{
	struct stat st;
	if (fstat(STDERR_FILENO, &st) != 0)
	{
		s_outputKind.store(kOutputNone);
		return;
	}
	if (S_ISREG(st.st_mode) || S_ISBLK(st.st_mode))
	{
		s_outputFd.store(STDERR_FILENO);
		s_outputKind.store(kOutputFile);
		return;
	}
	if (S_ISSOCK(st.st_mode))
	{
		s_outputFd.store(STDERR_FILENO);
		s_outputKind.store(kOutputSocket);
		return;
	}
#if defined(__APPLE__)
	const char *own = isatty(STDERR_FILENO) ? s_terminal : "";
#else
	const char *own = "/proc/self/fd/2";
#endif
	const int fd = open(own, O_WRONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
	if (fd >= 0)
	{
		s_outputFd.store(fd);
		s_outputKind.store(kOutputOwn);
		return;
	}
	if (errno == ENXIO)
	{
		s_outputKind.store(kOutputNone);	// a pipe or FIFO nobody reads
		return;
	}
	s_outputFd.store(STDERR_FILENO);
	s_outputKind.store(kOutputBlocking);
}

void closeOutput()
{
	const int fd = s_outputFd.exchange(-1);
	if (s_outputKind.exchange(kOutputNone) == kOutputOwn && fd >= 0)
		close(fd);
}

/// One attempt to write N bytes of S that does not wait (kOutputBlocking:
/// poll first, which narrows but does not close the window).
ssize_t writeOnce(const char *s, size_t n)
{
	const int fd = s_outputFd.load();
	switch (s_outputKind.load())
	{
	case kOutputOwn:
	case kOutputFile:
	case kOutputBlocking:
		return write(fd, s, n);
	case kOutputSocket:
		return send(fd, s, n, MSG_DONTWAIT | MSG_NOSIGNAL);
	default:
		errno = EBADF;
		return -1;
	}
}

/// N bytes of S to the report's output: chunks of at most 512 bytes (one
/// pipe write of at most PIPE_BUF bytes goes whole or not at all), each when
/// poll() says the descriptor can take it, until the report's deadline. A
/// failed write, or the deadline passed (checked on every turn: a ready poll
/// followed by EAGAIN repeats), ends the output for good (the rest of the
/// report is not written).
void putBytes(const char *s, size_t n)
{
	while (n > 0 && !s_outputDead.load())
	{
		const long left = remainingMs();
		if (left <= 0)
		{
			s_outputDead.store(true);
			return;
		}
		pollfd p = { s_outputFd.load(), POLLOUT, 0 };
		const int ready = poll(&p, 1, int(left));
		if (ready < 0 && errno == EINTR)
			continue;
		if (ready <= 0 || (p.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
		{
			s_outputDead.store(true);
			return;
		}
		const ssize_t w = writeOnce(s, n < 512 ? n : 512);
		if (w < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
			continue;
		if (w <= 0)
		{
			s_outputDead.store(true);
			return;
		}
		s += w;
		n -= size_t(w);
	}
}

void put(const char *s)
{
	if (s != nullptr)
		putBytes(s, std::strlen(s));
}

/// V in BASE into BUF (at least 24 bytes), the text's start returned.
const char *formatNumber(char *buf, size_t size, unsigned long long v, unsigned base)
{
	size_t i = size - 1;
	buf[i] = '\0';
	do
	{
		const unsigned d = unsigned(v % base);
		buf[--i] = char(d < 10 ? '0' + d : 'a' + d - 10);
		v /= base;
	} while (v != 0 && i > 0);
	return &buf[i];
}

void putNumber(unsigned long long v, unsigned base)
{
	char buf[32];
	put(formatNumber(buf, sizeof(buf), v, base));
}

void putHex(unsigned long long v)
{
	put("0x");
	putNumber(v, 16);
}

void setDefault(int sig)
{
	struct sigaction dfl;
	std::memset(&dfl, 0, sizeof(dfl));
	dfl.sa_handler = SIG_DFL;
	sigemptyset(&dfl.sa_mask);
	sigaction(sig, &dfl, nullptr);
}

/// Ends the process with SIG now: the default action, the signal unblocked
/// and raised; _exit(128 + SIG) if that returns (it cannot for these signals).
[[noreturn]] void endWith(int sig)
{
	setDefault(sig);
	sigset_t set;
	sigemptyset(&set);
	sigaddset(&set, sig);
	sigprocmask(SIG_UNBLOCK, &set, nullptr);
	raise(sig);
	_exit(128 + sig);
}

/// The watchdog (SIGALRM, armed by the report): the report took too long, so
/// the process ends with the signal being reported. Runs on whichever thread
/// takes SIGALRM.
void onWatchdog(int)
{
	const int sig = s_reportingSignal.load();
	if (sig == 0)
		return;
	// One attempt that does not wait (the report's output may be what is
	// slow), and none on a descriptor whose write can block.
	const int kind = s_outputKind.load();
	if (!s_outputDead.load() && kind != kOutputBlocking && kind != kOutputNone)
	{
		static const char line[] = ": the report did not finish in time (the watchdog); ending with the signal\n";
		char buf[sizeof(line) + 64];
		size_t n = 0;
		for (const char *t = s_tag; *t && n < 64; ++t)
			buf[n++] = *t;
		std::memcpy(buf + n, line, sizeof(line) - 1);
		const ssize_t w = writeOnce(buf, n + sizeof(line) - 1);
		(void)w;
	}
	endWith(sig);
}

void writeMarker(int sig)
{
	if (s_marker[0] == '\0')
		return;
	const int fd = open(s_marker, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);	// (a FIFO: no wait for a reader)
	if (fd < 0)
		return;
	char buf[96];
	char num[32];
	size_t n = 0;
	const auto add = [&](const char *s) {
		while (*s && n + 1 < sizeof(buf))
			buf[n++] = *s++;
	};
	add("SIGNAL ");
	add(formatNumber(num, sizeof(num), (unsigned long long)sig, 10));
	add(" ");
	add(signalName(sig));
	add("\n");
	const ssize_t w = write(fd, buf, n);
	(void)w;
	close(fd);
}

#if defined(RTS_FATAL_SIGNAL_BACKTRACE)
/// backtrace_symbols_fd's lines ("FILE(SYMBOL+0xOFFSET) [0xADDRESS]", or
/// "FILE(+0xOFFSET)" from the object's base without a symbol), written with
/// putBytes: backtrace_symbols_fd writes to a descriptor itself, without the
/// deadline. dladdr takes the dynamic loader's lock (the watchdog).
void putSymbols(void *const *frames, int count)
{
	for (int i = 0; i < count && !s_outputDead.load(); ++i)
	{
		Dl_info info;
		if (dladdr(frames[i], &info) != 0 && info.dli_fname != nullptr && info.dli_fname[0] != '\0')
		{
			put(info.dli_fname);
			const uintptr_t at = uintptr_t(frames[i]);
			const uintptr_t from = uintptr_t(info.dli_sname != nullptr ? info.dli_saddr : info.dli_fbase);
			if (info.dli_sname != nullptr || from != 0)
			{
				put("(");
				put(info.dli_sname);
				put(at >= from ? "+" : "-");
				putHex((unsigned long long)(at >= from ? at - from : from - at));
				put(")");
			}
			put(" ");
		}
		put("[");
		putHex((unsigned long long)uintptr_t(frames[i]));
		put("]\n");
	}
}
#endif

/// A signal the kernel raised for an instruction (si_code > 0): it names an
/// address (si_addr), but for SI_KERNEL.
bool kernelFault(int sig, const siginfo_t *info)
{
	return info != nullptr && info->si_code > 0
		&& (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE || sig == SIGTRAP);
}

/// The kernel's fault leaves the pc on the faulting instruction, so returning
/// from the handler executes it again: the four faults, and of the traps only
/// arm64's BRK (TRAP_BRKPT there; batch 45b, Astra's review: batch 45 returned
/// from every SIGTRAP with a positive code). x86's int3 (SI_KERNEL) leaves the
/// pc after itself, and a single step, a branch or a hardware breakpoint
/// (TRAP_TRACE, TRAP_BRANCH, TRAP_HWBKPT) is reported once the instruction
/// has run: returning would carry on after a reported fatal signal.
bool refaults(int sig, const siginfo_t *info)
{
	if (!kernelFault(sig, info))
		return false;
#if defined(__APPLE__)
	// (Batch 53) Darwin gives a raised SIGSEGV a fault's code too (2, address
	// 0): returning carried on after a reported signal. Always raised again.
	return false;
#endif
	if (sig != SIGTRAP)
		return true;
#if defined(__aarch64__)
	return info->si_code == TRAP_BRKPT;
#else
	return false;
#endif
}

void onFatalSignal(int sig, siginfo_t *info, void *context)
{
	// One report: a second thread's fatal signal waits for the first's end
	// (the watchdog's at the latest), then ends the process itself.
	int none = 0;
	if (!s_reportingSignal.compare_exchange_strong(none, sig))
	{
		for (unsigned i = 0; i < 4 * (s_watchdogSeconds + 1); ++i)
		{
			const timespec quarter = { 0, 250000000 };
			nanosleep(&quarter, nullptr);
		}
		endWith(sig);
	}
	// The report's limits: SIGPIPE ignored (a reader gone between poll and
	// write answers EPIPE, and a pending SIGPIPE is discarded), the watchdog
	// armed and SIGALRM deliverable to this thread, the writes' deadline at
	// half its time (a blocked stderr ends the output first; the watchdog is
	// for what else blocks).
	struct sigaction ignore;
	std::memset(&ignore, 0, sizeof(ignore));
	ignore.sa_handler = SIG_IGN;
	sigemptyset(&ignore.sa_mask);
	sigaction(SIGPIPE, &ignore, nullptr);
	struct sigaction watchdog;
	std::memset(&watchdog, 0, sizeof(watchdog));
	watchdog.sa_handler = onWatchdog;
	sigemptyset(&watchdog.sa_mask);
	watchdog.sa_flags = SA_ONSTACK;
	sigaction(SIGALRM, &watchdog, nullptr);
	sigset_t alarmSet;
	sigemptyset(&alarmSet);
	sigaddset(&alarmSet, SIGALRM);
	sigprocmask(SIG_UNBLOCK, &alarmSet, nullptr);
	clock_gettime(CLOCK_MONOTONIC, &s_deadline);
	const long halfMs = long(s_watchdogSeconds) * 500;
	s_deadline.tv_sec += time_t(halfMs / 1000);
	s_deadline.tv_nsec += (halfMs % 1000) * 1000000;
	if (s_deadline.tv_nsec >= 1000000000)
		s_deadline.tv_sec += 1, s_deadline.tv_nsec -= 1000000000;
	alarm(s_watchdogSeconds);
	openOutput();

	writeMarker(sig);
	put(s_tag);
	put(": fatal signal ");
	putNumber((unsigned long long)sig, 10);
	put(" (");
	put(signalName(sig));
	put(")");
	if (info != nullptr)
	{
		put(", si_code ");
		if (info->si_code < 0)
		{
			put("-");
			putNumber((unsigned long long)(-(long long)info->si_code), 10);
		}
		else
			putNumber((unsigned long long)info->si_code, 10);
		const char *code = signalCodeName(sig, info->si_code);
		if (*code)
		{
			put(" (");
			put(code);
			put(")");
		}
		if (kernelFault(sig, info))
		{
			if (RTS_IS_SI_KERNEL(info->si_code) && sig == SIGTRAP)
				put(": a breakpoint instruction (x86's int3; the pc is after it)");
			else if (RTS_IS_SI_KERNEL(info->si_code))
				put(": no address (the kernel gives none: a general protection fault, such as a non-canonical address)");
			else
			{
				put(" at address ");
				putHex((unsigned long long)(uintptr_t)info->si_addr);
			}
		}
		else if (info->si_code <= 0)
		{
			if (info->si_pid == getpid())
				put(", raised by the process itself");
#if defined(__APPLE__)
			// Darwin fills in no sender for the signals its kernel also uses
			// for exceptions (SIGFPE, SIGTRAP, ...), and gives a BRK code 0.
			else if (info->si_pid == 0)
				put(", raised or a trap (macOS names no sender)");
#endif
			else
			{
				put(", sent by process ");
				putNumber((unsigned long long)info->si_pid, 10);
			}
		}
	}
#if defined(__GLIBC__) && defined(__x86_64__)
	if (context != nullptr)
	{
		put(", pc ");
		putHex((unsigned long long)static_cast<const ucontext_t *>(context)->uc_mcontext.gregs[REG_RIP]);
	}
#elif defined(__APPLE__) && defined(__aarch64__)
	if (context != nullptr)
	{
		put(", pc ");
		putHex((unsigned long long)arm_thread_state64_get_pc(static_cast<const ucontext_t *>(context)->uc_mcontext->__ss));
	}
#elif defined(__APPLE__) && defined(__x86_64__)
	if (context != nullptr)
	{
		put(", pc ");
		putHex((unsigned long long)static_cast<const ucontext_t *>(context)->uc_mcontext->__ss.__rip);
	}
#elif defined(RTS_FATAL_SIGNAL_BACKTRACE) && defined(__aarch64__)
	if (context != nullptr)
	{
		put(", pc ");
		putHex((unsigned long long)static_cast<const ucontext_t *>(context)->uc_mcontext.pc);
	}
#else
	(void)context;
#endif
	put("\n");
#if defined(RTS_FATAL_SIGNAL_BACKTRACE)
	// The raw return addresses first (the unwinder only), then their names
	// (dladdr: the loader's lock); the watchdog covers a lock held.
	void *frames[64];
	const int count = backtrace(frames, 64);
	put(s_tag);
	put(": return addresses (");
	putNumber((unsigned long long)count, 10);
	put("; the executable at ");
	putHex((unsigned long long)s_executableBase);
	put(": addr2line -C -f -e EXECUTABLE ADDRESS-BASE):");
	for (int i = 0; i < count; ++i)
	{
		put(" ");
		putHex((unsigned long long)(uintptr_t)frames[i]);
	}
	put("\n");
	put(s_tag);
	put(": backtrace (");
	putNumber((unsigned long long)count, 10);
	put(" frames; addr2line -C -f -e EXECUTABLE OFFSET for lines):\n");
	putSymbols(frames, count);
#endif
	alarm(0);
	closeOutput();
	// A fault the kernel raised where the pc is still on its instruction: back
	// to it with the default action, which faults again and ends the process
	// with the kernel's siginfo (the core dump's). Anything else: raised again.
	setDefault(sig);
	if (refaults(sig, info))
		return;
	endWith(sig);
}

void threadStartHook()
{
	provisionThreadAltStack();
}

void threadEndHook()
{
	releaseThreadAltStack();
}

} // namespace

const char *signalName(int sig)
{
	switch (sig)
	{
	case SIGSEGV: return "SIGSEGV";
	case SIGBUS: return "SIGBUS";
	case SIGILL: return "SIGILL";
	case SIGFPE: return "SIGFPE";
	case SIGTRAP: return "SIGTRAP";
	case SIGABRT: return "SIGABRT";
	case SIGTERM: return "SIGTERM";
	case SIGKILL: return "SIGKILL";
	case SIGINT: return "SIGINT";
	case SIGPIPE: return "SIGPIPE";
	case SIGALRM: return "SIGALRM";
	default: return "signal";
	}
}

const char *signalCodeName(int sig, int code)
{
	switch (code)
	{
	case SI_USER: return "SI_USER";
	case SI_QUEUE: return "SI_QUEUE";
#ifdef SI_TKILL
	case SI_TKILL: return "SI_TKILL";
#endif
#ifdef SI_KERNEL
	case SI_KERNEL: return "SI_KERNEL";
#endif
	default: break;
	}
	if (code <= 0)
		return "";
	switch (sig)
	{
	case SIGSEGV:
		return code == SEGV_MAPERR ? "SEGV_MAPERR" : code == SEGV_ACCERR ? "SEGV_ACCERR" : "";
	case SIGBUS:
		return code == BUS_ADRALN ? "BUS_ADRALN" : code == BUS_ADRERR ? "BUS_ADRERR" : code == BUS_OBJERR ? "BUS_OBJERR" : "";
	case SIGILL:
		return code == ILL_ILLOPC ? "ILL_ILLOPC" : code == ILL_ILLOPN ? "ILL_ILLOPN" : code == ILL_ILLADR ? "ILL_ILLADR"
			: code == ILL_ILLTRP ? "ILL_ILLTRP" : code == ILL_PRVOPC ? "ILL_PRVOPC" : code == ILL_PRVREG ? "ILL_PRVREG"
			: code == ILL_COPROC ? "ILL_COPROC" : code == ILL_BADSTK ? "ILL_BADSTK" : "";
	case SIGFPE:
		return code == FPE_INTDIV ? "FPE_INTDIV" : code == FPE_INTOVF ? "FPE_INTOVF" : code == FPE_FLTDIV ? "FPE_FLTDIV"
			: code == FPE_FLTOVF ? "FPE_FLTOVF" : code == FPE_FLTUND ? "FPE_FLTUND" : code == FPE_FLTRES ? "FPE_FLTRES"
			: code == FPE_FLTINV ? "FPE_FLTINV" : code == FPE_FLTSUB ? "FPE_FLTSUB" : "";
	case SIGTRAP:
		// (batch 45c: every code the kernel gives, where the C library names it)
		switch (code)
		{
		case TRAP_BRKPT: return "TRAP_BRKPT";
		case TRAP_TRACE: return "TRAP_TRACE";
#ifdef TRAP_BRANCH
		case TRAP_BRANCH: return "TRAP_BRANCH";
#endif
#ifdef TRAP_HWBKPT
		case TRAP_HWBKPT: return "TRAP_HWBKPT";
#endif
#ifdef TRAP_UNK
		case TRAP_UNK: return "TRAP_UNK";
#endif
#ifdef TRAP_PERF
		case TRAP_PERF: return "TRAP_PERF";
#endif
		default: return "";
		}
	default:
		return "";
	}
}

bool provisionThreadAltStack()
{
#if defined(RTS_FATAL_SIGNAL_SANITIZED)
	return false;	// the sanitizers' own alternate stacks stay
#else
	if (t_altStack != nullptr)
		return true;
	void *stack = std::malloc(kAltStackBytes);
	if (stack == nullptr)
	{
		std::fprintf(stderr, "%s: no memory for a thread's alternate signal stack\n", s_tag);
		return false;
	}
	stack_t ss;
	std::memset(&ss, 0, sizeof(ss));
	ss.ss_sp = stack;
	ss.ss_size = kAltStackBytes;
	if (sigaltstack(&ss, nullptr) != 0)
	{
		std::fprintf(stderr, "%s: sigaltstack for a thread failed: %s\n", s_tag, std::strerror(errno));
		std::free(stack);
		return false;
	}
	t_altStack = stack;
	return true;
#endif
}

void releaseThreadAltStack()
{
	if (t_altStack == nullptr)
		return;
	stack_t ss;
	std::memset(&ss, 0, sizeof(ss));
	ss.ss_flags = SS_DISABLE;
	if (sigaltstack(&ss, nullptr) == 0)
		std::free(t_altStack);	// (on failure the stack stays: still in use)
	t_altStack = nullptr;
}

bool installFatalSignalHandlers(const char *tag, const char *marker, unsigned watchdogSeconds)
{
	bool ok = true;
	if (tag != nullptr)
		s_tag = tag;
	s_marker[0] = '\0';
	if (marker != nullptr && std::strlen(marker) < sizeof(s_marker))
		std::strcpy(s_marker, marker);
	s_watchdogSeconds = watchdogSeconds < 1 ? 1 : watchdogSeconds;
#if defined(__APPLE__)
	if (ttyname_r(STDERR_FILENO, s_terminal, sizeof(s_terminal)) != 0)
		s_terminal[0] = '\0';
#endif
#if defined(RTS_FATAL_SIGNAL_BACKTRACE)
	// The first call loads libgcc's unwinder (it allocates): not in a handler.
	void *frames[2];
	backtrace(frames, 2);
	Dl_info self;
	if (dladdr(reinterpret_cast<void *>(&installFatalSignalHandlers), &self) != 0)
		s_executableBase = uintptr_t(self.dli_fbase);
#endif
#if !defined(RTS_FATAL_SIGNAL_SANITIZED)
	// The main thread's alternate stack, then every created thread's.
	stack_t ss;
	std::memset(&ss, 0, sizeof(ss));
	ss.ss_sp = s_mainStack;
	ss.ss_size = sizeof(s_mainStack);
	if (sigaltstack(&ss, nullptr) != 0)
	{
		std::fprintf(stderr, "%s: sigaltstack failed: %s\n", s_tag, std::strerror(errno));
		ok = false;
	}
	rts::setNativeThreadHooks(threadStartHook, threadEndHook);
#endif
	struct sigaction sa;
	std::memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = onFatalSignal;
	sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
	sigemptyset(&sa.sa_mask);
#if defined(RTS_FATAL_SIGNAL_SANITIZED)
	const int signals[] = { SIGABRT };
#else
	const int signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
#endif
	for (int sig : signals)
		if (sigaction(sig, &sa, nullptr) != 0)
		{
			std::fprintf(stderr, "%s: sigaction(%s) failed: %s\n", s_tag, signalName(sig), std::strerror(errno));
			ok = false;
		}
	return ok;
}

} // namespace w3dnative
