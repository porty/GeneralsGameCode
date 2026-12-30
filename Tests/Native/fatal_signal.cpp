// The native client's fatal-signal report (W3DNativeDevice/FatalSignal.h;
// batch 39b, the review of batch 39), each case in a child process of its
// own:
//
//   native_fatal_signal_test BLOCK_LIBRARY
//
// - abort: raise(SIGABRT): the report (signal, si_code SI_TKILL, the raw
//   return addresses, the backtrace), the marker file, death by SIGABRT.
// - segv, fpe, ill: a null write, an integer division by zero, an illegal
//   instruction (real faults): the si_code and address (arm64: the division
//   does not fault, SIGFPE is raised); trap: a breakpoint instruction,
//   SIGTRAP (arm64: __builtin_trap's BRK, TRAP_BRKPT, batch 45; x86-64:
//   int3, Clang's __debugbreak, SI_KERNEL, batch 45b); trap-trace: a SIGTRAP
//   with a kernel code that is no breakpoint (TRAP_TRACE, queued by the
//   process to itself): reported and raised again, the process does not
//   carry on (batch 45 returned from it on arm64); gpf: a load from a
//   non-canonical address (x86-64): SI_KERNEL, no address (39 printed
//   "at address 0x0").
// - refault: the null write under ptrace: the SIGSEGV that ends the child
//   is the kernel's second fault (SEGV_MAPERR) after the handler returned,
//   not a raise from the handler (SI_TKILL): a core holds the fault's siginfo.
// - stack-main, stack-shim, stack-scope: a stack overflow on the main
//   thread, on a thread of the D3D8 shim's CreateThread, on a std::thread
//   with the native thread hooks (Utility/native_thread_hooks.h): reported
//   on each (39: a created thread had no alternate stack, no report).
// - pipe-closed: stderr a pipe whose reader is gone: death by SIGABRT, not
//   SIGPIPE (39 died of SIGPIPE).
// - pipe-full: stderr a full pipe nobody reads: death by SIGABRT within the
//   watchdog's time (39 blocked forever).
// - pipe-race: stderr a pipe that has room whenever poll() looks and is full
//   when the write comes (the test's poll wrapper, -Wl,--wrap=poll: before
//   the real poll it empties the pipe, after a ready answer it fills it
//   through another description, as another writer would): death by
//   SIGABRT before the watchdog's time (39b: poll reserved nothing, the
//   blocking write and then the watchdog's own write waited forever).
// - malloc-held: another thread holds the C library's main malloc arena
//   (malloc_stats writing to a stream that blocks): the report completes, no
//   deadlock (the handler allocates nothing).
// - loader-held: another thread inside dlopen, in a constructor that never
//   returns (the loader's lock held): the raw return addresses are written,
//   the symbol names block, the watchdog ends the process with SIGABRT
//   (39 blocked forever).
// Under a user-mode emulator (qemu-user; batch 45) pipe-full, pipe-race and
// refault are skipped and say so (userModeEmulator), and trap-trace (45b).
// Sanitizer builds handle SIGABRT only (the sanitizers report faults
// themselves): the fault and stack cases, and malloc-held under
// AddressSanitizer (its own allocator), are not run there.
#include "W3DNativeDevice/FatalSignal.h"
#include "Utility/native_thread_hooks.h"
#include "user_mode_emulator.h"

#include <windows.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <string>
#if defined(__APPLE__)
#include <cstdarg>
#include <malloc/malloc.h>
#include <sys/stat.h>
#else
#include <malloc.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#endif
#include <sys/resource.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define ADDRESS_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define ADDRESS_SANITIZED 1
#endif
#endif

namespace
{

int s_failures = 0;
std::string s_marker;
const char *s_blockLibrary = nullptr;
const unsigned kWatchdog = 2;
const int kQueueRefused = 3;	///< trap-trace's child: the kernel would not queue its SIGTRAP (batch 45c)

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	std::fflush(stdout);
	if (!ok)
		++s_failures;
}

volatile int s_zero = 0, s_seven = 7;	// (not 1 / x: GCC turns that into a comparison)
int *volatile s_null = nullptr;

__attribute__((noinline)) int overflow(int depth)
{
	volatile char frame[4096];
	frame[0] = char(depth);
	return overflow(depth + 1) + frame[0];
}

DWORD WINAPI overflowThread(LPVOID)
{
	return DWORD(overflow(0));
}

void waitForever()
{
	for (;;)
		sleep(1000);
}

// malloc-held: a stream whose writes block, standing in for stderr while
// malloc_stats holds the main arena's lock and writes to it.
int s_heldFd = -1;
#if !defined(__APPLE__)
ssize_t blockingWrite(void *, const char *, size_t)
{
	const char c = '1';
	const ssize_t w = write(s_heldFd, &c, 1);
	(void)w;
	waitForever();
	return 0;
}
#endif

// pipe-race: the pipe's read end and a non-blocking description of its
// write end (the "other writer"); -1 when not armed.
int s_raceRead = -1, s_raceFill = -1;

} // namespace

#if defined(__APPLE__)
// (batch 53) Apple's ld has no --wrap: the program's own poll is the one its
// code calls, the library's is found by RTLD_NEXT (main() looks it up before
// any handler runs).
int (*s_libraryPoll)(pollfd *, nfds_t, int) = nullptr;
#define __real_poll s_libraryPoll
#define __wrap_poll poll
#else
extern "C" int __real_poll(pollfd *fds, nfds_t n, int timeout);
#endif

/// Every poll() of this executable (FatalSignal.cpp's included: -Wl,--wrap=poll).
extern "C" int __wrap_poll(pollfd *fds, nfds_t n, int timeout)
{
	if (s_raceRead < 0)
		return __real_poll(fds, n, timeout);
	char b[4096];
	while (read(s_raceRead, b, sizeof(b)) > 0)
		;
	const int ready = __real_poll(fds, n, timeout);
	if (ready > 0)
	{
		std::memset(b, 'x', sizeof(b));
		while (write(s_raceFill, b, sizeof(b)) > 0)
			;
		while (write(s_raceFill, b, 1) > 0)
			;
	}
	return ready;
}

namespace
{

void waitByte(int fd)
{
	char c = 0;
	const ssize_t r = read(fd, &c, 1);
	(void)r;
}

/// The child's part of MODE; it never returns.
[[noreturn]] void child(const std::string &mode)
{
	rlimit none = { 0, 0 };
	setrlimit(RLIMIT_CORE, &none);
	if (mode == "pipe-closed")
	{
		int p[2];
		if (pipe(p) == 0)
		{
			close(p[0]);
			dup2(p[1], STDERR_FILENO);
			close(p[1]);
		}
	}
	else if (mode == "pipe-full")
	{
		int p[2];
		if (pipe(p) == 0)
		{
			fcntl(p[1], F_SETFL, O_NONBLOCK);
			char block[4096];
			std::memset(block, 'x', sizeof(block));
			while (write(p[1], block, sizeof(block)) > 0)
				;
			while (write(p[1], block, 1) > 0)
				;
			fcntl(p[1], F_SETFL, 0);
			dup2(p[1], STDERR_FILENO);
			close(p[1]);	// p[0] stays open, never read
		}
	}
	else if (mode == "pipe-race")
	{
		int p[2];
#if defined(__APPLE__)
		// (No /proc: a FIFO, which has a name to open a second description by.)
		const std::string fifo = s_marker + ".fifo";
		unlink(fifo.c_str());
		if (mkfifo(fifo.c_str(), 0600) == 0 && (p[0] = open(fifo.c_str(), O_RDONLY | O_NONBLOCK)) >= 0
			&& (p[1] = open(fifo.c_str(), O_WRONLY)) >= 0)
		{
			const int fill = open(fifo.c_str(), O_WRONLY | O_NONBLOCK);
			unlink(fifo.c_str());
#else
		if (pipe(p) == 0)
		{
			const std::string self = "/proc/self/fd/" + std::to_string(p[1]);
			const int fill = open(self.c_str(), O_WRONLY | O_NONBLOCK);
#endif
			fcntl(p[0], F_SETFL, O_NONBLOCK);
			dup2(p[1], STDERR_FILENO);	// stderr's own description stays blocking
			close(p[1]);
			if (fill < 0)
				_exit(101);
			s_raceRead = p[0];
			s_raceFill = fill;
		}
	}
	w3dnative::installFatalSignalHandlers("probe", s_marker.c_str(), kWatchdog);
	if (mode == "abort" || mode == "pipe-closed" || mode == "pipe-full" || mode == "pipe-race")
		raise(SIGABRT);
	else if (mode == "raised-segv")
		raise(SIGSEGV);
	else if (mode == "segv" || mode == "refault")
		*s_null = 1;
	else if (mode == "fpe")
	{
		std::printf("%d\n", s_seven / s_zero);
#if defined(__aarch64__)
		// arm64's SDIV gives 0 for a division by zero, no fault: no
		// instruction raises SIGFPE there (floating-point traps are optional
		// and usually absent). The report of a raised one instead.
		raise(SIGFPE);
#endif
	}
	else if (mode == "ill")
	{
#if defined(__aarch64__)
		__asm__ volatile(".inst 0x00000000");	// UDF #0 (__builtin_trap is BRK there: "trap")
#else
		__builtin_trap();
#endif
	}
	else if (mode == "trap")
	{
#if defined(__x86_64__)
		__asm__ volatile("int3");	// Clang's __debugbreak (__builtin_debugtrap); GCC's is __builtin_trap, UD2: "ill"
#else
		__builtin_trap();
#endif
	}
	else if (mode == "trap-trace")
	{
		// What a single step (or a hardware breakpoint) delivers: SIGTRAP with
		// a positive code after the instruction ran. A process may queue a
		// kernel code to itself (rt_tgsigqueueinfo refuses that only for
		// another process).
#if !defined(__APPLE__)
		siginfo_t info;
		std::memset(&info, 0, sizeof(info));
		info.si_signo = SIGTRAP;
		info.si_code = TRAP_TRACE;
		info.si_pid = getpid();
		// (batch 45c) A refusal is said and ends the child with its own status:
		// the parent reports it as a skip, not as a report that never came.
		if (syscall(SYS_rt_tgsigqueueinfo, getpid(), syscall(SYS_gettid), SIGTRAP, &info) != 0)
		{
			const int e = errno;
			std::printf("trap-trace: rt_tgsigqueueinfo refused (errno %d, %s)\n", e, std::strerror(e));
			std::fflush(stdout);
			_exit(kQueueRefused);
		}
#endif
	}
	else if (mode == "gpf")
	{
#if defined(__x86_64__)
		std::printf("%d\n", *reinterpret_cast<volatile int *>(uintptr_t(0x8000000000000000ull)));
#endif
	}
	else if (mode == "stack-main")
		overflow(0);
	else if (mode == "stack-shim")
	{
		if (CreateThread(nullptr, 0, overflowThread, nullptr, 0, nullptr))
			waitForever();
	}
	else if (mode == "stack-scope")
	{
		std::thread t([] {
			const rts::NativeThreadScope hooks;
			overflow(0);
		});
		t.join();
	}
	else if (mode == "malloc-held")
	{
		int p[2];
		if (pipe(p) == 0)
		{
			s_heldFd = p[1];
#if defined(__APPLE__)
			// Every lock of the default zone, held by another thread for good.
			std::thread t([] {
				malloc_zone_t *const zone = malloc_default_zone();
				zone->introspect->force_lock(zone);
				const char c = '1';
				const ssize_t w = write(s_heldFd, &c, 1);
				(void)w;
				waitForever();
			});
#else
			cookie_io_functions_t io = {};
			io.write = blockingWrite;
			FILE *held = fopencookie(nullptr, "w", io);
			setvbuf(held, nullptr, _IONBF, 0);
			stderr = held;	// malloc_stats writes here, holding the arena's lock
			std::thread t([] { malloc_stats(); });
#endif
			t.detach();
			waitByte(p[0]);
			raise(SIGABRT);
		}
	}
	else if (mode == "loader-held")
	{
		int p[2];
		if (pipe(p) == 0)
		{
			setenv("RTS_FATAL_SIGNAL_BLOCK_FD", std::to_string(p[1]).c_str(), 1);
			std::thread t([] { dlopen(s_blockLibrary, RTLD_NOW); });
			t.detach();
			waitByte(p[0]);
			raise(SIGABRT);
		}
	}
	_exit(100);	// the case did not end the process
}

struct Outcome
{
	bool exited = false, signaled = false, hung = false;
	int code = 0, sig = 0;
	double seconds = 0;
	std::string output;
	std::string marker;
	int lastSegvCode = 0, segvDeliveries = 0;	// refault (ptrace)
};

std::string readFile(const std::string &path)
{
	std::string data;
	if (FILE *f = std::fopen(path.c_str(), "rb"))
	{
		char b[256];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), f)) > 0)
			data.append(b, n);
		std::fclose(f);
	}
	return data;
}

const int kWaitOptions = WNOHANG;
#if defined(__APPLE__)
const int kWaitTraced = 0;	// (nothing is traced: Darwin's ptrace gives no siginfo)
#else
const int kWaitTraced = __WALL;
#endif

Outcome run(const std::string &mode, bool traced = false)
{
	Outcome o;
	unlink(s_marker.c_str());
	int out[2];
	if (pipe(out) != 0)
		return o;
	const auto start = std::chrono::steady_clock::now();
	const pid_t pid = fork();
	if (pid == 0)
	{
		close(out[0]);
		dup2(out[1], STDERR_FILENO);
		dup2(out[1], STDOUT_FILENO);
		close(out[1]);
		if (traced)
		{
#if !defined(__APPLE__)
			ptrace(PTRACE_TRACEME, 0, nullptr, nullptr);
#endif
			raise(SIGSTOP);
		}
		child(mode);
	}
	close(out[1]);
	fcntl(out[0], F_SETFL, O_NONBLOCK);
	int status = 0;
	bool done = false;
	for (;;)
	{
		char b[4096];
		ssize_t n;
		while ((n = read(out[0], b, sizeof(b))) > 0)
			o.output.append(b, size_t(n));
		const pid_t w = waitpid(pid, &status, kWaitOptions | (traced ? kWaitTraced : 0));
		if (w == pid)
		{
#if !defined(__APPLE__)
			if (traced && WIFSTOPPED(status))
			{
				const int sig = WSTOPSIG(status);
				int deliver = sig;
				if (sig == SIGSTOP)
					deliver = 0;
				else if (sig == SIGSEGV)
				{
					siginfo_t info = {};
					ptrace(PTRACE_GETSIGINFO, pid, nullptr, &info);
					o.lastSegvCode = info.si_code;
					++o.segvDeliveries;
				}
				ptrace(PTRACE_CONT, pid, nullptr, reinterpret_cast<void *>(intptr_t(deliver)));
				continue;
			}
#endif
			done = true;
			break;
		}
		if (std::chrono::steady_clock::now() - start > std::chrono::seconds(30))
		{
			kill(pid, SIGKILL);
			waitpid(pid, &status, 0);
			o.hung = true;
			break;
		}
		pollfd p = { out[0], POLLIN, 0 };
		poll(&p, 1, 20);
	}
	char b[4096];
	ssize_t n;
	while ((n = read(out[0], b, sizeof(b))) > 0)
		o.output.append(b, size_t(n));
	close(out[0]);
	o.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	if (done)
	{
		o.exited = WIFEXITED(status);
		o.code = o.exited ? WEXITSTATUS(status) : 0;
		o.signaled = WIFSIGNALED(status);
		o.sig = o.signaled ? WTERMSIG(status) : 0;
	}
	o.marker = readFile(s_marker);
	std::printf("--- %s: %s, %.1f s; output:\n%s---\n", mode.c_str(),
		o.hung ? "hung (killed after 30 s)" : o.signaled ? ("signal " + std::to_string(o.sig)).c_str() : ("exit " + std::to_string(o.code)).c_str(),
		o.seconds, o.output.c_str());
	return o;
}

// Under a user-mode emulator (userModeEmulator) three cases cannot be judged:
// ptrace (refault) is not emulated, and a write blocked on a full pipe is
// not ended by the report's deadline nor by its watchdog (pipe-full,
// pipe-race); the x86-64 build run under qemu-x86_64 hangs in the same two
// (and fails refault the same way) where the native run passes. Nor can
// trap-trace (batch 45b): qemu-user takes a host SIGTRAP with a kernel code
// as its own ("QEMU internal SIGTRAP") and ends the process before the
// guest's handler runs, for the x86-64 build under qemu-x86_64 too.


bool has(const Outcome &o, const char *text)
{
	return o.output.find(text) != std::string::npos;
}

std::string died(const Outcome &o)
{
	return o.hung ? "hung" : o.signaled ? "signal " + std::to_string(o.sig) : "exit " + std::to_string(o.code);
}

void reported(const Outcome &o, const std::string &mode, int sig, const char *line)
{
	check(o.signaled && o.sig == sig, mode + ": the process ends with signal " + std::to_string(sig) + " (" + died(o) + ")");
	check(has(o, line), mode + ": the report says \"" + line + "\"");
	check(has(o, "probe: return addresses (") && has(o, "probe: backtrace ("), mode + ": the raw return addresses and the backtrace follow");
	check(o.marker == "SIGNAL " + std::to_string(sig) + " " + w3dnative::signalName(sig) + "\n", mode + ": the marker file says the signal ("
		+ o.marker + ")");
}

void reported(const std::string &mode, int sig, const char *line)
{
	reported(run(mode), mode, sig, line);
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc != 2)
	{
		std::printf("usage: native_fatal_signal_test BLOCK_LIBRARY\n");
		return 2;
	}
	s_blockLibrary = argv[1];
#if defined(__APPLE__)
	s_libraryPoll = reinterpret_cast<int (*)(pollfd *, nfds_t, int)>(dlsym(RTLD_NEXT, "poll"));
#endif
	char cwd[4096];
	s_marker = std::string(getcwd(cwd, sizeof(cwd)) ? cwd : ".") + "/fatal-signal-marker";

	// (batch 45c) The report names every SIGTRAP code the C library has.
	{
		std::string got;
		bool all = true;
		const struct { int code; const char *name; } traps[] = {
			{ TRAP_BRKPT, "TRAP_BRKPT" }, { TRAP_TRACE, "TRAP_TRACE" },
#ifdef TRAP_BRANCH
			{ TRAP_BRANCH, "TRAP_BRANCH" },
#endif
#ifdef TRAP_HWBKPT
			{ TRAP_HWBKPT, "TRAP_HWBKPT" },
#endif
#ifdef TRAP_UNK
			{ TRAP_UNK, "TRAP_UNK" },
#endif
#ifdef TRAP_PERF
			{ TRAP_PERF, "TRAP_PERF" },
#endif
		};
		for (const auto &t : traps)
		{
			all = all && std::strcmp(w3dnative::signalCodeName(SIGTRAP, t.code), t.name) == 0;
			got += std::string(" ") + std::to_string(t.code) + "=" + w3dnative::signalCodeName(SIGTRAP, t.code);
		}
		check(all && std::strcmp(w3dnative::signalCodeName(SIGTRAP, 99), "") == 0, "the SIGTRAP codes are named:" + got);
	}
#if defined(__APPLE__)
	// Darwin: raise is code 0 with the sender, but no sender for the signals
	// that are exceptions too (the cases below).
	reported("abort", SIGABRT, "probe: fatal signal 6 (SIGABRT), si_code 0, raised by the process itself");
#else
	reported("abort", SIGABRT, "probe: fatal signal 6 (SIGABRT), si_code -6 (SI_TKILL), raised by the process itself");
#endif
	{
		const Outcome o = run("pipe-closed");
		check(o.signaled && o.sig == SIGABRT, "pipe-closed: stderr's reader gone, the process still ends with SIGABRT, not SIGPIPE (" + died(o) + ")");
	}
	const std::string emulator = userModeEmulator();
	if (!emulator.empty())
		std::printf("skip pipe-full, pipe-race, refault, trap-trace: under a user-mode emulator (%s), which neither ends a write "
			"blocked on a full pipe nor emulates ptrace, and takes a queued SIGTRAP as its own\n", emulator.c_str());
	if (emulator.empty())
	{
		const Outcome o = run("pipe-full");
		// The writes give up at half the watchdog's time (poll): the process
		// ends before the watchdog would fire.
		check(o.signaled && o.sig == SIGABRT && o.seconds < kWatchdog - 0.2,
			"pipe-full: stderr full and never read, the process ends with SIGABRT before the watchdog's time (" + died(o) + ", "
				+ std::to_string(o.seconds) + " s)");
	}
	if (emulator.empty())
	{
		const Outcome o = run("pipe-race");
#if defined(__APPLE__)
		// No way there to write a pipe without blocking but to change the
		// other writers' descriptor: the watchdog ends it.
		const double limit = kWatchdog + 1;
#else
		const double limit = kWatchdog - 0.2;
#endif
		check(o.signaled && o.sig == SIGABRT && o.seconds < limit,
			"pipe-race: stderr filled by another writer after each ready poll, the process ends with SIGABRT before the watchdog's time (on macOS: by it; "
				+ died(o) + ", " + std::to_string(o.seconds) + " s)");
	}
	{
		const Outcome o = run("loader-held");
		check(o.signaled && o.sig == SIGABRT && o.seconds < kWatchdog + 8,
			"loader-held: the loader's lock held, the process ends with SIGABRT by the watchdog (" + died(o) + ")");
#if defined(__APPLE__)
		// dyld's dladdr does not wait for a library being loaded: the report completes.
		check(has(o, "probe: return addresses (") && (has(o, "probe: backtrace (") || has(o, "did not finish in time (the watchdog)")),
			"loader-held: the raw return addresses were written, then the names or the watchdog's line");
#else
		check(has(o, "probe: return addresses (") && has(o, "did not finish in time (the watchdog)"),
			"loader-held: the raw return addresses were written, then the watchdog's line");
#endif
	}
#if !defined(ADDRESS_SANITIZED)
	{
		const Outcome o = run("malloc-held");
		check(o.signaled && o.sig == SIGABRT && has(o, "probe: backtrace (") && !has(o, "did not finish in time"),
			"malloc-held: another thread holds the main malloc arena, the report completes without the watchdog (" + died(o) + ")");
	}
#else
	std::printf("(malloc-held: not under AddressSanitizer, whose allocator is not the C library's)\n");
#endif
#if !defined(SANITIZED)
	// (Batch 53) Darwin gives a raised one a fault's code; the process ends all the same.
#if defined(__APPLE__)
	reported("raised-segv", SIGSEGV, "probe: fatal signal 11 (SIGSEGV), si_code ");
	// The page at 0 is mapped without access (__PAGEZERO): SEGV_ACCERR.
	reported("segv", SIGSEGV, "probe: fatal signal 11 (SIGSEGV), si_code 2 (SEGV_ACCERR) at address 0x0,");
#else
	reported("raised-segv", SIGSEGV, "probe: fatal signal 11 (SIGSEGV), si_code -6 (SI_TKILL), raised by the process itself");
	reported("segv", SIGSEGV, "probe: fatal signal 11 (SIGSEGV), si_code 1 (SEGV_MAPERR) at address 0x0,");
#endif
#if defined(__APPLE__) && defined(__aarch64__)
	reported("fpe", SIGFPE, "probe: fatal signal 8 (SIGFPE), si_code 0, raised or a trap (macOS names no sender)");
	reported("ill", SIGILL, "probe: fatal signal 4 (SIGILL), si_code 2 (ILL_ILLTRP) at address 0x");
	reported("trap", SIGTRAP, "probe: fatal signal 5 (SIGTRAP), si_code 0, raised or a trap (macOS names no sender)");
#elif defined(__aarch64__)
	reported("fpe", SIGFPE, "probe: fatal signal 8 (SIGFPE), si_code -6 (SI_TKILL), raised by the process itself");
	reported("ill", SIGILL, "probe: fatal signal 4 (SIGILL), si_code 1 (ILL_ILLOPC) at address 0x");
	reported("trap", SIGTRAP, "probe: fatal signal 5 (SIGTRAP), si_code 1 (TRAP_BRKPT) at address 0x");
#else
	reported("fpe", SIGFPE, "si_code 1 (FPE_INTDIV) at address 0x");
	reported("ill", SIGILL, "probe: fatal signal 4 (SIGILL), si_code ");
#if defined(__x86_64__)
	reported("trap", SIGTRAP, "probe: fatal signal 5 (SIGTRAP), si_code 128 (SI_KERNEL): a breakpoint instruction");
#endif
#endif
#if defined(__APPLE__)
	std::printf("skip trap-trace, refault: macOS neither queues a signal with a chosen code nor shows a tracer the siginfo\n");
	const bool traceable = false;
	const int threadOverflow = SIGBUS;	// a pthread's guard page is a protection failure Darwin reports as SIGBUS
#else
	const bool traceable = emulator.empty();
	const int threadOverflow = SIGSEGV;
#endif
	if (traceable)
	{
		const Outcome o = run("trap-trace");
		if (o.exited && o.code == kQueueRefused && has(o, "rt_tgsigqueueinfo refused"))
			std::printf("skip trap-trace: the kernel refused to queue the SIGTRAP (the child's line above); nothing was raised\n");
		else
			reported(o, "trap-trace", SIGTRAP, "probe: fatal signal 5 (SIGTRAP), si_code 2 (TRAP_TRACE) at address 0x");
	}
#if defined(__x86_64__)
	{
		const Outcome o = run("gpf");
		check(o.signaled && o.sig == SIGSEGV && has(o, "si_code 128 (SI_KERNEL): no address") && !has(o, "at address 0x0"),
			"gpf: a non-canonical address: SI_KERNEL and no address, not \"at address 0x0\" (" + died(o) + ")");
	}
#endif
	if (traceable)
	{
		const Outcome o = run("refault", true);
		check(o.signaled && o.sig == SIGSEGV && o.segvDeliveries == 2 && o.lastSegvCode == SEGV_MAPERR,
			"refault: the handler returns and the fault repeats: the final SIGSEGV is the kernel's (si_code " + std::to_string(o.lastSegvCode)
				+ ", " + std::to_string(o.segvDeliveries) + " deliveries; " + died(o) + ")");
	}
	for (const char *mode : { "stack-main", "stack-shim", "stack-scope" })
	{
		const Outcome o = run(mode);
		const int sig = std::strcmp(mode, "stack-main") == 0 ? SIGSEGV : threadOverflow;
		const std::string line = "probe: fatal signal " + std::to_string(sig) + " (" + w3dnative::signalName(sig) + ")";
		check(o.signaled && o.sig == sig && has(o, line.c_str()) && has(o, "probe: backtrace ("),
			std::string(mode) + ": a stack overflow on that thread is reported (" + died(o) + ")");
	}
#else
	std::printf("(the fault and stack cases: not in sanitizer builds, which report faults themselves)\n");
#endif
	unlink(s_marker.c_str());
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
