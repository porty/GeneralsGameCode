#include <initializer_list>
#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include "Lib/Debug.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>
#ifndef DEBUG_CRASHING
#error Native assertions must remain effective
#endif
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); std::abort(); }; } while (0)
int main()
{
 MemoryPoolFactory factory; factory.init();
 for (int size = 1; size < 100; size += 2) {
  MemoryPool pool;
  pool.init(&factory, "guard-runtime", size, 4, 4);
  auto *p = static_cast<unsigned char *>(pool.allocateBlockImplementation("guard-test"));
  CHECK(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
  std::memset(p, 0xa5, size);
  pool.freeBlock(p);
 }
 auto *dma = factory.createDynamicMemoryAllocator(0, nullptr);
 for (int size = 1; size < 100; size += 2) {
  void *p = dma->allocateBytes(size, "odd-dma");
  CHECK(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
  std::memset(p, 0x5a, size);
  dma->freeBytes(p);
 }
 factory.destroyDynamicMemoryAllocator(dma);
 for (bool over : {false, true}) {
  int output[2]; CHECK(pipe(output) == 0);
  pid_t child = fork(); CHECK(child >= 0);
  if (!child) {
   close(output[0]); dup2(output[1], STDERR_FILENO); close(output[1]);
   MemoryPool pool; pool.init(&factory, "corrupt-wall", 17, 4, 4);
   auto *p = static_cast<unsigned char *>(pool.allocateBlockImplementation("guard-test"));
   p[over ? pool.getAllocationSize() : -1] ^= 1;
   pool.freeBlock(p);
   _exit(0);
  }
  close(output[1]);
  char buffer[16384]; size_t used = 0; ssize_t count;
  while ((count = read(output[0], buffer + used, sizeof(buffer)-1-used)) > 0) used += count;
  buffer[used] = 0; close(output[0]);
  int status; CHECK(waitpid(child, &status, 0) == child);
  CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
  CHECK(std::strstr(buffer, over ? "memory overrun" : "memory underrun"));
 }
}
