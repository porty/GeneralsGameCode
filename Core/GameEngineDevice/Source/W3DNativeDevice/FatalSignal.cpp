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
#include <unistd.h>

#if defined(__GLIBC__)
#include <dlfcn.h>
#include <execinfo.h>
#include <ucontext.h>
#define RTS_FATAL_SIGNAL_BACKTRACE 1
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

/// N bytes of S to stderr: chunks of at most 512 bytes (a pipe takes one
/// whole once poll says it has room), each after poll() says the descriptor
/// can take it, until the report's deadline. A failed or timed-out write
/// ends the output for good (the rest of the report is not written).
void putBytes(const char *s, size_t n)
{
	while (n > 0 && !s_outputDead.load())
	{
		pollfd p = { STDERR_FILENO, POLLOUT, 0 };
		const int ready = poll(&p, 1, int(remainingMs()));
		if (ready < 0 && errno == EINTR)
			continue;
		if (ready <= 0 || (p.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
		{
			s_outputDead.store(true);
			return;
		}
		const ssize_t w = write(STDERR_FILENO, s, n < 512 ? n : 512);
		if (w < 0 && (errno == EINTR || errno == EAGAIN))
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
	if (!s_outputDead.load())
	{
		// One attempt, not waiting: the report's output may be what blocked.
		pollfd p = { STDERR_FILENO, POLLOUT, 0 };
		if (poll(&p, 1, 0) == 1 && (p.revents & POLLOUT) != 0)
		{
			static const char line[] = ": the report did not finish in time (the watchdog); ending with the signal\n";
			const ssize_t a = write(STDERR_FILENO, s_tag, std::strlen(s_tag));
			const ssize_t b = write(STDERR_FILENO, line, sizeof(line) - 1);
			(void)a;
			(void)b;
		}
	}
	endWith(sig);
}

void writeMarker(int sig)
{
	if (s_marker[0] == '\0')
		return;
	const int fd = open(s_marker, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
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

bool kernelFault(int sig, const siginfo_t *info)
{
	return info != nullptr && info->si_code > 0 && (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE);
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
			if (info->si_code == SI_KERNEL)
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
			else
			{
				put(", sent by process ");
				putNumber((unsigned long long)info->si_pid, 10);
			}
		}
	}
#if defined(RTS_FATAL_SIGNAL_BACKTRACE) && defined(__x86_64__)
	if (context != nullptr)
	{
		put(", pc ");
		putHex((unsigned long long)static_cast<const ucontext_t *>(context)->uc_mcontext.gregs[REG_RIP]);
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
	if (!s_outputDead.load())
		backtrace_symbols_fd(frames, count, STDERR_FILENO);
#endif
	alarm(0);
	// A fault the kernel raised: back to the faulting instruction with the
	// default action, which faults again and ends the process with the
	// kernel's siginfo (the core dump's). Anything else: raised again.
	setDefault(sig);
	if (kernelFault(sig, info))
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
	case SI_TKILL: return "SI_TKILL";
	case SI_KERNEL: return "SI_KERNEL";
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
	const int signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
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
