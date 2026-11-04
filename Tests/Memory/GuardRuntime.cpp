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
#if defined(EXPECT_CHECKPOINT) && !defined(MEMORYPOOL_CHECKPOINTING)
#error Checkpointing required
#endif
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); std::abort(); }; } while (0)
#ifdef MEMORYPOOL_CHECKPOINTING
static bool reportContains(DynamicMemoryAllocator *dma, int flags, const char *tag)
{
 DebugSetFlags(DEBUG_FLAG_LOG_TO_CONSOLE);
 FILE *capture = tmpfile(); CHECK(capture);
 int saved = dup(STDERR_FILENO); CHECK(saved >= 0);
 CHECK(dup2(fileno(capture), STDERR_FILENO) >= 0);
 dma->debugCheckpointReport(flags, 1, 3, "raw");
 fflush(stderr); CHECK(dup2(saved, STDERR_FILENO) >= 0); close(saved);
 rewind(capture); char text[16384]; size_t n=fread(text,1,sizeof(text)-1,capture);
 text[n]=0; fclose(capture); return std::strstr(text,tag)!=nullptr;
}
#endif
int main()
{
 MemoryPoolFactory factory; factory.init();
 for (int size = 1; size < 100; size += 2) {
  MemoryPool pool;
  pool.init(&factory, "guard-runtime", size, 4, 4);
  void *blocks[13];
  for (int pass=0;pass<2;++pass) {
   for (auto &p : blocks) {
    p = pool.allocateBlockImplementation("guard-test");
    CHECK(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
    std::memset(p, 0xa5, size);
   }
   for (auto p : blocks) pool.freeBlock(p);
  }
 }
 #ifdef MEMORYPOOL_CHECKPOINTING
 CHECK(factory.debugSetCheckpoint() == 1);
#endif
 auto *dma = factory.createDynamicMemoryAllocator(0, nullptr);
 for (int size = 1; size < 100; size += 2) {
  void *p = dma->allocateBytes(size, "odd-dma");
  CHECK(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
  std::memset(p, 0x5a, size);
  dma->freeBytes(p);
 }
 void *raw[7];
 for (int i=0;i<7;++i) { raw[i]=dma->allocateBytes(4097+i,"raw-list"); CHECK(reinterpret_cast<uintptr_t>(raw[i]) % alignof(std::max_align_t)==0); }
#ifdef MEMORYPOOL_CHECKPOINTING
 CHECK(factory.debugSetCheckpoint() == 2);
#endif
#ifdef MEMORYPOOL_CHECKPOINTING
 CHECK(reportContains(dma, REPORT_CP_LEAKS, "raw-list"));
 dma->freeBytes(raw[3]);
 CHECK(reportContains(dma, REPORT_CP_TRANSIENT, "raw-list"));
 dma->debugResetCheckpoints();
 CHECK(!reportContains(dma, REPORT_CP_ALL, "raw-list"));
#endif
#ifndef MEMORYPOOL_CHECKPOINTING
 dma->freeBytes(raw[3]);
#endif
 for (int i : {6,0,4,1,5,2}) dma->freeBytes(raw[i]);
 factory.destroyDynamicMemoryAllocator(dma);
#ifdef MEMORYPOOL_CHECKPOINTING
 factory.debugResetCheckpoints();
 CHECK(factory.getCurCheckpoint() == 0);
#endif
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
