// Production WorkerProcess.cpp natively (posix_spawn): output capture, exit
// codes, Windows-style command line splitting, kill, and a failed start.
// Under a user-mode emulator (qemu-user runs posix_spawn's CLONE_VFORK clone as
// a fork, so the child's exec failure never reaches the parent; batch 45: the
// x86-64 build under qemu-x86_64 the same) the missing executable "starts"
// and its worker ends with 127, the shell's "not found", instead.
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
#include <string>
#include <unistd.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)
// The emulator's path when one runs this process (its /proc/self/exe is the
// program, /proc/thread-self/exe the emulator), else empty.
static std::string userModeEmulator()
{
 char self[4096] = {}, thread[4096] = {};
 if (readlink("/proc/self/exe", self, sizeof(self) - 1) <= 0 || readlink("/proc/thread-self/exe", thread, sizeof(thread) - 1) <= 0)
  return std::string();
 return strcmp(self, thread) == 0 ? std::string() : std::string(thread);
}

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
  const std::string emulator = userModeEmulator();
  if (emulator.empty())
  {
   CHECK(!missing.startProcess(UnicodeString(L"/nonexistent/worker -x")));
   CHECK(!missing.isRunning());
  }
  else
  {
   printf("worker_process: under %s the missing executable's start is the child's exit 127\n", emulator.c_str());
   if (missing.startProcess(UnicodeString(L"/nonexistent/worker -x")))
   {
    runToEnd(missing);
    CHECK(missing.getExitCode() == 127);
   }
  }
  CHECK(!WorkerProcess().startProcess(UnicodeString(L"   ")));
 }
 startup.shutdownFileSystems(); // GlobalData, which GameDebugInit created
 startup.shutdownMemory();
 return 0;
}
