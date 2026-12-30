// Starts the program named by RTS_LIBM_SWAP_EXE with this program's arguments
// and DYLD_INSERT_LIBRARIES set to RTS_LIBM_SWAP_DYLIB: a test script is given
// this program as its engine (macOS removes DYLD_* variables when /bin/sh starts).
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv)
{
	const char *exe = getenv("RTS_LIBM_SWAP_EXE"), *lib = getenv("RTS_LIBM_SWAP_DYLIB");
	(void)argc;
	if (!exe || !lib) { fprintf(stderr, "libm_swap_run: RTS_LIBM_SWAP_EXE and RTS_LIBM_SWAP_DYLIB must be set\n"); return 2; }
	setenv("DYLD_INSERT_LIBRARIES", lib, 1);
	argv[0] = (char *)exe;
	execv(exe, argv);
	perror("libm_swap_run: execv");
	return 2;
}
