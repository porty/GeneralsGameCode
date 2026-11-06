// Production WorkerProcess.cpp natively (posix_spawn): output capture, exit
// codes, Windows-style command line splitting, kill, and a failed start.
#include "Utility/compat.h"
#include "Headless/headless_startup.h"
#include "Precompiled/BasePrecomp.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/GameMemory.h"
#include "Common/UnicodeString.h"
#include "Common/CriticalSection.h"
#include "Common/WorkerProcess.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)
// The engine's WinMain memory setup: critical sections, then initMemoryManager
// with the production pool tables and GameDebugInit (headless::Startup).

static void runToEnd(WorkerProcess &worker)
{
 for (int i = 0; i < 1000 && !worker.isDone(); ++i)
 {
  worker.update();
  usleep(10000);
 }
 CHECK(worker.isDone());
 CHECK(!worker.isRunning());
}

int main()
{
 headless::Startup startup;
 startup.initMemory();
 {
  // Output on stdout and stderr, \r replaced as on Windows, the exit code.
  WorkerProcess worker;
  CHECK(worker.startProcess(UnicodeString(L"/bin/sh -c \"printf 'one\\r\\n'; echo two >&2; exit 3\"")));
  CHECK(worker.isRunning());
  runToEnd(worker);
  CHECK(worker.getExitCode() == 3);
  CHECK(strcmp(worker.getStdOutput().str(), "one \ntwo\n") == 0);

  // CommandLineToArgvW splitting: quoted spaces, \" and backslashes.
  WorkerProcess args;
  CHECK(args.startProcess(UnicodeString(L"\"/bin/sh\" -c \"printf '[%s]' \\\"$@\\\"\" x \"a b\" c\\\\d \"e\\\"f\" \"g\\\\\\\\\" h")));
  runToEnd(args);
  CHECK(args.getExitCode() == 0);
  CHECK(strcmp(args.getStdOutput().str(), "[a b][c\\\\d][e\"f][g\\\\][h]") == 0);

  // A long-running worker is killed and reaped.
  WorkerProcess sleeper;
  CHECK(sleeper.startProcess(UnicodeString(L"/bin/sh -c \"sleep 30\"")));
  sleeper.update();
  CHECK(sleeper.isRunning() && !sleeper.isDone());
  sleeper.kill();
  CHECK(!sleeper.isRunning() && !sleeper.isDone());

  // A missing executable does not start.
  WorkerProcess missing;
  CHECK(!missing.startProcess(UnicodeString(L"/nonexistent/worker -x")));
  CHECK(!missing.isRunning());
  CHECK(!WorkerProcess().startProcess(UnicodeString(L"   ")));
 }
 startup.shutdownFileSystems(); // GlobalData, which GameDebugInit created
 startup.shutdownMemory();
 return 0;
}
