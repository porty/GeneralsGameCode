// Utility/process_arguments.h: the OS command line equals main's argv, including
// empty and space-containing arguments, and is available before main (a static
// initializer reads it, as GameDebugInit does from the first allocation).
#include "Utility/process_arguments.h"

#include <cstdio>
#include <cstring>

static int s_staticArgc = -1;
static char **s_staticArgv = nullptr;
static const bool s_readBeforeMain = getProcessArguments(s_staticArgc, s_staticArgv);

int main(int argc, char **argv)
{
	int osArgc = 0;
	char **osArgv = nullptr;
	bool ok = s_readBeforeMain && getProcessArguments(osArgc, osArgv)
		&& osArgc == argc && s_staticArgc == argc && s_staticArgv == osArgv && osArgv[argc] == nullptr;
	for (int i = 0; ok && i < argc; ++i)
		ok = std::strcmp(osArgv[i], argv[i]) == 0;
	// The test passes these; without them the comparison above still holds.
	ok = ok && argc == 4 && std::strcmp(argv[1], "two words") == 0 && argv[2][0] == 0 && std::strcmp(argv[3], "-last") == 0;
	std::printf("process arguments: %s\n", ok ? "match" : "MISMATCH");
	return ok ? 0 : 1;
}
