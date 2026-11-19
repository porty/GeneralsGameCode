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

// FatalSignal.h. Only async-signal-safe calls in the handler (write, the
// backtrace functions primed beforehand, sigaction, raise), no allocation.

#include "W3DNativeDevice/FatalSignal.h"

#include <csignal>
#include <cstdint>
#include <cstring>
#include <unistd.h>

#if defined(__GLIBC__)
#include <execinfo.h>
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
char s_stack[64 * 1024];	// the alternate stack (a stack overflow is a SIGSEGV too)

void put(const char *s)
{
	if (s == nullptr)
		return;
	size_t n = std::strlen(s);
	while (n > 0)
	{
		const ssize_t w = write(STDERR_FILENO, s, n);
		if (w <= 0)
			return;
		s += w;
		n -= size_t(w);
	}
}

void putNumber(unsigned long long v, unsigned base)
{
	char buf[32];
	int i = int(sizeof(buf)) - 1;
	buf[i] = '\0';
	do
	{
		const unsigned d = unsigned(v % base);
		buf[--i] = char(d < 10 ? '0' + d : 'a' + d - 10);
		v /= base;
	} while (v != 0 && i > 0);
	put(&buf[i]);
}

void onFatalSignal(int sig, siginfo_t *info, void *)
{
	put(s_tag);
	put(": fatal signal ");
	putNumber((unsigned long long)sig, 10);
	put(" (");
	put(signalName(sig));
	put(")");
	if (info != nullptr && (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE) && info->si_code > 0)
	{
		put(" at address 0x");
		putNumber((unsigned long long)(uintptr_t)info->si_addr, 16);
	}
	else if (info != nullptr && info->si_code <= 0)
	{
		if (info->si_pid == getpid())
			put(" raised by the client itself");
		else
		{
			put(" sent by process ");
			putNumber((unsigned long long)info->si_pid, 10);
		}
	}
	put("\n");
#if defined(RTS_FATAL_SIGNAL_BACKTRACE)
	void *frames[64];
	const int count = backtrace(frames, 64);
	put(s_tag);
	put(": backtrace (");
	putNumber((unsigned long long)count, 10);
	put(" frames; addr2line -C -f -e EXECUTABLE OFFSET for lines):\n");
	backtrace_symbols_fd(frames, count, STDERR_FILENO);
#endif
	// The default action again: the process ends as it would have (status
	// 128 + SIG to a shell, a core dump where enabled).
	struct sigaction dfl;
	std::memset(&dfl, 0, sizeof(dfl));
	dfl.sa_handler = SIG_DFL;
	sigemptyset(&dfl.sa_mask);
	sigaction(sig, &dfl, nullptr);
	raise(sig);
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
	default: return "signal";
	}
}

void installFatalSignalHandlers(const char *tag)
{
	if (tag != nullptr)
		s_tag = tag;
#if defined(RTS_FATAL_SIGNAL_BACKTRACE)
	// The first call loads libgcc's unwinder (it allocates): not in a handler.
	void *frames[2];
	backtrace(frames, 2);
#endif
	stack_t ss;
	std::memset(&ss, 0, sizeof(ss));
	ss.ss_sp = s_stack;
	ss.ss_size = sizeof(s_stack);
	sigaltstack(&ss, nullptr);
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
		sigaction(sig, &sa, nullptr);
}

} // namespace w3dnative
