// RTS_DEBUG build of production GameMemory.cpp: exercises the debug-only DMA
// pointer-alignment check and the W3D pool size asserts with sizes that are
// not multiples of MEM_BOUND_ALIGNMENT (the asserts must compare rounded sizes).
#include "ExpectedAlignment.h"
#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include "Common/Debug.h"
#include <cstddef>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#if !defined(RTS_DEBUG) || !defined(DEBUG_CRASHING) || !defined(MEMORYPOOL_DEBUG)
#error RTS_DEBUG allocator assertions must be compiled in
#endif
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); std::abort(); } } while (0)
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
// W3D pools are created with zero counts; the engine supplies them here.
void userMemoryAdjustPoolSize(const char *, Int& initial, Int& overflow)
{ if (initial <= 0) initial = 4; if (overflow <= 0) overflow = 4; }
static const PoolInitRec dmaParms[] = { { "dmaPool_16", 16, 4, 4 }, { "dmaPool_64", 64, 4, 4 } };
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{ *count = 2; *params = dmaParms; }
void userMemoryManagerInitPools() {}
// The engine's GameDebugInit (Common/System/Debug.cpp) needs GlobalData and the
// client, so it is linked by native_headless_main instead. This one does what it
// does to the allocator: initMemoryManager calls it once the allocator exists,
// and it allocates through the replaced operator new (CommandLine parsing,
// ClientInstance's std::string) before forwarding to the Lib logger. The
// allocator must not still treat that as recursive bootstrap allocation.
static bool gameDebugInitAllocated = false;
DEBUG_EXTERN_C void GameDebugInit(int flags)
{
 if (DebugGetFlags() != 0) return;
 std::string instanceName(64, 'x');
 instanceName += "-instance";
 gameDebugInitAllocated = instanceName.size() == 73;
 DebugInit(flags);
}
void* createW3DMemPool(const char *poolName, int allocationSize);
void* allocateFromW3DMemPool(void* pool, int allocationSize);
void* allocateFromW3DMemPool(void* pool, int allocationSize, const char* msg, int unused);
void freeFromW3DMemPool(void* pool, void* p);
int main()
{
 initMemoryManager();
 CHECK(gameDebugInitAllocated);
 for (int size : {1, 13, 17, 33, 4097}) {
  void *p = TheDynamicMemoryAllocator->allocateBytes(size, "debug-dma");
  CHECK(isAllocatorAligned(p));
  std::memset(p, 0x5a, size);
  TheDynamicMemoryAllocator->freeBytes(p);
 }
 // Pools retain the name pointer, so names must outlive them.
 static const struct { const char *name; int size; } w3dPools[] = { {"w3d-13", 13}, {"w3d-24", 24}, {"w3d-37", 37} };
 for (const auto &entry : w3dPools) {
  const char *name = entry.name; const int size = entry.size;
  void *pool = createW3DMemPool(name, size);
  CHECK(pool == createW3DMemPool(name, size));
  void *a = allocateFromW3DMemPool(pool, size);
  void *b = allocateFromW3DMemPool(pool, size, "w3d-msg", 0);
  CHECK(isAllocatorAligned(a));
  CHECK(isAllocatorAligned(b));
  std::memset(a, 0x11, size); std::memset(b, 0x22, size);
  freeFromW3DMemPool(pool, b);
  freeFromW3DMemPool(pool, a);
 }
 std::puts("debug_w3d passed");
 return 0;
}
