// native_fatal_signal's helper library (batch 39b): loaded by dlopen on a
// thread of the test, its constructor tells the test through a pipe
// (RTS_FATAL_SIGNAL_BLOCK_FD) and never returns, so the dynamic loader's
// lock stays held (glibc runs constructors under it) while the test's main
// thread reports a fatal signal: the symbol names of the backtrace (dladdr)
// wait for that lock, the watchdog must end the process.
#include <cstdlib>
#include <unistd.h>

__attribute__((constructor)) static void blockInConstructor()
{
	if (const char *fd = std::getenv("RTS_FATAL_SIGNAL_BLOCK_FD"))
	{
		const char c = '1';
		const ssize_t w = write(std::atoi(fd), &c, 1);
		(void)w;
	}
	for (;;)
		sleep(1000);
}
