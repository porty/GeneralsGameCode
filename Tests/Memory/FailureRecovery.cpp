#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <new>
#define CHECK(x) do { if (!(x)) std::abort(); } while (0)
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
extern int gameMemoryFailureCountdown;
static int rejection;
void userMemoryAdjustPoolSize(const char *, Int &initial, Int&) {
    if (rejection == 1) initial = -1;
}
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{ *count = 0; *params = nullptr; }
void userMemoryManagerInitPools() {
    if (rejection == 2) throw ERROR_OUT_OF_MEMORY;
}
int main() {
    // Every allocation in the default bootstrap: factory, DMA, seven pools,
    // seven blob objects and seven blob backing allocations.
    for (int stage = 0; stage < 23; ++stage) {
        gameMemoryFailureCountdown = stage;
        bool failed = false;
        try { initMemoryManager(); } catch (ErrorCode) { failed = true; }
        CHECK(failed);
        CHECK(!TheMemoryPoolFactory && !TheDynamicMemoryAllocator);
        CHECK(!isMemoryManagerOfficiallyInited());
        gameMemoryFailureCountdown = -1;
        initMemoryManager();
        void *p = TheDynamicMemoryAllocator->allocateBytesImplementation(37);
        TheDynamicMemoryAllocator->freeBytes(p);
        shutdownMemoryManager();
    }
    for (rejection = 1; rejection <= 2; ++rejection) {
        bool failed = false;
        try { initMemoryManager(); } catch (ErrorCode) { failed = true; }
        CHECK(failed && !TheMemoryPoolFactory && !TheDynamicMemoryAllocator);
    }
    rejection = 0;
    initMemoryManager();
    void *p = TheDynamicMemoryAllocator->allocateBytesImplementation(4097);
    TheDynamicMemoryAllocator->freeBytes(p);
    shutdownMemoryManager();
}
