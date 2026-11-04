// RTS_DEBUG build of production GameMemory.cpp: exercises the debug-only DMA
// pointer-alignment check and the W3D pool size asserts with sizes that are
// not multiples of MEM_BOUND_ALIGNMENT (the asserts must compare rounded sizes).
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
// client; only the Lib logger it forwards to is needed here.
DEBUG_EXTERN_C void GameDebugInit(int flags) { if (DebugGetFlags() == 0) DebugInit(flags); }
void* createW3DMemPool(const char *poolName, int allocationSize);
void* allocateFromW3DMemPool(void* pool, int allocationSize);
void* allocateFromW3DMemPool(void* pool, int allocationSize, const char* msg, int unused);
void freeFromW3DMemPool(void* pool, void* p);
int main()
{
 initMemoryManager();
 for (int size : {1, 13, 17, 33, 4097}) {
  void *p = TheDynamicMemoryAllocator->allocateBytes(size, "debug-dma");
  CHECK(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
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
  CHECK(reinterpret_cast<uintptr_t>(a) % alignof(std::max_align_t) == 0);
  CHECK(reinterpret_cast<uintptr_t>(b) % alignof(std::max_align_t) == 0);
  std::memset(a, 0x11, size); std::memset(b, 0x22, size);
  freeFromW3DMemPool(pool, b);
  freeFromW3DMemPool(pool, a);
 }
 std::puts("debug_w3d passed");
 return 0;
}
