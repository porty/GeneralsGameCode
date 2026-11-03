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
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{ *count = 0; *params = nullptr; }
void userMemoryManagerInitPools() {}
struct Lifetime {
    int *value;
    Lifetime() {
        CHECK(TheDynamicMemoryAllocator == nullptr);
        const size_t oversized = static_cast<size_t>(INT_MAX) + 1;
        bool rejected = false;
        try { void *p = ::operator new(oversized); ::operator delete(p); } catch (ErrorCode) { rejected = true; }
        CHECK(rejected && TheDynamicMemoryAllocator == nullptr);
        rejected = false;
        try { void *p = ::operator new[](oversized); ::operator delete[](p); } catch (ErrorCode) { rejected = true; }
        CHECK(rejected && TheDynamicMemoryAllocator == nullptr);
        rejected = false;
        try { STLSpecialAlloc::allocate(oversized); } catch (ErrorCode) { rejected = true; }
        CHECK(rejected && TheDynamicMemoryAllocator == nullptr);
        rejected = false;
        try { void *p = ::operator new(oversized, __FILE__, __LINE__); ::operator delete(p); }
        catch (ErrorCode) { rejected = true; }
        CHECK(rejected && TheDynamicMemoryAllocator == nullptr);
        rejected = false;
        try { void *p = ::operator new[](oversized, __FILE__, __LINE__); ::operator delete[](p); }
        catch (ErrorCode) { rejected = true; }
        CHECK(rejected && TheDynamicMemoryAllocator == nullptr);
        for (int stage = 0; stage < 23; ++stage) {
            gameMemoryFailureCountdown = stage;
            bool failed = false;
            try { void *p = ::operator new(sizeof(int)); ::operator delete(p); } catch (ErrorCode) { failed = true; }
            CHECK(failed && !TheMemoryPoolFactory && !TheDynamicMemoryAllocator);
            CHECK(!isMemoryManagerOfficiallyInited());
        }
        gameMemoryFailureCountdown = -1;
        value = new int(73);
    }
    ~Lifetime() { CHECK(*value == 73); delete value; }
} lifetime;
int main() {
    CHECK(!isMemoryManagerOfficiallyInited());
    DynamicMemoryAllocator *original = TheDynamicMemoryAllocator;
    initMemoryManager();
    CHECK(isMemoryManagerOfficiallyInited());
    CHECK(original == TheDynamicMemoryAllocator);
    int *scalar = new int(42);
    char *array = new char[4097];
    array[4096] = 9;
    CHECK(*scalar == 42 && array[4096] == 9);
    delete scalar;
    delete[] array;
    void *stl = STLSpecialAlloc::allocate(123);
    STLSpecialAlloc::deallocate(stl, 123);
    shutdownMemoryManager();
    CHECK(TheDynamicMemoryAllocator == original);
    // The pre-main allocator and locks outlive the final global delete.
}
